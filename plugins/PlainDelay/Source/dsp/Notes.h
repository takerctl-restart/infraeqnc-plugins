#pragma once

// Note lengths for times tied to the song's tempo. Shared by the plugin and the demo page.

#include "DelayEngine.h"
#include <algorithm>
#include <iterator>

namespace delay {

struct Note { const char* name; double quarters; };
inline constexpr Note kNotes[] = {
    { "1/64", 1.0 / 16 }, { "1/32T", 1.0 / 12 }, { "1/32", 1.0 / 8 }, { "1/16T", 1.0 / 6 }, { "1/32D", 3.0 / 16 }, { "1/16", 1.0 / 4 },
    { "1/8T", 1.0 / 3 }, { "1/16D", 3.0 / 8 }, { "1/8", 1.0 / 2 }, { "1/4T", 2.0 / 3 }, { "1/8D", 3.0 / 4 }, { "1/4", 1.0 },
    { "1/2T", 4.0 / 3 }, { "1/4D", 3.0 / 2 }, { "1/2", 2.0 }, { "1/2D", 3.0 }, { "1/1", 4.0 },
};

// A note that would not fit the delay is halved until it does, which keeps it on the beat
inline double noteSeconds(int note, double bpm)
{
    double s = kNotes[std::clamp(note, 0, (int) std::size(kNotes) - 1)].quarters * 60.0 / std::max(1.0, bpm);
    while (s > kMaxSeconds)
        s *= 0.5;
    return s;
}

} // namespace delay
