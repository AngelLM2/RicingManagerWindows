#pragma once

#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <span>

namespace rmw::audio
{

// Where the sound goes: stereo, interleaved. One thread uses it.
class SoundOutput
{
public:
    SoundOutput() = default;
    virtual ~SoundOutput() = default;
    SoundOutput(const SoundOutput&) = delete;
    SoundOutput& operator=(const SoundOutput&) = delete;
    SoundOutput(SoundOutput&&) = delete;
    SoundOutput& operator=(SoundOutput&&) = delete;

    // False: this PC has none now.
    [[nodiscard]] virtual bool open() = 0;
    virtual void close() noexcept = 0;
    [[nodiscard]] virtual double rate() const noexcept = 0;
    // The frames there is room for. None: the device went away.
    [[nodiscard]] virtual std::optional<std::size_t> room() = 0;
    // Seconds until what is written next is heard.
    [[nodiscard]] virtual double ahead() = 0;
    [[nodiscard]] virtual bool write(std::span<const float> stereo) = 0;
    [[nodiscard]] virtual bool start() = 0;
    virtual void stop() noexcept = 0;
};

// The default output of Windows. `changed` is called, on a thread of Windows, when that is another device
// from now on (or there is one, or none).
[[nodiscard]] std::unique_ptr<SoundOutput> defaultOutput(std::function<void()> changed);

// Whether an app that is not ours is heard on the default output now. COM is on already.
[[nodiscard]] bool othersPlay();

} // namespace rmw::audio
