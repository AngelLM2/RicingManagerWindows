#pragma once

#include "rmw/domain/Color.hpp"
#include "rmw/domain/MonitorSelector.hpp"
#include "rmw/domain/SemVer.hpp"
#include "rmw/domain/Value.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

// In-memory model of rice.toml (docs/03 §6). Every section is optional: a rice only manages what
// it mentions, and an absent field means "leave the system as it is". Paths are package-relative
// and already validated by PathRules.
namespace rmw::domain
{

inline constexpr int kRiceSchemaVersion = 1;

struct RiceMeta
{
    std::string id; // optional reverse-DNS id; the installer derives one from the name when empty
    std::string name;
    std::string author;
    std::string description;
    std::optional<SemVer> version;
    std::string license;
    std::optional<SemVer> minApp;
    // false: the rice holds files that are not its author's to give (a Wallpaper Engine wallpaper):
    // it is never packed or shared, only used on this computer.
    std::optional<bool> shareable;

    [[nodiscard]] bool canShare() const noexcept { return shareable.value_or(true); }
};

// "#RRGGBB" or a palette entry ("palette.base"). "palette.accent" always resolves, falling back
// to the active accent color.
struct ColorRef
{
    std::variant<Color, std::string> value; // Color, or the palette entry name

    bool isPalette() const noexcept { return std::holds_alternative<std::string>(value); }
    std::string toString() const;

    friend bool operator==(const ColorRef&, const ColorRef&) = default;
};

struct PaletteEntry
{
    std::string name;
    Color color;
};

// ---- appearance -------------------------------------------------------------------------------

enum class ThemeMode
{
    Light,
    Dark,
    System, // leave the light/dark choice to Windows
    Schedule,
    Mixed, // light apps, dark taskbar and Start: how Windows 10 comes
};

struct TimeOfDay
{
    std::uint8_t hour = 0;
    std::uint8_t minute = 0;

    static Result<TimeOfDay> parse(std::string_view text); // "HH:MM", 24 h
    friend auto operator<=>(const TimeOfDay&, const TimeOfDay&) = default;
};

struct AppearanceSchedule
{
    TimeOfDay lightAt{7, 0};
    TimeOfDay darkAt{19, 0};
};

struct AppearanceConfig
{
    std::optional<ThemeMode> mode;
    std::optional<Color> accent;
    std::optional<bool> transparency;
    std::optional<bool> accentOnTaskbar;
    std::optional<AppearanceSchedule> schedule;
};

// ---- wallpaper --------------------------------------------------------------------------------

enum class WallpaperLayout
{
    PerMonitor,
    Span, // one image across every monitor
};

enum class WallpaperKind
{
    Image,
    Slideshow,
    Video,
    Color,
};

enum class WallpaperFit
{
    Fill,
    Fit,
    Stretch,
    Center,
    Tile,
};

struct WallpaperPolicy
{
    std::optional<bool> pauseOnFullscreen;
    std::optional<bool> pauseOnBattery;
    std::optional<bool> pauseWhenCovered;
    std::optional<std::uint32_t> fpsLimit;
    std::optional<bool> mute;            // false: a video plays its own sound (3.4; before, always mute)
    std::optional<std::uint32_t> volume; // of that sound, 0..100
    std::optional<bool> quietForOthers;  // silent while another app plays sound
};

// What rmw-wallpaper does to a picture, a video or a color (M12): colors, motion. Every value is
// optional: what the rice leaves out stays as it is (and is not written back).
struct WallpaperEffects
{
    std::optional<double> brightness; // -1..1, 0 = as it is
    std::optional<double> contrast;   // 0..2, 1 = as it is
    std::optional<double> saturation; // 0..2, 1 = as it is (0 = gray)
    std::optional<double> hue;        // -180..180 degrees
    std::optional<double> speed;      // a video's playback rate, 0.25..4
    std::optional<double> blur;       // 0..40 (logical pixels; pictures)
    std::optional<double> parallax;   // 0..1: the picture follows the mouse a little
    std::optional<double> zoom;       // 0..1: a slow pan and zoom (pictures)
    std::optional<double> vignette;   // 0..1: darker corners

