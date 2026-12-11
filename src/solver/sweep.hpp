#pragma once
#include <bitset>
namespace orbtrace {
inline long long g_lastPress = -1; // most recent press tick
inline int g_lines = 0;            // total log lines (cap against flooding)
inline void reset() { g_lastPress = -1; }
}
namespace padtrace {
inline int g_lines = 0;            // total log lines (cap against flooding)
inline void reset() { g_lines = 0; }
}
// What the anchor payload is built from: the tick GD activated each touch
// trigger. dp's --start carries the physics state and not the values whose
// worth depends on earlier ticks, so a re-anchored solve begins with every
// door shut; reading it back out of the moving-geometry recording works only
// for objects the recording contains, which left 163 differences on lv22.
//
// The activation itself is observable, so nothing has to be inferred:
// EnhancedGameObject::activatedByPlayer is the only setter of the flag the
// spawn queue reads (+0x5b3), it is cleared only by resetObject, and triggers
// reach it because EffectGameObject derives from EnhancedGameObject.
//
// FIRST activation, and p1's only. First, because the flag latches within an
// attempt and dp writes its own fire tick once (markTouched skips a box whose
// bit is set). p1's only, because dp's markTouched reads p1's position -- a
// bit set from p2 would be one the model can never set going forward, so an
// anchor would claim what a whole run of the same plan would not.
namespace touchseed {
inline std::unordered_map<int, int> g_first;   // trigger uid -> first tick
// Activations by the SECOND player, counted and never carried. dp cannot
// express them, and the model-side check cannot even look: it compares against
// the model's own whole run, and lv20 -- the only level with both a dual
// portal and touch boxes -- dies at t=1,157 while its dual section starts near
// t=17,119. This counter runs inside GD, which replays lv20 to the end, so it
// is the one observer that reaches the case.
inline int g_p2 = 0;
// ...and how often the hook ran at all, so the p2 count has a denominator. A
// zero on its own cannot tell "watched and saw none" from "never watched",
// which is the reading that stalled three separate measurements on
// 2026-09-04. The reported line carries this beside it.
inline int g_calls = 0;
inline void reset() { g_first.clear(); g_p2 = 0; g_calls = 0; }
}
// ...and the TOUCH TRIGGERS themselves, which the map above does not hold: measured on four custom
// levels' kits, touchseed's map holds orbs and teleport portals only, never a touch-triggered Move or
// Pulse (one level's 187 Move and 93 Pulse boxes, another's 33 Moves: none). GD fires a touch trigger from
// collisionCheckObjects' object types 0x14 / 0x2d through GJBaseGameLayer::playerTouchedTrigger
// (0x217f50): when (uid, player) is not yet in the effect manager's triggered set it stores it and calls
// the trigger's triggerObject, and any later call that attempt is a no-op. So the first call per uid is
// the fire. Read-only: recorded before the call, nothing changed. p1's only, as touchseed, and for
// --rectouch (repair.hpp): the boxes GD fired in the attempt the recording comes from.
namespace touchfire {
inline std::unordered_map<int, int> g_first;   // touch trigger uid -> first tick, p1
inline int g_p2 = 0;                           // calls for the second player, counted only
inline int g_calls = 0;                        // a denominator for a zero -- see touchseed::g_calls
inline void reset() { g_first.clear(); g_p2 = 0; g_calls = 0; }
}
// cfg touchenteredeffect (off): the first tick GD's EffectGameObject::triggerObject ran for each trigger uid in the attempt (p1's attempt, the hook of trigfire.csv). touchfire's date is
// the first playerTouchedTrigger call, the tick the player's rect overlapped the box; the trigger's EFFECT can start later (a custom level: two touch Moves, touchfire 29102 / 29144, triggerObject
// 29150 / 29152 -- the group they move starts to move at 29150), and an anchor that is told the earlier date starts the Move ahead of the game. Recorded only with the cfg.
namespace effectfire {
inline std::unordered_map<int, int> g_first;   // trigger uid -> tick of the first triggerObject call
inline void reset() { g_first.clear(); }
}
// ...and the same question for GRAVITY PORTALS, which have the same hole:
// State::portalLatch accumulates over the run, so a state handed to dp's
// --start begins with an empty mask and believes every portal the run has
// already spent is still live. Unlike the rotation queue's version the wrong
// value is the LENIENT one (0 = nothing spent = the behaviour before the latch
// existed), so it degrades to blind rather than to inventing work -- but blind
// still means an anchored solve plans firings the whole run does not have.
//
// WHETHER THIS HOOK IS THE RIGHT SOURCE IS THE FIRST THING TO MEASURE, not to
// assume. sweep.hpp's note above says activatedByPlayer is the only setter of
// +0x5b3, the flag the SPAWN QUEUE reads. The portal latch was measured through
// hasBeenActivated() / hasBeenActivatedByPlayer(), which are virtual methods and
// need not be backed by that same byte. There is ground truth to check against:
// the ccl probe put lv22 uid 13833's transition at exactly t=6,300.
// Both halves, because the mask is per player (dp's State::portalLatch2).
namespace portalseed {
inline std::unordered_map<int, int> g_first;    // gravity-portal uid -> first tick, p1
inline std::unordered_map<int, int> g_first2;   // ...and p2
inline int g_calls = 0;   // a denominator for a zero -- see touchseed::g_calls
inline void reset() { g_first.clear(); g_first2.clear(); g_calls = 0; }
}
// ...and PADS (object types 8/9/10/34, dp's L.pads), for dp's --spentpad (dp --spentpad).
// GD's activatedByPlayer latch holds for the attempt and collisionCheckObjects drops a latched
// object before any shape test, so a pad fired before an anchor is dead after it -- while the
// model's State::usedPad starts empty there. Recorded here, where GD sets the latch, rather than
// rebuilt from the recording (py/gdtas/padhistory.py): the blue pad's polarity gate keeps a pad
// met with the wrong gravity live, and only the latch itself says which were fired. p1's only:
// dp seeds the first body's usedPad.
namespace padseed {
inline std::unordered_map<int, int> g_first;    // pad uid -> first tick, p1
inline int g_calls = 0;   // a denominator for a zero -- see touchseed::g_calls
inline void reset() { g_first.clear(); g_calls = 0; }
}
// ...and RINGS, for dp's --spentorb (dp --spentorb). A ring fires once per attempt, and an
// anchored model starts with no memory of which ones went. Recorded in the ringJump hook on the
// fire itself: a successful ringJump sets one of the per-tick fire latches 0x98b / 0x98c / 0x98d
// (0x398e08..0x398e26), and a call that returns early leaves them as they were. p1's only, in fire
// order.
// ...and p2's apart, for dp's --spentorb2 (passed only to a call that asks for it, dp --spentp2). GD keeps a
// ring's "fired" per body (EnhancedGameObject::hasBeenActivatedByPlayer reads +0x5b4 for p1, +0x5b5 for p2,
// and collisionCheckObjects skips a ring that answers yes), so p2's rings are not p1's.
namespace ringseed {
inline std::vector<std::pair<int, int>> g_fired;   // (ring uid, tick), p1, oldest first
inline std::vector<std::pair<int, int>> g_fired2;  // ...p2's
inline int g_calls = 0;   // ringJump calls on p1 -- a denominator for a zero
// cfg `dpevpre` only (empty otherwise): EVERY firing of a ring or pad by p1 outside dual, (uid, tick), oldest first, a ring fired again listed again -- dp --evpre, whose replay raises the game events of the firings before an
// anchor. p2's firings are not recorded.
inline std::vector<std::pair<int, int>> g_all;
inline void noteAll(int uid, int tick) { if (g_all.empty() || g_all.back() != std::pair<int, int>{uid, tick}) g_all.push_back({uid, tick}); }
// cfg `dpevraised` only (empty otherwise): every game event an Event trigger of the level listens for, as GJBaseGameLayer::gameEventTriggered raises it for material 0 and player 0 (a raise for a
// player calls itself again with player 0), (GJGameEvent, tick), once a tick for each event, oldest first, whatever raised it -- a ring, a pad, a portal, a landing, a gravity flip, a teleport --
// dp --evraised, which takes the place of --evpre's firings. g_listened: the events of the level's Event triggers (3604), read at the attempt's first raise.
inline std::vector<std::pair<int, int>> g_events;
inline std::bitset<128> g_listened;
inline bool g_listenedRead = false;
inline void noteEvent(int event, int tick) {
    if (event < 0 || event >= 128 || !g_listened.test((size_t)event)) return;
    for (auto it = g_events.rbegin(); it != g_events.rend() && it->second == tick; ++it)
        if (it->first == event) return;
    g_events.push_back({event, tick});
}
inline void reset() { g_fired.clear(); g_fired2.clear(); g_all.clear(); g_events.clear(); g_listened.reset(); g_listenedRead = false; g_calls = 0; }
}
