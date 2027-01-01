#include "rmw/plugins/PluginFiles.hpp"

#include "rmw/base/Limits.hpp"
#include "rmw/base/Utf.hpp"
#include "rmw/domain/Images.hpp"
#include "rmw/domain/PathRules.hpp"
#include "rmw/platform/FileSystem.hpp"

#include <algorithm>
#include <format>
#include <span>
#include <system_error>
#include <utility>
#include <vector>

namespace rmw::plugins
{
namespace
{

namespace fs = std::filesystem;

constexpr std::size_t kHashMaxFiles = limits::kPackageMaxEntries;
constexpr std::uint64_t kHashMaxBytes = 64u << 20;

// The files in it, by their names inside ("icons/sun.svg"), sorted.
Result<std::vector<std::pair<std::string, fs::path>>> filesOf(const fs::path& folder)
{
    std::vector<std::pair<std::string, fs::path>> files;
    std::error_code ec;
    for (fs::recursive_directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec))
    {
        if (!it->is_regular_file(ec))
        {
            continue;
        }
        if (files.size() >= kHashMaxFiles)
        {
            return fail(ErrorCode::LimitExceeded, "too many files");
        }
        files.emplace_back(utf16To8Lossy(it->path().lexically_relative(folder).generic_wstring()), it->path());
    }
    if (ec)
    {
        return fail(ErrorCode::Io, ec.message());
    }
    std::ranges::sort(files);
    return files;
}

} // namespace

std::string folderStamp(const fs::path& folder)
{
    const auto files = filesOf(folder);
    if (!files)
    {
        return {};
    }
    std::uint64_t mixed = 14'695'981'039'346'656'037U; // FNV-1a
    const auto mix = [&mixed](std::string_view bytes) {
        for (const char c : bytes)
        {
            mixed = (mixed ^ static_cast<unsigned char>(c)) * 1'099'511'628'211U;
        }
    };
    for (const auto& [name, file] : *files)
    {
        std::error_code ec;
        const auto size = fs::file_size(file, ec);
        const auto written = fs::last_write_time(file, ec).time_since_epoch().count();
        mix(std::format("{}|{}|{};", name, size, written));
    }
    return std::format("{:016x}", mixed);
}

Result<std::string> folderHash(const fs::path& folder)
{
    auto files = filesOf(folder);
    if (!files)
    {
        return std::unexpected(std::move(files.error()));
    }
    auto sha = platform::Sha256::create();
    if (!sha)
    {
        return std::unexpected(std::move(sha.error()));
    }
    std::uint64_t left = kHashMaxBytes;
    for (const auto& [name, file] : *files)
    {
        auto bytes = platform::readFileLimited(file, left);
        if (!bytes)
        {
            return std::unexpected(std::move(bytes.error()).withContext(name));
        }
        left -= bytes->size();
        if (domain::hasExtension(name, {"toml", "luau", "slint"}))
        {
            std::erase(*bytes, std::byte{'\r'});
        }
        const std::string head = std::format("{}|{}|", name, bytes->size());
        for (const auto part : {std::as_bytes(std::span(head)), std::span<const std::byte>(*bytes)})
        {
            if (auto fed = sha->update(part); !fed)
            {
                return std::unexpected(std::move(fed.error()));
            }
        }
    }
    auto digest = sha->finish();
    if (!digest)
    {
        return std::unexpected(std::move(digest.error()));
    }
    return platform::toHex(*digest);
}

Result<std::string> readPluginText(const std::filesystem::path& file, std::uint64_t maxBytes)
{
    auto bytes = platform::readFileLimited(file, maxBytes);
    if (!bytes)
    {
        return std::unexpected(std::move(bytes.error()));
    }
    return std::string(reinterpret_cast<const char*>(bytes->data()), bytes->size());
}

Result<LoadedManifest> readPluginManifest(const std::filesystem::path& folder,
                                          domain::Diagnostics* diagnostics)
{
    auto text = readPluginText(folder / L"plugin.toml", limits::kManifestMaxBytes);
    if (!text)
    {
        return std::unexpected(std::move(text.error()).withContext("plugin.toml"));
    }
    LoadedManifest loaded;
    auto manifest = domain::parsePluginManifest(*text, loaded.diagnostics, {});
    if (diagnostics != nullptr)
    {
        *diagnostics = loaded.diagnostics;
    }
    if (!manifest)
    {
        return std::unexpected(std::move(manifest.error()));
    }
    loaded.manifest = std::move(*manifest);
    return loaded;
}

Result<std::filesystem::path> pluginImageFile(const std::filesystem::path& folder,
                                              std::string_view packagePath)
{
    auto valid = domain::validatePackagePath(packagePath);
    if (!valid)
    {
        return std::unexpected(std::move(valid.error()));
    }
    if (!domain::hasExtension(*valid, {"png", "jpg", "jpeg", "svg"}))
    {
        return fail(ErrorCode::InvalidData, "expected a .png, .jpg or .svg file");
    }
    auto root = platform::finalPath(folder);
    auto file = platform::finalPath(folder / std::filesystem::path(utf8To16Lossy(*valid)));
    if (!root || !file || !platform::isWithin(*file, *root))
    {
        return fail(ErrorCode::AccessDenied,
                    std::format("'{}' is not a file in the plugin's folder", *valid));
    }
    auto bytes = platform::readFileLimited(*file, kPluginImageMaxBytes);
    if (!bytes)
    {
        return std::unexpected(std::move(bytes.error()));
    }
    if (!domain::hasExtension(*valid, {"svg"}))
    {
        const auto size = domain::rasterImageSize(*bytes);
        if (!size || size->width == 0 || size->height == 0 || size->width > kPluginImageMaxSide ||
            size->height > kPluginImageMaxSide)
        {
            return fail(ErrorCode::InvalidData,
                        std::format("'{}' is not a PNG or JPEG of at most {} x {} pixels", *valid,
                                    kPluginImageMaxSide, kPluginImageMaxSide));
        }
    }
    return std::move(*file);
}

} // namespace rmw::plugins