    [[nodiscard]] bool empty() const noexcept;
    friend bool operator==(const WallpaperEffects&, const WallpaperEffects&) = default;
};

enum class ParticleKind
{
    Sparkles,  // four-pointed glints that twinkle
    Stars,     // small dots that twinkle, still
    Snow,      // flakes falling, swaying
    Rain,      // streaks falling, slanted
    Petals,    // petals falling, turning
    Fireflies, // glowing dots wandering
    Magic,     // glowing motes rising, with a trail
    Notes,     // musical notes floating up
    Hearts,    // hearts floating up
    Bubbles,   // rings rising
};

// A layer of particles drawn over the wallpaper (M12).
struct ParticleLayer
{
    ParticleKind kind = ParticleKind::Sparkles;
    std::optional<ColorRef> color;      // default: the kind's own
    std::optional<std::uint32_t> count; // 1..1000
    std::optional<double> size;         // 0.25..4 (1 = the kind's own)
    std::optional<double> speed;        // 0..4 (1 = the kind's own)
    std::optional<double> direction;    // -360..360 degrees, 90 = down, 270 = up
    std::optional<bool> glow;           // a soft halo

    friend bool operator==(const ParticleLayer&, const ParticleLayer&) = default;
};

struct MonitorWallpaper
{
    MonitorSelector match;
    WallpaperKind kind = WallpaperKind::Image;
    std::string source;         // image/video file, or slideshow folder; empty for Color
    std::optional<Color> color; // Kind::Color
    WallpaperFit fit = WallpaperFit::Fill;
    std::string fallbackImage; // Kind::Video: shown while paused or when video is unavailable
    std::optional<std::uint32_t> intervalSeconds; // Kind::Slideshow
    std::optional<bool> shuffle;                  // Kind::Slideshow
    // Image, Video and Color (M12): with either, rmw-wallpaper draws this monitor; Windows' own
    // wallpaper stays underneath (like a video's fallback).
    WallpaperEffects effects;
    std::vector<ParticleLayer> particles;

