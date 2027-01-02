#include "rmw/settings/Model.hpp"

#include "rmw/base/Limits.hpp"
#include "rmw/base/Utf.hpp"
#include "rmw/domain/CursorFiles.hpp"
#include "rmw/domain/Images.hpp"
#include "rmw/domain/Parts.hpp"
#include "rmw/domain/PathRules.hpp"
#include "rmw/domain/RiceParser.hpp"
#include "rmw/domain/RiceWriter.hpp"
#include "rmw/domain/SoundFiles.hpp"
#include "rmw/platform/FileSystem.hpp"

#include <algorithm>
#include <array>
#include <cwctype>
#include <format>
#include <fstream>
#include <initializer_list>
#include <ranges>
#include <utility>

namespace rmw::settings
{
namespace
{

namespace fs = std::filesystem;

constexpr std::uint64_t kVideoMaxBytes = std::uint64_t{4} << 30; // the core's own limit
constexpr std::uint64_t kSettingsMaxBytes = 1u << 20;
constexpr std::size_t kFolderFilesMax = 500;
constexpr std::size_t kEntryColors = 7; // of its palette, shown in a row

constexpr std::initializer_list<std::string_view> kImageExtensions = {"jpg", "jpeg", "png", "bmp"};
constexpr std::initializer_list<std::string_view> kVideoExtensions = {"mp4", "m4v", "webm"};
constexpr std::initializer_list<std::string_view> kCursorExtensions = {"cur", "ani", "inf"};

std::string utf8(const fs::path& path)
{
    return utf16To8Lossy(path.native());
}

bool isLink(const fs::path& path)
{
    std::error_code ec;
    const auto status = fs::symlink_status(path, ec);
    return ec || fs::is_symlink(status) || fs::is_other(status);
}

// A name that is a valid package path component: letters, digits, spaces, '.', '-', '_' (others
// become '-'), no trailing dots or spaces, not too long.
Result<platform::Sha256Digest> hashFile(const fs::path& file)
{
    auto hash = platform::Sha256::create();
    if (!hash)
    {
        return std::unexpected(std::move(hash.error()));
    }
    std::ifstream in(file, std::ios::binary);
    if (!in)
    {
        return fail(ErrorCode::Io, std::format("cannot read {}", utf8(file)));
    }
    std::array<char, std::size_t{64} * 1024> buffer{};
    while (in)
    {
        in.read(buffer.data(), buffer.size());
        const auto read = static_cast<std::size_t>(in.gcount());
        if (read == 0)
        {
            break;
        }
        if (auto updated = hash->update(std::as_bytes(std::span(buffer.data(), read))); !updated)
        {
            return std::unexpected(std::move(updated.error()));
        }
    }
    return hash->finish();
}

bool sameContent(const fs::path& a, const fs::path& b)
{
    std::error_code ec;
    if (fs::file_size(a, ec) != fs::file_size(b, ec) || ec)
    {
        return false;
    }
    auto first = hashFile(a);
    auto second = hashFile(b);
    return first && second && *first == *second;
}

// Copies one file into `folder` under `name` (or "name 2.ext"...): the same content already there
// is reused. Returns the file name used.
Result<std::string> copyInto(const fs::path& source, const fs::path& folder, const std::string& name,
                             std::uint64_t maxBytes)
{
    if (isLink(source))
    {
        return fail(ErrorCode::AccessDenied, std::format("{} is a link; pick the file itself", utf8(source)));
    }
    std::error_code ec;
    fs::create_directories(folder, ec);
    const fs::path base(utf8To16Lossy(name));
    for (int attempt = 1; attempt < 1000; ++attempt)
    {
        const std::wstring stem = base.stem().native();
        const fs::path candidate =
            attempt == 1 ? base : fs::path(std::format(L"{} {}{}", stem, attempt, base.extension().native()));
        const fs::path target = folder / candidate;
        if (fs::exists(target, ec))
        {
            if (sameContent(source, target))
            {
                return utf8(candidate);
            }
            continue;
        }
        if (auto copied = platform::copyHashed(source, target, maxBytes); !copied)
        {
            return std::unexpected(std::move(copied.error()));
        }
        return utf8(candidate);
    }
    return fail(ErrorCode::AlreadyExists, std::format("too many files called {}", name));
}

std::string extensionOf(const fs::path& path)
{
    std::string extension = utf8(path.extension());
    if (!extension.empty())
    {
        extension.erase(0, 1);
    }
    std::ranges::transform(extension, extension.begin(), [](char c) {
        return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
    });
    return extension;
}

bool hasOneOf(const fs::path& path, std::initializer_list<std::string_view> extensions)
{
    return std::ranges::find(extensions, extensionOf(path)) != extensions.end();
}

std::string zoneKey(Zone zone)
{
    switch (zone)
    {
    case Zone::Left:
        return "left";
    case Zone::Center:
        return "center";
    case Zone::Right:
        return "right";
    }
    return "left";
}

bool equivalentFolders(const fs::path& a, const fs::path& b)
{
    std::error_code ec;
    const auto left = fs::absolute(a, ec).lexically_normal().native();
    const auto right = fs::absolute(b, ec).lexically_normal().native();
    return std::ranges::equal(left, right,
                              [](wchar_t x, wchar_t y) { return std::towlower(x) == std::towlower(y); });
}

} // namespace

namespace
{

// A picture of the whole of a look, in its folder.
constexpr std::array<const wchar_t*, 2> kWholePictures = {L"preview.jpg", L"preview.png"};

struct MaterialNames
{
    domain::DeskStyle widget;
    domain::BarBackground::Kind bar;
};
constexpr std::array<MaterialNames, 7> kMaterials = {
    {{domain::DeskStyle::Glass, domain::BarBackground::Kind::Acrylic},
     {domain::DeskStyle::Crystal, domain::BarBackground::Kind::Crystal},
     {domain::DeskStyle::Smoke, domain::BarBackground::Kind::Smoke},
     {domain::DeskStyle::Metal, domain::BarBackground::Kind::Metal},
     {domain::DeskStyle::Pearl, domain::BarBackground::Kind::Pearl},
     {domain::DeskStyle::Aero, domain::BarBackground::Kind::Aero},
     {domain::DeskStyle::Solid, domain::BarBackground::Kind::Solid}}};

} // namespace

int materialOf(const domain::Rice& rice)
{
    int found = -1;
    for (std::size_t i = 0; i < kMaterials.size(); ++i)
    {
        const auto& names = kMaterials[i];
        const bool widgets = std::ranges::all_of(rice.widgets, [&](const domain::DeskWidget& widget) {
            return widget.style == names.widget || widget.style == domain::DeskStyle::Clear;
        });
        const bool bars = std::ranges::all_of(rice.bars, [&](const domain::BarConfig& bar) {
            return domain::withStyle(bar).background.kind == names.bar;
        });
        const bool any =
            !rice.bars.empty() || std::ranges::any_of(rice.widgets, [](const domain::DeskWidget& widget) {
                return widget.style != domain::DeskStyle::Clear;
            });
        if (any && widgets && bars)
        {
            found = static_cast<int>(i);
            break;
        }
    }
    return found;
}

void setMaterial(domain::Rice& rice, int material)
{
    if (material < 0 || std::cmp_greater_equal(material, kMaterials.size()))
    {
        return;
    }
    const auto& names = kMaterials[static_cast<std::size_t>(material)];
    for (domain::DeskWidget& widget : rice.widgets)
    {
        if (widget.style != domain::DeskStyle::Clear) // it has no ground to be made of anything
        {
            widget.style = names.widget;
        }
    }
    for (domain::BarConfig& bar : rice.bars)
    {
        // Its color stays; how much of it there is is the material's, but for glass and the color alone.
        domain::BarBackground ground = domain::withStyle(bar).background;
        ground.kind = names.bar;
        ground.opacity =
            names.bar == domain::BarBackground::Kind::Acrylic ? std::optional(0.6) : std::nullopt;
        bar.background = ground;
        if (std::ranges::find(bar.keys, "background") == bar.keys.end())
        {
            bar.keys.emplace_back("background");
        }
    }
}

// ---- the library --------------------------------------------------------------------------------

fs::path ricesFolder(const fs::path& dataDirectory)
{
    return dataDirectory / L"rices";
}

fs::path previewOf(const fs::path& folder, const domain::Rice& rice)
{
    if (!rice.wallpaper)
    {
        return {};
    }
    if (rice.wallpaper->layout == domain::WallpaperLayout::Span && !rice.wallpaper->spanSource.empty())
    {
        return assetPath(folder, rice.wallpaper->spanSource);
    }
    for (const auto& rule : rice.wallpaper->monitors)
    {
        const std::string& picture = rule.kind == domain::WallpaperKind::Image   ? rule.source
                                     : rule.kind == domain::WallpaperKind::Video ? rule.fallbackImage
                                                                                 : std::string();
        if (!picture.empty())
        {
            return assetPath(folder, picture);
        }
    }
    return {};
}

RiceEntry readEntry(const fs::path& folder, bool darkNow)
{
    RiceEntry entry;
    entry.folder = folder;
    entry.name = utf8(folder.filename());
    auto loaded = loadRice(folder);
    if (!loaded)
    {
        entry.problem = loaded.error().message();
        return entry;
    }
    const domain::Rice& rice = loaded->rice;
    entry.name = rice.meta.name;
    entry.author = rice.meta.author;
    entry.description = rice.meta.description;
    entry.shareable = rice.meta.canShare();
    entry.theme = themeOf(rice, darkNow);
    for (const auto& color : rice.palette | std::views::take(kEntryColors))
    {
        entry.colors.push_back(color.color);
    }
    if (!rice.bars.empty())
    {
        entry.bar = summaryOf(rice.bars.front(), rice, entry.theme);
    }
    for (const auto& part : domain::lookParts())
    {
        if (domain::hasPart(rice, part.id))
        {
            entry.parts.emplace_back(part.id);
        }
    }
    entry.preview = previewOf(folder, rice);
    // A picture of the whole of it, for who made one.
    for (const wchar_t* name : kWholePictures)
    {
        std::error_code ec;
        if (fs::is_regular_file(folder / name, ec))
        {
            entry.preview = folder / name;
            entry.whole = true;
            break;
        }
    }
    entry.pet = rice.pet;
    entry.material = materialOf(rice);
    return entry;
}

std::vector<RiceEntry> scanLibrary(const fs::path& dataDirectory, std::span<const fs::path> extra,
                                   bool darkNow)
{
    std::vector<fs::path> folders;
    std::error_code ec;
    for (fs::directory_iterator it(ricesFolder(dataDirectory), ec), end; !ec && it != end; it.increment(ec))
    {
        if (it->is_directory(ec) && !isLink(it->path()) && fs::exists(it->path() / L"rice.toml", ec))
        {
            folders.push_back(it->path());
        }
    }
    for (const auto& folder : extra)
    {
        if (!folder.empty() &&
            std::ranges::none_of(folders, [&](const fs::path& f) { return equivalentFolders(f, folder); }))
        {
            folders.push_back(folder);
        }
    }
    std::vector<RiceEntry> entries;
    entries.reserve(folders.size());
    for (const auto& folder : folders)
    {
        entries.push_back(readEntry(folder, darkNow));
    }
    std::ranges::sort(entries, [](const RiceEntry& a, const RiceEntry& b) {
        return std::ranges::lexicographical_compare(a.name, b.name, [](char x, char y) {
            const auto lower = [](char c) {
                return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
            };
            return lower(x) < lower(y);
        });
    });
    return entries;
}

Result<fs::path> newRiceFolder(const fs::path& dataDirectory, std::string_view name)
{
    const std::string base = domain::safeFileName(name, "Rice");
    const fs::path root = ricesFolder(dataDirectory);
    std::error_code ec;
    fs::create_directories(root, ec);
    for (int attempt = 1; attempt < 1000; ++attempt)
    {
        const std::string folderName = attempt == 1 ? base : std::format("{} {}", base, attempt);
        fs::path folder = root / fs::path(utf8To16Lossy(folderName));
        if (fs::exists(folder, ec))
        {
            continue;
        }
        if (!fs::create_directory(folder, ec) || ec)
        {
            return fail(ErrorCode::Io, std::format("cannot create {}: {}", utf8(folder), ec.message()));
        }
        return folder;
    }
    return fail(ErrorCode::AlreadyExists, std::format("too many rices called {}", base));
}

std::expected<std::string, RiceNameProblem> checkRiceName(std::string_view name)
{
    while (!name.empty() && (name.front() == ' ' || name.front() == '\t'))
    {
        name.remove_prefix(1);
    }
    while (!name.empty() && (name.back() == ' ' || name.back() == '\t'))
    {
        name.remove_suffix(1);
    }
    if (name.empty())
    {
        return std::unexpected(RiceNameProblem::Empty);
    }
    if (name.size() > limits::kShortTextMaxBytes)
    {
        return std::unexpected(RiceNameProblem::TooLong);
    }
    if (!isValidUtf8(name))
    {
        return std::unexpected(RiceNameProblem::Character);
    }
    for (const char c : name)
    {
        if (static_cast<unsigned char>(c) < 0x20 || c == 0x7F || std::string_view(R"(/\:*?"<>|)").contains(c))
        {
            return std::unexpected(RiceNameProblem::Character);
        }
    }
    if (name.back() == '.')
    {
        return std::unexpected(RiceNameProblem::TrailingDot);
    }
    if (domain::isReservedDeviceName(name))
    {
        return std::unexpected(RiceNameProblem::DeviceName);
    }
    return std::string(name);
}

Result<fs::path> duplicateRice(const fs::path& dataDirectory, const fs::path& from, std::string_view name)
{
    auto loaded = loadRice(from);
    if (!loaded)
    {
        return std::unexpected(std::move(loaded.error()));
    }
    auto folder = newRiceFolder(dataDirectory, name);
    if (!folder)
    {
        return folder;
    }
    std::error_code ec;
    std::size_t copied = 0;
    for (fs::recursive_directory_iterator it(from, fs::directory_options::none, ec), end; !ec && it != end;
         it.increment(ec))
    {
        if (isLink(it->path()))
        {
            if (it->is_directory(ec))
            {
                it.disable_recursion_pending();
            }
            continue; // links are never followed nor copied
        }
        const fs::path relative = it->path().lexically_relative(from);
        if (it->is_directory(ec))
        {
            fs::create_directories(*folder / relative, ec);
            continue;
        }
        if (relative == L"rice.toml" || ++copied > limits::kPackageMaxEntries)
        {
            continue;
        }
        if (auto copy = platform::copyHashed(it->path(), *folder / relative, kVideoMaxBytes); !copy)
        {
            return std::unexpected(std::move(copy.error()));
        }
    }
    loaded->rice.meta.name = std::string(name);
    loaded->rice.meta.id.clear(); // a copy is a rice of its own
    if (auto saved = saveRice(*folder, loaded->rice); !saved)
    {
        return std::unexpected(std::move(saved.error()));
    }
    return folder;
}

// ---- a rice -----------------------------------------------------------------------------------

Result<LoadedRice> loadRice(const fs::path& folder)
{
    auto bytes = platform::readFileLimited(folder / L"rice.toml", limits::kManifestMaxBytes);
    if (!bytes)
    {
        return std::unexpected(std::move(bytes.error()));
    }
    const std::string_view text(reinterpret_cast<const char*>(bytes->data()), bytes->size());
    LoadedRice loaded;
    auto rice = domain::parseRice(text, loaded.diagnostics);
    if (!rice)
    {
        return std::unexpected(std::move(rice.error()));
    }
    loaded.rice = std::move(*rice);
    // Comments of the author's own, which saving would drop. Ours are not: the line that saving
    // writes, and the note `rmw export` opens a file with.
    std::size_t start = 0;
    if (text.starts_with("# Exported by Mira"))
    {
        while (start < text.size() && text[start] == '#')
        {
            start = std::min(text.find('\n', start), text.size()) + 1;
        }
    }
    while (start < text.size())
    {
        const std::size_t end = std::min(text.find('\n', start), text.size());
        std::string_view line = text.substr(start, end - start);
        while (!line.empty() && (line.front() == ' ' || line.front() == '\t'))
        {
            line.remove_prefix(1);
        }
        if (line.starts_with('#') && !line.starts_with(kWrittenByLine))
        {
            loaded.handWritten = true;
            break;
        }
        start = end + 1;
    }
    return loaded;
}

namespace
{

// What a picture of the whole look shows of it: with another wallpaper, other bars or widgets, or made of
// something else, it is a picture of another look.
std::string seenOf(const domain::Rice& rice)
{
    domain::Rice seen;
    seen.meta.name = "x";
    seen.palette = rice.palette;
    seen.wallpaper = rice.wallpaper;
    seen.bars = rice.bars;
    seen.widgets = rice.widgets;
    seen.island = rice.island;
    seen.pet = rice.pet;
    return domain::writeRice(seen);
}

} // namespace

Result<void> saveRice(const fs::path& folder, const domain::Rice& rice)
{
    const auto before = loadRice(folder);
    const bool sameSight = before && seenOf(before->rice) == seenOf(rice);
    const std::string text = std::string(kWrittenByLine) + "\n" + domain::writeRice(rice);
    // What would not read back is not written: the rice on disk stays the last one that read.
    domain::Diagnostics diagnostics;
    if (auto reread = domain::parseRice(text, diagnostics); !reread)
    {
        return fail(ErrorCode::InvalidData,
                    std::format("the rice would not read back: {}", reread.error().message()));
    }
    auto written = platform::writeFileAtomic(folder / L"rice.toml", std::as_bytes(std::span(text)));
    if (written && before && !sameSight)
    {
        for (const wchar_t* name : kWholePictures)
        {
            std::error_code ec;
            fs::remove(folder / name, ec);
        }
    }
    return written;
}

Result<std::string> importAsset(const fs::path& riceFolder, const fs::path& source, AssetKind kind)
{
    std::error_code ec;
    const bool folderKind = kind == AssetKind::Slideshow || kind == AssetKind::Cursors;
    if (folderKind != fs::is_directory(source, ec))
    {
        return fail(ErrorCode::InvalidArgument,
                    folderKind ? "pick a folder" : std::format("{} is not a file", utf8(source)));
    }
    if (kind == AssetKind::Icon)
    {
        if (!hasOneOf(source, {"ico"}))
        {
            return fail(ErrorCode::Unsupported, "pick an .ico icon");
        }
        auto bytes = platform::readFileLimited(source, limits::kIconMaxBytes);
        if (!bytes)
        {
            return std::unexpected(std::move(bytes.error()));
        }
        if (auto valid = domain::validateIconFile(*bytes); !valid)
        {
            return std::unexpected(std::move(valid.error()));
        }
        const std::string name = domain::safeFileName(utf8(source.filename()), "icon.ico");
        auto stored = copyInto(source, riceFolder / L"assets" / L"icons", name, limits::kIconMaxBytes);
        if (!stored)
        {
            return stored;
        }
        return "assets/icons/" + *stored;
    }
    if (kind == AssetKind::LockScreen)
    {
        if (!hasOneOf(source, {"jpg", "jpeg", "png"}))
        {
            return fail(ErrorCode::Unsupported, "pick a .jpg or .png picture");
        }
        auto bytes = platform::readFileLimited(source, limits::kImageMaxBytes);
        if (!bytes)
        {
            return std::unexpected(std::move(bytes.error()));
        }
        // Its declared size, as the core checks it (a small file can declare a huge picture).
        const auto size = domain::rasterImageSize(*bytes);
        if (!size || size->width == 0 || size->height == 0 || size->width > limits::kImageMaxSide ||
            size->height > limits::kImageMaxSide ||
            static_cast<std::uint64_t>(size->width) * size->height > limits::kImageMaxPixels)
        {
            return fail(ErrorCode::InvalidData,
                        std::format("{} is not a picture the lock screen can show", utf8(source)));
        }
        const std::string name = domain::safeFileName(utf8(source.filename()), "lockscreen.jpg");
        auto stored = copyInto(source, riceFolder / L"assets" / L"lockscreen", name, limits::kImageMaxBytes);
        if (!stored)
        {
            return stored;
        }
        return "assets/lockscreen/" + *stored;
    }
    if (kind == AssetKind::Sound)
    {
        if (!hasOneOf(source, {"wav"}))
        {
            return fail(ErrorCode::Unsupported, "pick a .wav sound");
        }
        auto bytes = platform::readFileLimited(source, limits::kSoundMaxBytes);
        if (!bytes)
        {
            return std::unexpected(std::move(bytes.error()));
        }
        if (auto valid = domain::validateWaveFile(*bytes); !valid)
        {
            return std::unexpected(std::move(valid.error()));
        }
        const std::string name = domain::safeFileName(utf8(source.filename()), "sound.wav");
        auto stored = copyInto(source, riceFolder / L"assets" / L"sounds", name, limits::kSoundMaxBytes);
        if (!stored)
        {
            return stored;
        }
        return "assets/sounds/" + *stored;
    }
    if (kind == AssetKind::Image || kind == AssetKind::Video)
    {
        const bool image = kind == AssetKind::Image;
        if (!hasOneOf(source, image ? kImageExtensions : kVideoExtensions))
        {
            return fail(ErrorCode::Unsupported,
                        image ? "pick a .jpg, .png or .bmp image" : "pick an .mp4 or .webm video");
        }
        if (image && platform::sniffFileType(source).empty())
        {
            return fail(ErrorCode::InvalidData, std::format("{} is not an image", utf8(source)));
        }
        const std::string sub = image ? "assets/wallpapers" : "assets/videos";
        const std::string name =
            domain::safeFileName(utf8(source.filename()), image ? "wallpaper.jpg" : "video.mp4");
        auto stored = copyInto(source, riceFolder / fs::path(utf8To16Lossy(sub)), name,
                               image ? limits::kImageMaxBytes : kVideoMaxBytes);
        if (!stored)
        {
            return stored;
        }
        return sub + "/" + *stored;
    }
    // A folder: its images (or cursor files), not its subfolders.
    const bool slides = kind == AssetKind::Slideshow;
    const std::string sub = slides ? "assets/slides/" : "assets/cursors/";
    std::string folderName = domain::safeFileName(utf8(source.filename()), slides ? "slides" : "cursors");
    fs::path target = riceFolder / fs::path(utf8To16Lossy(sub + folderName));
    for (int attempt = 2; fs::exists(target, ec) && attempt < 1000; ++attempt)
    {
        folderName = domain::safeFileName(std::format("{} {}", utf8(source.filename()), attempt), "folder");
        target = riceFolder / fs::path(utf8To16Lossy(sub + folderName));
    }
    std::size_t count = 0;
    for (fs::directory_iterator it(source, ec), end; !ec && it != end; it.increment(ec))
    {
        if (!it->is_regular_file(ec) || isLink(it->path()) ||
            !hasOneOf(it->path(), slides ? kImageExtensions : kCursorExtensions))
        {
            continue;
        }
        if (++count > kFolderFilesMax)
        {
            break;
        }
        // Its own name when a package may hold it: install.inf names the files as they are ("Help
        // (1).cur" became "Help -1-.cur", and the pack no longer applied).
        const std::string original = utf8(it->path().filename());
        const std::string name =
            domain::validatePackagePath(std::format("{}{}/{}", sub, folderName, original))
                ? original
                : domain::safeFileName(original, "file");
        if (auto stored =
                copyInto(it->path(), target, name, slides ? limits::kImageMaxBytes : limits::kCursorMaxBytes);
            !stored)
        {
            return stored;
        }
    }
    if (count == 0)
    {
        return fail(ErrorCode::NotFound, slides ? "the folder has no .jpg, .png or .bmp images"
                                                : "the folder has no .cur or .ani cursors");
    }
    return sub + folderName;
}

fs::path assetPath(const fs::path& riceFolder, std::string_view packagePath)
{
    auto checked = domain::validatePackagePath(packagePath);
    if (!checked)
    {
        return {};
    }
    return (riceFolder / fs::path(utf8To16Lossy(*checked))).make_preferred();
}

std::string windowsSound(ports::IRegistry& registry, domain::SoundEvent event)
{
    const auto value =
        registry.read(std::format(R"(AppEvents\Schemes\{}\.Default)", domain::registryKey(event)), "");
    if (!value || !*value ||
        ((*value)->type != ports::RegistryValue::Type::String &&
         (*value)->type != ports::RegistryValue::Type::ExpandString) ||
        (*value)->text.empty())
    {
        return {};
    }
    const std::string& file = (*value)->text;
    // A bare name is one of Windows' own media folder.
    return file.find_first_of("\\/") == std::string::npos ? R"(%SystemRoot%\media\)" + file : file;
}

// ---- the wallpaper ----------------------------------------------------------------------------

domain::MonitorWallpaper& wallpaperRule(domain::Rice& rice, const domain::MonitorSelector& match)
{
    if (!rice.wallpaper)
    {
        rice.wallpaper = domain::WallpaperConfig{};
    }
    auto& rules = rice.wallpaper->monitors;
    if (const auto found = std::ranges::find(rules, match, &domain::MonitorWallpaper::match);
        found != rules.end())
    {
        return *found;
    }
    domain::MonitorWallpaper rule;
    rule.match = match;
    // "all" takes what the others leave: it stays last.
    const auto all = std::ranges::find_if(
        rules, [](const auto& r) { return r.match.kind == domain::MonitorSelector::Kind::All; });
    if (match.kind != domain::MonitorSelector::Kind::All && all != rules.end())
    {
        return *rules.insert(all, std::move(rule));
    }
    rules.push_back(std::move(rule));
    return rules.back();
}

void removeWallpaperRule(domain::Rice& rice, const domain::MonitorSelector& match)
{
    if (rice.wallpaper)
    {
        std::erase_if(rice.wallpaper->monitors, [&](const auto& rule) { return rule.match == match; });
    }
}

// ---- the bar ----------------------------------------------------------------------------------

std::span<const std::string_view> builtinWidgets() noexcept
{
    return domain::barWidgetKinds();
}

std::vector<domain::BarItem>& zoneOf(domain::BarConfig& bar, Zone zone)
{
    switch (zone)
    {
    case Zone::Left:
        return bar.left;
    case Zone::Center:
        return bar.center;
    case Zone::Right:
        return bar.right;
    }
    return bar.left;
}

void markKey(domain::BarConfig& bar, std::string_view key)
{
    // A bar that names no keys and has no skin or style writes them all already.
    if ((bar.keys.empty() && bar.skin.empty() && !bar.style) || std::ranges::contains(bar.keys, key))
    {
        return;
    }
    bar.keys.emplace_back(key);
}

namespace
{

// A bar of a ready-made style shows the style's widgets in the zones it does not set itself: before one of
// them changes, those become the bar's own (what is on the screen is what is edited).
void ownZone(domain::BarConfig& bar, Zone zone)
{
    if (bar.style)
    {
        domain::BarConfig shown = domain::withStyle(bar);
        zoneOf(bar, zone) = std::move(zoneOf(shown, zone));
    }
}

} // namespace

void moveItem(domain::BarConfig& bar, Zone from, std::size_t index, Zone to, std::size_t toIndex)
{
    ownZone(bar, from);
    ownZone(bar, to);
    if (from == to && toIndex > index)
    {
        --toIndex; // before the item that is there now, once this one is out
    }
    auto& source = zoneOf(bar, from);
    if (index >= source.size())
    {
        return;
    }
    domain::BarItem item = std::move(source[index]);
    source.erase(source.begin() + static_cast<std::ptrdiff_t>(index));
    auto& target = zoneOf(bar, to);
    const std::size_t at = std::min(toIndex, target.size());
    target.insert(target.begin() + static_cast<std::ptrdiff_t>(at), std::move(item));
    markKey(bar, zoneKey(from));
    markKey(bar, zoneKey(to));
}

void addItem(domain::BarConfig& bar, Zone zone, std::string id)
{
    ownZone(bar, zone);
    auto& items = zoneOf(bar, zone);
    if (items.size() < limits::kBarMaxItemsPerZone)
    {
        items.push_back({std::move(id), {}});
        markKey(bar, zoneKey(zone));
    }
}

void removeItem(domain::BarConfig& bar, Zone zone, std::size_t index)
{
    ownZone(bar, zone);
    auto& items = zoneOf(bar, zone);
    if (index < items.size())
    {
        items.erase(items.begin() + static_cast<std::ptrdiff_t>(index));
        markKey(bar, zoneKey(zone));
    }
}

domain::BarConfig newBar()
{
    domain::BarConfig bar;
    bar.monitor = *domain::MonitorSelector::parse("primary");
    bar.position = domain::BarPosition::Bottom;
    bar.mode = domain::BarMode::Reserve;
    bar.thickness = 44;
    bar.background.kind = domain::BarBackground::Kind::Acrylic;
    bar.background.opacity = 0.6;
    bar.hideNativeTaskbar = true;
    for (const auto* id : {"start", "desktops", "windows"})
    {
        bar.left.push_back({id, {}});
    }
    bar.center.push_back({"clock", {}});
    for (const auto* id : {"tray", "volume", "network", "battery", "notifications"})
    {
        bar.right.push_back({id, {}});
    }
    return bar;
}

// ---- settings.toml ----------------------------------------------------------------------------

fs::path settingsFile(const fs::path& dataDirectory)
{
    return dataDirectory / L"config" / L"settings.toml";
}

Result<domain::Settings> loadSettings(const fs::path& dataDirectory,
                                      std::span<const std::string_view> knownActions)
{
    const fs::path file = settingsFile(dataDirectory);
    std::error_code ec;
    if (!fs::exists(file, ec))
    {
        return domain::Settings{};
    }
    auto bytes = platform::readFileLimited(file, kSettingsMaxBytes);
    if (!bytes)
    {
        return std::unexpected(std::move(bytes.error()));
    }
    domain::Diagnostics diagnostics;
    return domain::parseSettings(
        std::string_view(reinterpret_cast<const char*>(bytes->data()), bytes->size()), diagnostics,
        knownActions);
}

Result<void> saveSettings(const fs::path& dataDirectory, const domain::Settings& settings)
{
    const fs::path file = settingsFile(dataDirectory);
    std::error_code ec;
    fs::create_directories(file.parent_path(), ec);
    const std::string text = std::string(kWrittenByLine) + "\n" + domain::writeSettings(settings);
    return platform::writeFileAtomic(file, std::as_bytes(std::span(text)));
}

Result<ReadSettings> readSettings(const fs::path& dataDirectory,
                                  std::span<const std::string_view> knownActions)
{
    const fs::path file = settingsFile(dataDirectory);
    std::error_code ec;
    if (!fs::exists(file, ec))
    {
        return ReadSettings{domain::Settings{}, std::nullopt};
    }
    auto bytes = platform::readFileLimited(file, kSettingsMaxBytes);
    if (!bytes)
    {
        return std::unexpected(std::move(bytes.error()));
    }
    std::string text(reinterpret_cast<const char*>(bytes->data()), bytes->size());
    domain::Diagnostics diagnostics;
    auto settings = domain::parseSettings(text, diagnostics, knownActions);
    if (!settings)
    {
        return std::unexpected(std::move(settings.error()));
    }
    return ReadSettings{std::move(*settings), std::move(text)};
}

domain::Settings mergeSettings(const domain::Settings& base, const domain::Settings& edited,
                               const domain::Settings& onDisk)
{
    domain::Settings merged = onDisk;
    const auto take = [](auto& into, const auto& before, const auto& after) {
        if (after != before)
        {
            into = after;
        }
    };
    take(merged.keepInTray, base.keepInTray, edited.keepInTray);
    take(merged.language, base.language, edited.language);
    take(merged.lookChange, base.lookChange, edited.lookChange);
    take(merged.startWinKey, base.startWinKey, edited.startWinKey);
    take(merged.startButton, base.startButton, edited.startButton);
    take(merged.machineIcons, base.machineIcons, edited.machineIcons);
    take(merged.updates, base.updates, edited.updates);
    take(merged.ownFiles, base.ownFiles, edited.ownFiles);
    take(merged.buddy, base.buddy, edited.buddy);
    take(merged.ourPanels, base.ourPanels, edited.ourPanels);
    take(merged.graphics, base.graphics, edited.graphics);
    take(merged.hotkeys, base.hotkeys, edited.hotkeys);
    take(merged.rules, base.rules, edited.rules);
    domain::TilingSettings& tiling = merged.tiling;
    const domain::TilingSettings& was = base.tiling;
    const domain::TilingSettings& now = edited.tiling;
    take(tiling.enabled, was.enabled, now.enabled);
    take(tiling.mode, was.mode, now.mode);
    take(tiling.layout, was.layout, now.layout);
    take(tiling.workspaces, was.workspaces, now.workspaces);
    take(tiling.gap, was.gap, now.gap);
    take(tiling.outerGap, was.outerGap, now.outerGap);
    take(tiling.masterPercent, was.masterPercent, now.masterPercent);
    take(tiling.own, was.own, now.own);
    take(tiling.border, was.border, now.border);
    take(tiling.borderColor, was.borderColor, now.borderColor);
    take(tiling.runAsAdmin, was.runAsAdmin, now.runAsAdmin);
    take(tiling.animations, was.animations, now.animations);
    take(tiling.keys, was.keys, now.keys);
    take(tiling.rules, was.rules, now.rules);
    return merged;
}

Result<ReadSettings> saveSettingsOver(const fs::path& dataDirectory, const ReadSettings& read,
                                      const domain::Settings& edited,
                                      std::span<const std::string_view> knownActions)
{
    auto now = readSettings(dataDirectory, knownActions);
    if (!now)
    {
        // Being written, or broken by hand: the person's file is not replaced by the window's copy.
        return std::unexpected(
            std::move(now.error()).withContext("settings.toml does not read now; not saved"));
    }
    domain::Settings settings = edited;
    if (now->text != read.text)
    {
        settings = mergeSettings(read.settings, edited, now->settings);
        // The two edits together may not hold (a hotkey on a tiling shortcut): nothing written then.
        if (const auto problem = domain::tilingProblem(settings);
            problem && *problem != domain::tilingProblem(edited))
        {
            return fail(
                ErrorCode::InvalidData,
                std::format("settings.toml changed meanwhile and this change does not fit it: {}", *problem));
        }
    }
    if (auto saved = saveSettings(dataDirectory, settings); !saved)
    {
        return std::unexpected(std::move(saved.error()));
    }
    return readSettings(dataDirectory, knownActions);
}

} // namespace rmw::settings
