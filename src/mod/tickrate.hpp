#pragma once

// The physics tick rate on the mod's side: steps of the game's physics in one second. Every conversion between seconds and ticks in src/ goes through these (dp's is dp/src/dp/tickrate.hpp, which the
// mod hands the same number with `--tickrate` in the solver's arguments whenever it is not 240; the Python tools' is py/gdtas/tickrate.py).
//
// The rate is the game's: tickrate_read.hpp reads the literals the running game steps its physics with (another mod can rewrite them) and calls set(). Without a reading it is 240, the rate the project was
// measured at.
//
// Another rate does NOT adapt the mod or the solver. Tick counts written as plain numbers (backoff rungs, probe windows, HUD windows, the lead of a takeover) and the solver's per-tick constants
// were measured at 240, and so are the values the game's recordings carry per tick. The mod says so when it is not 240 (verified() is false): solving at another rate is not verified and a solution is
// not guaranteed.

#include <string>

namespace tickrate {

inline constexpr int kDefaultTicksPerSecond = 240;   // for a window written in ticks (itermap.hpp, takeover.hpp), which does not follow the rate

inline int kTicksPerSecondI = kDefaultTicksPerSecond;
inline double kTicksPerSecond = kDefaultTicksPerSecond;
inline float kTicksPerSecondF = (float)kDefaultTicksPerSecond;

// What the last reading of the game found (tickrate_read.hpp): the sentence for the log and the screen, and whether the project's own rate is what the game steps with.
inline bool g_verified = true;
inline std::string g_note;   // empty when the game steps at 240 and the two literals agree

inline bool verified() { return g_verified; }

inline void set(int tps) {
    kTicksPerSecondI = tps;
    kTicksPerSecond = (double)tps;
    kTicksPerSecondF = (float)tps;
}

}  // namespace tickrate