    // Drawn by rmw-wallpaper: a video, or a picture or color with effects or particles.
    [[nodiscard]] bool live() const noexcept
    {
        return kind == WallpaperKind::Video || !effects.empty() || !particles.empty();
    }
};

struct WallpaperConfig
{
    WallpaperLayout layout = WallpaperLayout::PerMonitor;
    std::optional<Color> background; // global Windows background color
    std::string spanSource;          // Layout::Span: the image
    WallpaperPolicy policy;
    std::vector<MonitorWallpaper> monitors; // Layout::PerMonitor
};

// ---- cursors ----------------------------------------------------------------------------------

// The 17 system cursor roles. Rice names are the ones Windows Settings shows; registry value
// names are under HKCU\Control Panel\Cursors.
enum class CursorRole
{
    Normal,      // Arrow
    Help,        // Help
    Working,     // AppStarting
    Busy,        // Wait
    Precision,   // Crosshair
    Text,        // IBeam
    Handwriting, // NWPen
    Unavailable, // No
    Vertical,    // SizeNS
    Horizontal,  // SizeWE
    Diagonal1,   // SizeNWSE
    Diagonal2,   // SizeNESW
    Move,        // SizeAll
    Alternate,   // UpArrow
    Link,        // Hand
    Location,    // Pin
    Person,      // Person
};

inline constexpr std::size_t kCursorRoleCount = 17;

std::string_view riceName(CursorRole role) noexcept;
std::string_view registryValueName(CursorRole role) noexcept;
std::optional<CursorRole> cursorRoleFromRiceName(std::string_view name) noexcept;

struct CursorAssignment
{
    CursorRole role;
    std::string file; // relative to CursorConfig::source
};

// Pointers Mira draws itself (CursorArt.hpp), in the rice's colors: no files.
enum class CursorStyle
{
    Classic,
    Soft,  // rounder and thicker
    Heart, // its point is a heart's
    Pixel, // as in old games, with a cat's paw for links
    Neon,  // a lit tube
    Candy, // one color that becomes another
    Glass, // seen through
    Dot,   // a round spot, pointed at from its middle
    Sword, // and an hourglass that waits
    Cat,   // a paw; a cat runs while it waits
    Magic, // a wand with a star
    Rocket,
};

struct CursorConfig
{
    std::string source; // folder inside the package; "" with a style
    std::optional<CursorStyle> style;
    std::optional<ColorRef>
        fill; // of a style; left out: the accent, a line that is seen on it, and the accent's own
    std::optional<ColorRef> outline;
    std::optional<ColorRef> accent;
    std::optional<std::uint32_t> size;
    std::vector<CursorAssignment> map; // empty: read install.inf from `source`
};

// ---- sounds (M14) -----------------------------------------------------------------------------

// The sound events a rice may set. Windows keeps each one's file at
// HKCU\AppEvents\Schemes\Apps\<app>\<event>\.Current.
enum class SoundEvent : std::uint8_t
{
    Beep,             // .Default\.Default
    Asterisk,         // .Default\SystemAsterisk
    Exclamation,      // .Default\SystemExclamation
    Critical,         // .Default\SystemHand
    Question,         // .Default\SystemQuestion
    Notification,     // .Default\Notification.Default
    Message,          // .Default\Notification.IM
    Mail,             // .Default\Notification.Mail
    Reminder,         // .Default\Notification.Reminder
    DeviceConnect,    // .Default\DeviceConnect
    DeviceDisconnect, // .Default\DeviceDisconnect
    DeviceFail,       // .Default\DeviceFail
    LowBattery,       // .Default\LowBatteryAlarm
    CriticalBattery,  // .Default\CriticalBatteryAlarm
    Unlock,           // .Default\WindowsUnlock
    PrintComplete,    // .Default\PrintComplete
    EmptyRecycleBin,  // Explorer\EmptyRecycleBin
    Navigating,       // Explorer\Navigating
};

inline constexpr std::size_t kSoundEventCount = 18;

std::string_view riceName(SoundEvent event) noexcept;
// "Apps\.Default\SystemAsterisk": the event's key under HKCU\AppEvents\Schemes.
std::string_view registryKey(SoundEvent event) noexcept;
std::optional<SoundEvent> soundEventFromRiceName(std::string_view name) noexcept;

// What the events not set one by one do.
enum class SoundScheme : std::uint8_t
{
    None, // silence (Windows' "No Sounds")
};

// Sounds Mira makes itself (SoundArt.hpp), one for every event: no files.
enum class SoundPack : std::uint8_t
{
    Glass,  // struck glass and small bells
    Wood,   // a marimba, warm and dry
    Drops,  // water and bubbles
    Arcade, // the square waves of old games
    Soft,   // a felted piano, very quiet
    Aero,   // bells, a choir and water, bright and airy
};

struct SoundAssignment
{
    SoundEvent event = SoundEvent::Beep;
    std::string file; // a .wav in the package; empty: no sound for that event
};

struct SoundsConfig
{
    std::optional<SoundScheme> scheme;
    std::vector<SoundAssignment> events;
    std::optional<SoundPack> pack; // what the events not set one by one play, before `scheme`
};

// What an event plays once the rice is applied: its own file, or else its pack's sound, or else the scheme's
// silence, or else what Windows has.
struct HeardSound
{
    enum class From : std::uint8_t
    {
        File,
        Pack,
        Silence,
        Windows,
    };

