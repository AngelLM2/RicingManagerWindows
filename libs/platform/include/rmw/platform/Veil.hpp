#pragma once

#include <chrono>
#include <memory>

namespace rmw::platform
{

// What the screen shows now, held in front of it while a whole look changes underneath (the wallpaper, the
// bars, every window's colors, one after another), and let go of softly: the change is seen as one. The mouse
// and the keyboard go through it. It has a thread of its own, and goes by itself whatever happens to who
// asked for it.
//
// How what is new comes through it: all at once, softly; out of the mouse, in a circle; as a curtain that
// opens in the middle; or as a wave from the left.
enum class VeilEffect : unsigned char
{
    Fade,
    Grow,
    Curtain,
    Wave,
};

class Veil
{
public:
    // Over every monitor; on the screen when it returns. Nothing when there is nothing to soften: Windows'
    // animations are off, a game or a video fills the screen, nobody is at the PC (locked).
    [[nodiscard]] static std::unique_ptr<Veil> cover(
        VeilEffect effect = VeilEffect::Fade,
        std::chrono::milliseconds most = std::chrono::milliseconds(2400));
    ~Veil(); // lets go of it now, unless lift() said when; it does not wait
    Veil(const Veil&) = delete;
    Veil& operator=(const Veil&) = delete;
    Veil(Veil&&) = delete;
    Veil& operator=(Veil&&) = delete;

    // It fades in that long: what changed has shown itself by then.
    void lift(std::chrono::milliseconds after);

    struct Shared;

private:
    explicit Veil(std::shared_ptr<Shared> shared);

    std::shared_ptr<Shared> m_shared;
    bool m_told = false;
};

// SetWindowPos for a window that stays over the others: over all of them, but under a veil that is up (any
// program's of ours). What is new shows when that lets go, with everything else.
void placeOver(void* window, int x, int y, int width, int height, unsigned flags) noexcept;

} // namespace rmw::platform
