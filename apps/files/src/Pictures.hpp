#pragma once

#include "rmw/files/Model.hpp"

#include <slint.h>

#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <list>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

namespace rmw::files
{

// The pictures of files: the shell's own icon of each (so the look's icon pack shows), or what is in a
// picture or a video. Made on a thread of their own, for the very pixels they are drawn on, and kept up to a
// limit: a folder of ten thousand photos holds those in sight and a few screens more.
class Pictures
{
public:
    struct Want
    {
        std::wstring path;
        std::uint64_t stamp = 0; // when it was changed: another picture then
        Kind kind = Kind::Other;
        bool dressed = false; // a folder with an icon of its own
        int icon = 0;         // pixels of an icon's side
        int width = 0;        // and of the place of a thumbnail; 0: no thumbnail, whatever it is
        int height = 0;
        int corner = 0;
    };
    struct Made
    {
        slint::Image image;
        bool thumbnail = false;
    };

    // `ready` runs on the UI thread, a moment after something wanted is there.
    explicit Pictures(std::function<void()> ready);
    ~Pictures();
    Pictures(const Pictures&) = delete;
    Pictures& operator=(const Pictures&) = delete;
    Pictures(Pictures&&) = delete;
    Pictures& operator=(Pictures&&) = delete;

    // What tells one picture from another: all plain text files share theirs.
    [[nodiscard]] static std::wstring keyOf(const Want& want);
    // UI thread. Nothing yet: it is being made.
    [[nodiscard]] std::optional<Made> of(const std::wstring& key, const Want& want);
    // What `who` waits for is not waited for any more (it scrolled away); called before asking again.
    void forget(const void* who);
    void asking(const void* who) noexcept { m_asking = who; }
    // Windows changed its icons: all of them again.
    void clear();

private:
    struct Job
    {
        std::wstring key;
        Want want;
        const void* who = nullptr;
        std::uint64_t turn = 0;
    };
    struct Kept
    {
        std::wstring key;
        Made made;
        std::size_t bytes = 0;
    };

    void work(const std::stop_token& stop);
    void keep(const std::wstring& key, Made made, std::size_t bytes);

    std::function<void()> m_ready;
    const void* m_asking = nullptr;
    // UI thread only: the newest used first.
    std::list<Kept> m_kept;
    std::map<std::wstring, std::list<Kept>::iterator> m_index;
    std::size_t m_bytes = 0;
    bool m_told = false;

    std::mutex m_mutex;
    std::condition_variable_any m_wake;
    std::deque<Job> m_jobs;
    std::wstring m_doing;
    std::uint64_t m_turn = 0; // another one each clear()
    std::jthread m_thread;    // last: stops first
};

} // namespace rmw::files