    From from = From::Windows;
    std::string file;                  // From::File: a .wav in the package
    SoundPack pack = SoundPack::Glass; // From::Pack
};
HeardSound heardSound(const std::optional<SoundsConfig>& sounds, SoundEvent event);

// ---- icons (M14) ------------------------------------------------------------------------------

// The icons on the desktop. Windows keeps them per user at
// HKCU\Software\Microsoft\Windows\CurrentVersion\Explorer\CLSID\{...}\DefaultIcon.
enum class DesktopIcon : std::uint8_t
{
    ThisPc,
    RecycleBin, // empty
    RecycleBinFull,
    Network,
    UserFiles, // the user's own folder
    ControlPanel,
};

inline constexpr std::size_t kDesktopIconCount = 6;

// The user's folders (their desktop.ini).
enum class UserFolder : std::uint8_t
{
    Desktop,
    Documents,
    Downloads,
    Pictures,
    Music,
    Videos,
};

inline constexpr std::size_t kUserFolderCount = 6;

// Advanced mode (M14): the icons of every folder and every drive, for every user of the PC
// (HKLM\...\Explorer\Shell Icons), set by rmw-elevated through the UAC.
enum class MachineIcon : std::uint8_t
{
    Folder,
    Drive,
};

inline constexpr std::size_t kMachineIconCount = 2;

std::string_view riceName(DesktopIcon icon) noexcept;
std::string_view riceName(UserFolder folder) noexcept;
std::optional<DesktopIcon> desktopIconFromRiceName(std::string_view name) noexcept;
std::optional<UserFolder> userFolderFromRiceName(std::string_view name) noexcept;
std::string_view riceName(MachineIcon icon) noexcept;
std::optional<MachineIcon> machineIconFromRiceName(std::string_view name) noexcept;

// Icons Mira draws itself (IconArt.hpp), in the look's colors: no files.
enum class IconPack : std::uint8_t
{
    Aero,  // glass with a window's light on it
    Soft,  // two calm tones
    Line,  // only lines
    Paper, // cut out of paper
    Neon,  // dark, light in its edges
    Pixel, // large squares, as in old games
};

struct IconsConfig
{
    // For every icon that has no file of its own below: the desktop's, the user's folders', and with the
    // advanced mode every folder and drive.
    std::optional<IconPack> pack;
    std::optional<ColorRef> color;  // the folders' (none: the rice's accent)
    std::optional<ColorRef> second; // what is on them (none: one of the palette that goes with it)
    std::vector<std::pair<DesktopIcon, std::string>> desktop; // .ico files of the package
    std::vector<std::pair<UserFolder, std::string>> folders;
    // By program ("firefox.exe", lower case): its shortcuts (Start, desktop, taskbar) and its icon in
    // Mira's bar and Start.
    std::vector<std::pair<std::string, std::string>> apps;
    // By file type ("txt", lower case, no dot): the icon of its files (HKCU\Software\Classes).
    std::vector<std::pair<std::string, std::string>> types;
    // [icons.machine]: every folder and drive, for every user (advanced mode, settings.toml).
    std::vector<std::pair<MachineIcon, std::string>> machine;
};

// "firefox.exe": a program's file name, 1..64 bytes, letters, digits, " ._-" and ending in .exe.
[[nodiscard]] bool isValidProgramName(std::string_view name) noexcept;
// "txt": a file extension without the dot, 1..16 bytes of a-z, 0-9, "_", "-" and "+".
[[nodiscard]] bool isValidFileExtension(std::string_view extension) noexcept;

// ---- lock screen (M14) ------------------------------------------------------------------------

// Which side of the lock screen the widgets are on: Windows' own clock has the middle, or the bottom left.
enum class LockSide : std::uint8_t
{
    Left,
    Right,
};

// Where one of them was put by hand: its middle, in parts of the picture (0 to 1), so it is the same place on
// any monitor.
struct LockPlace
{
    std::string kind;
    double x = 0.5;
    double y = 0.5;

    friend bool operator==(const LockPlace&, const LockPlace&) = default;
};

struct LockScreenConfig
{
    std::string image;             // a .jpg/.png of the package; "" leaves the picture alone
    std::optional<bool> spotlight; // true: Windows Spotlight (no image); false: the picture stays
    std::optional<bool> tips;      // fun facts, tips and more over the lock screen
    // Drawn into the picture (nothing of ours runs there): of lockWidgetKinds(), in order. Without an image
    // they go over the rice's wallpaper, or the person's own lock screen picture.
    std::vector<std::string> widgets;
    LockSide side = LockSide::Right;
    std::vector<LockPlace> places; // of the ones that are not in the column at that side

    // Whether it says what the picture is ("tips" alone, or spotlight = false, leaves it).
    [[nodiscard]] bool setsPicture() const noexcept
    {
        return !image.empty() || spotlight == true || !widgets.empty();
    }
};

// What may be on the lock screen: what a still picture can say and is nobody's secret. Never a clock: Windows
// draws its own.
[[nodiscard]] std::span<const std::string_view> lockWidgetKinds() noexcept;

// ---- other apps' windows (M14) ----------------------------------------------------------------

// Windows 11's DWM attributes, set by rmw-tiler from the outside.
enum class WindowCorners : std::uint8_t
{
    Round,
    Small,
    Square,
};

enum class WindowBackdrop : std::uint8_t
{
    None,
    Mica,
    Acrylic,
    Tabbed,
};

struct WindowsLookConfig
{
    std::optional<WindowCorners> corners;
    std::optional<ColorRef> border;
    bool noBorder = false;           // border = "none"
    std::optional<ColorRef> caption; // the title bar
    std::optional<ColorRef> title;   // the title's text
    std::optional<WindowBackdrop> backdrop;
    std::optional<bool> dark;         // dark title bars (light buttons)
    std::vector<std::string> exclude; // programs left as they are ("code.exe", lower case)

