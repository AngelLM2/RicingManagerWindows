#pragma once

#include "rmw/providers/Media.hpp"

#include <slint.h>

#include <cstddef>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace rmw::barapp
{

// The words of a song, as they are sung. They come from lrclib.net, which is open and asks for no account.
// Nothing goes there until the person turns it on (PersonalData::lyrics), and then only what the song is
// called and who sings it.
struct LyricLine
{
    double at = 0.0;  // seconds from its beginning
    std::string text; // empty: only the music, for a while

    friend bool operator==(const LyricLine&, const LyricLine&) = default;
};

// "[01:23.45] words", in the order they are sung; what is written in another way is left out.
[[nodiscard]] std::vector<LyricLine> linesOfLrc(std::string_view text);
// The words of a song as one recording of it has them.
struct LyricVersion
{
    double length = 0.0; // seconds; 0: nobody knows
    std::vector<LyricLine> lines;
};
// All those in the service's answer.
[[nodiscard]] std::vector<LyricVersion> versionsFromJson(std::string_view text);
// The ones of the recording that is as long as this one (0: nobody knows how long it is, and any will do).
[[nodiscard]] const std::vector<LyricLine>& versionFor(const std::vector<LyricVersion>& versions,
                                                       double lengthSeconds) noexcept;
// Without what players write beside a song's name and nobody sings: "(Official Video)", "- 2011 Remaster".
[[nodiscard]] std::string plainTitle(std::string_view title);
// Without what a video site writes beside who sings: "ArtistVEVO", "Artist - Topic".
[[nodiscard]] std::string plainArtist(std::string_view artist);

// What is being sung at a moment of the song: -1 before the first line.
[[nodiscard]] int lineAt(const std::vector<LyricLine>& lines, double seconds) noexcept;

// The words of what plays, asked for once whoever shows them, and forgotten with the program. One per
// process, UI thread.
class LyricsBook
{
public:
    struct Song
    {
        bool known = false;                 // the answer came
        bool reached = false;               // or there is no network, and it is asked again in a while
        std::vector<LyricVersion> versions; // none: nobody wrote its words down
    };

    static LyricsBook& instance();
    LyricsBook(const LyricsBook&) = delete;
    LyricsBook& operator=(const LyricsBook&) = delete;
    LyricsBook(LyricsBook&&) = delete;
    LyricsBook& operator=(LyricsBook&&) = delete;

    // Asks for them the first time. Subscribers hear when the answer comes.
    [[nodiscard]] const Song& of(const std::string& title, const std::string& artist, double lengthSeconds);
    [[nodiscard]] std::size_t subscribe(std::function<void()> changed);
    void unsubscribe(std::size_t id);

private:
    LyricsBook() = default;
    ~LyricsBook() = default;
    void answered(const std::string& key, bool reached, std::vector<LyricVersion> versions);
    void tell();

    std::map<std::string, Song> m_songs;
    std::map<std::size_t, std::function<void()>> m_subscribers;
    std::size_t m_next = 1;
};

// Sings along: knows the line of now, and says so each time it changes. Asks for nothing while nobody looks.
// UI thread.
class Singer
{
public:
    explicit Singer(std::function<void()> changed);
    ~Singer();
    Singer(const Singer&) = delete;
    Singer& operator=(const Singer&) = delete;
    Singer(Singer&&) = delete;
    Singer& operator=(Singer&&) = delete;

    // What plays, and whether somebody sees the words now.
    void follow(const providers::MediaState& song, bool seen);

    // "off" (the person did not ask for them), "looking", "none" (nobody wrote them down), "away" (no
    // network), "on".
    [[nodiscard]] std::string_view state() const noexcept { return m_state; }
    [[nodiscard]] const std::string& line() const noexcept { return m_line; }
    [[nodiscard]] const std::string& next() const noexcept { return m_after; }
    [[nodiscard]] int turn() const noexcept { return m_turn; } // another with each line

private:
    void sing();

    std::function<void()> m_changed;
    providers::MediaState m_song;
    bool m_seen = false;
    std::string_view m_state = "off";
    std::string m_line;
    std::string m_after;
    int m_turn = 0;
    std::size_t m_book = 0; // its subscriptions
    std::size_t m_personal = 0;
    slint::Timer m_timer;
};

// How far a song is by now: players only say so now and then.
[[nodiscard]] double positionNow(const providers::MediaState& song) noexcept;

} // namespace rmw::barapp
