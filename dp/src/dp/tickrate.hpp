#pragma once

// The physics tick rate: steps of the game's physics in one second. Every conversion between seconds and ticks in dp/ goes through these (the mod's is src/mod/tickrate.hpp, the Python tools' py/gdtas/tickrate.py).
//
// The rate is the game's: the mod reads the constants the running game steps its physics with and hands the number over (dp --tickrate, setTickRate below; without it the rate is 240, the one the project
// was measured at). It is set once, before the solver's threads start, so the readers take no lock.
//
// A rate other than 240 does NOT adapt the model. What it holds per tick -- gravity, speeds and jump impulses in the step functions and the tables (models/*.hpp), windows counted in ticks (24 ticks =
// 0.1 s, the resim ladder's rungs, search horizons) -- was measured at 240 and is written as plain numbers, and so are the values the game's recordings carry per tick. Solving at another rate is not
// verified and a solution is not guaranteed.

namespace dp {

inline constexpr int kDefaultTicksPerSecond = 240;

inline int kTicksPerSecondI = kDefaultTicksPerSecond;
inline double kTicksPerSecond = kDefaultTicksPerSecond;
inline float kTicksPerSecondF = (float)kDefaultTicksPerSecond;   // for the arithmetic the game does in float
// the physics steps of one 1/60 s frame at 1x, for the places that keep the game's order of operations (frame time / steps)
inline double kSubstepsPerFrame = kDefaultTicksPerSecond / 60.0;

inline bool tickRateIsDefault() { return kTicksPerSecondI == kDefaultTicksPerSecond; }

// The one place that writes the four. Before the solver's threads start.
inline void setTickRate(int tps) {
    kTicksPerSecondI = tps;
    kTicksPerSecond = (double)tps;
    kTicksPerSecondF = (float)tps;
    kSubstepsPerFrame = (double)tps / 60.0;
}

}  // namespace dp