    [[nodiscard]] bool empty() const noexcept
    {
        return !corners && !border && !noBorder && !caption && !title && !backdrop && !dark;
    }
};

// ---- native taskbar (ADR-0003) -----------------------------------------------------------------

enum class TaskbarAlignment
{
    Left,
    Center,
};

enum class TaskbarSearch
{
    Hidden,
    Icon,
    Box,
    Button,
};

struct TaskbarConfig
{
    std::optional<TaskbarAlignment> alignment; // applied after an explicit Explorer restart
    std::optional<bool> autohide;
    std::optional<bool> taskView;
    std::optional<TaskbarSearch> search;
};

// ---- Start ([start], M11) ----------------------------------------------------------------------

enum class StartMenuKind
{
    Windows, // Windows' own Start (what the rice says below about it still applies)
    Ours,    // Mira's: opened by our bar's Start button (and the Win key, unless the user says not)
};

// Windows' own Start: what its settings allow (Settings > Personalization > Start).
enum class StartLayout
{
    Default,
    MorePins,
    MoreRecommendations,
};

struct StartConfig
{
    // Left out: ours when a bar of the rice takes the place of Windows' taskbar (opensOurStart()).
    std::optional<StartMenuKind> menu;
    std::vector<std::string> pinned;     // our menu's pinned apps, ids as `rmw apps` lists them
    std::optional<StartLayout> layout;   // Windows' menu
    std::optional<bool> recommendations; // Windows' menu: recent files and tips in "Recommended"
};

// ---- own bar ([[bar]]) --------------------------------------------------------------------------

enum class BarPosition
{
    Top,
    Bottom,
    Left,
    Right,
};

enum class BarMode
{
    Reserve, // AppBar: pushes maximized windows away
    Float,   // over the desktop, no reserved space
};

struct BarLength
{
    bool percent = true;
    double value = 100.0; // percent of the monitor edge, or logical pixels
    bool fit = false;     // "auto": as long as what the bar shows, centered (M10)
};

// A ready-made look for a bar (M10): like a skin that comes with Mira. The bar's own keys
// win, then its skin's, then the style's.
enum class BarStyle
{
    Windows, // at the bottom, Start and the apps in the middle, like Windows 11
    Dock,    // floating at the bottom, as long as its apps, icons that grow under the mouse
    Island,  // a floating pill at the top
    Status,  // a thin line at the top, Waybar/Polybar style
    Side,    // along the left edge
};

struct BarBackground
{
    enum class Kind
    {
        Solid,
        Transparent,
        Acrylic,
        Mica,
        // Materials of our own, the same as a widget's (DeskStyle):
        Crystal,
        Smoke,
        Metal,
        Pearl,
        Aero,
    };

    Kind kind = Kind::Solid;
    std::optional<ColorRef> tint;
    std::optional<double> opacity; // 0..1
};

// One widget slot: a built-in ("clock") or a plugin ("io.github.fulano.now-playing"), with its
// own settings (validated later by the widget's schema).
struct BarItem
{
    std::string id;
    Value config;

