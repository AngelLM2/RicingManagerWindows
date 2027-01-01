#pragma once

#include "rmw/domain/Color.hpp"

#include <filesystem>

namespace rmw::barapp
{

// Windows' arrow, its hand and the two that wait, as a small dot: the very tip of a pointer whose body is
// drawn elsewhere (BuddyWindow). Windows itself moves it, so it is where the hand is, whatever we are doing.
// The text cursor and the ones that resize stay as they are. The person's own come back when this goes, and
// the core puts them back after a bar that ended badly (<data>\bar\pointer.ours tells it). UI thread.
class DotPointer
{
public:
    explicit DotPointer(std::filesystem::path folder);
    ~DotPointer();
    DotPointer(const DotPointer&) = delete;
    DotPointer& operator=(const DotPointer&) = delete;
    DotPointer(DotPointer&&) = delete;
    DotPointer& operator=(DotPointer&&) = delete;

    // `scale`: pixels to a logical one.
    void wear(double scale, domain::Color color);
    void leave() noexcept;
    // Whether the arrow is still the dot: another look's pointers, or Windows' settings, put theirs on over
    // it.
    [[nodiscard]] bool there() const noexcept;

private:
    std::filesystem::path m_mark;
    bool m_worn = false;
    unsigned m_middle = 0; // of the dot, in its picture: where it points
};

} // namespace rmw::barapp
