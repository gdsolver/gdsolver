#pragma once
// GJGameEvent (Geode Enums.hpp) raised by the objects the player touches, as a pure function of the GameObjectType.
// [R] 22091 FUN_14033b210 (base+0x33b210), called by PlayerObject::ringJump (a ring that has fired), GJBaseGameLayer::bumpPlayer (a pad that bumped) and FUN_14031a210:
// the table below is its switch, entry for entry (a type it does not list gives 0 = GJGameEvent::None).
// What the callers raise with it ([R], r2091 notes event_orb_producer_design_gd03_1119.md):
//   ringJump (after its gate: a ring the press has not used, the slot down, ...): gameEventTriggered(OrbActivated = 8, material 0, the player's id), then (gdEventOfType(ring type), 0, the player's id)
//   bumpPlayer (a pad):                                                           gameEventTriggered(gdEventOfType(pad type), 0, 0), then (PadActivated = 9, 0, 0)
// gameEventTriggered 0x33ac80 spawns the group of each Event trigger (id 3604) listening for the event, once a step for each (event, material * 10000 + player) key, and calls itself again with the player 0.
#include <cstdio>
#include <set>
#include <string>
#include <tuple>
#include "dp/tickrate.hpp"
#include <atomic>
#include <cstdlib>
#include <cmath>
#include <cstdlib>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <cstdlib>
#include <mutex>
#include <cstdlib>
#include <unordered_map>
#include <cstdlib>
#include <unordered_set>
#include <cstdlib>
#include <vector>

