#include "rmw/bar/BuddyMind.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace rmw::bar::buddy
{
namespace
{

constexpr float kPi = 3.14159265F;
constexpr float kBeside =
    33.0F; // where it stops, from the pointer: beside it and below, so nothing is hidden
constexpr float kBelow = 60.0F;
constexpr float kLiesAfter = 9.0F; // seconds without the hand
constexpr float kSleepsAfter = 20.0F;
constexpr std::size_t kMostFlying = 14;

// How each one runs.
struct Gait
{
    float fastest = 760.0F; // units a second
    float stride = 0.115F;  // of its steps, to a unit
    float bounce = 3.0F;
    bool hops = false;
};
constexpr std::array<Gait, kKinds> kGaits = {{
    {.fastest = 820.0F, .stride = 0.105F, .bounce = 3.4F, .hops = false},
    {.fastest = 780.0F, .stride = 0.100F, .bounce = 4.0F, .hops = false},
    {.fastest = 800.0F, .stride = 0.062F, .bounce = 13.0F, .hops = true},
    {.fastest = 700.0F, .stride = 0.185F, .bounce = 1.5F, .hops = false},
}};

float around(float angle) noexcept
{
    return std::remainder(angle, 2.0F * kPi);
}
float smooth(float from, float to, float x) noexcept
{
    const float t = std::clamp((x - from) / (to - from), 0.0F, 1.0F);
    return t * t * (3.0F - (2.0F * t));
}
// Out quickly and back: a paw's tap, `age` seconds after it began.
float tap(float age) noexcept
{
    return smooth(0.0F, 0.055F, age) * (1.0F - smooth(0.12F, 0.30F, age));
}

} // namespace

void Mind::Spring::to(float goal, float quick, float bounce, float seconds) noexcept
{
    // Stiff ones in small steps: they never run away, however long a frame took.
    const int steps = std::clamp(static_cast<int>(std::ceil(seconds * quick * 2.0F)), 1, 12);
    const float dt = seconds / static_cast<float>(steps);
    for (int i = 0; i < steps; ++i)
    {
        speed += ((goal - at) * quick * quick * dt) - (speed * 2.0F * quick * (1.0F - bounce) * dt);
        at += speed * dt;
    }
}

Mind::Mind(Kind kind, std::uint32_t seed)
    : m_kind(kind)
    , m_seed(seed | 1U)
{
    m_sit.at = 1.0F;
    m_squash.at = 1.0F;
    m_eyes.at = 1.0F;
    m_tailLift.at = 0.3F;
    m_pupils.at = 0.5F;
}

float Mind::chance() noexcept
{
    m_seed ^= m_seed << 13U;
    m_seed ^= m_seed >> 17U;
    m_seed ^= m_seed << 5U;
    return static_cast<float>(m_seed % 10'000U) / 10'000.0F;
}

float Mind::voicePitch() noexcept
{
    return 0.94F + (chance() * 0.14F);
}

void Mind::say(Sound sound, float pitch, float loud)
{
    if (m_heard.size() < 8)
    {
        m_take = (m_take + 1 + static_cast<int>(chance() * (kTakes - 1))) % kTakes;
        m_heard.push_back({sound, pitch, loud, m_take});
    }
}

std::vector<Heard> Mind::heard()
{
    return std::exchange(m_heard, {});
}

void Mind::fly(Mark::Shape shape, float x, float y, float size, float vx, float vy, float life, float turning)
{
    if (m_flying.size() >= kMostFlying)
    {
        m_flying.erase(m_flying.begin());
    }
    Flying one;
    one.mark = {shape, x, y, size, 0.0F, 1.0F};
    one.vx = vx;
    one.vy = vy;
    one.life = life;
    one.turning = turning;
    m_flying.push_back(one);
}

void Mind::begin(Doing doing)
{
    if (m_doing == doing)
    {
        return;
    }
    m_doing = doing;
    m_since = 0.0F;
    m_nextMark = 0.0F;
}

void Mind::become(Kind kind)
{
    m_kind = kind;
    begin(Doing::Glad);
    m_turnGlad = m_yaw;
    m_squash.speed = 5.0F;
    say(Sound::Voice, voicePitch());
}

void Mind::stand(Place place)
{
    if (std::exchange(m_place, place) != place && m_there)
    {
        come(m_px, m_py);
    }
}

void Mind::come(float x, float y)
{
    const bool pointer = m_place == Place::Pointer;
    m_px = m_wasX = x;
    m_py = m_wasY = y;
    m_x = x + (pointer ? -kTipX : kBeside);
    m_y = y + (pointer ? kTipY : kBelow);
    m_trailX = m_trailY = {};
    m_vx = m_vy = 0.0F;
    m_there = true;
}

void Mind::pointer(float x, float y)
{
    if (!m_there)
    {
        come(x, y);
        return;
    }
    const float dx = x - m_px;
    const float dy = y - m_py;
    if (std::abs(dx) + std::abs(dy) < 0.25F)
    {
        return;
    }
    m_px = x;
    m_py = y;
    m_still = 0.0F;
    feelShake(dx, dy);
    if ((m_down[0] || m_down[1]) && !m_drags && std::hypot(x - m_downX, y - m_downY) > 14.0F)
    {
        m_drags = true;
        m_toyFade = 1.0F;
        m_toyFall = 0.0F;
    }
}

void Mind::feelShake(float dx, float dy)
{
    const float along = std::abs(dx) >= std::abs(dy) ? dx : dy;
    if (along * m_way < 0.0F)
    {
        if (m_run > 26.0F)
        {
            m_turns[m_turn++ % m_turns.size()] = m_time;
        }
        m_run = 0.0F;
    }
    m_way = along;
    m_run += std::abs(along);
    const auto lately = [&](float seconds) {
        return std::ranges::count_if(m_turns, [&](float at) { return at > 0.0F && m_time - at < seconds; });
    };
    if (m_drags || m_time - m_shaken < 2.5F || m_doing == Doing::Dizzy)
    {
        return;
    }
    if (lately(0.75F) >= 7)
    {
        m_shaken = m_time;
        begin(Doing::Dizzy);
        say(Sound::Bonk, voicePitch());
    }
    else if (lately(1.1F) >= 5 && lately(0.55F) <= 3)
    {
        m_shaken = m_time;
        begin(Doing::Glad);
        m_turnGlad = m_yaw;
        say(Sound::Purr, voicePitch());
    }
}

void Mind::press(Button button)
{
    m_down[static_cast<std::size_t>(button)] = true;
    m_downX = m_px;
    m_downY = m_py;
    m_drags = false;
    m_still = 0.0F;
    // Its right paw is on our left, as it looks at us.
    if (button != Button::Right)
    {
        m_tapRight = 0.0F;
    }
    if (button != Button::Left)
    {
        m_tapLeft = 0.0F;
    }
    if (m_place == Place::Pointer)
    {
        fly(Mark::Shape::Ring, kTipX, kTipY, 3.0F, 0.0F, 0.0F, 0.34F);
        m_flying.back().grows = 30.0F;
        m_squash.speed -= 1.1F;
    }
    say(button == Button::Left    ? Sound::TapLeft
        : button == Button::Right ? Sound::TapRight
                                  : Sound::TapBoth,
        0.96F + (chance() * 0.09F));
    if (m_doing == Doing::Sleep || m_doing == Doing::Lie)
    {
        begin(Doing::Sit);
    }
}

void Mind::release(Button button)
{
    m_down[static_cast<std::size_t>(button)] = false;
    if (m_drags && !m_down[0] && !m_down[1])
    {
        m_drags = false;
        m_toySpeed = 0.0F;
        say(Sound::Bounce, voicePitch());
    }
    else if (!m_drags)
    {
        say(Sound::Lift, (button == Button::Right ? 1.07F : 1.0F) * (0.97F + (chance() * 0.06F)), 0.9F);
    }
}

void Mind::wheel(float notches)
{
    m_still = 0.0F;
    if (m_rolling > 0.55F)
    {
        say(Sound::Whoosh, 0.95F + (chance() * 0.12F), 0.8F);
    }
    m_rolling = 0.0F;
    m_spinSpeed = std::clamp(m_spinSpeed - (notches * 7.0F), -26.0F, 26.0F);
    if (m_doing == Doing::Sleep || m_doing == Doing::Lie)
    {
        begin(Doing::Sit);
    }
}

void Mind::volume(float level, bool muted)
{
    const bool first = m_level < 0.0F;
    const bool changed = std::abs(level - m_level) > 0.004F || muted != m_muted;
    m_level = level;
    m_muted = muted;
    if (first || !changed)
    {
        return;
    }
    if (m_sings > 0.45F && !muted)
    {
        say(Sound::Voice, 0.82F + (level * 0.5F), 0.55F + (level * 0.45F));
    }
    m_sings = 0.0F;
    m_still = 0.0F;
    if (!muted)
    {
        fly(Mark::Shape::Note, 22.0F, 58.0F, 6.5F, 12.0F + (chance() * 10.0F), 26.0F, 1.1F, 0.5F);
    }
}

void Mind::busy(bool waiting)
{
    m_waits = waiting;
}

void Mind::walk(float seconds, float speed)
{
    const Gait& gait = kGaits[static_cast<std::size_t>(m_kind)];
    m_phase += speed * gait.stride * seconds;
}

void Mind::carried(float seconds)
{
    // How fast the hand goes, over the last few moments.
    const float vx = (m_px - m_wasX) / seconds;
    const float vy = (m_py - m_wasY) / seconds;
    m_wasX = m_px;
    m_wasY = m_py;
    const float take = 1.0F - std::exp(-seconds * 20.0F);
    m_vx += (vx - m_vx) * take;
    m_vy += (vy - m_vy) * take;
    const float speed = std::hypot(m_vx, m_vy);
    m_quick += (std::min(speed, 620.0F) - m_quick) * (1.0F - std::exp(-seconds * 14.0F));
    m_slow = speed > 34.0F ? 0.0F : m_slow + seconds;
    // Its paw is the tip, exactly; the rest of it gives a little, as something soft that is carried.
    const float most = 6.0F;
    const float give = speed > 1.0F ? most * (1.0F - std::exp(-speed / 900.0F)) / speed : 0.0F;
    m_trailX.to(-m_vx * give, 30.0F, 0.35F, seconds);
    m_trailY.to(-m_vy * give, 30.0F, 0.35F, seconds);
    // What is drawn now is seen a moment later: it is put where the hand will be.
    constexpr float kAhead = 0.009F;
    m_x = m_px - kTipX + m_trailX.at + (m_vx * kAhead);
    m_y = m_py + kTipY + m_trailY.at + (m_vy * kAhead);
}

void Mind::step(float seconds)
{
    const float dt = std::clamp(seconds, 0.0F, 0.1F);
    m_time += dt;
    m_since += dt;
    m_still += dt;
    m_tapLeft += dt;
    m_tapRight += dt;
    m_rolling += dt;
    m_sings += dt;
    m_blink += dt;
    m_whimAge += dt;

    const bool pointer = m_place == Place::Pointer;
    const float before = m_vx;
    if (pointer)
    {
        carried(std::max(dt, 0.001F));
    }
    // Where it wants to be: beside the pointer; with a toy in the hand, right behind it.
    const float goalX = m_px + (m_drags ? (m_x >= m_px ? 24.0F : -24.0F) : kBeside);
    const float goalY = m_py + (m_drags ? 26.0F : kBelow);
    const float dx = goalX - m_x;
    const float dy = goalY - m_y;
    // (As the pointer it is there already: it runs while the hand goes, and sits once it stays.)
    const float far = pointer ? (m_slow > 0.10F || m_drags ? 0.0F : 100.0F) : std::hypot(dx, dy);
    const Gait& gait = kGaits[static_cast<std::size_t>(m_kind)];
    const bool held =
        m_doing == Doing::Dizzy || (m_doing == Doing::Glad && m_since < 0.9F) || m_doing == Doing::Stretch;

    switch (m_doing)
    {
    case Doing::Sit:
        if (far > 30.0F)
        {
            begin(Doing::Chase);
        }
        else if (m_waits)
        {
            begin(Doing::Busy);
        }
        else if (m_still > kLiesAfter)
        {
            begin(Doing::Lie);
        }
        break;
    case Doing::Busy:
        if (far > 30.0F)
        {
            begin(Doing::Chase);
        }
        else if (!m_waits)
        {
            begin(Doing::Sit);
        }
        break;
    case Doing::Chase:
        if (far < 5.0F && m_quick < 60.0F)
        {
            begin(Doing::Sit);
            m_squash.speed -= 1.4F;
        }
        break;
    case Doing::Lie:
        if (far > 30.0F)
        {
            begin(Doing::Chase);
        }
        else if (m_still < 0.2F)
        {
            begin(Doing::Sit);
        }
        else if (m_still > kSleepsAfter)
        {
            begin(Doing::Sleep);
        }
        break;
    case Doing::Sleep:
        if (m_still < 0.2F)
        {
            begin(Doing::Stretch);
        }
        break;
    case Doing::Stretch:
        if (m_since > 0.85F)
        {
            begin(Doing::Sit);
        }
        break;
    case Doing::Dizzy:
        if (m_since > 2.3F)
        {
            begin(Doing::Sit);
            m_squash.speed = 3.0F;
        }
        break;
    case Doing::Glad:
        if (m_since > 1.5F)
        {
            begin(Doing::Sit);
        }
        break;
    }

    // Its speed: as much as there is to run, and no more than its legs give; very far, the ground helps.
    const float most = gait.fastest * (1.0F + std::max(0.0F, (far - 700.0F) / 500.0F));
    const float wanted = m_doing == Doing::Chase && !held ? std::min(far * 5.6F, most) : 0.0F;
    const float grip = 1.0F - std::exp(-dt * (m_doing == Doing::Chase ? 11.0F : 16.0F));
    const float wx = far > 0.5F ? dx / far * wanted : 0.0F;
    const float wy = far > 0.5F ? dy / far * wanted : 0.0F;
    if (!pointer)
    {
        m_vx += (wx - m_vx) * grip;
        m_vy += (wy - m_vy) * grip;
        m_x += m_vx * dt;
        m_y += m_vy * dt;
        m_quick += (std::hypot(m_vx, m_vy) - m_quick) * (1.0F - std::exp(-dt * 12.0F));
    }
    const float speed = pointer ? m_quick : std::hypot(m_vx, m_vy);
    walk(dt, speed);

    // Which way it stands.
    float yaw = m_x >= m_px ? -0.42F : 0.42F;
    if (speed > 46.0F && !(pointer && m_drags))
    {
        yaw = std::atan2(m_vx, m_vy * 0.75F);
    }
    if (m_rolling < 0.7F && speed <= 46.0F)
    {
        yaw = m_spinSpeed <= 0.0F ? 1.35F : -1.35F;
    }
    if (m_doing == Doing::Glad)
    {
        yaw = m_turnGlad + (2.0F * kPi * smooth(0.0F, 0.8F, m_since));
        m_yaw = around(yaw);
    }
    else
    {
        m_yaw = around(m_yaw + (around(yaw - m_yaw) * (1.0F - std::exp(-dt * 13.0F))));
    }

    // The ball of wool, let go of: it falls, bounces and goes.
    if (m_drags)
    {
        m_toyHomeX = m_px;
        m_toyFall = m_py;
    }
    else if (m_toyFade > 0.0F)
    {
        m_toySpeed += 900.0F * dt;
        m_toyFall += m_toySpeed * dt;
        const float floor = m_y - 7.0F;
        if (m_toyFall > floor)
        {
            m_toyFall = floor;
            m_toySpeed = m_toySpeed > 60.0F ? -m_toySpeed * 0.52F : 0.0F;
        }
        m_toyFade = std::max(0.0F, m_toyFade - (dt * 0.7F));
    }

    m_spin += m_spinSpeed * dt;
    m_spinSpeed *= std::exp(-dt * (m_rolling < 0.25F ? 1.2F : 4.5F));

    // What it does by itself, now and then.
    m_nextBlink -= dt;
    if (m_nextBlink <= 0.0F)
    {
        m_blink = 0.0F;
        m_nextBlink = chance() < 0.18F ? 0.24F : 1.8F + (chance() * 3.6F);
    }
    if (m_doing == Doing::Sit && m_still > 1.6F)
    {
        m_nextWhim -= dt;
        if (m_nextWhim <= 0.0F)
        {
            m_whim = static_cast<int>(chance() * 4.0F);
            m_whimAge = 0.0F;
            m_nextWhim = 5.0F + (chance() * 5.0F);
            if (m_whim == 3)
            {
                say(Sound::Munch, voicePitch(), 0.7F);
            }
        }
    }

    m_earsLag.to(std::clamp(m_quick / 520.0F, 0.0F, 1.0F) +
                     std::clamp((m_vx - before) * 0.004F, -0.35F, 0.35F),
                 13.0F, 0.62F, dt);
    set(dt);

    // What flies around it.
    m_nextMark -= dt;
    if (m_nextMark <= 0.0F)
    {
        switch (m_doing)
        {
        case Doing::Sleep:
            fly(Mark::Shape::Sleep, 22.0F, 34.0F, 5.0F, 5.0F, 11.0F, 2.6F, 0.18F);
            m_flying.back().grows = 1.2F;
            m_nextMark = 1.5F;
            break;
        case Doing::Glad:
            fly(Mark::Shape::Heart, (chance() * 44.0F) - 22.0F, 50.0F + (chance() * 10.0F),
                5.0F + (chance() * 2.5F), (chance() * 16.0F) - 8.0F, 30.0F, 1.1F, (chance() - 0.5F) * 0.8F);
            m_nextMark = 0.17F;
            break;
        case Doing::Busy: {
            const float turn = m_time * 5.0F;
            fly(Mark::Shape::Spark, std::cos(turn) * 13.0F, 80.0F + (std::sin(turn) * 5.0F), 4.2F, 0.0F, 0.0F,
                0.55F);
            m_nextMark = 0.13F;
            break;
        }
        case Doing::Chase:
            if (m_quick > 330.0F && !gait.hops)
            {
                fly(Mark::Shape::Dust, (m_vx > 0.0F ? -15.0F : 15.0F) + (chance() * 6.0F), 3.0F, 3.4F,
                    m_vx * -0.05F, 9.0F, 0.42F);
                m_flying.back().grows = 7.0F;
            }
            m_nextMark = 0.085F;
            break;
        case Doing::Dizzy: // its stars turn around its head: they are laid out below
        case Doing::Sit:
        case Doing::Lie:
        case Doing::Stretch:
            m_nextMark = 0.2F;
            break;
        }
    }
    m_marks.clear();
    for (Flying& one : m_flying)
    {
        one.age += dt;
        one.mark.x += one.vx * dt;
        one.mark.y += one.vy * dt;
        one.mark.size += one.grows * dt;
        one.mark.turn = one.turning * std::sin(one.age * 5.0F);
        Mark mark = one.mark;
        const float t = one.age / one.life;
        mark.seen = smooth(0.0F, 0.12F, t) * (1.0F - smooth(0.62F, 1.0F, t));
        mark.size *= 0.6F + (0.4F * smooth(0.0F, 0.18F, t));
        m_marks.push_back(mark);
    }
    std::erase_if(m_flying, [](const Flying& one) { return one.age >= one.life; });
    if (m_doing == Doing::Dizzy && m_since > 0.35F)
    {
        const float seen = smooth(0.35F, 0.6F, m_since) * (1.0F - smooth(1.9F, 2.3F, m_since));
        for (int i = 0; i < 3; ++i)
        {
            const float turn = (m_since * 5.2F) + (static_cast<float>(i) * 2.0F * kPi / 3.0F);
            m_marks.push_back({Mark::Shape::Star, std::cos(turn) * 23.0F, 56.0F + (std::sin(turn) * 6.0F),
                               5.4F + (std::sin(turn) * -1.1F), turn * 0.4F, seen});
        }
    }
}

void Mind::set(float dt)
{
    const Gait& gait = kGaits[static_cast<std::size_t>(m_kind)];
    // (With something in the hand, it hangs on to it.)
    const bool hangs = m_place == Place::Pointer && m_drags;
    const bool runs = !hangs && (m_doing == Doing::Chase || m_quick > 30.0F);
    const float fast = std::clamp(m_quick / 420.0F, 0.0F, 1.0F);
    const bool rolls = m_rolling < 0.5F && m_doing != Doing::Dizzy;
    const bool onWheel = m_kind == Kind::Hamster;
    const bool still = m_doing == Doing::Sit || m_doing == Doing::Busy;
    const bool whim = still && m_whimAge < 1.5F;

    m_sit.to(!runs && (still || hangs || m_doing == Doing::Glad) && !(rolls && onWheel) ? 1.0F : 0.0F, 13.0F,
             0.32F, dt);
    m_lie.to(m_doing == Doing::Lie || m_doing == Doing::Sleep ? 1.0F
             : m_doing == Doing::Dizzy                        ? 0.55F
                                                              : 0.0F,
             7.0F, 0.15F, dt);
    m_ball.to(rolls && !onWheel ? 1.0F : 0.0F, 17.0F, 0.30F, dt);
    m_bow.to(m_doing == Doing::Stretch ? 1.0F : 0.0F, 11.0F, 0.2F, dt);
    m_flop.to(m_doing == Doing::Dizzy && m_since < 1.95F ? 1.0F : 0.0F, 12.0F, 0.42F, dt);
    m_squash.to(1.0F, 17.0F, 0.68F, dt);
    m_earsUp.to(gait.hops && runs     ? std::sin(m_phase * 2.0F) * fast
                : m_kind == Kind::Dog ? fast * (0.55F + (0.4F * std::sin(m_phase * 2.0F)))
                                      : 0.0F,
                18.0F, 0.5F, dt);
    const bool covers = m_muted && m_sings < 1.4F;
    m_earsBack.to(covers ? 1.0F : m_doing == Doing::Sleep ? 0.45F : fast * 0.4F, 14.0F, 0.3F, dt);

    // The paws that tap; muted, both go to its ears.
    const float left = covers ? 0.75F : tap(m_tapLeft);
    const float right = covers ? 0.75F : tap(m_tapRight);
    m_left.to(whim && m_whim == 1 ? 0.85F : left, 60.0F, 0.15F, dt);
    m_right.to(right, 60.0F, 0.15F, dt);

    // The head follows the pointer; the eyes get there first.
    const float hx = m_px - m_x;
    const float hy = m_py - (m_y - 44.0F);
    const float toward = std::atan2(hx, 95.0F);
    const bool dreams = m_doing == Doing::Sleep || m_doing == Doing::Dizzy;
    const float wander = whim && m_whim == 0 ? std::sin(m_whimAge * 4.2F) * 0.7F : 0.0F;
    // (On the run it looks where it goes, a little towards us: its face is what one wants to see.)
    // Its right is on our left when it looks at us: that way round.
    const float ahead = std::clamp(m_yaw * 0.36F, -0.62F, 0.62F);
    const float seeks = std::clamp(-around(toward - m_yaw), -0.85F, 0.85F);
    m_headYaw.to(dreams ? 0.0F : runs || m_drags || rolls ? ahead : seeks + wander, 11.0F, 0.25F, dt);
    const float up = m_doing == Doing::Busy ? 0.34F : std::clamp(-hy / 210.0F, -0.35F, 0.42F);
    m_headPitch.to(m_doing == Doing::Sleep ? -0.12F : whim && m_whim == 1 ? -0.25F : up, 11.0F, 0.25F, dt);
    const float nod = m_doing == Doing::Busy    ? std::sin(m_time * 2.6F) * 0.24F
                      : whim && m_whim == 2     ? 0.30F
                      : m_doing == Doing::Sleep ? 0.16F
                                                : 0.0F;
    m_headRoll.to(nod, 9.0F, 0.35F, dt);
    m_lookX.to(runs ? std::clamp(-std::sin(m_yaw), -1.0F, 1.0F) * 0.7F
                    : std::clamp((std::sin(m_yaw) * 0.6F) - (hx / 70.0F), -1.0F, 1.0F),
               24.0F, 0.1F, dt);
    m_lookY.to(m_doing == Doing::Busy ? 1.0F : std::clamp(-hy / 60.0F, -1.0F, 1.0F), 24.0F, 0.1F, dt);

    const float blink = m_blink < 0.15F ? std::abs((m_blink / 0.075F) - 1.0F) : 1.0F;
    const bool glad = m_doing == Doing::Glad || m_doing == Doing::Stretch || (m_sings < 0.7F && !m_muted);
    m_smile.to(glad ? 1.0F : 0.0F, 26.0F, 0.1F, dt);
    m_eyes.to(m_doing == Doing::Sleep || covers ? 0.0F
              : m_doing == Doing::Lie           ? 0.55F
                                                : 1.0F,
              12.0F, 0.0F, dt);
    const bool yawns = m_doing == Doing::Stretch;
    const bool sings = m_sings < 0.42F && !m_muted;
    const bool pants = m_kind == Kind::Dog && runs && fast > 0.4F;
    const bool chews = whim && m_whim == 3;
    m_mouth.to(yawns   ? 1.0F
               : sings ? 0.85F
               : pants ? 0.55F
               : chews ? std::abs(std::sin(m_whimAge * 16.0F)) * 0.4F
                       : 0.0F,
               26.0F, 0.1F, dt);
    m_pupils.to(m_drags ? 0.95F : fast > 0.3F ? 0.78F : 0.5F, 9.0F, 0.1F, dt);

    const float lively = m_kind == Kind::Dog ? (still || m_doing == Doing::Glad ? 11.0F : 7.0F) : 2.1F;
    const float swing = m_kind == Kind::Dog       ? (m_doing == Doing::Glad ? 0.95F
                                                     : still                ? 0.5F
                                                                            : 0.3F)
                        : m_doing == Doing::Sleep ? 0.06F
                                                  : 0.32F;
    m_tailSway.to(std::sin(m_time * lively) * swing, 16.0F, 0.3F, dt);
    m_tailLift.to(runs                     ? 0.72F
                  : m_doing == Doing::Glad ? 1.0F
                  : m_kind == Kind::Dog    ? 0.75F
                                           : 0.22F,
                  8.0F, 0.35F, dt);

    Pose& p = m_pose;
    p = {};
    p.yaw = m_yaw;
    p.sit = std::clamp(m_sit.at, 0.0F, 1.08F);
    p.lie = std::clamp(m_lie.at, 0.0F, 1.0F);
    p.ball = std::clamp(m_ball.at, 0.0F, 1.0F);
    p.spin = m_spin;
    p.bow = std::clamp(m_bow.at, 0.0F, 1.0F);
    p.flop = std::clamp(m_flop.at, 0.0F, 1.1F);
    p.squash = std::clamp(m_squash.at, 0.82F, 1.2F);
    p.dizzy = m_doing == Doing::Dizzy ? 1.0F : 0.0F;
    if (m_doing == Doing::Dizzy)
    {
        p.spin = m_since * 2.0F;
    }

    // Its steps.
    const float phase = onWheel && rolls ? m_spin * 3.0F : m_phase * 2.0F;
    const float reach = onWheel && rolls ? 0.9F : hangs ? 0.0F : std::clamp(m_quick / 210.0F, 0.0F, 1.0F);
    for (std::size_t i = 0; i < 4; ++i)
    {
        const bool front = i < 2;
        // Two by two across when it trots; front and hind together when it gallops or hops.
        const float trot = (i == 0 || i == 3) ? 0.0F : kPi;
        const float run = (front ? 0.0F : kPi * 0.9F) + (i % 2 == 0 ? 0.0F : 0.45F);
        const float gallop = gait.hops ? 1.0F : smooth(0.45F, 0.8F, fast);
        const float at = phase + trot + ((run - trot) * gallop);
        p.legs[i].swing = std::cos(at) * reach;
        p.legs[i].lift = std::max(0.0F, -std::sin(at)) * reach;
    }
    if (m_doing == Doing::Dizzy)
    {
        for (std::size_t i = 0; i < 4; ++i)
        {
            p.legs[i] = {std::sin((m_since * 9.0F) + static_cast<float>(i) * 1.7F) * 0.6F, 0.3F};
        }
    }
    const float hop = gait.hops ? std::max(0.0F, std::sin(phase)) : std::abs(std::sin(phase));
    p.lift = std::max(0.0F, (hop * gait.bounce * reach) +
                                (m_drags ? std::abs(std::sin(m_time * 9.0F)) * 3.0F : 0.0F));
    if (gait.hops && reach > 0.2F)
    {
        p.squash *= 1.0F + ((std::sin(phase + 0.6F) * 0.07F) * reach);
    }
    p.roll = std::clamp(m_vx / 5200.0F, -0.1F, 0.1F) * (1.0F - p.ball);

    p.reachLeft = std::clamp(m_left.at, 0.0F, 1.1F);
    p.reachRight = std::clamp(m_right.at, 0.0F, 1.1F);
    p.reachUp = covers ? 1.55F : whim && m_whim == 1 ? 1.15F + (std::sin(m_whimAge * 13.0F) * 0.12F) : 0.62F;
    if (m_drags && !hangs)
    {
        const float bat = std::sin(m_time * 14.0F);
        p.reachLeft = std::max(p.reachLeft, bat * 0.8F);
        p.reachRight = std::max(p.reachRight, -bat * 0.8F);
    }
    p.headYaw = m_headYaw.at;
    p.headPitch = m_headPitch.at;
    p.headRoll = m_headRoll.at;
    p.earsBack = std::clamp(m_earsBack.at, 0.0F, 1.0F);
    p.earsLag = m_earsLag.at;
    p.earsUp = m_earsUp.at;
    p.tailSway = m_tailSway.at;
    p.tailLift = std::clamp(m_tailLift.at, 0.0F, 1.2F);
    p.tailCurl = 0.45F + (0.2F * std::sin(m_time * 1.3F));
    p.eyes = std::clamp(m_eyes.at, 0.0F, 1.0F) * blink;
    p.smile = std::clamp(m_smile.at, 0.0F, 1.0F);
    p.mouth = std::clamp(m_mouth.at, 0.0F, 1.0F);
    // The tip of the pointer: a click is a pat on what is there.
    const bool free = m_tip && m_place == Place::Pointer && ((still && !runs && !rolls && !covers) || hangs);
    m_points.to(free ? 1.0F : 0.0F, 22.0F, 0.25F, dt);
    p.points = std::clamp(m_points.at, 0.0F, 1.0F);
    const float pat = tap(m_tapRight);
    p.handX = m_px - m_x + (pat * 1.5F);
    p.handY = m_y - m_py - (pat * 7.0F);
    p.tongue = m_kind == Kind::Dog && (pants || (still && m_still > 3.0F && m_still < 7.5F)) ? 0.8F : 0.0F;
    p.lookX = m_lookX.at;
    p.lookY = m_lookY.at;
    p.pupils = std::clamp(m_pupils.at, 0.0F, 1.0F) + (m_kind == Kind::Cat ? 0.0F : 0.28F);
    p.pupils = std::min(p.pupils, 1.0F);
    p.blush = glad ? 0.75F : 0.32F;
    p.breath = std::sin(m_time * (m_doing == Doing::Sleep ? 1.7F : 3.0F));

    if (onWheel && rolls)
    {
        p.toy = Toy::Wheel;
        p.toySpin = m_spin * 0.35F;
        p.toySeen = 1.0F - smooth(0.32F, 0.5F, m_rolling);
        p.lift = 0.0F;
    }
    else if (m_drags || m_toyFade > 0.0F)
    {
        p.toy = Toy::Favorite;
        // (Held by its paw, a little beyond the tip.)
        p.toyX = std::clamp(m_toyHomeX - m_x - (hangs ? 5.0F : 0.0F), -58.0F, 58.0F);
        p.toyY = std::clamp(m_y - m_toyFall + (hangs ? 4.0F : 0.0F), 6.0F, 92.0F);
        p.toySpin = m_toyHomeX / 9.0F;
        p.toySeen = m_drags ? 1.0F : smooth(0.0F, 0.35F, m_toyFade);
    }
    else if (chews)
    {
        p.toy = Toy::Favorite;
        const float seen = smooth(0.0F, 0.15F, m_whimAge) * (1.0F - smooth(1.2F, 1.5F, m_whimAge));
        p.toyX = std::sin(m_yaw + m_headYaw.at) * 15.0F;
        p.toyY = 21.0F;
        p.toySeen = seen * 0.72F;
        p.toySpin = 0.5F;
        p.reachLeft = std::max(p.reachLeft, seen * 0.45F);
        p.reachRight = std::max(p.reachRight, seen * 0.45F);
    }
}

int Mind::pace() const noexcept
{
    if (m_doing == Doing::Chase || m_doing == Doing::Dizzy || m_doing == Doing::Glad ||
        m_doing == Doing::Stretch || m_drags || m_quick > 6.0F || m_rolling < 0.9F || m_tapLeft < 0.5F ||
        m_tapRight < 0.5F || m_toyFade > 0.0F || m_sings < 1.6F)
    {
        return 60;
    }
    if (m_doing == Doing::Sleep)
    {
        return 12;
    }
    return m_doing == Doing::Busy || m_whimAge < 1.6F || m_blink < 0.2F || m_since < 0.8F || m_still < 0.6F
               ? 40
               : 24;
}

} // namespace rmw::bar::buddy
