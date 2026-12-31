#include "UpdateWorker.hpp"

#include "rmw/base/Limits.hpp"
#include "rmw/base/Log.hpp"
#include "rmw/base/Utf.hpp"
#include "rmw/base/Version.hpp"
#include "rmw/json/Json.hpp"
#include "rmw/platform/FileSystem.hpp"
#include "rmw/platform/Pipe.hpp"
#include "rmw/platform/Process.hpp"
#include "rmw/platform/Updates.hpp"

#include <windows.h>

#include <array>
#include <chrono>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <utility>

namespace rmw::core
{
namespace
{

namespace fs = std::filesystem;
using namespace std::chrono_literals;
using json::Json;

constexpr std::uint64_t kWorkerMemoryLimit = 192ull << 20;
constexpr auto kWorkerTimeout = 45min; // a large setup on a slow connection
constexpr auto kPoll = 250ms;

fs::path reportFile(const fs::path& dataDirectory)
{
    return updatesFolder(dataDirectory) / L"report.json";
}

std::optional<Json> readReport(const fs::path& dataDirectory)
{
    auto bytes = platform::readFileLimited(reportFile(dataDirectory), limits::kUpdateStateMaxBytes);
    if (!bytes)
    {
        return std::nullopt;
    }
    auto parsed = json::parse(std::string_view(reinterpret_cast<const char*>(bytes->data()), bytes->size()));
    if (!parsed || !parsed->is_object())
    {
        return std::nullopt;
    }
    return std::move(*parsed);
}

Result<void> writeReport(const fs::path& dataDirectory, const Json& value)
{
    const std::string body = json::dump(value);
    return platform::writeFileAtomic(reportFile(dataDirectory), std::as_bytes(std::span(body)));
}

Look failedLook(std::string why)
{
    return {.result = LookResult::Failed, .version = {}, .sha256 = {}, .error = std::move(why)};
}

platform::HttpGate gateOf(const updates::Source& source)
{
    return [source](std::string_view url) -> std::optional<platform::HttpTarget> {
        const auto address = source.address(url);
        if (!address)
        {
            return std::nullopt;
        }
        return platform::HttpTarget{address->secure, utf8To16Lossy(address->host), address->port,
                                    utf8To16Lossy(address->path)};
    };
}

// What the worker found, for its report.
Result<Json> lookAndBring(const fs::path& dataDirectory)
{
    const updates::Source source = updateSource();
    const auto gate = gateOf(source);
    auto text = platform::httpRead(source.checksumsUrl(), gate, limits::kUpdateChecksumsMaxBytes);
    if (!text)
    {
        return std::unexpected(std::move(text.error()).withContext("SHA256SUMS.txt"));
    }
    const auto offer = updates::parseChecksums(*text);
    if (!offer)
    {
        return std::unexpected(offer.error());
    }
    const auto current = domain::SemVer::parse(kVersion);
    if (!current)
    {
        return std::unexpected(current.error());
    }
    const std::string version = offer->version.toString();
    if (offer->version <= *current)
    {
        log::info("updates: {} is the latest; nothing newer than this one", version);
        return Json{{"state", "newest"}};
    }
    const Json ready{{"state", "ready"}, {"version", version}, {"sha256", offer->sha256}};
    const fs::path setup =
        updatesFolder(dataDirectory) / fs::path(utf8To16Lossy(updates::installerName(offer->version)));
    if (const auto there = platform::sha256OfFile(setup, limits::kUpdateInstallerMaxBytes);
        there && *there == offer->sha256)
    {
        return ready;
    }
    log::info("updates: version {} is out; downloading its setup", version);
    if (auto told = writeReport(dataDirectory, Json{{"state", "downloading"}, {"version", version}}); !told)
    {
        return std::unexpected(std::move(told.error()));
    }
    fs::path part = setup;
    part += L".part";
    std::error_code ec;
    fs::remove(part, ec); // half of one, from a worker that was ended
    const auto brought = platform::httpDownload(source.installerUrl(offer->version), gate, part,
                                                limits::kUpdateInstallerMaxBytes);
    if (!brought)
    {
        return std::unexpected(brought.error());
    }
    if (*brought != offer->sha256)
    {
        fs::remove(part, ec);
        return fail(ErrorCode::InvalidData, "the setup is not the one SHA256SUMS.txt names; thrown away");
    }
    if (auto placed = platform::replaceFile(part, setup); !placed)
    {
        fs::remove(part, ec);
        return std::unexpected(std::move(placed.error()));
    }
    log::info("updates: the setup of version {} is here, checked", version);
    return ready;
}

} // namespace

updates::Source updateSource()
{
    std::array<wchar_t, 64> value{};
    const DWORD length =
        GetEnvironmentVariableW(L"RMW_UPDATE_SOURCE", value.data(), static_cast<DWORD>(value.size()));
    if (length > 0 && length < value.size())
    {
        if (auto local = updates::Source::local(utf16To8Lossy(std::wstring_view(value.data(), length))))
        {
            return std::move(*local);
        }
    }
    return updates::Source::github();
}

fs::path updatesFolder(const fs::path& dataDirectory)
{
    return dataDirectory / L"updates";
}

Look lookInWorker(const fs::path& dataDirectory, bool asked, const std::stop_token& stop,
                  const std::function<void()>& downloading)
{
    std::error_code ec;
    fs::create_directories(updatesFolder(dataDirectory), ec);
    fs::remove(reportFile(dataDirectory), ec);
    if (ec)
    {
        // An old report would be read as this look's.
        return failedLook("the last report is in the way: " + std::to_string(ec.value()));
    }
    auto self = platform::currentExecutable();
    if (!self)
    {
        return failedLook(self.error().toString());
    }
    platform::ChildOptions options;
    options.memoryLimitBytes = kWorkerMemoryLimit;
    options.noChildProcesses = true;
    const std::wstring arguments = L"--update-worker --data-dir " +
                                   platform::quoteArgument(dataDirectory.native()) +
                                   (asked ? L" --asked" : L"");
    auto child = platform::ChildProcess::spawn(*self, arguments, options);
    if (!child)
    {
        return failedLook(child.error().toString());
    }
    const auto deadline = std::chrono::steady_clock::now() + kWorkerTimeout;
    bool told = false;
    std::optional<std::uint32_t> code;
    for (code = child->wait(kPoll); !code; code = child->wait(kPoll))
    {
        if (stop.stop_requested())
        {
            child->terminate();
            return {.result = LookResult::Stopped, .version = {}, .sha256 = {}, .error = {}};
        }
        if (std::chrono::steady_clock::now() > deadline)
        {
            child->terminate();
            return failedLook("it took too long");
        }
        if (!told)
        {
            const auto report = readReport(dataDirectory);
            told = report && json::stringOr(*report, "state", "") == "downloading";
            if (told)
            {
                downloading();
            }
        }
    }
    const auto report = readReport(dataDirectory);
    const std::string state = report ? json::stringOr(*report, "state", "") : std::string();
    if (*code != 0 || state.empty() || state == "downloading")
    {
        return failedLook("the update worker stopped (exit code " + std::to_string(*code) + ")");
    }
    if (state == "ready")
    {
        return {.result = LookResult::Ready,
                .version = json::stringOr(*report, "version", ""),
                .sha256 = json::stringOr(*report, "sha256", ""),
                .error = {}};
    }
    if (state == "newest" || state == "later")
    {
        return {.result = state == "newest" ? LookResult::Newest : LookResult::Later,
                .version = {},
                .sha256 = {},
                .error = {}};
    }
    return failedLook(json::stringOr(*report, "error", "?"));
}

int runUpdateWorker(const fs::path& dataDirectory, bool asked)
{
    Json report;
    if (!asked && platform::meteredConnection())
    {
        log::info("updates: this connection is paid by what it carries; another time");
        report = Json{{"state", "later"}};
    }
    else if (auto looked = lookAndBring(dataDirectory))
    {
        report = std::move(*looked);
    }
    else
    {
        // No network, a server that is down, a full disk: said in the log only, and tried again later.
        log::info("updates: not this time: {}", looked.error().toString());
        report = Json{{"state", "failed"}, {"error", looked.error().message()}};
    }
    if (auto written = writeReport(dataDirectory, report); !written)
    {
        log::warn("update worker: {}", written.error().toString());
        return 1;
    }
    return 0;
}

} // namespace rmw::core