namespace dp {
namespace gdev {

inline constexpr int kOrbActivated = 8;
inline constexpr int kPadActivated = 9;
inline constexpr int kGravityInverted = 10;
inline constexpr int kGravityRestored = 11;
inline constexpr int kSpiderTeleport = 18;

inline int gdEventOfType(int objType) {
    switch (objType) {
    case 3: return 0x32;
    case 4: return 0x33;
    case 5: return 0x1b;
    case 6: return 0x1a;
    case 8: return 0x2d;
    case 9: return 0x2e;
    case 10: return 0x30;
    case 0xb: return 0x22;
    case 0xc: return 0x23;
    case 0xd: return 0x25;
    case 0xe: return 0x35;
    case 0xf: return 0x36;
    case 0x10: return 0x1c;
    case 0x11: return 0x37;
    case 0x12: return 0x38;
    case 0x13: return 0x1d;
    case 0x15: return 0x3d;
    case 0x16: case 0x1f: return 0x3e;
    case 0x17: return 0x39;
    case 0x18: return 0x3a;
    case 0x1a: return 0x1e;
    case 0x1b: return 0x1f;
    case 0x1c: return 0x3b;
    case 0x1d: return 0x26;
    case 0x1e: return 0x3f;
    case 0x20: return 0x27;
    case 0x21: return 0x20;
    case 0x22: return 0x2f;
    case 0x23: return 0x24;
    case 0x24: return 0x28;
    case 0x25: return 0x29;
    case 0x26: return 0x2a;
    case 0x29: return 0x21;
    case 0x2a: return 0x34;
    case 0x2b: return 0x2b;
    case 0x2c: return 0x31;
    case 0x2e: return 0x2c;
    default: return 0;
    }
}

// The mode portals. GJBaseGameLayer::collisionCheckObjects (0x31bce0) calls FUN_14031a210(layer, player, portal) for one of these types once the portal's gate for that player (FUN_14031ef50) lets it
// through, and that function raises gameEventTriggered(gdEventOfType(type), 0, 0): the player 0, whatever the mode the player was in (cube 26, ship 27, ball 28, UFO 29, wave 30, robot 31, spider 32, swing 33).
inline bool isModePortalType(int t) { return t == 5 || t == 6 || t == 0x10 || t == 0x13 || t == 0x1a || t == 0x1b || t == 0x21 || t == 0x29; }
// PlayerObject::startDashing (0x4f3b20; called by ringJump for a dash ring, type 0x25 / 0x26, after the ring's own event) raises this one at its end, and does nothing at all while the player is dashing (+0x9ec)
inline constexpr int kDashStart = 23;
inline bool isDashRingType(int t) { return t == 0x25 || t == 0x26; }
// the pad types bumpPlayer is called for
inline bool isPadType(int t) { return t == 8 || t == 9 || t == 0xa || t == 0x22 || t == 0x2c; }

// the two events one firing of a ring or pad of this type raises, in the game's order (the table of callers above)
inline void eventsOfFiring(int type, int (&e)[2]) {
    e[0] = isPadType(type) ? gdEventOfType(type) : kOrbActivated;
    e[1] = isPadType(type) ? kPadActivated : gdEventOfType(type);
}

// ---- the world's event record (State::evgate) --------------------------------------------------------------------------------------------------------------------------------------------------
// The game events a body raised that some Event trigger of the level listens for, along its lineage: State::evgate is the digest of the chain (0 = none), and g_evChain keeps each link (digest -> the digest
// before it, the step, the events of that step in the order they were raised), so a timeline that must be told the events a state has raised can walk the chain from the digest it was last told. Nothing is
// recorded where the level has no listener (evgate stays 0 and the chain empty). The chain is a level's side table: it outlives a call (a ladder resume walks it again) and is emptied by the level's reset.
struct EvTok { int ev = 0, uid = -1, type = -1; };
// The events of what a pass fired fresh (collide.hpp's `fired`: (type + 1000, uid) for a fresh fire, (type, uid) else): a pad's two (eventsOfFiring) and a mode portal's one. Pure: dptest holds the fixtures.
inline void eventsOfFired(const std::vector<std::pair<int, int>>& fired, std::vector<EvTok>& out) {
    for (const auto& f : fired) {
        if (f.first < 1000) continue;
        const int ty = f.first - 1000;
        if (isPadType(ty)) { out.push_back({gdEventOfType(ty), f.second, ty}); out.push_back({kPadActivated, f.second, ty}); }
        else if (isModePortalType(ty)) out.push_back({gdEventOfType(ty), f.second, ty});
    }
}
// ...and of one ring a player fired: OrbActivated, the ring type's own, then DashStart for a dash ring fired by a player that was not dashing (`dashing`, set by it: the next dash ring of the pass raises none)
inline void eventsOfRing(int uid, int type, bool& dashing, std::vector<EvTok>& out) {
    out.push_back({kOrbActivated, uid, type});
    out.push_back({gdEventOfType(type), uid, type});
    if (isDashRingType(type) && !dashing) { out.push_back({kDashStart, uid, type}); dashing = true; }
}

inline void noteOrbEvents(std::vector<EvTok>* out, int uid, int type) {
    if (!out) return;
    out->push_back({kOrbActivated, uid, type});
    out->push_back({gdEventOfType(type), uid, type});
}
inline void notePadEvents(std::vector<EvTok>* out, int uid, int type) {
    if (!out) return;
    out->push_back({gdEventOfType(type), uid, type});
    out->push_back({kPadActivated, uid, type});
}
// The objects only an Event trigger's chain (3604 -> its target group -> a spawn-triggered Move / Toggle -> their target) acts on, with no touch box and no crossing trigger of their own (triggers.hpp
// loadSpawnReachedMovers): dynamics.hpp applyTriggersImpl hands them the shadow's on / off as it does an object an autonomous trigger controls. An object such a chain switches stood on for the model, which never visited it.
inline std::unordered_set<int> g_supplyEventUids;
inline uint64_t g_evListened[2] = {0, 0};   // the GJGameEvents some Event trigger (3604) of the level listens for (bit e, e < 128): set by the loader, emptied by the reset
inline bool evListened(int e) { return e >= 0 && e < 128 && ((g_evListened[e >> 6] >> (e & 63)) & 1ull); }
// From which progress x on an event can be HEARD: a listener exists only after its Event trigger has run (activateEventTrigger 0x33ada0 registers it in the listener map, layer +0x588), and gameEventTriggered
// (0x33ac80) looks a raised event up in that map: an event raised before the registration finds no entry and nothing happens. An Event trigger nothing but the player's crossing can run (not a spawn trigger, not a touch
// trigger, and in no group another trigger targets) runs no earlier than the player's x reaches its own: g_evFromX[e] is the least such x over the triggers that listen for e (-inf: one that something else can run, so
// no event is early for it; +inf: no listener). The crossing is the trigger shadow's own (trigshadow.hpp checkSpawnObjects, the game's: a crossing trigger fires in the first step whose player x -- read once when
// the loop starts -- is not below the trigger's x, the travel direction forward and on the main channel), so the threshold is the trigger's x exactly; the pass reads the x after its step, which is never below that one.
inline double g_evFromX[128];   // set by the loader (evFromReset), lowered per listening trigger
inline void evFromReset() { for (double& v : g_evFromX) v = std::numeric_limits<double>::infinity(); }
inline void evFromLower(int e, double x) { if (e >= 0 && e < 128 && x < g_evFromX[e]) g_evFromX[e] = x; }
// an event raised at progress x that some Event trigger could have registered a listener for by then
inline bool evHeardAt(int e, double x) { return evListened(e) && x >= g_evFromX[e]; }   // (the pass' x after the step: never below the x the crossing loop read)
inline bool evAnyListened() { return (g_evListened[0] | g_evListened[1]) != 0; }
struct EvNode { uint64_t prev = 0; long long step = 0; std::vector<int> events; };
inline std::unordered_map<uint64_t, EvNode> g_evChain;
inline std::mutex g_evChainMu;
inline uint64_t evMix(uint64_t h, uint64_t v) { h ^= v + 0x9e3779b97f4a7c15ULL + (h << 6) + (h >> 2); h *= 0xff51afd7ed558ccdULL; return h ^ (h >> 31); }
// the digest after `events` were raised at `step` on top of `prev` (State::evKey takes this without the link)
inline uint64_t evDigest(uint64_t prev, long long step, const std::vector<int>& events) {
    uint64_t h = evMix(evMix(0x4556474154ULL, prev), (uint64_t)step);
    for (const int e : events) h = evMix(h, (uint64_t)(uint32_t)e);
    if (h == 0) h = 1;
    return h;
}
// the digest after `events` were raised at `step` on top of `prev`; the link is recorded
inline uint64_t evChainAdd(uint64_t prev, long long step, const std::vector<int>& events) {
    const uint64_t h = evDigest(prev, step, events);
    std::lock_guard<std::mutex> lk(g_evChainMu);
    EvNode& n = g_evChain[h];
    n.prev = prev; n.step = step; n.events = events;
    return h;
}
// --evcanoncheck: each lineage's OWN chain (its events at their own steps), which --evcanon / --evorderkey replace in the states by their group's: the chain by the evKey it made, and the evKey it came from.
inline std::mutex g_evOwnMu;
inline std::unordered_map<uint64_t, uint64_t> g_evOwnChain, g_evOwnParent;
// A Tap's press (Touch trigger 1595, touch = 0 / spawn = 0) rides the same chain as a game event: its token is kTapTok + 4 * (the Tap's index in gdtrig::g_togTable.taps) + kind (1 = a press, 2 = a release), above every
// GJGameEvent (< 128). It is recorded only on a level where the shadow runs the Taps' chains (g_tapFed: a Tap whose group holds a trigger; set by TrigLive when the base shadow is built, emptied by the reset), only from the
// x the Tap listens from (the Tap's own cx, as g_evFromX is for an event) and only until the Stop that ends it (gdtrig::TogTap::cx / stopCx, from the level's triggers). A press the Tap does not hear leaves no trace.
inline constexpr int kTapTok = 1 << 12;
inline bool g_tapFed = false;
// --evcanon (off): the members of a search group take the group's first member's State::evgate. The key keeps of a Tap's presses a count, an age and the last effect window (search_key.hpp tapKeyBits), so one
// group can hold states whose chains name other ticks; the group's timeline is told the first member's chain, and a child of another member then finds no told digest on its own chain, so feedEvents hands the
// whole chain to a timeline that has run it already (a Tap's toggle runs again).
inline bool g_evCanon = false;
// --evorderkey (on; --no-evorderkey off): a search group's event signature is the order of the chain's events, with an event's step only while its effect can still depend on it (trigshadow_live.hpp evOrderDigest); the dedupe
// key keeps evKey as it is, and a group's members share their first member's chain (as --evcanon).
inline bool g_evOrderKey = true;
// --tapcountform (off): trigevent_togstate.hpp CountForm. g_feedCountTaps: --evcanoncheck feeds a member's own timeline the presses a group's timeline is not told (the truth the form is checked against).
inline bool g_tapCountForm = false;
inline thread_local bool g_feedCountTaps = false;
// DP_EVORDERBREAK (env, a test only: --evcanoncheck's positive control under --evorderkey): set = the key's digest ignores the chain's events; "2" = the key ignores the events altogether; "3" = the order is kept and every step dropped (the tick condition's control).
inline const int g_evOrderBreak = [] { const char* e = std::getenv("DP_EVORDERBREAK"); return !e ? 0 : e[0] == '2' ? 2 : e[0] == '3' ? 3 : 1; }();
// --evcanoncheck (an instrument): for each distinct (evgate, the line it was stepped in) among a group's members, that line is copied, told that chain and stepped as the group's timeline is, and its content is
// held against the group's: what the group's one timeline says of a member's world against the member's own lineage. Counted at the end (TrigLive). The step memo and the taking over of parent timelines are off.
inline bool g_evCanonCheck = false;
// --tapedgekey (off): the key also reads which edge each chain Tap heard last (State::tapDown). tapN counts a press and a release alike (a Tap's release acts the opposite way, e.g. its toggle), so two states with the
// same count whose newest edges differ are two worlds; the first edge a lineage hears is a release where the button was already held when the player reached the Tap's x.
inline bool g_tapEdgeKey = false;
// State::tapDown after Tap slot `slot` heard `edge` (1 a press, 2 a release)
inline void tapEdgeNote(uint8_t& down, int slot, int edge) { if (g_tapEdgeKey && slot >= 0) down = (uint8_t)(edge == 1 ? down | (1u << slot) : down & ~(1u << slot)); }
// --lockxkey (off): from the first Move locked to the player's x on, a search group holds only members of one x (now and before this step), and its timeline continues its first member's own line. Such a Move
// moves its group by the player's displacement of the step before (trigshadow.hpp), so a timeline fed the front x places the group for that x alone: members at another x, and lineages whose last x differ, read
// other places.
// --crosspendkey (off): a state whose crossing of an x-crossing trigger is one step old keys apart from the ones that crossed before it. The shadow applies what a crossing starts after the crossing step, so
// two lineages that crossed on neighbouring steps count the same triggers while one of their worlds does not hold the effect yet (an instant Move: the blocks 30 px apart).
inline bool g_crossPendKey = false;
inline bool g_lockXKey = false;
inline int g_lockXKeyParts = 3;   // (an instrument) --lockxkeyparts: 1 the x in the signature alone, 2 the own-line parent alone, 3 both
// What the KEY sees of the presses (State::tapN / tapWin, search_key.hpp tapKeyBits): g_tapWinTicks = how long a press's effect keeps running over the Tap's chain, from the level's triggers (the longest Move duration /
// Spawn delay along the chain, in the shadow's steps, plus kTapLag: the press reaches the timeline at the head of the step after its pass, and a command's first step does not advance it); a press older than that
// changes the world only by being counted. At most 31 (the window is a 32-bit mask), 8 chain Taps (State::tapN), 255 steps of age after a count (State::tapAge): these are the CAPACITY of the fields, not a rule about the
// game -- a level over one is not run by the shadow (TrigLive) and is handled as it was before the Taps' chains were run; a wider field lifts the limit. The chain Taps' slots (TogTap::slot) index State::tapN.
inline constexpr int kTapLag = 2;
inline int g_tapWinTicks = 0;
inline uint32_t g_tapWinMask = 0;
// Where the chains' effects are: the x span of every object a chain trigger moves, widened by the trigger's own offset. The key reads the effect window (State::tapWin) only while the player is within kTapNearPx of one of
// them: far from everything a press moves, the edges' exact ticks cannot reach the player's collisions, and states that pressed at other ticks are one world (counted by tapN / tapAge all the same). kTapNearPx is a
// margin g_tapNearPx, from the level: the cube's reach on both sides (2 * kCubeHalf, the moved object's own half-size counted as one cube) plus how far the player can travel while a press is still in the window (g_tapWinTicks steps at
// the fastest speed portal, 576 px/s = 2.4 px per 240 Hz step). gd-01's world audit (Grief, 3000 layers) is the check of this reading: mixed keys must stay 0.
// (Now a box per object, in x AND y: each member's position widened by the trigger's offset and by the member's own reach (half size or radius + the cube; decorations and triggers are left out), and at the query by how far the
// player can travel in the window: g_tapNearPx / g_tapNearPy.) The vertical bound is 30 (world vy) * 0.225 px per step, the largest speed a pad / orb / portal gives.
struct TapNearBox { double xlo, xhi, ylo, yhi; };
// The call's objrects has the sscx / sscy columns (GameObject::m_startScaleX / Y), so the trigger timeline knows the scale each dumped object stands at (trigshadow_live.hpp osx0): a turned hazard's box is
// then the dumped box times the timeline's ratio since the dump (shadow_step.hpp), and its angle is the rows' (dynamics.hpp turnedBox). False for an older objrects: those stay as they were.
inline bool g_objrectsStartScale = false;
inline std::vector<TapNearBox> g_tapNear;
inline double g_tapNearPx = 0, g_tapNearPy = 0;
inline double kMaxStepPx() { return 576.0 / kTicksPerSecond; }   // the farthest a player moves in one step (a function: the tick rate is set at run time, tickrate.hpp)
inline constexpr double kMaxVyStepPx = 30.0 * 0.225;
// Past x per Tap slot (a narrow Tap, whose presses move objects by the count): once the player is beyond the farthest x any object the Tap moves can reach (its x, what every Move on its groups can add, the member's reach, and how far the player travels in the effect window), the count cannot change what the player meets, and the key leaves it out (search_key.hpp tapKeyBits). +inf = the count is always read.
inline double g_tapPastX[8] = {std::numeric_limits<double>::infinity(), std::numeric_limits<double>::infinity(), std::numeric_limits<double>::infinity(), std::numeric_limits<double>::infinity(), std::numeric_limits<double>::infinity(), std::numeric_limits<double>::infinity(), std::numeric_limits<double>::infinity(), std::numeric_limits<double>::infinity()};
inline bool tapNearXY(double x, double y) { for (const auto& b : g_tapNear) if (x >= b.xlo - g_tapNearPx && x <= b.xhi + g_tapNearPx && y >= b.ylo - g_tapNearPy && y <= b.yhi + g_tapNearPy) return true; return false; }
// --collevent: a contact of player 1 with the Collision Blocks (1816) of one block ID rides the same chain: kCollTok + 2 * (the ID's slot) + (1 = the contact starts, 0 = it ends), above every Tap token. The slots are the
// block IDs named by the level's modelled P1 Collision triggers (1815, "P1" with block B), set by TrigLive when the base shadow is built; at most kCollSlots (the bits of State::collOn).
inline constexpr int kCollTok = 1 << 20;
inline constexpr int kCollSlots = 7;
inline constexpr uint8_t kCollUnknown = 0x80;   // State::collOn: the contacts at this state have not been looked at (a call's anchor): the first look sets them without a token
struct CollRect { int slot; int uid; double w, h; };   // one block of a slot: its place and on / off are the group timeline's, its size the dump's
inline bool g_collFed = false;
inline std::vector<int> g_collIds;        // slot -> block ID
inline std::vector<CollRect> g_collRects;
inline long long g_collAnchorT = 0;       // the call's anchor tick: a timeline replayed up to it takes the contacts from the track's rows
// the slots player 1 overlaps in the current group's timeline (trigshadow_live.hpp): a square of half side `half` at (x, y); a slot with a block the timeline cannot place keeps `prev`'s bit. Null until the shadow is built.
inline uint8_t (*g_collLook)(double x, double y, double half, uint8_t prev) = nullptr;
// the half side of the box that is looked with: 30 x the player's size, turned by its rotation (degrees) and taken axis-aligned (a long block's face; a block narrower than the player would need the turned box itself)
inline double collHalf(double sizeMul, double rotDeg) { const double a = rotDeg * 3.14159265358979323846 / 180.0; return 15.0 * sizeMul * (std::fabs(std::cos(a)) + std::fabs(std::sin(a))); }
// A Toggle Orb's fire (1594) that the call's touch-box window holds no box for rides the same chain: kOrbTok + 4 * (the orb's index in g_orbTokUids) + (1 = the call was the button phase's, State::trigBtn's
// reading) + (2 = dated one step before the link's, a latency-2 body's own fire: markTouched's fireAt), above every contact token. The touch boxes are a window of kTouchBits a call, so an orb the body fires
// outside it had no latch bit and the timeline was never told (a custom level: a switch-off orb 300 units past the window's last box stayed on in the shadow, and the model died on what it switches off).
// g_orbTokUids: the level's touch Toggle Orbs the shadow runs (sorted uids; set by TrigLive when the base shadow is built, emptied by the reset).
inline constexpr int kOrbTok = 1 << 24;
// --pickuptok (triggers.hpp): a touch-triggered Pickup (1817) the call's window holds no box for rides the same chain when the body first meets it: kPickTok + its index in g_pickTokUids (sorted), above
// every contact token and below the orbs'. A Pickup that targets no group has no triggers.txt row, so no box of the model's ever stands for it.
inline constexpr int kPickTok = 1 << 23;
inline std::vector<int> g_pickTokUids;
inline std::atomic<long long> g_pickTokMade{0};
inline bool isPickTok(int e) { return e >= kPickTok && e < kOrbTok; }
// --touchroottok (triggers.hpp): a touch-triggered Spawn / Toggle whose chain reaches a Gravity or Teleport trigger AFTER A DELAY rides the same tokens. The model takes such a chain's undelayed triggers by
// a box of the root's rect (--gravtouch / --tptouch) and leaves the delayed ones to the trigger shadow's timeline (a box no overlap reaches) -- but the timeline is told a touch only for the boxes of the
// call's window, and a root whose chain moves nothing is no such box. g_rootTokWant: the roots of this call (cli.hpp, where the chains are walked); rootTokMerge puts them into g_pickTokUids, sorted.
inline std::set<int> g_rootTokWant;
// --timelinealone (triggers.hpp): this call's level has a Gravity trigger only the trigger shadow's timeline fires (cli.hpp gravphantom) or a touch root told by a token: the timelines are stepped
// for it even where the shadow supplies no object (TrigLive::supplyOn).
inline bool g_timelineForPlayer = false;
inline void rootTokMerge() {
    if (g_rootTokWant.empty()) return;
    std::set<int> all(g_pickTokUids.begin(), g_pickTokUids.end());
    all.insert(g_rootTokWant.begin(), g_rootTokWant.end());
    g_pickTokUids.assign(all.begin(), all.end());
}
inline std::vector<int> g_orbTokUids;
inline std::atomic<long long> g_orbTokMade{0};   // the orb tokens put on a chain (a report, printed by TrigLive with the tokens it handed over; emptied by the reset)
inline bool isOrbTok(int e) { return e >= kOrbTok; }
// TSORBDBG (env, off; a diagnosis): the three moments of a Toggle Orb fired outside the touch-box window, on stderr -- the pass that puts its token on a chain ("orbdbg token"), the timeline step it is handed
// over at ("orbdbg fed"), and each change of the supply's on / off answer for the object whose uid the variable names ("orbdbg supply"). The first of each (orb, tick) only.
inline const int g_orbDbgUid = [] { const char* e = std::getenv("TSORBDBG"); return e ? std::atoi(e) : -1; }();
inline void orbDbgOnce(const char* what, int uid, long long t, int extra) {
    static std::mutex mu; static std::set<std::tuple<std::string, int, long long>> seen;
    std::lock_guard<std::mutex> lk(mu);
    if (seen.insert({what, uid, t}).second) std::fprintf(stderr, "orbdbg %s uid %d t %lld (%d)\n", what, uid, t, extra);
}
inline bool isCollTok(int e) { return e >= kCollTok && e < kPickTok; }
inline bool isTapTok(int e) { return e >= kTapTok && e < kCollTok; }
inline bool evChainOn() { return evAnyListened() || g_tapFed || g_collFed || !g_orbTokUids.empty() || !g_pickTokUids.empty(); }   // the level has something State::evgate records: a listened game event or a Tap whose chain the shadow runs
// Can the player's x go back on this level (a teleport portal whose exit lies behind it, a Reverse 1917 or Rotate Gameplay 2900 trigger)? Decided where the live shadow reads the level (trigshadow_live.hpp); true until it has.
inline bool g_levelMayGoBack = true;
inline void evChainReset() { { std::lock_guard<std::mutex> lk2(g_evOwnMu); g_evOwnChain.clear(); g_evOwnParent.clear(); } std::lock_guard<std::mutex> lk(g_evChainMu); g_evChain.clear(); g_evListened[0] = g_evListened[1] = 0; evFromReset(); g_tapFed = false; g_orbTokUids.clear(); g_orbTokMade.store(0); g_pickTokUids.clear(); g_pickTokMade.store(0); g_collFed = false; g_collIds.clear(); g_collRects.clear(); g_collAnchorT = 0; g_collLook = nullptr; g_tapWinTicks = 0; g_tapWinMask = 0; g_levelMayGoBack = true; for (double& p : g_tapPastX) p = std::numeric_limits<double>::infinity(); }

}  // namespace gdev
}  // namespace dp
