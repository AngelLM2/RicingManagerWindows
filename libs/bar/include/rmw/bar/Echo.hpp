#pragma once

#include <chrono>
#include <optional>
#include <set>
#include <string>
#include <string_view>

namespace rmw::bar
{

// Which rice.toml a plan was made from: a short mark of its text.
[[nodiscard]] std::string stampOf(std::string_view riceText);

// What is changed on the screen shows at once, is written into the rice's file, read by the core and told
// back in a plan, a moment later. When it was changed again meanwhile, that plan tells of the change before,
// and following it took the screen back until the next one came. This knows which plans those are. Not thread
// safe.
class Echoes
{
public:
    using TimePoint = std::chrono::steady_clock::time_point;
    // Longer than that without the plan of the last change: whatever the plan says is what there is.
    static constexpr std::chrono::milliseconds kPatience{6000};

    // A change was made on the screen; it is on its way to the file.
    void asked(TimePoint now);
    // It is there: the marks of the file before it and with it (both the same, or empty: nothing was
    // written).
    void written(const std::string& before, const std::string& with, TimePoint now);
    // Whether a plan with this mark is from before the last change. The first that is not ends the wait.
    [[nodiscard]] bool isOld(std::string_view stamp, TimePoint now);
    // Until when an old plan may be passed over; nullopt: none is waited for.
    [[nodiscard]] std::optional<TimePoint> until() const;

private:
    void forget();

    int m_onTheWay = 0;
    std::set<std::string, std::less<>> m_before;
    std::string m_last;
    TimePoint m_when;
};

} // namespace rmw::bar
