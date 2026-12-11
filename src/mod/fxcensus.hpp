#pragma once
// Census of live effect nodes and sweeping of leaked circle waves (fast-mode hygiene).
#include "mod/itermap.hpp"

namespace p1 {

// ============================================================
// Census of visual-effect nodes (fxcensus). Counts, per type, what is alive on screen
// (a tool for naming what is piling up before adding a suppression)
// ============================================================
inline void censusInto(cocos2d::CCNode* n, int depth, std::map<std::string, int>& out) {
    if (!n || depth > 3) return;
    const char* kind = "other";
    // Test the most-derived types first (a CCParticleSystemQuad is also a CCParticleSystem)
    if (geode::cast::typeinfo_cast<PlayerObject*>(n))                      kind = "PlayerObject";
    else if (geode::cast::typeinfo_cast<GameObject*>(n))                   kind = "GameObject";
    else if (geode::cast::typeinfo_cast<cocos2d::CCParticleSystem*>(n))    kind = "Particle";
    else if (geode::cast::typeinfo_cast<CCCircleWave*>(n))                 kind = "CircleWave";
    else if (geode::cast::typeinfo_cast<cocos2d::CCSpriteBatchNode*>(n))   kind = "BatchNode";
    else if (geode::cast::typeinfo_cast<cocos2d::CCLabelBMFont*>(n))       kind = "Label";
    else if (geode::cast::typeinfo_cast<cocos2d::CCSprite*>(n))            kind = "Sprite";
    else if (geode::cast::typeinfo_cast<cocos2d::CCLayer*>(n))             kind = "Layer";
    ++out[kind];
    auto* kids = n->getChildren();
    if (!kids) return;
    for (unsigned i = 0; i < kids->count(); ++i)
        censusInto(static_cast<cocos2d::CCNode*>(kids->objectAtIndex(i)), depth + 1, out);
}

// One line of "what is alive right now". tag names the moment it was taken (switch /
// session_end etc.)
inline std::string fxCensus(const char* tag) {
    std::map<std::string, int> c;
    if (auto* pl = PlayLayer::get()) censusInto(pl, 0, c);
    std::string s = std::string("fxcensus[") + tag + "]";
    for (auto& kv : c) s += " " + kv.first + "=" + std::to_string(kv.second);
    return s;
}

// Sweep the CCCircleWaves that accumulated while not rendering (cfg `fxsweep=0` disables, A/B
// only). A CCCircleWave removes itself via the scheduler, not an action, so
// purgeDanglingActions cannot reach it and it piles up without bound during the fast loop
// (the family GD spawns directly on orb firing and death).
// Removal follows the same order as the game itself: notify the delegate first, then detach
// (skipping that leaves a dangling pointer)
inline bool g_fxSweep = true;
inline long long g_fxSwept = 0;
inline void collectCircleWaves(cocos2d::CCNode* n, int depth,
                               std::vector<CCCircleWave*>& out) {
    if (!n || depth > 3) return;
    auto* kids = n->getChildren();
    if (!kids) return;
    for (unsigned i = 0; i < kids->count(); ++i) {
        auto* k = static_cast<cocos2d::CCNode*>(kids->objectAtIndex(i));
        if (auto* cw = geode::cast::typeinfo_cast<CCCircleWave*>(k)) out.push_back(cw);
        else collectCircleWaves(k, depth + 1, out);
    }
}
inline void sweepCircleWaves() {
    auto* pl = PlayLayer::get();
    if (!pl) return;
    std::vector<CCCircleWave*> waves;
    collectCircleWaves(pl, 0, waves);
    for (auto* cw : waves) {
        // Do not drive the refcount down to zero ourselves: if someone releases mid-sweep it
        // goes below 0 and the autorelease pool steps on a freed pointer. retain before
        // touching it, and at the end autorelease to defer the release to a safe point of the
        // pool (always balanced)
        cw->retain();
        if (cw->m_delegate) cw->m_delegate->circleWaveWillBeRemoved(cw);
        cw->m_delegate = nullptr;   // cut off further callbacks (the other side may die first)
        cw->removeFromParentAndCleanup(true);
        cw->autorelease();
        ++g_fxSwept;
    }
}

// Swallow log on the render (visit) side. Split out because a function containing an SEH block
// cannot construct C++ objects. Counter and log are separate (the log is cut off at 5 entries,
// so it cannot be used to count)
inline long long g_visitAVs = 0;
inline long long g_visAVs = 0;
// Times a re-entrantly called update was passed through (so that "zero" is visible)
inline long long g_reentrantUpdates = 0;
// Times the auto-pause on focus loss was swallowed (the main cause of frozen workers)
inline long long g_unfocusPauseBlocked = 0;
inline void logVisitCrashSwallowed() {
    static int s_count = 0;
    ++g_visitAVs;
    if (++s_count <= 5)
        log::warn("GJBaseGameLayer::visit access violation swallowed ({}), frame skipped",
                  s_count);
}

// Mode chosen on the play menu, the popup a level's play button opens (hooks_playmenu.cpp). The
// mode lives here because both loadConfig (cfg `uimode=`, which presets it for the session setup;
// the menu opens on what the level has stored) and the session setup, which come earlier in the
// chain, need it.
//
// The numbering is append-only: `uimode=1` has meant Replay since before Solve existed.
inline constexpr int UI_MODE_NORMAL = 0;   // the game as it is; the mod only watches
inline constexpr int UI_MODE_REPLAY = 1;   // replay a stored solution file for this level
inline constexpr int UI_MODE_SOLVE = 2;    // solve the level in-process, then replay the result
inline constexpr int UI_MODE_COUNT = 3;

inline const char* uiModeName(int m) {
    switch (m) {
        case UI_MODE_REPLAY: return "Replay";
        case UI_MODE_SOLVE: return "Solve";
        default: return "Normal";
    }
}

inline int g_uiMode = UI_MODE_NORMAL;
// ...and the menu's second switch, shown only in Replay and Solve: whether that session is about
// the level's coins. Solve then routes for every coin as well as the end (cfg coinroute), and
// Replay plays the coin solution rather than the plain one. The two kinds of solution are kept in
// separate files (Config::coinFiles), so neither mode overwrites the other's.
inline bool g_uiCoins = false;
// ...and the third, shown only in Solve: search without the routes that need frame-level precision
// (the glitch-avoid mode, Config::glitchDeco). A choice about how to solve, not a
// kind of solution: the plan it finds is filed where Solve always files it.
inline bool g_uiGlitch = false;
// ...which has three values since the Options popup stopped being a checkbox: off, the glitch-avoid
// margins alone (what the checkbox was), and those plus the wave's behaviour (an input-interval floor
// for the wave, Config::wavePulse). g_uiGlitch stays
// "any of the last two". Numbered for the saved value ("play-glitch-mode"), append-only.
inline constexpr int UI_GLITCH_OFF = 0;
inline constexpr int UI_GLITCH_ONLY = 1;
inline constexpr int UI_GLITCH_WAVE = 2;
inline constexpr int UI_GLITCH_COUNT = 3;
inline const char* uiGlitchName(int g) {   // as the menu shows it
    switch (g) {
        case UI_GLITCH_ONLY: return "Glitches only";
        case UI_GLITCH_WAVE: return "Glitches + wave";
        default: return "Off";
    }
}
inline int g_uiGlitchMode = UI_GLITCH_OFF;
// ...and whether a Solve may hand a wall to the section solver (cfg dpsecauto). On by default; a
// choice about how to solve, like the two above, set in Options.
inline bool g_uiSecSolve = true;
// ...and, for a Replay, whether it advances in fixed 1/60 s steps (replaystep.hpp): the menu's Options. Off by default; cfg `replaystep` overrides it.
inline bool g_uiReplayStep = false;
// ...and the search a Solve's calls are answered by (cfg dpsearch): the layer DP, or one of the two
// experimental searches. Chosen in the menu's Options with the glitch-avoid switch; like it, a
// choice about how to solve, filed where Solve always files it. Numbered for the saved value
// ("play-search"), append-only.
inline constexpr int UI_SEARCH_DP = 0;
inline constexpr int UI_SEARCH_BEAM = 1;
inline constexpr int UI_SEARCH_MONTECARLO = 2;
inline constexpr int UI_SEARCH_COUNT = 3;
inline const char* uiSearchName(int s) {   // as the menu shows it
    switch (s) {
        case UI_SEARCH_BEAM: return "Beam";
        case UI_SEARCH_MONTECARLO: return "Monte Carlo";
        default: return "DP";
    }
}
inline const char* uiSearchCfg(int s) {    // as cfg dpsearch and dp's --search spell it
    switch (s) {
        case UI_SEARCH_BEAM: return "beam";
        case UI_SEARCH_MONTECARLO: return "montecarlo";
        default: return "dp";
    }
}
inline int g_uiSearch = UI_SEARCH_DP;
// The level the menu's Start was pressed for. PlayLayer::init starts a session only for this
// level, and disarms it whatever it decides: the choice is made per play, not left standing.
// A standing mode is what the old corner panel had, and there it was visible; a menu that has
// closed is not, so a Solve left armed would start on the next level entered by any path the
// menu does not hook. Held by address, never dereferenced -- it is only compared.
inline const void* g_uiArmedLevel = nullptr;
// The takeover from a menu Solve (mod setting takeover-in-solve, takeover_solve.hpp): the takeover key pressed while the solver runs only raises the request (a key's
// polling context may not touch the level); the frame boundary answers it. The plan file is what the next session -- a Replay armed for the takeover (cfg takeoverkey) -- flies.
inline bool g_takeSolveReq = false;
// Test hooks of the takeover from a Solve (cfg testuimenu / testkeys / testtakeover; never set by a person): the play menu's Solve is entered without the menu, and the takeover keys
// are pressed on a timetable (seconds from the first poll of the first session), so the whole route can be walked unattended by a worker.
inline bool g_testUiMenu = false;
inline std::vector<std::pair<double, int>> g_testKeys;   // seconds, 8 = F8 (the takeover key), 9 = F9, 7 = F7
inline bool g_logTakeLayer = false;   // the first frame of a takeover from a Solve says which level is in play
inline int g_testBtn = 0;        // cfg testkeys P / R: the jump button pressed / released by the main thread at the next frame boundary (a person's press, for an unattended test)
inline bool g_testClear = false;  // cfg testkeys C: the level is completed as GD would at the end (the end animation raised, then levelComplete), to walk the path after a person's clear without flying to it
inline bool g_testShot = false;  // cfg testkeys S: one screenshot of the running scene, to the data root
// cfg testtiming=1 (T285): where the time goes between a takeover key press and the next level's first frame. t285Start(what) zeroes the clock at the press, t285Mark(what) says how long since the last mark and since the press.
// cfg bootskip (T285, on by default since 12-10; bootskip=0 is off): a Solve that goes on from a takeover's plan does not run the bootstrap pass again on a level (the same level string) whose last bootstrap pass in this
// process took no samples and was discarded -- that pass is deterministic (no inputs, no dying), so it would discard again, and costs the whole level's run (about 4 s on a large one).
inline bool g_testPracticeSync = false;   // cfg testpracticesync=1 (T290 test): the practice-music-sync byte next to m_isPracticeMode is set to 1 before a takeover enters Practice
inline bool g_latchOff = false;   // cfg latchoff=1 (T293 test): the takeover key's press latch is ignored, as it was before it existed
inline unsigned g_tkAfterCalls = 0;   // T293: how many times takeoverAfterUpdate has run (the poll's pending-press line says whether it runs at all)
// T292: Escape during a section search. The pause menu cannot be opened in the middle of a layer (the world belongs to the search), so the first press is kept as ONE request (g_secPauseReq; later presses are ignored
// until the menu is up), shown on the loading window, and answered at the next layer boundary (hooks_gamelayer update), where the search stays suspended and GD's own pause menu opens. g_secUserPause is held while that
// menu is up, so the self-recovery that resumes a mid-session pause (visit) and the loading window both leave it alone; g_secPauseBypass lets the boundary's own pauseGame call through the hook.
inline bool g_secPauseReq = false, g_secUserPause = false, g_secPauseBypass = false;
inline double g_testSecResumeS = 0.0;   // cfg testsecresume=<s> (test only): the pause menu of a section search is answered with Resume after this many seconds
inline unsigned g_plInits = 0;   // PlayLayer::init calls so far (T291: the switch window closes a frame after the last one)
inline int g_switchOverlay = 1;   // cfg switchoverlay (T291): a window over the game's while a level is replaced -- 1 on (the person's own game), 0 off, 2 on in a worker too (switch_overlay.hpp)
inline int g_takeoverBtn = 1;   // cfg takeoverbtn (T296): on-screen Takeover / Replay / Remove-checkpoint buttons -- 1 on (the person's own game), 0 off, 2 on in a worker too (takeover_buttons.hpp)
inline bool g_bootClose = true;   // on by default (user ruling 12-10); cfg bootclose=0 turns it off (T288): see finishDeepRecord (repair.hpp)
inline bool g_bootSkip = true;   // on by default (user ruling 12-10); cfg bootskip=0 turns it off
inline std::set<std::string> g_bootDiscarded;   // "level id : hash of the level string" of the levels whose bootstrap pass was discarded
inline bool g_t285 = false;
inline std::chrono::steady_clock::time_point g_t285T0{}, g_t285Last{};
inline void t285Start(const char* what) {
    if (!g_t285) return;
    g_t285T0 = g_t285Last = std::chrono::steady_clock::now();
    geode::log::info("T285 +0 ms (0 ms since the key): {}", what);
}
inline void t285Mark(const char* what) {
    if (!g_t285) return;
    const auto n = std::chrono::steady_clock::now();
    geode::log::info("T285 +{} ms ({} ms since the key): {}", (long long)std::chrono::duration_cast<std::chrono::milliseconds>(n - g_t285Last).count(), (long long)std::chrono::duration_cast<std::chrono::milliseconds>(n - g_t285T0).count(), what);
    g_t285Last = n;
}
inline std::string g_pendingToast;   // a toast the key asks for: the key's polling context only leaves the text, the frame boundary shows it (notify.hpp)
inline std::string g_uiTakeoverPlan;
// ...and the way back (takeover_solve.hpp): the person's F8 in a takeover that came from a Solve starts a Solve again from the plan so far (a seed, the explicit resume of the same
// lineage), with the plan up to the person's last tick pinned (g_humanPin: the ladder anchors nowhere before it). The stretches a person played are kept to be marked in the filed solution.
inline std::string g_uiSeedPlan;
inline long long g_uiHumanPin = -1;
inline long long g_humanPin = -1;    // the same, for the stretch a person played in a takeover that went back to the solver: never dropped (g_secPin falls back to it)
inline std::vector<std::pair<long long, long long>> g_humanRanges;   // [from, to] ticks of the plan a person played (survives the sessions of one Solve)
inline void (*g_takeClearHook)() = nullptr;   // takeover_solve.hpp: a person cleared the level in a takeover that came from a Solve (the solution is filed and its replay entered)
inline void (*g_takeToSolverHook)(bool keepHuman) = nullptr;   // takeover_solve.hpp: the takeover's F8 (keepHuman) / F9 (abandon) in a takeover that came from a Solve

// F8: temporarily toggle between fast mode and realtime (spectating hotkey)
inline bool g_realtimeOverride = false;
// The dt cfg `vtime` pins right now (0 = none). Given (> 0): that, as it always was. Not given (< 0): the fast loop's dt
// while the fast loop is what is running (hooks_gamelayer.cpp), so a replay and the F8 view keep the screen's dt.
inline float vtimeNow() {
    if (g_vtime > 0.f) return g_vtime;
    if (g_vtime < 0.f && g_cfg.fastdt > 0.f && !g_realtimeOverride) return g_cfg.fastdt;
    return 0.f;
}
// Trigger the F8 equivalent mechanically (cfg `watchat=<tick>`). Hotkeys only work in the
// foreground window, so headless reproduction/diagnosis walks the same path through this
inline long long g_watchAtTick = 0;
// Variant fired on the player's x (cfg `watchatx=<x>`). tick resets to 0 every attempt, so use
// this to target a deep position (the condition where the visible-section catch-up is large)
inline float g_watchAtX = 0.f;
// Number of ticks after returning to realtime before going back to frame skip (cfg
// `watchback=<ticks>`). The CTD happens on the return leg (realtime -> frame skip), not the
// outbound one
inline long long g_watchBackTicks = 0;
inline long long g_watchStartTick = -1;   // tick at which we switched to realtime
// Variant fired on the wall clock (cfg `watchafter=<seconds>`). The condition "after skipping for
// a long time" cannot be expressed in tick / x
inline double g_watchAfterSec = 0.0;
// Variant that keeps going back and forth (cfg `watchcycle=<seconds>`). Flips realtime <-> fast
// every N wall-clock seconds
inline double g_watchCycleSec = 0.0;
inline double g_watchCycleLast = -1.0;   // wall-clock second of the last flip
inline long long g_watchFlips = 0;

// Measurement of the "idle spinning" from death to the start of the next attempt

}  // namespace p1
