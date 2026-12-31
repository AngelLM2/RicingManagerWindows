#include "Http.hpp"
#include "Lyrics.hpp"
#include "Personal.hpp"

#include "rmw/base/Log.hpp"

#include <algorithm>
#include <chrono>
#include <format>
#include <iterator>
#include <utility>

namespace rmw::barapp
{
namespace
{

using namespace std::chrono_literals;

constexpr const wchar_t* kHost = L"lrclib.net";
constexpr std::size_t kMaxSongs = 40;
constexpr unsigned long kTooMany = 429;
constexpr unsigned long kServersFault = 500;
constexpr double kEarly = 0.2; // seconds: a line takes as long to come up

std::string keyOf(const std::string& title, const std::string& artist)
{
    return title + '\n' + artist;
}

} // namespace

LyricsBook& LyricsBook::instance()
{
    static LyricsBook book;
    return book;
}

const LyricsBook::Song& LyricsBook::of(const std::string& title, const std::string& artist,
                                       double lengthSeconds)
{
    const std::string key = keyOf(title, artist);
    if (const auto known = m_songs.find(key); known != m_songs.end())
    {
        return known->second;
    }
    if (m_songs.size() >= kMaxSongs)
    {
        m_songs.clear();
    }
    const Song& song = m_songs[key];
    const std::string name = plainTitle(title);
    const std::string who = plainArtist(artist);
    std::vector<std::wstring> asks;
    if (!who.empty())
    {
        asks.push_back(L"/api/search?track_name=" + queryText(name) + L"&artist_name=" + queryText(who));
    }
    // A video's name says who sings, too: "Somebody - Their Song".
    if (who.empty() || name.find(" - ") != std::string::npos)
    {
        asks.push_back(L"/api/search?q=" + queryText(name));
    }
    inBackground("lyrics", [key, asks = std::move(asks), lengthSeconds] {
        bool reached = false;
        std::vector<LyricVersion> versions;
        for (const std::wstring& ask : asks)
        {
            unsigned long status = 0;
            const auto text = httpsGet(kHost, ask, "lyrics", &status);
            // Too many asked, or the service is ill: another time.
            const bool ill = status == kTooMany || status >= kServersFault;
            reached = reached || text || (status != 0 && !ill);
            if (text)
            {
                auto more = versionsFromJson(*text);
                versions.insert(versions.end(), std::make_move_iterator(more.begin()),
                                std::make_move_iterator(more.end()));
            }
            if (!versionFor(versions, lengthSeconds).empty())
            {
                break;
            }
        }
        slint::invoke_from_event_loop([key, reached, versions = std::move(versions)]() mutable {
            LyricsBook::instance().answered(key, reached, std::move(versions));
        });
    });
    return song;
}

void LyricsBook::answered(const std::string& key, bool reached, std::vector<LyricVersion> versions)
{
    log::info("lyrics: {} versions", versions.size()); // never of what
    if (reached)
    {
        Song& song = m_songs[key];
        song.known = true;
        song.reached = true;
        song.versions = std::move(versions);
    }
    else
    {
        // No network: looked for again in a while, when somebody still wants them.
        m_songs[key].known = true;
        slint::Timer::single_shot(60s, [key] {
            auto& book = LyricsBook::instance();
            book.m_songs.erase(key);
            book.tell();
        });
    }
    tell();
}

void LyricsBook::tell()
{
    const auto subscribers = m_subscribers; // one of them may leave
    for (const auto& [id, changed] : subscribers)
    {
        if (m_subscribers.contains(id))
        {
            changed();
        }
    }
}

std::size_t LyricsBook::subscribe(std::function<void()> changed)
{
    m_subscribers.emplace(m_next, std::move(changed));
    return m_next++;
}

void LyricsBook::unsubscribe(std::size_t id)
{
    m_subscribers.erase(id);
}

// ---- along with the song
// -----------------------------------------------------------------------------------

Singer::Singer(std::function<void()> changed)
    : m_changed(std::move(changed))
{
    m_book = LyricsBook::instance().subscribe([this] { sing(); });
    m_personal = Personal::instance().subscribe([this] { sing(); });
}

Singer::~Singer()
{
    LyricsBook::instance().unsubscribe(m_book);
    Personal::instance().unsubscribe(m_personal);
}

void Singer::follow(const providers::MediaState& song, bool seen)
{
    m_song = song;
    m_seen = seen;
    sing();
}

void Singer::sing()
{
    std::string_view state = "off";
    std::string line;
    std::string after;
    int turn = 0;
    m_timer.stop();
    if (Personal::instance().data().lyrics && !m_song.title.empty())
    {
        if (!m_seen)
        {
            return; // as it was: nobody looks
        }
        const LyricsBook::Song& song =
            LyricsBook::instance().of(m_song.title, m_song.artist, m_song.lengthSeconds);
        const std::vector<LyricLine>& lines = versionFor(song.versions, m_song.lengthSeconds);
        state = !song.known ? "looking" : !song.reached ? "away" : lines.empty() ? "none" : "on";
        if (state == "on")
        {
            const double now = positionNow(m_song) + kEarly;
            const int at = lineAt(lines, now);
            const auto wordsOf = [&](int index) {
                const auto i = static_cast<std::size_t>(index);
                return index >= 0 && i < lines.size() ? lines[i].text : std::string();
            };
            line = wordsOf(at);
            line = line.empty() ? "..." : line; // only the music
            after = wordsOf(at + 1);
            turn = at + 2;
            if (const auto next = static_cast<std::size_t>(at + 1); m_song.playing && next < lines.size())
            {
                const std::chrono::duration<double> left(std::clamp(lines[next].at - now, 0.02, 600.0));
                m_timer.start(slint::TimerMode::SingleShot,
                              std::chrono::ceil<std::chrono::milliseconds>(left), [this] { sing(); });
            }
        }
    }
    if (state == m_state && line == m_line && after == m_after && turn == m_turn)
    {
        return;
    }
    m_state = state;
    m_line = std::move(line);
    m_after = std::move(after);
    m_turn = turn;
    m_changed();
}

} // namespace rmw::barapp