    bool isPlugin() const noexcept;
};

struct BarConfig
{
    MonitorSelector monitor;
    BarPosition position = BarPosition::Bottom;
    BarMode mode = BarMode::Reserve;
    std::uint32_t thickness = 40; // logical px
    BarLength length;
    double place =
        50.0; // where along its edge a bar shorter than it stands: 0 at the start, 50 in the middle
    std::array<std::uint32_t, 4> margin{}; // top, right, bottom, left
    std::uint32_t radius = 0;
    BarBackground background;
    std::optional<ColorRef> foreground;
    bool autohide = false;
    bool hideNativeTaskbar = false;
    std::vector<BarItem> left;
    std::vector<BarItem> center;
    std::vector<BarItem> right;
    // A bar.skin plugin this bar starts from: the skin fills every key the bar leaves out.
    std::string skin;
    std::optional<BarStyle> style; // M10: fills what the bar and its skin leave out
    // The keys written in rice.toml (or in the skin's [skin]): "thickness", "left"...
    std::vector<std::string> keys;
};

// The widgets a bar has of its own; any other is a plugin's, by its reverse-DNS id.
[[nodiscard]] std::span<const std::string_view> barWidgetKinds() noexcept;

// The bar with what `skin` (a plugin's [skin]) writes and `bar` leaves out.
[[nodiscard]] BarConfig applySkin(const BarConfig& bar, const BarConfig& skin);
// A style as a skin: every key it sets is in `keys`.
[[nodiscard]] BarConfig barStyle(BarStyle style);
// The bar with its style applied (after its skin, which the core applies first).
[[nodiscard]] BarConfig withStyle(const BarConfig& bar);

// ---- on the desktop ([[widget]], [pet], [island]) -----------------------------------------------

// The corner, side or middle of the screen a widget's place is measured from: it keeps to it on a monitor of
// another size.
enum class DeskAnchor
{
    TopLeft,
    Top,
    TopRight,
    Left,
    Center,
    Right,
    BottomLeft,
    Bottom,
    BottomRight,
};

enum class DeskSize
{
    Small,
    Medium,
    Large,
};

enum class DeskStyle
{
    Glass,   // the wallpaper behind it, blurred, under a tint
    Crystal, // clear, with bright edges
    Smoke,   // dark glass
    Metal,   // brushed, of the tint
    Pearl,   // light, with a shimmer
    Aero,    // glossy glass, a window's light on its upper part
    Solid,
    Clear, // no ground at all
};

// A widget on the desktop, over the wallpaper and under every window.
struct DeskWidget
{
    std::string kind; // one of deskWidgetKinds()
    MonitorSelector monitor{MonitorSelector::Kind::Primary, {}};
    DeskAnchor anchor = DeskAnchor::TopLeft;
    std::int32_t x = 32; // logical px from the anchor inward; from the middle, to the right and down
    std::int32_t y = 32;
    DeskSize size = DeskSize::Medium;
    // As far as the person stretched it, logical px: the size above is then the nearest one, for what knows
    // only those. None: that size's own.
    std::optional<std::int32_t> width;
    std::optional<std::int32_t> height;
    DeskStyle style = DeskStyle::Glass;
    std::optional<ColorRef> tint;
    std::optional<ColorRef> foreground;
    std::optional<ColorRef> accent;
    Value settings; // its own: a clock's face, a countdown's day
};

// What a [[widget]] may be: "clock", "calendar", "music"...
[[nodiscard]] std::span<const std::string_view> deskWidgetKinds() noexcept;

// A little creature that walks on the bar (or along the bottom of the screen).
struct PetConfig
{
    // One of petKinds(): "cat", "mini" (the same cat in large pixels), "eyes", or an animal of the mouse
    // ("brasa", "dog"...).
    std::string kind = "cat";
    std::string coat;              // a cat's: one of petCoats(); an animal's: one of its own; "": the first
    std::optional<ColorRef> color; // the "eyes" creature's
    DeskSize size = DeskSize::Medium;
};

// The one of the four creatures that were a plugin each up to 4.0 is this one now.
inline constexpr std::string_view kCreaturePlugin = "io.github.angellm2.creature";
// What took the place of a plugin that came with the app up to 4.0: the bar's own piece that does the same ("clock"),
// or kCreaturePlugin. "": it is still there, or was never ours.
[[nodiscard]] std::string_view insteadOfPlugin(std::string_view id) noexcept;

[[nodiscard]] std::span<const std::string_view> petKinds() noexcept;
[[nodiscard]] std::span<const std::string_view> petCoats() noexcept;
// Whether a pet of this kind may have this coat. (Of an animal of the mouse: a word; one it does not have is its first.)
[[nodiscard]] bool petWears(std::string_view kind, std::string_view coat) noexcept;

// The island at the top of the screen: it opens under the mouse, with what is playing, the volume of each
// app, a timer, the tasks of the day and a shelf for files.
enum class IslandShape : std::uint8_t
{
    Notch, // cut out of the screen's upper edge
    Pill,  // hanging a little under it
};

struct IslandConfig
{
    MonitorSelector monitor{MonitorSelector::Kind::Primary, {}};
    IslandShape shape = IslandShape::Notch;
    std::vector<std::string> shows; // of islandTabs(), in order; empty: all of them
    std::optional<ColorRef> tint;
    std::optional<ColorRef> foreground;
    std::optional<ColorRef> accent;
};

[[nodiscard]] std::span<const std::string_view> islandTabs() noexcept;
// What [desk] none may name: "widgets", "pet", "island".
[[nodiscard]] std::span<const std::string_view> deskParts() noexcept;

// ---- plugins ----------------------------------------------------------------------------------

// A value a tweak plugin sets (P1, docs/12 §3): checked against the allow-list (Tweaks.hpp).
enum class RegistryType
{
    Dword,
    String,
};

struct Tweak
{
    std::string key;   // under HKEY_CURRENT_USER, normalized: "Software\Microsoft\...\Advanced"
    std::string value; // value name ("" = the key's default value)
    RegistryType type = RegistryType::Dword;
    std::variant<std::uint64_t, std::string> data;
    // Explorer reads it only when it starts: the user is told to restart it (we never do).
    bool needsExplorerRestart = false;

