#pragma once

#include "rmw/base/Error.hpp"
#include "rmw/domain/Rice.hpp"
#include "rmw/domain/Settings.hpp"
#include "rmw/json/Json.hpp"

#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// What the core hands rmw-bar: the rice's [[bar]]s with palette references resolved to colors,
// written to <data>\bar\bars.json. rmw-bar reads it with the JSON limits and checks its shape like
// any other input; a plan of another major version is refused.
namespace rmw::bar
{

inline constexpr int kPlanVersion = 1;

// A plugin whose widget some bar shows: where its files are (rmw-bar reads its manifest and its
// .slint, and checks them, itself).
struct PlanPlugin
{
    std::string id;
    std::filesystem::path folder;
    bool dev = false; // being written (rmw plugin dev): reloaded when its files change
    // NOLINTNEXTLINE(readability-redundant-member-init): lets a caller leave it out
    std::string stamp = {}; // of its files: another one, and they are read again

    friend bool operator==(const PlanPlugin&, const PlanPlugin&) = default;
};

// Mira's Start menu (M11), shown by rmw-bar.
struct StartPlan
{
    bool ours = false;   // the bar's Start button opens ours (else Windows')
    bool winKey = false; // ...and the Win key alone (the user's choice, in settings.toml)
    std::vector<std::string> pinned;
    std::string language = "en"; // its words: "en" or "pt-BR" (the core's choice)
    domain::StartButton button = domain::StartButton::Face; // what the button shows (settings.toml)

    friend bool operator==(const StartPlan&, const StartPlan&) = default;
};

// A program's icon from the rice's [icons.apps] (M14): our bar, dock and Start draw it for the
// program. rmw-bar checks the file (validateIconFile) before it draws it.
struct PlanAppIcon
{
    std::string program;        // "firefox.exe"
    std::filesystem::path file; // an .ico in the rice's folder (absolute)

    friend bool operator==(const PlanAppIcon&, const PlanAppIcon&) = default;
};

// Which rice each part on the screen came from (its folder, as text; "": none). A rice changes what it
// mentions: the widgets of the one before stay when the new one has none.
struct PlanSources
{
    std::string bars;
    std::string widgets;
    std::string pet;
    std::string island;

    friend bool operator==(const PlanSources&, const PlanSources&) = default;
};

// The widgets drawn into the lock screen's picture (Lock.hpp, ADR-0032): rmw-bar draws it, the core puts it
// on.
struct LockPlan
{
    std::vector<domain::DeskWidget>
        widgets; // their looks resolved; where they are on the desktop says nothing
    domain::LockSide side = domain::LockSide::Right;
    std::vector<domain::LockPlace> places; // the ones put somewhere by hand
    // What they are drawn on; empty: the wallpaper of the main monitor, whatever it is then.
    std::filesystem::path picture;
    std::string source;    // the folder of the rice that has them, as text
    std::int64_t turn = 0; // another number each time a look goes on: drawn again
};

// A new version of the app, for the person to hear of on the screen: put in by the core.
struct UpdateNotice
{
    std::string version;
    bool arrived = false; // it is the one that runs now
    bool itself = false;  // it goes in by itself when nobody is there

    friend bool operator==(const UpdateNotice&, const UpdateNotice&) = default;
};
[[nodiscard]] json::Json noticeToJson(const UpdateNotice& notice);

// The study timer as it is now, for what shows it (the island, the desktop): put in by the core. Times are
// seconds since 1970; while it runs who shows it counts by itself, and nothing is told again until it changes.
struct StudySubject
{
    std::string id;
    std::string name;
    domain::Color color;

    friend bool operator==(const StudySubject&, const StudySubject&) = default;
};
struct StudyNow
{
    std::string phase = "idle"; // "focus", "rest", "long-rest"
    bool held = false;
    bool waits = false;     // for the person to begin what comes next
    std::int64_t ends = 0;  // 0: it does not run
    std::int64_t left = 0;  // while it does not
    std::int64_t whole = 0; // how long the phase is
    int round = 0;
    int rounds = 4;
    std::string subject;    // the one that runs, or the last one chosen
    std::int64_t today = 0; // studied, without the focus that runs
    std::int64_t all = 0;   // since the first day, the same way: what the creatures grow with
    std::int64_t since = 0; // when that one began; 0: none
    std::int64_t goal = 0;  // a day; 0: none
    int streak = 0;
    std::array<std::int64_t, 7> week{};
    std::vector<StudySubject> subjects;

