#pragma once

#include "PopupMenu.hpp"

#include "rmw/bar/Plan.hpp"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace rmw::barapp
{

// The study timer as the core last said it (bar::StudyNow), for the island and the desktop: what is left, what
// was studied today, and what the person asks of it. The core keeps the time; who shows it counts by itself.
// UI thread.
class StudyLink
{
public:
    static StudyLink& instance();
    StudyLink(const StudyLink&) = delete;
    StudyLink& operator=(const StudyLink&) = delete;
    StudyLink(StudyLink&&) = delete;
    StudyLink& operator=(StudyLink&&) = delete;

    void open(std::filesystem::path dataDirectory);
    void tell(const std::optional<bar::StudyNow>& now);
    [[nodiscard]] std::size_t subscribe(std::function<void()> changed);
    void unsubscribe(std::size_t id);

    [[nodiscard]] const bar::StudyNow& now() const noexcept { return m_now; }
    [[nodiscard]] bool idle() const noexcept { return m_now.phase == "idle"; }
    [[nodiscard]] bool runs() const noexcept { return m_now.ends > 0; }
    [[nodiscard]] bool rests() const noexcept { return m_now.phase == "rest" || m_now.phase == "long-rest"; }
    [[nodiscard]] std::int64_t left() const noexcept;  // seconds
    [[nodiscard]] std::int64_t all() const noexcept; // since the first day
    [[nodiscard]] std::int64_t today() const noexcept; // studied, with the focus that runs
    [[nodiscard]] double part() const noexcept;        // of the phase that is left, 0..1
    [[nodiscard]] const bar::StudySubject* subject() const noexcept;
    // "Focus", "Break": or what its button would do next.
    [[nodiscard]] std::string phaseText() const;
    [[nodiscard]] std::string subjectText() const;
    [[nodiscard]] std::string todayText() const; // "1h20"

    // Asked of the core; what it will answer is shown at once.
    void toggle();
    void skip();
    void stop();
    void choose(const std::string& subject);
    void add(const std::string& name);
    void minutes(int focus);

    // Its subjects for a menu ("subject:s1", "subject:", "subject-new"), and one of them chosen; true when it was
    // one of these. `fresh`: asks for the name of a new one.
    [[nodiscard]] std::vector<PopupRow> rows() const;
    bool chosen(std::string_view id, const std::function<void()>& fresh);

private:
    StudyLink() = default;
    ~StudyLink() = default;
    void ask(std::wstring_view words) const;
    void changed();

    std::filesystem::path m_data;
    bar::StudyNow m_now;
    std::map<std::size_t, std::function<void()>> m_subscribers;
    std::size_t m_next = 1;
};

} // namespace rmw::barapp