    friend bool operator==(const Tweak&, const Tweak&) = default;
};

struct PluginRequirement
{
    std::string id;
    VersionReq version;
};

struct PluginSettings
{
    std::string id;
    Value config;
};

// ---- the rice ---------------------------------------------------------------------------------

struct Rice
{
    int schema = kRiceSchemaVersion;
    RiceMeta meta;
    std::vector<PaletteEntry> palette;
    std::optional<AppearanceConfig> appearance;
    std::optional<WallpaperConfig> wallpaper;
    std::optional<CursorConfig> cursors;
    std::optional<SoundsConfig> sounds;
    std::optional<IconsConfig> icons;
    std::optional<LockScreenConfig> lockscreen;
    std::optional<WindowsLookConfig> windows;
    std::optional<TaskbarConfig> taskbar;
    std::optional<StartConfig> start;
    std::vector<BarConfig> bars;
    std::vector<DeskWidget> widgets;
    std::optional<PetConfig> pet;
    std::optional<IslandConfig> island;
    // [desk] none: what it says the screen has none of ("widgets", "pet", "island"). Without it, a rice that
    // does not speak of them leaves the ones of the rice before.
    std::vector<std::string> none;
    std::vector<PluginRequirement> pluginRequirements;
    std::vector<PluginSettings> pluginSettings;
    // Not in rice.toml: the values of the tweak plugins this rice requires, added by the core
    // (the "tweaks" module applies them).
    std::vector<Tweak> tweaks;

    const PaletteEntry* findPalette(std::string_view name) const noexcept;
};

// Whether the bars of the rice open Mira's Start: what [start] menu says, else ours as soon as one
// of them hides Windows' taskbar, Start button and all.
[[nodiscard]] bool opensOurStart(const Rice& rice);

// Enum <-> rice.toml spelling, shared by the parser, the exporter and error messages.
std::string_view toString(ThemeMode value) noexcept;
std::string_view toString(WallpaperLayout value) noexcept;
std::string_view toString(WallpaperKind value) noexcept;
std::string_view toString(WallpaperFit value) noexcept;
std::string_view toString(ParticleKind value) noexcept;
std::string_view toString(TaskbarAlignment value) noexcept;
std::string_view toString(TaskbarSearch value) noexcept;
std::string_view toString(BarPosition value) noexcept;
std::string_view toString(BarMode value) noexcept;
std::string_view toString(BarStyle value) noexcept;
std::string_view toString(StartMenuKind value) noexcept;
std::string_view toString(StartLayout value) noexcept;
std::string_view toString(BarBackground::Kind value) noexcept;
std::string_view toString(DeskAnchor value) noexcept;
std::string_view toString(DeskSize value) noexcept;
std::string_view toString(DeskStyle value) noexcept;
std::string_view toString(IslandShape value) noexcept;
std::string_view toString(LockSide value) noexcept;
std::optional<DeskAnchor> deskAnchorFromName(std::string_view name) noexcept;
std::optional<DeskSize> deskSizeFromName(std::string_view name) noexcept;
std::optional<DeskStyle> deskStyleFromName(std::string_view name) noexcept;
std::optional<IslandShape> islandShapeFromName(std::string_view name) noexcept;
std::string_view toString(SoundScheme value) noexcept;
std::string_view toString(SoundPack value) noexcept;
std::string_view toString(IconPack value) noexcept;
std::string_view toString(WindowCorners value) noexcept;
std::string_view toString(WindowBackdrop value) noexcept;
std::optional<WindowCorners> windowCornersFromName(std::string_view name) noexcept;
std::optional<WindowBackdrop> windowBackdropFromName(std::string_view name) noexcept;

} // namespace rmw::domain
