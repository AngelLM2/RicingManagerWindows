#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace rmw::providers
{

// An app that plays, or could, through the default output device.
struct MixerApp
{
    std::wstring identity; // its Store id, or its program's path; "": Windows' own sounds
    float level = 0.0F;    // 0..1, of the device's
    bool muted = false;
    bool playing = false;

    friend bool operator==(const MixerApp&, const MixerApp&) = default;
};

struct MixerState
{
    bool device = false; // false: no output device
    float level = 0.0F;  // of everything
    bool muted = false;
    std::vector<MixerApp> apps; // one for each app, however many sounds it makes

    friend bool operator==(const MixerState&, const MixerState&) = default;
};

// The volume of each app, as Windows' own mixer has it. Asked on a thread of its own (Core Audio's service
// may take its time), again and again while somebody looks (Windows tells only of the sessions one already
// holds).
class Mixer
{
public:
    // `changed` runs on that thread, whenever something is different. It may run once more while the mixer is
    // being destroyed: capture only what outlives it (a shared handle).
    explicit Mixer(std::function<void(const MixerState&)> changed);
    ~Mixer();
    Mixer(const Mixer&) = delete;
    Mixer& operator=(const Mixer&) = delete;
    Mixer(Mixer&&) = delete;
    Mixer& operator=(Mixer&&) = delete;

    void watch(bool on); // off until asked
    void setLevel(float level);
    void toggleMute();
    void setLevel(const std::wstring& identity, float level);
    void toggleMute(const std::wstring& identity);

    struct Shared;

private:
    std::shared_ptr<Shared> m_shared;
};

} // namespace rmw::providers
