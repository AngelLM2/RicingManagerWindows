#pragma once

#include <array>
#include <chrono>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace rmw::platform
{

// Explorer goes on with a theme, and with a wallpaper, after the call has returned, and writes late over what
// was put there meanwhile. What has to stay is looked at again 0.4 and 1.6 s after, and put back. Each such
// call waits for that by itself; when several parts of a look go on one after another (defer(), the apply
// helper), one wait after the last of them is for all. Used by one thread.
class Settling
{
public:
    using Fields = std::span<const std::string>;

    struct Care
    {
        std::string name;           // one of a kind: a new one takes its place
        std::function<void()> look; // puts back what changed
        // A module of ours wrote these fields: that is how they stay from now on (may be empty).
        std::function<void(std::string_view module, Fields fields)> changed;
        std::function<void()> done; // after the last look (may be empty)
    };

    static Settling& instance();
    explicit Settling(std::array<std::chrono::milliseconds, 2> looks = {std::chrono::milliseconds(400),
                                                                        std::chrono::milliseconds(1600)});

    // From now on nothing is waited for until finish().
    void defer() noexcept { m_deferred = true; }
    // The wait starts (again) from here; over when this returns, unless it is deferred.
    void add(Care care);
    // Before and after a module of ours writes its values while something is cared for.
    void before();
    void changed(std::string_view module, Fields fields);
    // Waits for the looks that are left, and ends the deferring.
    void finish();

private:
    void look() const;

    std::array<std::chrono::milliseconds, 2> m_looks;
    std::vector<Care> m_cares;
    std::chrono::steady_clock::time_point m_since;
    bool m_deferred = false;
};

} // namespace rmw::platform
