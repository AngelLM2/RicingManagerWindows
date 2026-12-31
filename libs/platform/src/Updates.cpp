#include "rmw/platform/Updates.hpp"

#include "rmw/base/Limits.hpp"
#include "rmw/base/ScopeExit.hpp"
#include "rmw/base/Utf.hpp"
#include "rmw/platform/FileSystem.hpp"
#include "rmw/platform/WinError.hpp"

#include <windows.h>

#include <shellapi.h>
#include <wil/com.h>
#include <wil/resource.h>

#include <netlistmgr.h>
#include <objbase.h>
#include <winhttp.h>

#include <format>
#include <span>
#include <utility>
#include <vector>

namespace rmw::platform
{
namespace
{

constexpr int kTimeoutMs = 20'000; // of each step (a name, a connection, a piece), not of the whole
constexpr std::size_t kPieceBytes = std::size_t{256} << 10;
constexpr BYTE kLowBatteryPercent = 40;

using Internet = wil::unique_any<HINTERNET, decltype(&WinHttpCloseHandle), WinHttpCloseHandle>;
using TakePiece = std::function<Result<void>(std::span<const std::byte>)>;

// One question to one host. `next`: where a redirect points (the caller decides whether to follow).
Result<void> askOnce(const HttpTarget& target, std::uint64_t maxBytes, const TakePiece& take,
                     std::string& next)
{
    // Only the app's name: nothing about the person or the PC. The tests' server is this PC: no proxy.
    const Internet session(WinHttpOpen(
        L"RicingManager", target.secure ? WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY : WINHTTP_ACCESS_TYPE_NO_PROXY,
        WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
    if (!session)
    {
        return std::unexpected(lastError("WinHttpOpen"));
    }
    WinHttpSetTimeouts(session.get(), kTimeoutMs, kTimeoutMs, kTimeoutMs, kTimeoutMs);
    const Internet connection(WinHttpConnect(session.get(), target.host.c_str(), target.port, 0));
    if (!connection)
    {
        return std::unexpected(lastError("WinHttpConnect"));
    }
    const Internet request(WinHttpOpenRequest(connection.get(), L"GET", target.path.c_str(), nullptr,
                                              WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                              target.secure ? WINHTTP_FLAG_SECURE : 0));
    if (!request)
    {
        return std::unexpected(lastError("WinHttpOpenRequest"));
    }
    // Redirects are ours to judge, and nobody is told who asks.
    DWORD never = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    DWORD without = WINHTTP_DISABLE_COOKIES;
    if (WinHttpSetOption(request.get(), WINHTTP_OPTION_REDIRECT_POLICY, &never, sizeof(never)) == FALSE ||
        WinHttpSetOption(request.get(), WINHTTP_OPTION_DISABLE_FEATURE, &without, sizeof(without)) == FALSE)
    {
        return std::unexpected(lastError("WinHttpSetOption"));
    }
    if (WinHttpSendRequest(request.get(), WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0,
                           0) == FALSE ||
        WinHttpReceiveResponse(request.get(), nullptr) == FALSE)
    {
        return std::unexpected(lastError("no answer"));
    }
    DWORD status = 0;
    DWORD size = sizeof(status);
    if (WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                            WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX) == FALSE)
    {
        return std::unexpected(lastError("read the answer's status"));
    }
    if (status == 301 || status == 302 || status == 303 || status == 307 || status == 308)
    {
        std::wstring location(limits::kUpdateUrlMaxChars + 1, L'\0');
        size = static_cast<DWORD>(location.size() * sizeof(wchar_t));
        if (WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_LOCATION, WINHTTP_HEADER_NAME_BY_INDEX,
                                location.data(), &size, WINHTTP_NO_HEADER_INDEX) == FALSE)
        {
            return std::unexpected(lastError("read where the answer points"));
        }
        location.resize(size / sizeof(wchar_t)); // without the zero at its end
        next = utf16To8Lossy(location);
        return {};
    }
    if (status != HTTP_STATUS_OK)
    {
        return fail(status == HTTP_STATUS_NOT_FOUND ? ErrorCode::NotFound : ErrorCode::Io,
                    std::format("the server answered {}", status), status);
    }
    std::vector<std::byte> piece(kPieceBytes);
    std::uint64_t total = 0;
    while (true)
    {
        DWORD read = 0;
        if (WinHttpReadData(request.get(), piece.data(), static_cast<DWORD>(piece.size()), &read) == FALSE)
        {
            return std::unexpected(lastError("read the answer"));
        }
        if (read == 0)
        {
            return {};
        }
        total += read;
        if (total > maxBytes)
        {
            return fail(ErrorCode::LimitExceeded,
                        std::format("the answer is larger than {} bytes", maxBytes));
        }
        if (auto taken = take(std::span<const std::byte>(piece.data(), read)); !taken)
        {
            return taken;
        }
    }
}

Result<void> ask(std::string_view url, const HttpGate& gate, std::uint64_t maxBytes, const TakePiece& take)
{
    std::string at(url);
    for (int hop = 0; hop <= limits::kUpdateMaxRedirects; ++hop)
    {
        const auto target = gate(at);
        if (!target)
        {
            return fail(ErrorCode::AccessDenied, "the address is not one of GitHub's; not followed");
        }
        std::string next;
        if (auto asked = askOnce(*target, maxBytes, take, next); !asked)
        {
            return std::unexpected(std::move(asked.error()).withContext(utf16To8Lossy(target->host)));
        }
        if (next.empty())
        {
            return {};
        }
        at = std::move(next);
    }
    return fail(ErrorCode::LimitExceeded, "too many redirects");
}

Result<std::string> hashOf(HANDLE file, std::uint64_t maxBytes)
{
    auto hash = Sha256::create();
    if (!hash)
    {
        return std::unexpected(std::move(hash.error()));
    }
    std::vector<std::byte> piece(kPieceBytes);
    std::uint64_t total = 0;
    while (true)
    {
        DWORD read = 0;
        if (ReadFile(file, piece.data(), static_cast<DWORD>(piece.size()), &read, nullptr) == FALSE)
        {
            return std::unexpected(lastError("read file"));
        }
        if (read == 0)
        {
            break;
        }
        total += read;
        if (total > maxBytes)
        {
            return fail(ErrorCode::LimitExceeded, "the file is too large");
        }
        if (auto hashed = hash->update(std::span<const std::byte>(piece.data(), read)); !hashed)
        {
            return std::unexpected(std::move(hashed.error()));
        }
    }
    auto digest = hash->finish();
    if (!digest)
    {
        return std::unexpected(std::move(digest.error()));
    }
    return toHex(*digest);
}

// To read, with nobody writing or deleting meanwhile; a link is not followed.
Result<wil::unique_hfile> openStill(const std::filesystem::path& file)
{
    wil::unique_hfile opened(CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                                         FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_SEQUENTIAL_SCAN, nullptr));
    if (!opened)
    {
        return std::unexpected(lastError("open file"));
    }
    FILE_ATTRIBUTE_TAG_INFO tag{};
    if (GetFileInformationByHandleEx(opened.get(), FileAttributeTagInfo, &tag, sizeof(tag)) == FALSE)
    {
        return std::unexpected(lastError("read file attributes"));
    }
    if ((tag.FileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY)) != 0)
    {
        return fail(ErrorCode::InvalidData, "not a regular file (links and folders are refused)");
    }
    return opened;
}

} // namespace

