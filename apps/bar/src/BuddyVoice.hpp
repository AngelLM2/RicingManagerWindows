#pragma once

#include "rmw/bar/BuddySounds.hpp"

#include <memory>

namespace rmw::barapp
{

// Plays the companion's sounds, several at once and as soon as they happen, on a thread of its own. The sound
// device is opened with the first one and let go of after a while of silence; without one, nothing is heard
// and nothing is wrong.
class BuddyVoice
{
public:
    BuddyVoice();
    ~BuddyVoice();
    BuddyVoice(const BuddyVoice&) = delete;
    BuddyVoice& operator=(const BuddyVoice&) = delete;
    BuddyVoice(BuddyVoice&&) = delete;
    BuddyVoice& operator=(BuddyVoice&&) = delete;

    // It is about to be heard: its sounds are made, and the device is opened in silence. (Opened with the
    // first click, Windows left a gap of a few thousandths in the middle of it: a crack.)
    void prepare(bar::buddy::Kind kind);
    // `loud`: 0..1, the person's choice.
    void play(bar::buddy::Kind kind, const bar::buddy::Heard& heard, float loud);

private:
    struct Shared;
    std::unique_ptr<Shared> m_shared;
};

} // namespace rmw::barapp