    friend bool operator==(const StudyNow&, const StudyNow&) = default;
};
[[nodiscard]] json::Json studyToJson(const StudyNow& study);

struct Plan
{
    std::string riceName;
    std::filesystem::path riceFolder; // where its rice.toml is: what is edited on the screen is written there
    std::string riceStamp;            // which text of that file it was made from (Echo.hpp); "": not said
    StartPlan start;
    std::vector<domain::BarConfig> bars; // every ColorRef holds a Color (or nothing)
    bool barsOff = false;                // the user switched the bars off; the rest stays
    // The parts the user switched off, whatever the rice: "bar", "widgets", "pet", "island". What they have
    // stays here, and does not show.
    std::vector<std::string> off;
    std::vector<domain::DeskWidget> widgets;
    std::optional<domain::PetConfig> pet;
    std::optional<domain::IslandConfig> island;
    std::optional<LockPlan> lock;
    std::optional<domain::BuddySettings>
        buddy;                          // the person's (settings.toml), put in by the core; no rice has it
    std::optional<UpdateNotice> update; // put in by the core too
    std::optional<StudyNow> study;      // and this; it puts nothing on the screen by itself
    // What the rice says the screen has none of (domain::Rice::none): for after(); not written.
    std::vector<std::string> none;
    // The rice's palette, "accent" first: what a color on the screen is chosen from.
    std::vector<domain::PaletteEntry> palette;
    PlanSources sources;
    bool ourPanels = true; // what the network, the volume, the battery and the clock open (settings.toml)
    std::vector<PlanPlugin> plugins;
    std::vector<PlanAppIcon> appIcons;
    bool ownFiles =
        false; // folders open in rmw-files (the person's choice, put in by the core; no rice has it)

    [[nodiscard]] bool isOff(std::string_view part) const noexcept;
};

// What `Plan::off` may name.
[[nodiscard]] std::span<const std::string_view> planParts() noexcept;

// Resolves palette references. The rice parser checked the rice's own; a name only a skin uses and
// the rice does not define is left out (the bar's default color shows). "palette.accent" always is a color:
// the palette's, or the rice's accent, or `accent` (Windows').
[[nodiscard]] Result<Plan> planFromRice(const domain::Rice& rice,
                                        std::optional<domain::Color> accent = std::nullopt);
// The rice's [icons.apps], its files in `riceFolder` (the parser checked their paths).
void addAppIcons(Plan& plan, const domain::Rice& rice, const std::filesystem::path& riceFolder);

// The rice's [lockscreen] widgets, dressed as its widgets on the desktop (the first of the same kind, else
// the first there is); nullopt when it has none. The core says the picture, the source and the turn.
[[nodiscard]] std::optional<LockPlan> lockFromRice(const domain::Rice& rice,
                                                   std::optional<domain::Color> accent = std::nullopt);

[[nodiscard]] std::string toJson(const Plan& plan);
[[nodiscard]] json::Json buddyToJson(const domain::BuddySettings& buddy);
[[nodiscard]] Result<Plan> planFromJson(std::string_view text);

// What the screen shows once `next`, the plan of the rice in `folder`, comes after `before`: its parts, and
// the parts it does not have as they were, unless they were its own (it had them, and has them no more). The
// lock screen stays as it was: it is Windows', and changes only when a look is applied.
[[nodiscard]] Plan after(const Plan& before, Plan next, const std::filesystem::path& folder);
// Nothing to put on the screen: no process is needed for it.
[[nodiscard]] bool isEmpty(const Plan& plan) noexcept;
// Something in it comes from a look, shown or switched off: not the mouse's companion alone.
[[nodiscard]] bool hasLook(const Plan& plan) noexcept;
// Some bar wants Windows' own taskbar out of the way.
[[nodiscard]] bool hidesNativeTaskbar(const Plan& plan) noexcept;

} // namespace rmw::bar