Result<std::string> httpRead(std::string_view url, const HttpGate& gate, std::size_t maxBytes)
{
    std::string text;
    auto asked = ask(url, gate, maxBytes, [&text](std::span<const std::byte> piece) -> Result<void> {
        text.append(reinterpret_cast<const char*>(piece.data()), piece.size());
        return {};
    });
    if (!asked)
    {
        return std::unexpected(std::move(asked.error()));
    }
    return text;
}

Result<std::string> httpDownload(std::string_view url, const HttpGate& gate,
                                 const std::filesystem::path& target, std::uint64_t maxBytes)
{
    auto hash = Sha256::create();
    if (!hash)
    {
        return std::unexpected(std::move(hash.error()));
    }
    wil::unique_hfile file(
        CreateFileW(target.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr));
    if (!file)
    {
        return std::unexpected(lastError("create the download"));
    }
    ScopeExit removeTarget([&]() noexcept {
        file.reset();
        DeleteFileW(target.c_str());
    });
    auto asked = ask(url, gate, maxBytes, [&](std::span<const std::byte> piece) -> Result<void> {
        if (auto hashed = hash->update(piece); !hashed)
        {
            return hashed;
        }
        return writeAll(file.get(), piece);
    });
    if (!asked)
    {
        return std::unexpected(std::move(asked.error()));
    }
    if (FlushFileBuffers(file.get()) == FALSE)
    {
        return std::unexpected(lastError("flush the download"));
    }
    auto digest = hash->finish();
    if (!digest)
    {
        return std::unexpected(std::move(digest.error()));
    }
    removeTarget.release();
    return toHex(*digest);
}

