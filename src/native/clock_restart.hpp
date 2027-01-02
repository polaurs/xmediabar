#pragma once
#include "common.hpp"

namespace mb::restart {
struct Player {
    DWORD pid=0;
    uint64_t created=0;
    bool operator==(Player const&) const=default;
};
struct Moment {
    Tick now=0,awake=0;
};
struct Ticket {
    ClockResume clock{};
    Player player{};
    Moment saved{};
    bool accepts(Player current,Moment check) const;
};

// One volatile value per interactive user session. A separate slot permits
// testing the real Windows round trip without touching the live user's slot.
bool offer(wstring const& slot,Ticket const& ticket);
Ticket take(wstring const& slot);
void save(MediaState const& state);
ClockResume load(bool desktop);
}
