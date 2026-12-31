#pragma once

#include <memory>
#include <optional>

namespace rmw::providers
{

// How loud what comes out of the speakers is at this moment: for what dances to the music. Asked for, never
// pushed: it costs nothing while nobody does. One thread's, with COM on it.
class Loudness
{
public:
    Loudness();
    ~Loudness();
    Loudness(const Loudness&) = delete;
    Loudness& operator=(const Loudness&) = delete;
    Loudness(Loudness&&) = delete;
    Loudness& operator=(Loudness&&) = delete;

    // 0 silence .. 1, as the ear takes it. Nothing: this PC has no speakers to ask.
    [[nodiscard]] std::optional<double> now();

private:
    struct State;
    std::unique_ptr<State> m_state;
};

} // namespace rmw::providers
