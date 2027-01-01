#pragma once

#include "BuiltUi.hpp"
#include "IslandWindow.hpp"
#include "Lyrics.hpp"
#include "PanelLook.hpp"
#include "Prompt.hpp"
#include "Widgets.hpp"

#include "rmw/domain/Color.hpp"
#include "rmw/domain/Rice.hpp"
#include "rmw/providers/Loudness.hpp"
#include "rmw/providers/Media.hpp"
#include "rmw/providers/Mixer.hpp"

#include <array>
#include <chrono>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace rmw::barapp
{

// The island at the top of the screen (apps/bar/ui/island.slint): a pill with what is going on, or just its
// two eyes, which opens under the mouse into what is playing, the volume of each app, a timer, the tasks of
// the day and a shelf where files are left to be picked up elsewhere. Behind the edge while a window is where
// it would be.
class Island
{
public:
    // Where it hangs from: physical pixels of the screen.
    struct Place
    {
        void* monitor = nullptr; // HMONITOR
        std::int32_t middle = 0;
        std::int32_t line = 0;
        double scale = 1.0;
        bool notch = false; // at the screen's own edge, and cut out of it
        double bar = 0.0;   // how thick the bar is whose empty middle it takes, logical pixels; 0: none

        // Black, as the edge of the screen: cut out of it, or of the bar there.
        [[nodiscard]] bool cut() const noexcept { return notch || bar > 0.0; }
        friend bool operator==(const Place&, const Place&) = default;
    };
    struct Host
    {
        std::function<PanelLook()> look;                          // for the colors the rice leaves out
        std::function<void(std::vector<std::string> shows)> show; // which of its parts, chosen in its menu
        std::function<void()> remove;
        std::function<void()> customize;
        std::function<void(bool shown)> character; // the app's face, here and on the Start button
    };

    explicit Island(Host host);
    ~Island();
    Island(const Island&) = delete;
    Island& operator=(const Island&) = delete;
    Island(Island&&) = delete;
    Island& operator=(Island&&) = delete;

    // As the plan has it, there; again whenever one of them changed.
    void show(const domain::IslandConfig& config, const Place& place);
    void lookAgain(); // the window in front changed
    // Above the bar it is part of, which has just come to the front.
    void raise();
    void open(std::string_view tab = {});

    // While it is being made, the window Slint asks for is its.
    [[nodiscard]] static bool wantsWindow() noexcept;
    [[nodiscard]] static std::unique_ptr<slint::platform::WindowAdapter> makeWindow();

private:
    class DropTarget;
    struct Owner
    {
        std::mutex mutex;
        Island* island = nullptr; // UI thread only, and only while it lives
    };

    bool ensure();
    void dress();
    void settle();                    // the pill or all of it, where it belongs
    [[nodiscard]] double gap() const; // from the line it hangs from down to it, logical pixels
    void close();
    void hovered(bool over);
    void leaving();
    void beat();     // every second
    void restless(); // the eyes, or the bars of the music
    void dance();
    void shine(); // the colors of what plays, or of the wallpaper
    [[nodiscard]] bool covered() const;
    [[nodiscard]] std::vector<std::string_view> tabs() const;
    [[nodiscard]] std::string_view resting() const; // what it shows closed: "drop", "timer", "music" or nothing
    void menu();

    static void tellFrom(const std::shared_ptr<Owner>& owner, std::function<void(Island&)> what);
    void played(const providers::MediaState& state);
    void mixed(const providers::MixerState& state);
    void tellMusic();
    void tellApps();
    void tellClock();
    void tellTasks();
    void tellFiles();
    void act(std::string_view what);
    void studyChanged();
    void chooseSubject();
    void addSubject();
    void openPrompt(Prompt::Ask ask);
    void addTask();
    void drag(int index);
    void dropped(const std::vector<std::wstring>& files);
    void over(bool files);

    Host m_host;
    Ui m_instance;
    IslandWindow* m_window = nullptr; // Slint owns it
    domain::IslandConfig m_config;
    Place m_place;
    PanelLook m_look;
    std::shared_ptr<Owner> m_owner = std::make_shared<Owner>();
    std::size_t m_personal = 0; // its subscriptions
    std::size_t m_faces = 0;

    bool m_open = false;
    bool m_tucked = false;
    bool m_away = false; // something fills the screen
    bool m_filesOver = false;
    bool m_dragging = false; // a file of the shelf, away from it
    std::string m_tab;
    std::string m_rested; // what it showed closed when it last opened
    std::chrono::steady_clock::time_point m_news; // it shows itself until then
    slint::Timer m_beat;
    slint::Timer m_restless;
    std::chrono::milliseconds m_pace{0}; // of m_restless
    slint::Timer m_hover;
    slint::Timer m_leave;
    long m_mouseX = 0;
    long m_mouseY = 0;
    int m_wink = 0;

    providers::MediaState m_music;
    slint::Image m_cover;
    slint::Image m_smallCover;
    std::shared_ptr<const providers::IconPixels> m_coverOf;
    int m_coverSide = 0;
    std::optional<domain::Color> m_tone; // what of the cover catches the eye, and what it is on the whole
    std::optional<domain::Color> m_whole;
    std::unique_ptr<Singer> m_singer; // the song's words
    bool m_asks = false;              // whether to turn them on
    providers::Loudness m_loudness;
    double m_loud = 0.0;
    std::array<double, 5> m_levels{};
    std::shared_ptr<slint::VectorModel<slint::interpreter::Value>> m_levelRows;
    std::size_t m_backdrop = 0; // its subscription

    std::vector<providers::MixerApp> m_apps; // in the order they came
    providers::MixerState m_mix;
    std::shared_ptr<slint::VectorModel<slint::interpreter::Value>> m_appRows;

    std::size_t m_study = 0; // its subscription to the study timer
    std::string m_studyPhase = "idle";
    bool m_studyRan = false;
    std::map<std::string, slint::Image> m_pictures; // of the shelf's files
    bool m_ole = false;
    void* m_target = nullptr; // DropTarget

    std::unique_ptr<providers::Mixer> m_mixer; // last: they stop before the rest goes away
    std::unique_ptr<providers::MediaWatcher> m_player;
};

} // namespace rmw::barapp
