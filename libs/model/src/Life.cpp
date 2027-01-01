#include "Shape.hpp"

#include <utility>

namespace rmw::model
{
namespace
{

// Units a second. It takes a little more to begin than to go on.
constexpr float kWalks = 20.0F;
constexpr float kWalksOn = 9.0F;
constexpr float kRuns = 240.0F;
constexpr float kRunsOn = 180.0F;

const Clip* own(const Shape& shape, Action action) noexcept
{
    const auto i = static_cast<std::size_t>(action);
    return i < kActions && shape.clips[i] ? &*shape.clips[i] : nullptr;
}

} // namespace

const Clip* clipFor(const Shape& shape, Action action) noexcept
{
    if (const Clip* clip = own(shape, action))
    {
        return clip;
    }
    switch (action)
    {
    case Action::Walk:
        return own(shape, Action::Run);
    case Action::Run:
        return own(shape, Action::Walk);
    case Action::Sit:
    case Action::Sleep:
    case Action::Jump: // (the hop itself is ours)
        return own(shape, Action::Idle);
    case Action::Idle:
        break;
    }
    return nullptr;
}

void Life::begin(Action action)
{
    if (action == m_state.now.action)
    {
        return;
    }
    // (Half-way between two: from the one that is seen the most.)
    if (m_state.blend >= 0.5F)
    {
        m_state.before = m_state.now;
        m_state.blend = 0.0F;
    }
    else
    {
        m_state.blend = 1.0F - m_state.blend;
        if (m_state.before.action == action)
        {
            std::swap(m_state.before, m_state.now);
            return;
        }
        m_state.blend = 0.0F;
    }
    m_state.now = {action, 0.0F};
}

void Life::step(const Model& model, const Moment& moment, float seconds)
{
    const float dt = std::clamp(seconds, 0.0F, 0.1F);
    const Shape& shape = model.shape();
    m_state.pose = moment.pose;
    const float far = std::hypot(moment.x - m_x, moment.y - m_y);
    // (Farther than it can run: it was put there.)
    const float speed = m_there && dt > 0.0F && far < 400.0F ? far / dt : 0.0F;
    m_x = moment.x;
    m_y = moment.y;
    m_there = true;
    m_speed += (speed - m_speed) * (1.0F - std::exp(-dt * 14.0F));

    const Action was = m_state.now.action;
    Action now = Action::Idle;
    if (moment.asleep)
    {
        now = Action::Sleep;
    }
    else if (moment.up > 0.02F || moment.pose.leaps > 0.25F)
    {
        now = Action::Jump;
    }
    else if (m_speed > (was == Action::Run ? kRunsOn : kRuns))
    {
        now = Action::Run;
    }
    else if (m_speed > (was == Action::Walk || was == Action::Run ? kWalksOn : kWalks))
    {
        now = Action::Walk;
    }
    else if (moment.pose.lie > 0.5F)
    {
        now = Action::Sit;
    }
    begin(now);

    const float moving = now == Action::Jump ? 0.0F : smooth(kWalksOn, 520.0F, m_speed);
    m_state.moving += (moving - m_state.moving) * (1.0F - std::exp(-dt * 12.0F));
    const float asleep = moment.asleep ? 1.0F : 0.0F;
    m_state.asleep += (asleep - m_state.asleep) * (1.0F - std::exp(-dt * (moment.asleep ? 2.2F : 9.0F)));
    if (std::abs(asleep - m_state.asleep) < 0.002F)
    {
        m_state.asleep = asleep;
    }
    m_state.blend = std::min(1.0F, m_state.blend + (dt / (now == Action::Jump ? 0.08F : 0.18F)));

    const auto on = [&](State::Playing& playing) {
        const Clip* clip = clipFor(shape, playing.action);
        if (clip == nullptr || clip->length <= 0.0F)
        {
            playing.at = 0.0F;
            return;
        }
        float pace = 1.0F;
        if (playing.action == Action::Walk)
        {
            pace = own(shape, Action::Walk) != nullptr ? std::clamp(m_speed / 90.0F, 0.7F, 1.8F) : 0.6F;
        }
        else if (playing.action == Action::Run)
        {
            pace =
                std::clamp(m_speed / 420.0F, 0.8F, 1.5F) * (own(shape, Action::Run) != nullptr ? 1.0F : 1.9F);
        }
        else if (playing.action == Action::Jump && own(shape, Action::Jump) != nullptr)
        {
            // A click is quick: all of the jump is seen, and its end stays.
            playing.at = std::min(playing.at + (dt * std::max(1.0F, clip->length / 0.5F)), clip->length);
            return;
        }
        playing.at = std::fmod(playing.at + (dt * pace), clip->length);
    };
    on(m_state.now);
    on(m_state.before);
}

} // namespace rmw::model
