#pragma once

#include "rmw/bar/Buddy.hpp"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace rmw::bar::buddy
{

enum class Button : std::uint8_t
{
    Left,
    Right,
    Middle,
};

// What is heard of it.
enum class Sound : std::uint8_t
{
    TapLeft,
    TapRight,
    TapBoth,
    Lift,  // the button comes back up
    Voice, // a meow, a woof, a squeak
    Purr,  // glad, in its own way
    Whoosh,
    Bonk,
    Bounce,
    Munch,
};
inline constexpr std::size_t kSounds = 10;

struct Heard
{
    Sound sound = Sound::TapLeft;
    float pitch = 1.0F;
    float loud = 1.0F;
    int take = 0; // of kTakes: no two clicks in a row are the same
};
inline constexpr int kTakes = 4;

// Where it is: it is the pointer itself, with a small arrow of its own ahead of it; or it stays beside
// Windows' arrow and runs after it. Either way a click is a jump: up on what is clicked, and down again.
enum class Place : std::uint8_t
{
    Pointer,
    Beside,
};
// The tip, from its feet (up is positive), when it is the pointer and sits. It is always ahead of it: on its
// other side once the hand has gone the other way; and farther when it walks, so that its nose hides nothing.
inline constexpr float kTipX = -33.0F;
inline constexpr float kTipY = 47.0F;
inline constexpr float kTipWalks = 46.0F;

// What it does and how it moves, from what the hand does. All of it in units (Buddy.hpp), x to the right and
// y down as on a screen; the time is given to it, so the same hand gives the same dance.
class Mind
{
public:
    Mind(Kind kind, std::uint32_t seed);

    void become(Kind kind); // another animal: it shows itself
    void stand(Place place);
    // As the pointer: whether the tip is its paw now; over a text or an edge Windows' own cursor is.
    void point(bool tip) { m_tip = tip; }
    // Where it goes to, in units a second: for what moves it between two steps.
    [[nodiscard]] bool isPointer() const noexcept { return m_place == Place::Pointer; }
    // Where the pointer is.
    void pointer(float x, float y);
    void press(Button button);
    void release(Button button);
    void wheel(float notches);
    void volume(float level, bool muted); // 0..1; the first one says how it is, the next ones that it changed
    void busy(bool waiting);              // the pointer says something is loading
    void come(float x, float y);          // there at once (another monitor, back from a full-screen app)

    // `seconds` later.
    void step(float seconds);

    [[nodiscard]] float x() const noexcept { return m_seenX; } // its feet
    [[nodiscard]] float y() const noexcept { return m_seenY; }
    // On what was clicked, or on its way there or back: 1, its feet are on the tip.
    [[nodiscard]] float up() const noexcept { return m_up; }
    // Which side of it the tip is on: -1, our left.
    [[nodiscard]] float side() const noexcept { return m_toward; }
    [[nodiscard]] const Pose& pose() const noexcept { return m_pose; }
    [[nodiscard]] std::span<const Mark> marks() const noexcept { return m_marks; }
    // What was heard since the last time asked.
    [[nodiscard]] std::vector<Heard> heard();
    // How many times a second it is worth drawing now: running it is many, asleep a few.
    [[nodiscard]] int pace() const noexcept;
    [[nodiscard]] bool asleep() const noexcept { return m_doing == Doing::Sleep; }

private:
    enum class Doing : std::uint8_t
    {
        Sit,
        Chase,
        Lie,
        Sleep,
        Stretch,
        Dizzy,
        Glad, // a turn on itself, with hearts
        Busy,
    };

    // Moves to a place as if held by a spring.
    struct Spring
    {
        float at = 0.0F;
        float speed = 0.0F;
        void to(float goal, float quick, float bounce, float seconds) noexcept;
    };
    struct Flying // a mark on its way
    {
        Mark mark;
        float vx = 0.0F;
        float vy = 0.0F;
        float turning = 0.0F;
        float age = 0.0F;
        float life = 1.0F;
        float grows = 0.0F;
    };

    enum class Jump : std::uint8_t;
    void begin(Doing doing);
    void begin(Jump jump);
    void say(Sound sound, float pitch = 1.0F, float loud = 1.0F);
    void fly(Mark::Shape shape, float x, float y, float size, float vx, float vy, float life,
             float turning = 0.0F);
    [[nodiscard]] float chance() noexcept; // 0..1
    void feelShake(float dx, float dy);
    void jumps(float seconds); // what answers a click
    void lands();
    void walk(float seconds, float speed);
    void carried(float seconds); // it is the pointer: it goes where the hand goes, at once
    void set(float seconds);     // the pose, from all that
    [[nodiscard]] float voicePitch() noexcept;

    Kind m_kind;
    std::uint32_t m_seed;
    Place m_place = Place::Pointer;
    bool m_tip = true;
    float m_wasX = 0.0F; // the pointer, a step before
    float m_wasY = 0.0F;
    float m_slow = 0.0F; // how long the hand has been slow
    float m_toward = -1.0F; // which side of it the tip is on
    float m_gone = 0.0F;    // how far the hand has gone the other way
    Spring m_side;
    // The jump on what is clicked.
    enum class Jump : std::uint8_t
    {
        None,
        Up,
        On,
        Hop, // once more, on the same spot
        Down,
    };
    Jump m_jump = Jump::None;
    float m_jumped = 0.0F;   // since this part of it began
    float m_from = 0.0F;     // how high up it was then
    float m_up = 0.0F;       // 0: on the ground, 1: on the tip
    float m_air = 0.0F;      // over the way between the two
    float m_freed = 9.0F;    // since the button came up
    bool m_again = false;    // another click came on its way up
    float m_seenX = 0.0F;    // where it is drawn: between the ground and the tip
    float m_seenY = 0.0F;
    Spring m_hit;
    Spring m_leaps;
    Spring m_steps; // how much of its steps there is: none in the air
    Doing m_doing = Doing::Sit;
    float m_since = 0.0F; // doing it
    float m_time = 0.0F;
    float m_x = 0.0F;
    float m_y = 0.0F;
    float m_vx = 0.0F;
    float m_vy = 0.0F;
    bool m_there = false;

    float m_px = 0.0F; // the pointer
    float m_py = 0.0F;
    float m_still = 0.0F; // for how long it has been
    float m_quick = 0.0F; // its speed, smoothed
    std::array<bool, 3> m_down{};
    float m_downX = 0.0F;
    float m_downY = 0.0F;
    bool m_drags = false;

    // Shakes: turns of the hand, one way and the other.
    float m_way = 0.0F;
    float m_run = 0.0F; // since the last turn
    std::array<float, 10> m_turns{};
    std::size_t m_turn = 0;
    float m_shaken = -10.0F;

    float m_phase = 0.0F; // of its steps
    float m_yaw = 0.0F;
    float m_rolling = 9.0F; // since the wheel turned
    float m_spin = 0.0F;
    float m_spinSpeed = 0.0F;
    float m_sings = 9.0F; // since the volume changed
    float m_level = -1.0F;
    bool m_muted = false;
    bool m_waits = false;
    int m_take = 0;
    float m_blink = 9.0F;
    float m_nextBlink = 2.0F;
    float m_nextWhim = 6.0F; // something it does by itself
    int m_whim = 0;
    float m_whimAge = 9.0F;
    float m_nextMark = 0.0F;
    float m_toyFade = 0.0F;
    float m_toyFall = 0.0F;
    float m_toySpeed = 0.0F;
    float m_toyHomeX = 0.0F;
    float m_turnGlad = 0.0F;

    Spring m_sit;
    Spring m_lie;
    Spring m_ball;
    Spring m_bow;
    Spring m_flop;
    Spring m_squash;
    Spring m_headYaw;
    Spring m_headPitch;
    Spring m_headRoll;
    Spring m_earsLag;
    Spring m_earsUp;
    Spring m_earsBack;
    Spring m_tailSway;
    Spring m_tailLift;
    Spring m_left;
    Spring m_right;
    Spring m_eyes;
    Spring m_smile;
    Spring m_mouth;
    Spring m_lookX;
    Spring m_lookY;
    Spring m_lift;
    Spring m_pupils;
    Spring m_arrow;
    Spring m_trailX; // its body, a little late
    Spring m_trailY;

    Pose m_pose;
    std::vector<Flying> m_flying;
    std::vector<Mark> m_marks;
    std::vector<Heard> m_heard;
};

} // namespace rmw::bar::buddy
