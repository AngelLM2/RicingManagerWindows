#include "AppLook.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <utility>

namespace rmw::barapp
{
namespace
{

using Known = std::pair<std::string_view, std::string_view>;

// By program file, lower case and without ".exe".
constexpr auto kPrograms = std::to_array<Known>({
    {"windowsterminal", "term"},
    {"wt", "term"},
    {"cmd", "term"},
    {"powershell", "term"},
    {"pwsh", "term"},
    {"conhost", "term"},
    {"openconsole", "term"},
    {"alacritty", "term"},
    {"wezterm-gui", "term"},
    {"kitty", "term"},
    {"mintty", "term"},
    {"hyper", "term"},
    {"tabby", "term"},
    {"warp", "term"},
    {"putty", "term"},
    {"wsl", "term"},
    {"chrome", "web"},
    {"msedge", "web"},
    {"firefox", "web"},
    {"brave", "web"},
    {"opera", "web"},
    {"opera_gx", "web"},
    {"vivaldi", "web"},
    {"arc", "web"},
    {"zen", "web"},
    {"librewolf", "web"},
    {"waterfox", "web"},
    {"chromium", "web"},
    {"thorium", "web"},
    {"floorp", "web"},
    {"iexplore", "web"},
    {"explorer", "files"},
    {"totalcmd", "files"},
    {"totalcmd64", "files"},
    {"doublecmd", "files"},
    {"files", "files"},
    {"onecommander", "files"},
    {"dopus", "files"},
    {"code", "code"},
    {"code - insiders", "code"},
    {"cursor", "code"},
    {"vscodium", "code"},
    {"windsurf", "code"},
    {"zed", "code"},
    {"devenv", "code"},
    {"sublime_text", "code"},
    {"notepad++", "code"},
    {"neovide", "code"},
    {"idea64", "code"},
    {"pycharm64", "code"},
    {"webstorm64", "code"},
    {"clion64", "code"},
    {"rider64", "code"},
    {"goland64", "code"},
    {"studio64", "code"},
    {"notepad", "note"},
    {"wordpad", "note"},
    {"onenote", "note"},
    {"obsidian", "note"},
    {"notion", "note"},
    {"winword", "note"},
    {"logseq", "note"},
    {"spotify", "music"},
    {"itunes", "music"},
    {"applemusic", "music"},
    {"foobar2000", "music"},
    {"aimp", "music"},
    {"musicbee", "music"},
    {"tidal", "music"},
    {"deezer", "music"},
    {"vlc", "video"},
    {"mpv", "video"},
    {"mpc-hc64", "video"},
    {"mpc-be64", "video"},
    {"obs64", "video"},
    {"potplayermini64", "video"},
    {"capcut", "video"},
    {"resolve", "video"},
    {"photos", "photo"},
    {"i_view64", "photo"},
    {"imageglass", "photo"},
    {"snippingtool", "photo"},
    {"sharex", "photo"},
    {"mspaint", "paint"},
    {"photoshop", "paint"},
    {"illustrator", "paint"},
    {"krita", "paint"},
    {"aseprite", "paint"},
    {"figma", "paint"},
    {"clipstudiopaint", "paint"},
    {"blender", "paint"},
    {"discord", "chat"},
    {"telegram", "chat"},
    {"whatsapp", "chat"},
    {"slack", "chat"},
    {"ms-teams", "chat"},
    {"teams", "chat"},
    {"signal", "chat"},
    {"element", "chat"},
    {"zoom", "chat"},
    {"vesktop", "chat"},
    {"outlook", "mail"},
    {"olk", "mail"},
    {"thunderbird", "mail"},
    {"hxoutlook", "mail"},
    {"steam", "game"},
    {"steamwebhelper", "game"},
    {"epicgameslauncher", "game"},
    {"robloxplayerbeta", "game"},
    {"robloxstudiobeta", "game"},
    {"minecraftlauncher", "game"},
    {"minecraft.windows", "game"},
    {"riotclientux", "game"},
    {"leagueclientux", "game"},
    {"battle.net", "game"},
    {"goggalaxy", "game"},
    {"upc", "game"},
    {"eadesktop", "game"},
    {"xboxpcapp", "game"},
    {"playnite.desktopapp", "game"},
    {"playnite.fullscreenapp", "game"},
    {"unrealeditor", "game"},
    {"unity", "game"},
    {"godot", "game"},
    {"systemsettings", "gear"},
    {"control", "gear"},
    {"mmc", "gear"},
    {"taskmgr", "pulse"},
    {"perfmon", "pulse"},
    {"resmon", "pulse"},
    {"btop", "pulse"},
    {"calculatorapp", "calc"},
    {"calc", "calc"},
    {"winstore.app", "bag"},
});

// By a piece of the AppUserModelID, lower case: Store apps, whose windows belong to a host.
constexpr auto kApps = std::to_array<std::pair<std::wstring_view, std::string_view>>({
    {L"windowsterminal", "term"},
    {L"microsoft.windows.explorer", "files"},
    {L"windowscalculator", "calc"},
    {L"windowsstore", "bag"},
    {L"windows.photos", "photo"},
    {L"screensketch", "photo"},
    {L"microsoft.paint", "paint"},
    {L"mspaint", "paint"},
    {L"windowsnotepad", "note"},
    {L"stickynotes", "note"},
    {L"microsoft.todos", "note"},
    {L"windowslive.calendar", "calendar"},
    {L"windowslive.mail", "mail"},
    {L"outlookforwindows", "mail"},
    {L"zunemusic", "music"},
    {L"spotify", "music"},
    {L"zunevideo", "video"},
    {L"netflix", "video"},
    {L"immersivecontrolpanel", "gear"},
    {L"gamingapp", "game"},
    {L"minecraft", "game"},
    {L"whatsapp", "chat"},
    {L"telegram", "chat"},
    {L"msteams", "chat"},
    {L"windowsalarms", "calendar"},
});

char lowerAscii(char c) noexcept
{
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
}

std::string lowered(std::string_view text)
{
    std::string out(text);
    std::ranges::transform(out, out.begin(), lowerAscii);
    return out;
}

} // namespace

std::string_view lineIconOf(std::string_view program, std::wstring_view identity) noexcept
{
    try
    {
        std::string stem = lowered(program);
        if (stem.ends_with(".exe"))
        {
            stem.resize(stem.size() - 4);
        }
        if (const auto found = std::ranges::find(kPrograms, std::string_view(stem), &Known::first);
            found != kPrograms.end())
        {
            return found->second;
        }
        std::wstring app(identity);
        std::ranges::transform(app, app.begin(), [](wchar_t c) {
            return c >= L'A' && c <= L'Z' ? static_cast<wchar_t>(c - L'A' + L'a') : c;
        });
        for (const auto& [piece, icon] : kApps)
        {
            if (app.find(piece) != std::wstring::npos)
            {
                return icon;
            }
        }
    }
    catch (...) // NOLINT(bugprone-empty-catch): out of memory only: its own icon then
    {
    }
    return {};
}

providers::IconPixels oneColor(const providers::IconPixels& icon)
{
    const auto width = static_cast<std::size_t>(std::max(0, icon.width));
    const auto height = static_cast<std::size_t>(std::max(0, icon.height));
    const std::size_t count = width * height;
    if (count == 0 || icon.rgba.size() < count * 4)
    {
        return {};
    }
    const auto channel = [&](std::size_t i, std::size_t c) {
        return static_cast<double>(icon.rgba[(i * 4) + c]);
    };
    // How much of the square it covers, and the color along its edge (where the next point is clear).
    double covered = 0;
    std::array<double, 3> rim{};
    double rimWeight = 0;
    const auto alphaAt = [&](std::size_t x, std::size_t y) { return channel((y * width) + x, 3) / 255.0; };
    const std::size_t reach = std::max<std::size_t>(1, width / 12);
    for (std::size_t y = 0; y < height; ++y)
    {
        for (std::size_t x = 0; x < width; ++x)
        {
            const double a = alphaAt(x, y);
            covered += a;
            if (a < 0.9)
            {
                continue;
            }
            const bool edge = x < reach || y < reach || x + reach >= width || y + reach >= height ||
                              alphaAt(x - reach, y) < 0.5 || alphaAt(x + reach, y) < 0.5 ||
                              alphaAt(x, y - reach) < 0.5 || alphaAt(x, y + reach) < 0.5;
            if (edge)
            {
                for (std::size_t c = 0; c < 3; ++c)
                {
                    rim[c] += channel((y * width) + x, c);
                }
                rimWeight += 1;
            }
        }
    }
    covered /= static_cast<double>(count);
    if (rimWeight > 0)
    {
        for (double& c : rim)
        {
            c /= rimWeight;
        }
    }
    // A plate (a square, a circle) with something on it, or a shape alone.
    const bool plate = covered > 0.62;
    std::vector<double> strength(count, 0.0);
    double most = 0;
    double least = 1;
    for (std::size_t i = 0; i < count; ++i)
    {
        if (channel(i, 3) < 128)
        {
            continue;
        }
        const double r = channel(i, 0);
        const double g = channel(i, 1);
        const double b = channel(i, 2);
        strength[i] =
            plate ? std::max({std::abs(r - rim[0]), std::abs(g - rim[1]), std::abs(b - rim[2])}) / 255.0
                  : ((0.299 * r) + (0.587 * g) + (0.114 * b)) / 255.0;
        most = std::max(most, strength[i]);
        least = std::min(least, strength[i]);
    }
    const bool blank = plate && most < 0.12; // a plain plate: shown whole
    const double range = most - least;
    providers::IconPixels out;
    out.width = icon.width;
    out.height = icon.height;
    out.rgba.assign(count * 4, 255);
    for (std::size_t i = 0; i < count; ++i)
    {
        double solid = 1.0;
        if (plate && !blank)
        {
            // What is drawn on the plate stands out; the plate itself stays as a faint ground.
            solid = 0.14 + (0.86 * std::clamp(strength[i] / (most * 0.72), 0.0, 1.0));
        }
        else if (!plate && range > 0.12)
        {
            solid = 0.45 + (0.55 * (strength[i] - least) / range);
        }
        out.rgba[(i * 4) + 3] =
            static_cast<std::uint8_t>(std::lround(channel(i, 3) * std::clamp(solid, 0.0, 1.0)));
    }
    return out;
}

std::string tidyAppName(std::string_view name)
{
    while (!name.empty() && (name.front() == ' ' || name.front() == '\t'))
    {
        name.remove_prefix(1);
    }
    while (!name.empty() && (name.back() == ' ' || name.back() == '\t'))
    {
        name.remove_suffix(1);
    }
    std::string out(name);
    if (lowered(out).ends_with(".exe"))
    {
        out.resize(out.size() - 4);
        if (!out.empty() && out[0] >= 'a' && out[0] <= 'z')
        {
            out[0] = static_cast<char>(out[0] - 'a' + 'A'); // a file's name, not a person's choice
        }
    }
    return out;
}

} // namespace rmw::barapp