Result<std::string> sha256OfFile(const std::filesystem::path& file, std::uint64_t maxBytes)
{
    auto opened = openStill(file);
    if (!opened)
    {
        return std::unexpected(std::move(opened.error()));
    }
    return hashOf(opened->get(), maxBytes);
}

Result<ChildProcess> startVerified(const std::filesystem::path& file, std::string_view sha256Hex,
                                   std::uint64_t maxBytes, const std::wstring& arguments)
{
    const auto opened = openStill(file);
    if (!opened)
    {
        return std::unexpected(opened.error());
    }
    auto hash = hashOf(opened->get(), maxBytes);
    if (!hash)
    {
        return std::unexpected(std::move(hash.error()));
    }
    if (*hash != sha256Hex)
    {
        return fail(ErrorCode::InvalidData, "the file is not the one that was checked");
    }
    // Still open here: what runs is what was read.
    return ChildProcess::spawn(file, arguments,
                               {.breakawayFromJob = true, .ownJob = false, .inheritHandles = {}});
}

bool meteredConnection() noexcept
{
    const HRESULT init = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const ScopeExit uninitialize([init]() noexcept {
        if (SUCCEEDED(init))
        {
            CoUninitialize();
        }
    });
    wil::com_ptr_nothrow<INetworkCostManager> costs;
    DWORD cost = 0;
    if (FAILED(CoCreateInstance(__uuidof(NetworkListManager), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&costs))) ||
        FAILED(costs->GetCost(&cost, nullptr)))
    {
        return false;
    }
    constexpr auto kPaid =
        static_cast<DWORD>(NLM_CONNECTION_COST_FIXED | NLM_CONNECTION_COST_VARIABLE |
                           NLM_CONNECTION_COST_OVERDATALIMIT | NLM_CONNECTION_COST_ROAMING);
    return (cost & kPaid) != 0;
}

PersonState personState() noexcept
{
    PersonState state;
    LASTINPUTINFO input{};
    input.cbSize = sizeof(input);
    if (GetLastInputInfo(&input) != FALSE)
    {
        const auto now = static_cast<DWORD>(GetTickCount64());
        state.idle = std::chrono::seconds((now - input.dwTime) / 1000);
    }
    QUERY_USER_NOTIFICATION_STATE shown = QUNS_ACCEPTS_NOTIFICATIONS;
    if (SUCCEEDED(SHQueryUserNotificationState(&shown)))
    {
        state.fullScreen =
            shown == QUNS_BUSY || shown == QUNS_RUNNING_D3D_FULL_SCREEN || shown == QUNS_PRESENTATION_MODE;
    }
    SYSTEM_POWER_STATUS power{};
    if (GetSystemPowerStatus(&power) != FALSE)
    {
        state.lowBattery = power.ACLineStatus == 0 && power.BatteryLifePercent < kLowBatteryPercent;
    }
    return state;
}

} // namespace rmw::platform
