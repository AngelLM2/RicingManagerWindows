#include "rmw/providers/Media.hpp"

#include <algorithm>

namespace rmw::providers
{

MediaState goingOn(const MediaState& before, MediaState next, std::chrono::system_clock::time_point now)
{
    const bool sameSong = before.session && next.session && before.app == next.app &&
                          before.title == next.title && before.artist == next.artist &&
                          before.lengthSeconds == next.lengthSeconds;
    if (!sameSong || next.lengthSeconds <= 0.0 || next.saidSeconds != before.saidSeconds ||
        next.saidAt != before.saidAt)
    {
        return next;
    }
    const double since =
        before.playing ? std::max(std::chrono::duration<double>(now - before.at).count(), 0.0) : 0.0;
    next.positionSeconds = std::min(before.positionSeconds + since, next.lengthSeconds);
    next.at = now;
    return next;
}

} // namespace rmw::providers
