#pragma once
#include <atomic>
#include <array>
#include <charconv>
#include <cmath>
#include <iomanip>
#include <limits>
#include <sstream>
#include <unordered_map>

#include "lend_groups.hpp"

namespace solver {

// A text sink with the formatting of a default-constructed std::ostream, for the level dumps (writeObjRects
// below): ints in decimal, floats and doubles as `%g` with six significant digits (the stream's default,
// which std::to_chars with chars_format::general and precision 6 is specified to give), bool as 0 / 1. The
// stream took ~60 insertions a row and 2.8 s for a 167k-object level; this appends into one string. A
// value the stream spells in its own way (nan, inf) is handed to a stream, so the text is the stream's
// whatever the value. The overloads are exactly the types a dump row inserts: an operand of any other type
// is a compile error here rather than a silent conversion.
// cfg `exportdigits` (default 9; 6 is the stream's default and the old export): the significant digits of every float in the level dumps below. Six digits give
// 0.1 px at x >= 10,000 and 1 px at x >= 100,000 -- the corners of a turned hazard's box (obb.txt) and the positions of every object are
// rounded to that, and a wave that grazes a small turned spike by 0.02 px is not killed by a box that was rounded by 0.03 (a custom level, x 67,718).
inline int g_exportDigits = 9;

struct TextBuf {
    std::string s;
    TextBuf& operator<<(const char* p) { s.append(p); return *this; }
    TextBuf& operator<<(char c) { s.push_back(c); return *this; }
    TextBuf& operator<<(const std::string& v) { s.append(v); return *this; }
    TextBuf& operator<<(bool v) { s.push_back(v ? '1' : '0'); return *this; }
    TextBuf& operator<<(int v) { return integer(v); }
    TextBuf& operator<<(unsigned v) { return integer(v); }
    TextBuf& operator<<(long v) { return integer(v); }
    TextBuf& operator<<(unsigned long v) { return integer(v); }
    TextBuf& operator<<(long long v) { return integer(v); }
    TextBuf& operator<<(unsigned long long v) { return integer(v); }
    TextBuf& operator<<(float v) { return general((double)v); }
    TextBuf& operator<<(double v) { return general(v); }
    template <class T> TextBuf& operator<<(T) = delete;
private:
    template <class I> TextBuf& integer(I v) {
        char b[24];
        const auto r = std::to_chars(b, b + sizeof b, v);
        s.append(b, (size_t)(r.ptr - b));
        return *this;
    }
    TextBuf& general(double v) {
        if (!std::isfinite(v)) {
            std::ostringstream o;
            o << v;
            s += o.str();
            return *this;
        }
        char b[40];
        const auto r = std::to_chars(b, b + sizeof b, v, std::chars_format::general, g_exportDigits);
        s.append(b, (size_t)(r.ptr - b));
        return *this;
    }
};

struct TickInfo {
    float x;
    float y;
    uint8_t grounded;
    uint8_t mode; // 0=cube 1=ship 2=ball 3=ufo 4=wave 5=robot 6=spider 7=swing
    uint8_t grounded2; // m_isOnGround2 (the checkpoint does not restore it, so it is
                       // filled in from here on restore)
    float yvel;        // for boundary selection: m_isOnGround can be set even while falling
    // In dual mode one input moves both bodies at once, so even if p1 is airborne
    // the press is meaningful if p2 is grounded. Keep p2's grounded state as
    // branch-point information too
    uint8_t dual = 0;      // m_gameState.m_isDualMode
    uint8_t p2Grounded = 0;
};

// POI: orbs extracted from the level's live memory (resolved real coordinates).
// id=kind (36=yellow 84=blue 141=pink).
// dash (DashRing/GravityDashRing) is not a tap but "rides the rail only while
// held" = the hold length is what matters
// uid = m_uniqueID. Only the coins fill it, and only so that GD's own pickup
// call -- which hands back the OBJECT, not an index -- can be matched to a row
// here. Position cannot do that job: a coin under group control is not where
// the dump says it is (lv21's third moves -120, lv22's third +180).
// hw = half the object rect's width, coins only: how far past the coin's centre the player can
// still be touching it, which is where cfg `coinroute` calls a coin missed.
struct Poi { float x; float y; int id = 0; bool dash = false; int uid = -1; float hw = 0.f; };
inline std::vector<Poi> g_pois;
inline bool g_poisBuilt = false;
// cfg `orbalias3643` (on by default; 0 = off): the level tables (objrects.txt, triggers.txt) name an object 3643 as 1594. GD's id 3643 is a touch object of type 36 that acts as a Toggle Orb does (measured: it fires on a press made inside it, the press's own tick (a custom level: the press at t4845 fires it at t4845, a press at t4827 at t4829), and its Activate Group switches the group on and spawns it -- the group's spawn-triggered Toggle fires on the same tick), and the model has the rules of that object under 1594 only.
inline bool g_aliasOrb3643 = true;
inline int dpObjId(GameObject* o) { return (g_aliasOrb3643 && o->m_objectID == 3643) ? 1594 : (int)o->m_objectID; }
// Latch to report dual entry only once (diagnostics)
inline bool g_dualSeen = false;
// In dual mode both bodies can die at the same time; latch so one run's death
// is not booked twice
inline bool g_deathBooked = false;
// Coins (ID142=secret/1329=user). Pickup detection is our own: a coordinate
// collision with the player centre is tested every tick and the pickup tick is
// recorded. Does not depend on GD's coin state at all
inline std::vector<Poi> g_coins;
inline std::vector<long long> g_coinPickupTick; // -1=not picked up
// [2026-08-31] MEASURED against GD at last, by replaying all 22 stored solutions
// with the pickupItem hook on (24 credited pickups). The half of the old comment
// that survives is the direction: not one pickup was claimed here that GD did not
// also credit. The rest of it was wrong in a way that matters.
//   * IT IS NOT A CIRCLE AND IT IS NOT 20. GD credits the coin the moment the
//     boxes overlap: the largest offsets seen at the crediting tick are
//     |dx| 34.80 (lv5) and |dy| 34.86 (lv9), each with the other axis near zero,
//     while lv6's is credited at (33.82, 32.13) AT ONCE -- 46.7 px away, which
//     no circle that also stops at 34.9 on an axis can reach.
//   * SO IT MISSES REAL PICKUPS: 4 of the 24 (lv4 #2, lv7 #0, lv10 #2, lv12 #1),
//     one in six, all of them beyond 20 px in one axis or both.
//   * AND IT IS LATE: 5 to 34 ticks behind GD, always behind, because it waits
//     for the centres to close to 20 after the boxes have already touched.
// THE RULE ITSELF was then measured on the coincal rig, which carries the table
// (py/mklevel.py): the player's axis-aligned box against THE COIN'S OWN ORIENTED
// box, the same 4-axis SAT the model already runs for portal firing. Touching
// counts. Unturned it collapses to one number per axis, confirmed eight ways --
// cube 35, mini 29, ball 35, robot 35, spider 33.5 (its half is 13.5 and it
// rests at y=103.5, which is what made the first spider run look like a
// different rule), and by scaling the COIN to move the boundary to 25, to 55,
// and to 55-in-x-25-in-y with a non-uniform scale.
// TURNED, THE BOUNDING BOX IS NOT IT: a coin at rot=45 is reported w=h=56.5686
// but its three stations are credited at |dx| 43.05 / 38.06 / 14.91 -- three
// different separating axes -- where the bounding box would say 43.28 for all
// three. Wrong by 28 px at the far station, and wrong in the direction that
// makes a route claim a coin GD never credits.
// So on the COIN's side there is no constant to carry at all, only the object:
// w0,h0, the per-axis scale and the rotation are all exported already. (64 of
// the 66 official coins are a plain 40x40 at rot 0 and the other two are scaled
// with rot 0, so the distinction costs the corpus nothing and is entirely about
// custom levels.)
// On the PLAYER's side it is a per-mode half, measured for all eight at both
// sizes: 15 for cube/ship/ball/ufo/robot/swing, 13.5 for the spider, and 5 for
// the WAVE -- which is not a box the model holds for anything else, and not the
// one the wave sits on either (it rests 10 px above the floor). Mini is x0.6
// throughout. The table with its brackets is in py/mklevel.py.
// COIN_RADIUS is left at 20 all the same. Nothing reads it but the HUD and this
// file's own bookkeeping, and the place to put the rule is the search, not a
// second copy of it here.
constexpr float COIN_RADIUS = 20.f;
// ...and GD's OWN verdict on the same coins, one entry per g_coins row, written
// by the pickupItem hook (hooks_gamelayer.cpp). -1 = GD never credited it.
//
// The two exist side by side because the sentence above -- "our detection means
// the real game surely picks it up too" -- is an ASSERTION, and until this
// column was added nothing had ever checked it against GD. A coin route is
// built on that claim, so it has to become a measurement first.
inline std::vector<long long> g_coinGdTick;
// The coins this attempt has, by either witness (the HUD's count: GD's call, or our own pickup
// test -- see hud.hpp), and the most any attempt of this level has had. Display only: nothing in
// the loop reads it. Updated when an attempt's record is cleared (hooks_playlayer.cpp) and zeroed
// with the level's coin list (buildPois).
inline size_t coinsThisAttempt() {
    size_t got = 0;
    for (size_t i = 0; i < g_coins.size(); ++i)
        if ((i < g_coinGdTick.size() && g_coinGdTick[i] >= 0)
            || (i < g_coinPickupTick.size() && g_coinPickupTick[i] >= 0))
            ++got;
    return got;
}
inline size_t g_coinBest = 0;
// pickupItem calls that matched no row in g_coins. GD collects unique ITEMS
// through the same call, so a non-zero count is information rather than an
// error: it counts the collectibles the coin list does not know about (lv21's
// ten id-1840 pickups are exactly this).
inline int g_coinGdUnmatched = 0;
// cfg `coinroute`: this attempt has already been told to end at a missed coin. GD does not
// always take the order -- a player in the "moving zombie" state (alive, advancing, killable
// by nothing; the loop's overlong guard is what ends those) refuses its own hazards' kills
// too -- and without a latch the request, and its result line, repeat every tick: 45,606
// lines on the 2026-09-20 run, 25,250 of them from one attempt.
inline bool g_coinMissFired = false;
// ...and which coin that was (index into g_coins; -1 = a coin gate's cut, or none).
inline int g_coinMissIdx = -1;
// One `coinlive:` line per coin per attempt (hooks_gamelayer.cpp): where the
// object actually is when the player draws level with it.
inline std::vector<uint8_t> g_coinLiveSaid;
// ...and whether this level turns the gameplay frame (id 2900 anywhere). Where it
// does, travel is not one-way and a coin the player has passed can be reached
// again -- lv22 runs -x through the maze its third coin sits in -- so the missed
// verdict above has no bound to stand on and is withheld. The search's own miss
// prune is gated on the same fact (dp cli.hpp).
inline bool g_hasRotGameplay = false;
// GD's own item counters, as its updateCounters tells them (hooks_gamelayer.cpp).
// What a Count trigger compares against, and therefore what a re-anchored search
// has to be told (repair.hpp passes it as --itembase): the pickups behind the
// anchor are not in the window the model's own mask numbers. Per attempt.
inline std::map<int, int> g_itemCounts;
// Where a coin that only a counting tap's gate switches on is lost for good (dp
// Outcome::coinGates, refreshed after every solve): the Stop that shuts the
// tap's window, in GD's terms -- the rotation channel it sits on, its point and
// that channel's direction -- and the count the gate needs. Per level.
struct CoinGate {
    int uid = 0, chan = 0, dir = 4, item = 0, need = 0;
    double x = 0.0, y = 0.0;
    // ...and, when the coin lies ahead of the shut point on that channel's run,
    // the coin's far edge on it: passed without the coin, it is gone for good.
    bool miss = false;
    double mx = 0.0, my = 0.0;
};
inline std::vector<CoinGate> g_coinGates;
// The coins dp's search does not call missed when passed (Outcome::coinNoPrune): something past
// them turns the player round, or the frame comes back behind them. Read by the coinroute attempt
// cut under cfg coinmissrev. Per level, refreshed by every search.
inline std::vector<int> g_coinNoMiss;
// Per coin (g_coins order): the largest x of a Move trigger (901, not spawn-fired) whose target
// group holds the coin, -1e9 when none. While the player is short of it the coin can still be
// carried somewhere else, so passing its load position is not final -- read by the coinroute
// attempt cut under cfg coinmissmove (SubZero 4002's third coin is dropped 600 px by the Move at
// x=31,899 and taken on the way back; the cut used to end the attempt at x=31,243 on the way out).
inline std::vector<float> g_coinMoveX;
// How many End triggers (id 3600) the level holds (buildPois). An End trigger finishes the level
// wherever it fires: SubZero 4002 spawns one from a touch box at x=30,857 on the way back, 6,278 px
// short of its end portal, and that is where the only route through its third coin ends.
inline int g_endTriggers = 0;
// The level's Two-Player Mode (kA10), as the last levelsettings.txt export read it: the loop needs it before it asks the solver anything.
inline bool g_levelTwoPlayer = false;
// The level's kA42 as its header says (level_entry.hpp levelHeaderReverseSync), -1 until a level has been entered.
inline int g_levelReverseSync = -1;
// ...and the tick one fired this attempt (EndTriggerGameObject::triggerObject, hooks_player.cpp),
// -1 while none has. Reset with the attempt.
inline long long g_endTriggerFiredTick = -1;
// Where each coin actually was during this attempt: a row whenever its position or its on/off
// changes (hooks_gamelayer, every tick in coin mode), reset with the attempt. The load position
// in g_coins is where a coin STARTS -- SubZero 4002's third drops 600 px when the player passes
// x=31,899 and is taken on the way back, 600 px from where it loaded. g_coinObjs holds the objects
// (buildPois); a coin not found there keeps an empty log and is measured at its load position.
struct CoinPos {
    long long t;
    float x, y;
    uint8_t on;
};
inline std::vector<std::vector<CoinPos>> g_coinPosLog;
inline std::vector<GameObject*> g_coinObjs;
// Line budget for the two observation hooks, reset per SESSION rather than left
// as a function-local static: --one-session runs every level in one process, and
// a static that ran out on level 1 would leave later levels silently unobserved.
inline int g_coinLogLines = 0;
// Hazard/solid geometry (sorted by x). Used by the clearance table (clearance.hpp)
struct Obj { float x; float y; int id; };
inline std::vector<Obj> g_hazards;
inline std::vector<Obj> g_solids;

// Observation of moving gates (cfg `gatetrace=x0,x1` + `gatetick=t0,t1`).
// The only way to know when and where a moving block is, is to look at its real
// position every tick
inline bool g_gateTrace = false;
inline float g_gateX0 = 0.f, g_gateX1 = 0.f;
inline long long g_gateT0 = 0, g_gateT1 = 0;
inline long long g_gateStride = 1;   // record every how many ticks
inline std::vector<GameObject*> g_gateObjs;
// On the first recording, emit once the m_uniqueID and the real getObjectRect()
// rect of each target (to match against lcol = the unique ID of m_lastCollision*)
inline bool g_gateHdrDone = false;

// State-injection probe (cfg `colprobe=T,y0,ystep,vy,n`). Piggybacks on the
// replay of a known solution; at tick T of attempt k it injects
// y = y0 + (k-1)*ystep and m_yVelocity = vy and observes the resolution over n
// ticks (y', vy', death, lcol). Uses GD itself as the transition oracle.
// Note: put T in a window without plan input (the plan keeps running after injection)
inline bool g_colProbe = false;
inline long long g_cpT = 0;
inline double g_cpY0 = 0, g_cpYStep = 0, g_cpVy = 0;
inline int g_cpN = 30;
inline long long g_cpEndTick = -1;
inline bool g_cpInjected = false;   // injected in this attempt already? (false at attempt start)

inline std::vector<TickInfo> g_log;       // per-tick recording of the current attempt

// Largest object x in the level (computed in buildPois).
inline float g_levelMaxX = 0;
// cfg slicedrop: the largest x of the objects the layer's copy does not build. The placeholder copy holds them, and the layer's largest x (the
// horizon is that + 2000) is theirs if they lie past every built object; 0 outside a slicedrop copy.
inline float g_dropMaxX = 0;
// ...and the objgroups.txt rows (uid, then the groups as that file writes them) of the ones with groups: the placeholder copy lists them as members, and dp
// reads group members from that file (byGroup: the chain of a touch box, the groups a shadow can supply). The uid is the level's for the copy of the whole
// level, a number past every real uid for a stage piece.
inline std::vector<std::pair<int, std::string>> g_dropGroupRows;
// The true goal x = position of GJBaseGameLayer::m_endPortal. On levels whose
// ending runs backwards the goal is far short of the last object. 0 = not
// obtained (fallback is levelMaxX)
inline float g_goalX = 0;

// x of the previous tick. Passing within ±20px of a coin during the end-of-level
// suck-in animation gives a false pickup, so coin pickup is restricted to "normal
// movement". Normal movement (dx≈1.3px/tick) vs suck-in (dx>5px) / stall (dx≈0)
// are cleanly separated by dx
inline float g_prevTickX = -1e9f;

inline long long g_totalAttempts = 0;
// Wall time spent in resetLevel (fixed cost per attempt. Used for resets= in stall.txt)
inline long long g_resetNanos = 0;
inline long long g_resetCalls = 0;
inline std::chrono::steady_clock::time_point g_solveStart;

// Restore tick of the most recent respawn (0=full run). Always 0 in serve/replay
// (diag emits it)
inline long long g_restoreTickDbg = -1;

inline uint8_t modeOf(PlayerObject* p) {
    if (p->m_isShip) return 1;
    if (p->m_isBall) return 2;
    if (p->m_isBird) return 3;
    if (p->m_isDart) return 4;
    if (p->m_isRobot) return 5;
    if (p->m_isSpider) return 6;
    if (p->m_isSwing) return 7;
    return 0;
}

// Is the plan input holding at tick T
inline bool holdingAt(const std::vector<InputCmd>& plan, long long t) {
    bool h = false;
    for (auto& c : plan) {
        if (c.step > t) break;
        if (!c.p2) h = c.down;
    }
    return h;
}

// Write the objrects table: one row per GameObject, with GD's own hitbox numbers.
//
// Split out of buildPois so that the SAME writer serves both consumers: the dump on
// disk that the leveldp CLI reads, and the in-memory buffer the mod hands to the solver
// core (src/mod/dp_bridge.cpp). One writer and one parser is what keeps 'the level the
// mod solves' and 'the level the CLI solves' the same object.
// 0 for everything that is not a force block, which is what leveldp reads it as.
inline float forceOf(GameObject* obj) {
    auto* fb = geode::cast::typeinfo_cast<ForceBlockGameObject*>(obj);
    return fb ? fb->m_force : 0.f;
}

// The one body, written once for both sinks: a std::ostream (the reference formatting) and a TextBuf
// (the fast one, same text). `Out` is only ever inserted into.
template <class Out>
inline void writeObjRectsTo(Out& rf, GJBaseGameLayer* l) {
    // ---- objrects.txt: GD's own real hitbox dimensions -----------------------
    // Columns: id,type,cx,cy,w,h,groups,uid,radius,rot,sy0,sy1,shz,sdir,sup,w0,h0,
    //     tpy,tpg,tpix,tpiy  (columns are only ever appended at the end: existing
    //     readers only look at the leading columns)
    // - cx,cy,w,h: getObjectRect(). Axis-aligned bounding box, so objects whose
    //   rotation is not a multiple of 90 degrees are much larger than their real
    //   size (using it for activation fires tens of px early)
    // - groups: identifies moving floors/gates (the static dump alone misreads
    //   them as "impassable")
    // - uid: m_uniqueID. Stair snap (checkSnapJumpToObject) processes the solids
    //   in contact in descending uniqueID order and the last one becomes
    //   m_objectSnappedTo. It is assigned in load order and cannot be derived
    //   from the geometry, so emit it
    // - radius: m_objectRadius. Sawblades (88/89/98) are tested as circles, not
    //   rects (0=rect)
    // - rot: getRotation(). Pads/orbs have an orientation (0=upward, 180=downward)
    // - sy0,sy1: surface height of a slope (type 25). A segment from sampling
    //   GD's slopeYPos() twice, at the left and right edges of the rect.
    //   shz=m_slopeIsHazard, sdir=m_slopeDirection, sup=m_slopeUphill (which
    //   side of the line is solid cannot be determined from the line alone)
    // - w0,h0: m_width/m_height = real size before rotation (back-computing
    //   from bounding box + angle is ambiguous and unreliable)
    // - tpy,tpg,tpix,tpiy: teleport portal (type 28, from
    //   GJBaseGameLayer::teleportPlayer). tpy is the absolute target y =
    //   getRealPosition().y + m_teleportYOffset. A closed form that needs no
    //   partner portal; the reference is getRealPosition() (a different point
    //   from the bounding-box centre cx,cy, so it is emitted as an absolute
    //   value, not an offset). tpg=m_gravityMode (1=force normal 2=force flipped
    //   3=toggle 0=unchanged), tpix/tpiy=m_ignoreX/Y. Fires on a plain rect
    //   overlap; vy/x are unchanged.
    //   m_saveOffset (prop 351) is emitted in the columns tpsave, tpxoff, tpry at
    //   the end of the row (see there)
    //   [2026-08-18 correction] The closed form for tpy is for id 747 ONLY.
    //   When m_orangePortal (portal+0x748) is linked, teleportPlayer overwrites
    //   m_teleportYOffset on the spot with "exit.y − entry.y" (0x20fe44), and
    //   only id 747 uses portal.y + yOffset (compared with 0x2eb at 0x20ff5e).
    //   For everything else (2902) the target is the exit object's real position
    //   itself (0x20ff6a). The saved yOffset stays 0 for 2902, so tpy just
    //   mirrors the entry's y — lv22 uid6425 has tpy=705 while GD's real landing
    //   is 1905.000 (the position of the exit half). Hence:
    // - tpex,tpey: m_orangePortal->getRealPosition(). Unlinked is 0,0 (leveldp
    //   falls back to tpy and warns). The orange half does not appear in
    //   m_objects (it is not exported), so it can only be reached via the link
    // - tw: time-warp (id 1935) factor = EffectGameObject::m_timeWarpTimeMod.
    //   This is a factor on "time itself": dx, the integration of y and the vy
    //   increment ALL shrink by the same coefficient (measured at lv22 x=4,535:
    //   dx 1.95019->0.39014, dy 3.375->0.675, dvy 0.215->0.043; each exactly
    //   0.2x). Distinct from speed portals; the dump's `speed` column stays at
    //   1.3 and does not move. There is a partner with factor 1.0 at x=4,615
    //   where it returns. lv1-21 have none; only lv22 has 2
    // - dis: m_isDisabled (initial toggle state at load). Portals under Toggle
    //   (id 1049) control (lv22 group 309) start OFF and do not fire until ON.
    //   The transition is named by the MOD's `togl:` line (hitboxtrace=1)
    rf << "id,type,cx,cy,w,h,groups,uid,radius,rot,sy0,sy1,shz,sdir,sup,w0,h0,"
          "tpy,tpg,tpix,tpiy,tw,zoom,zdur,zease,zrate,mvdir,gnddir,"
          "optp1,optp2,flipx,flipy,nofx,notouch,tpex,tpey,dis,"
    // - force: ForceBlockGameObject::m_force, the push strength the level's
    //   author set on this instance (0 for everything that is not a force
    //   block). It is what the uid table in level_loader.hpp was standing in
    //   for: the strength is a per-object editor property, so no amount of
    //   geometry recovers it and the model had to write one number per object.
    //   The full settings (min/max/relative/range/id) are in forceblocks.txt;
    //   only the strength is needed here, and appending one column is the
    //   documented-safe way to reach leveldp.
    // - touch / spawn: EffectGameObject's m_isTouchTriggered (property 11) and
    //   m_isSpawnTriggered (62), on every trigger row. THE X-CROSSING QUEUE DOES
    //   NOT ADMIT THEM: the effective gate GD applies is
    //   `m_isTrigger && [+0x4e8]==1 && !touch && !spawn` (isSpecialSpawnObject,
    //   which the model's queue was reading, is a constant false on all 37
    //   trigger classes). A queue that holds objects GD never enqueues fires
    //   things that never fire, which is part of why the parked entry-burst
    //   model came out too wide.
    // - chan: m_channelValue (170), the rotation channel a trigger switches to.
    //   Same queue question, and already dumped per-object in rotgameplay.txt --
    //   here so the ordinary trigger rows carry it too.
    // - axis: m_moveTargetMode (101), MoveTargetType {Both=0, XOnly=1, YOnly=2}:
    //   which axis a Static Camera (1914) actually touches.
    // - exstat: CameraTriggerGameObject::m_exitStatic (110).
    //   The 1914 rows are already in the dump as geometry; these two are the
    //   properties that say what they do, and the band's height depends on them.
    // - rev: EffectGameObject::m_isReverse (117). A ring (ringJump) or a pad
    //   (GJBaseGameLayer::bumpPlayer) with it set calls reversePlayer before its
    //   own impulse, which turns the player round. No official main level has
    //   one; the SubZero levels do.
    // - nocol: the byte at [object+0x515]. collidedWithObjectInternal returns
    //   false for an object that has it set, whatever the geometry says -- which
    //   is why lv22's uid 4705 (id 1910) is not a wall. The model had to stand in
    //   for that with the ID, because the byte was not dumped, and the stand-in
    //   held only while the corpus had exactly one such object: SubZero 4002's
    //   uid 11433 has the same id, is NOT flagged, and the game crushes the
    //   player against it (t=16,760). The bindings carry no name for the byte, so
    //   it is read at a literal offset, as the field probe in hooks_player.cpp
    //   already does.
    // - multiact / nomultiact: EnhancedGameObject's m_isMultiActivate (99) and
    //   m_isNoMultiActivate (444). canMultiActivate (0x1a4a60) answers the first
    //   in a classic level and NOT the second in a platformer one, and an object
    //   that can multi-activate is never marked used (activatedByPlayer 0x1a4a90),
    //   so collisionCheckObjects keeps offering it: a ring with the flag fires
    //   again on the next press while the player is still inside it. 0 on every
    //   object that is not an EnhancedGameObject.
    // - gmod / gpl: the gravity trigger's (id 2066) m_gravityValue (148), which
    //   EffectGameObject::triggerObject (0x4a5f30, its case at 0x4a6e1c) writes into
    //   the player's m_gravityMod, and which players it writes: bit 0 m_targetPlayer1
    //   (138, player 1 only), bit 1 m_targetPlayer2 (200, player 2 only), bit 2
    //   m_followCPP (201, the player that set it off). 0 on every other object.
    // - dontslide: the gameplay rotation's (id 2900) m_dontSlide (585). rotateGameplay raises
    //   the velocity-limit exemption (+0x952) when it swaps the axes (0x399faa) and lowers it
    //   again only for this flag (0x39a00d). 0 on every other object.
          "editvel,vmodx,vmody,ovrvel,force,free,touch,spawn,chan,axis,exstat,rev,"
    // - tpfm,tpf,tpang,tprmod,tprmin,tprmax: the velocity a teleport (type 28, the trigger 3022,
    //   the orb 3027) gives the player after the move -- the static or redirected force and the
    //   direction it takes, or Redirect Dash; see where they are computed. 0 on every other object.
          "nocol,multiact,nomultiact,gmod,gpl,dontslide,"
          "tpfm,tpf,tpang,tprmod,tprmin,tprmax,"
    // - optudg: the Options trigger's (id 2899) m_unlinkDualGravity (property 160), On=1 / Off=-1 /
    //   unchanged=0 like optp1. processOptionsTrigger copies it to the layer byte (+0x860) that
    //   GJBaseGameLayer::flipGravity tests before turning the dual partner, and toggleDualMode
    //   tests before giving the new body the inverse gravity. 0 on every other object.
          "optudg,"
    // - extcol: GameObject::m_hasExtendedCollision (+0x280, property 511). addToSection (0x226500) files
    //   such an object in the collision pass's always-checked list instead of its section cell, and
    //   checkCollisions tests that list every tick after the 3x3 cells around the player.
          "extcol,"
    // - tpsave / tprx / tpry: a teleport portal's m_saveOffset (property 351) and its real position. With the
    //   flag the body keeps its place relative to the portal: p' = exit + (p - real position of the entry),
    //   both axes (measured on a custom level: y' = exit y + (y - 720) for entry heights 705 to 762, and x
    //   14.70 behind where it would have been, which is exit x - real x = 3,347 - 3,361.7, not the bounding
    //   box centre 3,369 that cx holds). 0 on every other row.
          "tpsave,tprx,tpry,"
    // - pcctl: the Player Control trigger's (id 1932, PlayerControlGameObject) components and targets: bit 0
    //   m_stopJump (property 540), 1 m_stopMove (541), 2 m_stopRotation (542), 3 m_stopSlide (543), then which
    //   players it is aimed at as activatePlayerControlTrigger (0x2174e0) reads them: bit 4 m_targetPlayer1 (138),
    //   bit 5 m_targetPlayer2 (200); neither is both. 0 on every other row.
          "pcctl,scx,scy,"
    // - posx,posy: GameObject::m_positionX / m_positionY (doubles at +0x3b8 / +0x3c0), the position GJBaseGameLayer::addToSection files the object
    //   in its section cell by (the rect centre cx,cy can stand up to a few px off it: a pad turned 90 degrees has its centre 2 px to one side, so two pads
    //   on one spot straddle a 100 px cell edge in the rect and not in the game). These two columns use round-trip
    //   precision, not exportdigits: getRealPosition (0x294cd6..0x294cf0) rounds the actual doubles to float only at the call.
          "posx,posy,"
    // - claim: a spawn / toggle orb's Claim Touch (RingObject::m_claimTouch, +0x740, property 445). Appended at the END; 0 on every other row.
          "claim,"
    // - sscx,sscy: GameObject::m_startScaleX / m_startScaleY, the scale the level string gave the object (the game's +0x3dc / +0x3e0). scx / scy (+0x488 / +0x48c) are the scale the object holds NOW, and a
    //   call's objrects is written at a reset, where an object a Scale trigger had resized may stand as the previous attempt left it: a custom level uid 16076 reads scx 0.019068 in a call's dump against 0.227
    //   at the level's start. The dp trigger timeline's osx / osy is the ratio to the level-string scale, so scx / sscx is the ratio the dump already holds. Appended at the END.
          "sscx,sscy,"
    // - outerob: GameObject::m_shouldUseOuterOb (+0x2e8), which damagingObjectsInRect (2.2091 0x318bd1) reads after getObjectRect.
          "outerob,"
    // - spidersecx,spidersecy: the actual non-effect cell, not one rebuilt from the rounded position.
    //   staticObjectsInRect (2.2091 0x3183b4..0x318403) and damagingObjectsInRect (0x318850..0x318894)
    //   visit the slots below the live count. -1 is not filed (e.g. addUIObject, 0x32ecf9); -2 is not captured.
    // - spiderfixedslot: a slot in the cell's plain, ungrouped terrain prefix; -1 if the slot can change.
    // - slopelockx: rotateGameplayObject (2.2091 0x4ef815 / 0x4ef8bd) drops the X shift if m_tempOffsetXRelated is set.
    // - slopecachedoffset,slopeboxdx,slopeboxdy: getBoxOffset returns the raw custom offset if it compares equal
    //   to zero (0x29e702; CCPoint::equals, libcocos2d.dll 0xc930),
    //   or the saved parent-space offset outside the editor when +0x2d4 is clear (0x29e74e..0x29e80b).
    // - rectx,recty: the stored CCRect origin, which the 2.2091 static query passes to intersectsRect
    //   at 0x318456..0x318472. Reversing the centre calculation can round a different endpoint.
    // - spideruidetached: addUIObject sets the UI flag and outer section to -1 (2.2091 0x32ed0c..0x32ed19).
          "spidersecx,spidersecy,spiderfixedslot,slopelockx,slopecachedoffset,slopeboxdx,slopeboxdy,rectx,recty,spideruidetached,"
    // - boxdx,boxdy: GameObject::getBoxOffset(), what the game adds to the object's position (posx, posy) to place its box (cx, cy). It does not turn with the object, so whatever turns or scales a group about a
    //   centre turns the positions and adds this back (the dp trigger timeline). Appended at the END; a reader of an older dump takes 0.
          "boxdx,boxdy\n";
    // PlayLayer's anti-cheat spike (id 8, created last, at 0,105) sits in m_objects but never
    // collides: GD only hands it to destroyPlayer as a check (hooks_playlayer.cpp). Written out,
    // the model read it as a hazard on the spawn point and a ship or ball start died on tick 2
    // (two custom levels).
    PlayLayer* const pl = typeinfo_cast<PlayLayer*>(l);
    GameObject* const anticheat = pl ? pl->m_anticheatSpike : nullptr;
    const bool editorBoxOffset = GameManager::sharedState()->m_editorEnabled;
    const cocos2d::CCPoint zeroBoxOffset(0.0f, 0.0f);
    // addToSection appends (0x32f9c3); removeObjectFromSection swaps the last live slot into the hole
    // (0x32fbce..0x32fbec). Thus changes after a fixed prefix cannot exchange any of its slots.
    // addToGroups (0x32bbc0) registers no groups when the count is zero; group moves (0x3368d0) can refile their members.
    const auto fixedTerrain = [l, anticheat](const GameObject* o) {
        if (!o || o == anticheat || o == l->m_endPortal || o == l->m_player1CollisionBlock
            || o == l->m_player2CollisionBlock || o->m_classType != GameObjectClassType::Game || o->m_groupCount != 0) return false;
        const auto type = o->m_objectType;
        // Glass (customSetup 2.2091 0x290997) stays in its slot when destroyObject hides it (0x31d52a..0x31d575).
        return type == GameObjectType::Solid || type == GameObjectType::Hazard || type == GameObjectType::Slope
            || (type == GameObjectType::Breakable && o->m_objectID == 143);
    };
    std::unordered_map<const std::vector<GameObject*>*, int> spiderPrefixes;
    const auto spiderCell = [&](const GameObject* obj) -> std::array<int, 3> {
        const int x = obj->m_outerSectionIndex, y = obj->m_middleSectionIndex;
        const int slot = obj->m_innerSectionIndex;   // addToSection 0x32f9c3 writes the non-effect slot (+0x274)
        if (x < 0 || y < 0 || slot < 0 || (size_t)x >= l->m_nonEffectObjects.size()) return {-1, -1, -1};
        const auto* col = l->m_nonEffectObjects[x];
        if (!col || (size_t)y >= col->size()) return {-1, -1, -1};
        const auto* cell = (*col)[y];
        if (!cell) return {-1, -1, -1};
        const int count = (*l->m_nonEffectObjectsSizes[x])[y];
        if (slot >= count || (*cell)[slot] != obj) return {-1, -1, -1};
        if (!fixedTerrain(obj)) return {x, y, -1};
        auto [it, inserted] = spiderPrefixes.try_emplace(cell, 0);
        int& prefix = it->second;
        if (inserted) while (prefix < count && fixedTerrain((*cell)[prefix])) ++prefix;
        return {x, y, slot < prefix ? slot : -1};
    };
    for (auto* obj : CCArrayExt<GameObject*>(l->m_objects)) {
        if (!obj || obj == anticheat) continue;
        const int type = (int)obj->m_objectType;
        const auto [spiderSecX, spiderSecY, spiderFixedSlot] = !obj->m_hasExtendedCollision
            && (type == 0 || type == 2 || type == 21 || type == 25 || type == 47)
            ? spiderCell(obj) : std::array<int, 3>{-2, -2, -1};
        auto r = obj->getObjectRect();
        double sy0 = 0.0, sy1 = 0.0;
        int shz = 0, sdir = 0, sup = 0;
        if ((int)obj->m_objectType == 25) {
            sy0 = obj->slopeYPos(r.origin.x);
            sy1 = obj->slopeYPos(r.origin.x + r.size.width);
            shz = obj->m_slopeIsHazard ? 1 : 0;
            sdir = obj->m_slopeDirection;
            sup = obj->m_slopeUphill ? 1 : 0;
        }
        double tpy = 0.0, tpex = 0.0, tpey = 0.0;
        int tpg = 0, tpix = 0, tpiy = 0;
        int tpfm = 0;
        int tpsave = 0;
        double tprx = 0.0, tpry = 0.0;
        float tpf = 0.f, tpang = 0.f, tprmod = 0.f, tprmin = 0.f, tprmax = 0.f;
        // The teleport TRIGGER (id 3022) is a TeleportPortalObject too, created as a trigger:
        // EffectGameObject::triggerObject (0x4a5f30, its id table at 0x4a8384 / 0x4a8350) sends it
        // to the same teleportPlayer with no player, which then moves player 1 to the target
        // group's object, honouring the same gravity mode and ignoreX/Y. Its row is type 20, so
        // leveldp reads none of these columns from it unless it asks for them.
        // The teleport ORB (GameObjectType 46, id 3027) as well: PlayerObject::ringJump (0x398c00,
        // its type 46 branch at 0x398faf) hands the ring itself to teleportPlayer as the portal,
        // with the player that pressed it. Taken only when the object really is one.
        if ((int)obj->m_objectType == 28 || obj->m_objectID == 3022
            || ((int)obj->m_objectType == 46
                && geode::cast::typeinfo_cast<TeleportPortalObject*>(obj))) {
            auto* tp = static_cast<TeleportPortalObject*>(obj);
            tpy = obj->getRealPosition().y + tp->m_teleportYOffset;
            tpg = tp->m_gravityMode;
            tpix = tp->m_ignoreX ? 1 : 0;
            tpiy = tp->m_ignoreY ? 1 : 0;
            tpsave = tp->m_saveOffset ? 1 : 0;
            if (tpsave) {
                const auto rp = obj->getRealPosition();
                tprx = (double)rp.x;
                tpry = (double)rp.y;
            }
            GameObject* exitObj = nullptr;
            if (tp->m_orangePortal) {
                exitObj = tp->m_orangePortal;
                auto ep = tp->m_orangePortal->getRealPosition();
                tpex = ep.x;
                tpey = ep.y;
            } else if (tp->m_targetGroupID > 0) {
                // 2nd path of teleportPlayer (0x20fe8a): without a partner it
                // picks one member of the m_targetGroupID group. With several
                // members it picks RANDOMLY via an LCG, but with one it is
                // deterministic at index 0 (the cmp eax,1 at 0x20feb6 skips the
                // RNG). Both 2902s in lv22 were single-member groups (the
                // decorations uid 6435/6436).
                auto* grp = l->getGroup(tp->m_targetGroupID);
                const int n = grp ? (int)grp->count() : 0;
                if (n >= 1) {
                    auto* ex = static_cast<GameObject*>(grp->objectAtIndex(0));
                    exitObj = ex;
                    auto ep = ex->getRealPosition();
                    tpex = ep.x;
                    tpey = ep.y;
                }
                if (n != 1)
                    log::info("solver: teleport uid {} target group {} has {} "
                              "members (random exit - NOT deterministic)",
                              obj->m_uniqueID, tp->m_targetGroupID, n);
            }
            // The velocity teleportPlayer gives after the move (0x2103e7..0x2105c8):
            // tpfm bit 0 m_staticForceEnabled (345), bit 1 m_staticForceAdditive (443),
            // bit 2 m_redirectForceEnabled (347, which wins over the static force);
            // bit 3 m_redirectDash (591), bit 4 marks its angle as coming from the entry itself.
            // tpf m_staticForce (346); tprmod / tprmin / tprmax the redirect's
            // m_redirectForceMod / Min / Max, passed to PlayerObject::redirectPlayerForce
            // (0x39fc60). tpang is the direction both use, in degrees, computed in float as
            // the game does: from the exit when there is one -- (flipped in x ? 180 : 0) +
            // (an exit of id 38 / 747 / 749 / 2064 / 2902 ? 180 : 90) - its rotation
            // (0x210105..0x210173) -- else from the portal itself, (flipped in x ? 180 :
            // 0) - its rotation (0x2103ba). A random exit (several members) takes member 0.
            tpfm = (tp->m_staticForceEnabled ? 1 : 0) | (tp->m_staticForceAdditive ? 2 : 0)
                   | (tp->m_redirectForceEnabled ? 4 : 0);
            if (tp->m_redirectDash) tpfm |= exitObj ? 8 : 24;
            tpf = tp->m_staticForce;
            tprmod = tp->m_redirectForceMod;
            tprmin = tp->m_redirectForceMin;
            tprmax = tp->m_redirectForceMax;
            if (exitObj) {
                const int eid = exitObj->m_objectID;
                const bool portalLike = eid == 38 || eid == 747 || eid == 749 || eid == 2064
                                        || eid == 2902;
                const float a = (portalLike ? 180.f : 90.f) - exitObj->getRotation();
                tpang = (exitObj->m_isFlipX ? 180.f : 0.f) + a;
            } else {
                tpang = (obj->m_isFlipX ? 180.f : 0.f) - obj->getRotation();
            }
        }
        double tw = 0.0;
        if (obj->m_objectID == 1935)
            tw = static_cast<EffectGameObject*>(obj)->m_timeWarpTimeMod;
        // Zoom (id 1913). The invisible ceiling is "270 / camera zoom", not a
        // per-mode constant (measured: (pmax-pmin) * camscale = exactly 270.000
        // holds for cube/spider/ball/swing/robot alike). The value is eased, so
        // duration and easing are needed too. lv1-21 have 0 of 1913; only lv22
        // has 20
        double zm = 0.0, zdur = 0.0, zrate = 0.0;
        int zease = 0;
        if (obj->m_objectID == 1913) {
            auto* e = static_cast<EffectGameObject*>(obj);
            zm = e->m_zoomValue;
            zdur = e->m_duration;
            zease = (int)e->m_easingType;
            zrate = e->m_easingRate;
        }
        // [Important] id 2900 is not a "rotation": it SETS THE DIRECTION AS AN
        // ABSOLUTE VALUE. m_groundDirection = new travel direction (1=up 2=down
        // 3=left 4=right), m_moveDirection = new gravity direction. From rot
        // alone, two objects with the same orot=0 cannot be told apart when one
        // travels +X and the other -X (= backwards).
        // Measured 2026-08-15, matches for all 20 activations in lv22 (details
        // in memory).
        int mvdir = 0, gnddir = 0;
        // Velocity change (2026-08-19, target 5): when editvel=m_editVelocity(169)
        // is set, vy at the switch tick becomes "travel speed × vmody" (the
        // default for a missing key is 0.0, and that was the real cause of the
        // "starts from rest" at lv22 t=4,665).
        // ovrvel=m_overrideVelocity(584) is an absolute assignment, not a
        // multiplication. The parsed member values are dumped, so GD's own
        // defaults carry over as-is.
        int editvel = 0, ovrvel = 0, dontslide = 0;
        float vmodx = 0.f, vmody = 0.f;
        if (obj->m_objectID == 2900) {
            auto* rg = static_cast<RotateGameplayGameObject*>(obj);
            mvdir = rg->m_moveDirection;
            gnddir = rg->m_groundDirection;
            editvel = rg->m_editVelocity ? 1 : 0;
            ovrvel = rg->m_overrideVelocity ? 1 : 0;
            dontslide = rg->m_dontSlide ? 1 : 0;
            vmodx = rg->m_velocityModX;
            vmody = rg->m_velocityModY;
        }
        // [Important] id 2899 is NOT backwards travel but the Options trigger
        // (GameOptionsTrigger). All 10 in lv22 exist to "kill / restore the
        // player's controls"; the m_controlsDisabled transitions measured in GD
        // (endtrace=1, 2026-08-18) are
        //   t=13,461 x=15,255 ON / t=14,225 x=15,765 OFF /
        //   t=18,259 x=22,275 ON / t=18,613 x=22,305 OFF /
        //   t=19,152 x=21,435 ON / t=19,577 x=21,465 OFF /
        //   t=20,110 x=22,325 ON / t=20,488 x=22,275 OFF
        // which match the x of the 10 exactly. During this the button is
        // COMPLETELY IGNORED (neither presses nor the cube's held re-jump
        // happen). No vertical overlap is needed (the trigger is at cy=1,995
        // and the player fired it at 1,890-1,920).
        // Values are GameOptionsSetting: On=1 (= disable controls) / Off=-1
        // (= restore) / Disabled=0 (= leave this item alone).
        // Flip flags and the "no effects / no touch" flags. A pad's orientation
        // does NOT show in rot: a pad attached to the ceiling still has rot=0,
        // and up/down is held by m_isFlipY. The blue pad uid1823 (11085,327) in
        // lv10 has a box that fully overlaps the player yet GD never fires it,
        // while the other 67 in the same level fire even on a |dy|=17.8 graze —
        // geometry cannot explain it, so emit the per-object differences.
        const int flx = obj->m_isFlipX ? 1 : 0;
        const int fly = obj->m_isFlipY ? 1 : 0;
        const int nofx = obj->m_hasNoEffects ? 1 : 0;
        const int notch = obj->m_isNoTouch ? 1 : 0;
        int optp1 = 0, optp2 = 0, optudg = 0;
        if (obj->m_objectID == 2899) {
            auto* go = static_cast<GameOptionsTrigger*>(obj);
            optp1 = (int)go->m_disableP1Controls;
            optp2 = (int)go->m_disableP2Controls;
            optudg = (int)go->m_unlinkDualGravity;
        }
        // The trigger properties the x-crossing queue and the band need. Read
        // from the typed members like every other column here, not from a raw
        // property table: an EffectGameObject parses them at load and the
        // members are what the game itself then reads.
        int touch = 0, spawn = 0, chan = 0, axis = 0, exstat = 0, freem = 0, rev = 0;
        if (auto* e = geode::cast::typeinfo_cast<EffectGameObject*>(obj)) {
            rev = e->m_isReverse ? 1 : 0;
            touch = e->m_isTouchTriggered ? 1 : 0;
            spawn = e->m_isSpawnTriggered ? 1 : 0;
            chan = e->m_channelValue;
            axis = (int)e->m_moveTargetMode;
            // Free Mode, property 111. The name reads as a camera setting and
            // the field is one -- it frees the camera from the mode's band,
            // which is exactly why the band stops being written -- and the
            // bindings' own source carries `// property 111` directly above it,
            // which is a stronger identification than matching an offset.
            freem = e->m_cameraIsFreeMode ? 1 : 0;
        }
        if (auto* c = geode::cast::typeinfo_cast<CameraTriggerGameObject*>(obj))
            exstat = c->m_exitStatic ? 1 : 0;
        int multiAct = 0, noMultiAct = 0;
        if (auto* eg = geode::cast::typeinfo_cast<EnhancedGameObject*>(obj)) {
            multiAct = eg->m_isMultiActivate ? 1 : 0;
            noMultiAct = eg->m_isNoMultiActivate ? 1 : 0;
        }
        // claim: a spawn / toggle orb's Claim Touch (RingObject::m_claimTouch, +0x740, property 445). RingObject::customObjectSetup (0x643d70) reads it only for a type 0x24 object;
        // pushButton (0x4f6200) fires such a ring alone and clears the hold, playerTouchedRing (0x31f5a0) does not fire it on a touch. 0 on every other row.
        int claim = 0;
        if ((int)obj->m_objectType == 36)
            if (auto* ro = geode::cast::typeinfo_cast<RingObject*>(obj)) claim = ro->m_claimTouch ? 1 : 0;
        double gmod = 0.0;
        int gpl = 0;
        if (obj->m_objectID == 2066) {
            auto* e = static_cast<EffectGameObject*>(obj);
            gmod = e->m_gravityValue;
            gpl = (e->m_targetPlayer1 ? 1 : 0) | (e->m_targetPlayer2 ? 2 : 0)
                  | (e->m_followCPP ? 4 : 0);
        }
        int pcctl = 0;
        if (obj->m_objectID == 1932) {
            auto* pc = static_cast<PlayerControlGameObject*>(obj);
            pcctl = (pc->m_stopJump ? 1 : 0) | (pc->m_stopMove ? 2 : 0) | (pc->m_stopRotation ? 4 : 0)
                    | (pc->m_stopSlide ? 8 : 0) | (pc->m_targetPlayer1 ? 16 : 0) | (pc->m_targetPlayer2 ? 32 : 0);
        }
        const bool rawSlopeOffset = type == 25 && obj->m_customBoxOffset.equals(zeroBoxOffset);
        const bool useSlopeCache = type == 25 && !rawSlopeOffset && !editorBoxOffset && !obj->m_boxOffsetCalculated;
        const auto& slopeOffset = rawSlopeOffset ? obj->m_customBoxOffset : useSlopeCache ? obj->m_boxOffset : zeroBoxOffset;
        char posX[32], posY[32], rectX[32], rectY[32];
        *std::to_chars(posX, posX + sizeof(posX) - 1, obj->m_positionX).ptr = '\0';
        *std::to_chars(posY, posY + sizeof(posY) - 1, obj->m_positionY).ptr = '\0';
        *std::to_chars(rectX, rectX + sizeof(rectX) - 1, r.origin.x).ptr = '\0';
        *std::to_chars(rectY, rectY + sizeof(rectY) - 1, r.origin.y).ptr = '\0';
        rf << dpObjId(obj) << "," << type << ","
           << (r.origin.x + r.size.width * 0.5f) << ","
           << (r.origin.y + r.size.height * 0.5f) << ","
           << r.size.width << "," << r.size.height << ","
           << (int)obj->m_groupCount << "," << obj->m_uniqueID << ","
           << obj->m_objectRadius << "," << obj->getRotation() << ","
           << sy0 << "," << sy1 << "," << shz << "," << sdir << "," << sup
           << "," << obj->m_width << "," << obj->m_height
           << "," << tpy << "," << tpg << "," << tpix << "," << tpiy
           << "," << tw
           << "," << zm << "," << zdur << "," << zease << "," << zrate
           << "," << mvdir << "," << gnddir
           << "," << optp1 << "," << optp2
           << "," << flx << "," << fly << "," << nofx << "," << notch
           << "," << tpex << "," << tpey
           << "," << (obj->m_isDisabled ? 1 : 0)
           << "," << editvel << "," << vmodx << "," << vmody << "," << ovrvel
           << "," << forceOf(obj)
           << "," << freem << "," << touch << "," << spawn << "," << chan
           << "," << axis << "," << exstat << "," << rev
           << "," << (int)(unsigned char)reinterpret_cast<const char*>(obj)[gdoff::kObjPassable]
           << "," << multiAct << "," << noMultiAct
           << "," << gmod << "," << gpl
           << "," << dontslide
           << "," << tpfm << "," << tpf << "," << tpang
           << "," << tprmod << "," << tprmin << "," << tprmax
           << "," << optudg
           << "," << (obj->m_hasExtendedCollision ? 1 : 0)
           << "," << tpsave << "," << tprx << "," << tpry
           << "," << pcctl
           // scx,scy: m_scaleX / m_scaleY (GameObject). w0,h0 are the unscaled sprite size, and a turned object's bound alone cannot
           // give both scales when the turn is a multiple of 45 degrees (the two bound equations coincide), so a pad stretched along
           // one axis only was rebuilt with the uniform factor. Appended at the END; a reader that knows the name reads them.
           << "," << obj->m_scaleX << "," << obj->m_scaleY
           << "," << static_cast<const char*>(posX) << "," << static_cast<const char*>(posY)
           << "," << claim
           << "," << obj->m_startScaleX << "," << obj->m_startScaleY
           << "," << (obj->m_shouldUseOuterOb ? 1 : 0)
           << "," << spiderSecX << "," << spiderSecY << "," << spiderFixedSlot
           << "," << (type == 25 && obj->m_tempOffsetXRelated ? 1 : 0)
           << "," << (rawSlopeOffset || useSlopeCache ? 1 : 0)
           << "," << slopeOffset.x << "," << slopeOffset.y
           << "," << static_cast<const char*>(rectX) << "," << static_cast<const char*>(rectY)
           << "," << (obj->m_isUIObject && obj->m_outerSectionIndex < 0 ? 1 : 0)
           << "," << obj->getBoxOffset().x << "," << obj->getBoxOffset().y
           << "\n";
    }
}

inline void writeObjRects(std::ostream& rf, GJBaseGameLayer* l) { writeObjRectsTo(rf, l); }

// The same text as writeObjRects gives, LF line ends, built without a stream.
inline std::string objRectsText(GJBaseGameLayer* l) {
    TextBuf b;
    b.s.reserve(l && l->m_objects ? (size_t)l->m_objects->count() * 160 : 0);
    writeObjRectsTo(b, l);
    return std::move(b.s);
}

// The text buildPois wrote to objrects.txt in this reset, for the solve that starts in the same reset to take as
// its level table instead of making it a second time (repair.hpp start): the layer it describes and the text. Set
// by buildPois, taken (and emptied) by the first start() on that layer, and emptied at the end of the reset
// that made it, so nothing outlives the moment the objects stood as it describes.
inline GJBaseGameLayer* g_objRectsLayer = nullptr;
inline std::string g_objRectsText;
inline void forgetObjRectsText() {
    g_objRectsLayer = nullptr;
    std::string gone = std::move(g_objRectsText);   // destroyed here, its buffer with it
    g_objRectsText = std::string();
}

// (cfg stopdump=1) writes stopdump.txt once per layer: the Stop triggers' mode and control-ID flag, which triggers.txt does not carry, and the control ID of every trigger that has one.
// TriggerControlGameObject::triggerObject (0x664310 in 2.209) reads the mode (0 stop, 1 pause, 2 resume) at +0x760 -- the 4 bytes after its std::string m_triggerControlFrame, a member the
// bindings do not name -- and EffectGameObject::m_targetControlID (property 535): set, the trigger works on the commands whose creator carries m_controlID (property 534) == its target group id.
// Rows: `uid,id,target,mode,usecontrol,controlid`; mode is -1 on a trigger that is not a Stop. Windows 2.209 only (the +0x760 read is that build's layout).
inline void writeStopDump(GJBaseGameLayer* l) {
    static GJBaseGameLayer* s_done = nullptr;
    if (s_done == l) return;
    s_done = l;
#if defined(GEODE_IS_WINDOWS) && GEODE_COMP_GD_VERSION >= 22090
    std::ofstream sf(std::string(DATA_DIR) + "/stopdump.txt", std::ios::trunc);
    sf << "uid,id,target,mode,usecontrol,controlid\n";
    // areaeffect.txt: the Effect ID of every Area trigger (EnterEffectObject::m_effectID, +0x7d8; 3006..3010 and the Edit Area 3011..3015), which an Area Stop (3024) matches on its own +0x5c8; `uid,id,effectid,useeffectid`
    // multi.txt: every trigger object's m_isMultiTriggered (+0x690, property 87), spawn and touch flags; SpawnObject (GJBaseGameLayer 0x3227a0) fires a spawn-triggered trigger only when this is set or the object's virtual at +0x578 is 0; `uid,multi,spawn,touch`
    std::ofstream mf(std::string(DATA_DIR) + "/multi.txt", std::ios::trunc);
    mf << "uid,multi,spawn,touch\n";
    std::ofstream af(std::string(DATA_DIR) + "/areaeffect.txt", std::ios::trunc);
    af << "uid,id,effectid,useeffectid\n";
    bool logged = false;
    for (auto* obj : CCArrayExt<GameObject*>(l->m_objects)) {
        if (!obj) continue;
        auto* e = geode::cast::typeinfo_cast<EffectGameObject*>(obj);
        if (!e) continue;
        mf << obj->m_uniqueID << "," << (e->m_isMultiTriggered ? 1 : 0) << "," << (e->m_isSpawnTriggered ? 1 : 0) << "," << (e->m_isTouchTriggered ? 1 : 0) << "\n";
        if (obj->m_objectID >= 3006 && obj->m_objectID <= 3015)
            if (auto* ee = geode::cast::typeinfo_cast<EnterEffectObject*>(obj)) af << obj->m_uniqueID << "," << obj->m_objectID << "," << ee->m_effectID << "," << (ee->m_useEffectID ? 1 : 0) << "\n";
        const bool stop = obj->m_objectID == 1616;
        if (!stop && e->m_controlID == 0) continue;
        int mode = -1;
        if (stop)
            if (auto* tc = geode::cast::typeinfo_cast<TriggerControlGameObject*>(obj)) {
                const char* base = reinterpret_cast<const char*>(tc);
                const char* after = reinterpret_cast<const char*>(&tc->m_triggerControlFrame) + sizeof(std::string);
                mode = *reinterpret_cast<const int*>(after);
                if (!logged) {
                    log::info("stopdump: m_triggerControlFrame=+{:#x} mode read at +{:#x}", (size_t)(reinterpret_cast<const char*>(&tc->m_triggerControlFrame) - base), (size_t)(after - base));
                    logged = true;
                }
            }
        sf << obj->m_uniqueID << "," << obj->m_objectID << "," << e->m_targetGroupID << "," << mode << "," << (e->m_targetControlID ? 1 : 0) << "," << e->m_controlID << "\n";
    }
#endif
}
// (the run's dp arguments hold --keyframes) writes keyframes.txt once per layer: for every Keyframe Animate trigger (3033), the entries of the group command GJEffectManager::createKeyframeCommand builds from
// its keyframe points -- asked of the game itself, as GJBaseGameLayer::playKeyframeAnimation (0x217bc0) asks it, but with the command made temporary (createKeyframeCommand's `temporary` argument: the
// command is taken from the temporary pool and nothing is registered with the effect manager). The shadow reads the table with `--keyframes @DATA@/keyframes.txt` (dp trigshadow.hpp KfTrig). Rows:
// `trig,idx,n,duration,easing,rate,refOnly,spawnGroup,spawnDelay,proximity,spawned,curve,curveLength,refRunDuration,timeMode,pdx,pdy,scaleX,scaleY,rotation,cmdDuration` (the columns of the kfsegs.csv
// the game's own run wrote, which the table was checked against). A trigger whose keyframe group holds points of more than one animation makes one command per animation, in the order the animations first appear in the group; each is a table of its own (`anim` = the animation id).
// Windows 2.209 only; elsewhere the file holds the header alone.
inline void writeKeyframes(GJBaseGameLayer* l) {
    static GJBaseGameLayer* s_done = nullptr;
    if (s_done == l) return;
    s_done = l;
    std::ofstream kf(std::string(DATA_DIR) + "/keyframes.txt", std::ios::trunc);
    kf << "trig,anim,idx,n,duration,easing,rate,refOnly,spawnGroup,spawnDelay,proximity,spawned,curve,curveLength,refRunDuration,timeMode,pdx,pdy,scaleX,scaleY,rotation,cmdDuration\n";
#if defined(GEODE_IS_WINDOWS) && GEODE_COMP_GD_VERSION >= 22090
    auto* em = l->m_effectManager;
    if (!em || !l->m_keyframeGroups || !l->m_objects) return;
    kf.precision(10);
    int tables = 0, skipped = 0, skipNoPoints = 0, skipNoArr = 0, skipNoCmd = 0, seen3033 = 0;   // (why a trigger is left out: the log line below counts them)
    for (auto* obj : CCArrayExt<GameObject*>(l->m_objects)) {
        if (!obj || obj->m_objectID != 3033) continue;
        ++seen3033;
        auto* t = geode::cast::typeinfo_cast<KeyframeAnimTriggerObject*>(obj);
        if (!t) continue;
        auto* grp = l->getGroup(t->m_animationID);
        std::vector<int> anims;   // the animation ids of the keyframe points of the trigger's keyframe group, in the order they first appear
        int targetFromPoint = 0;
        if (grp)
            for (auto* p : CCArrayExt<GameObject*>(grp)) {
                if (!p || p->m_objectID != 3032) continue;
                if (auto* k = geode::cast::typeinfo_cast<KeyframeGameObject*>(p)) {
                    if (std::find(anims.begin(), anims.end(), k->m_keyframeGroup) == anims.end()) anims.push_back(k->m_keyframeGroup);
                    if (!targetFromPoint) targetFromPoint = k->m_targetGroupID;
                }
            }
        if (anims.empty()) { ++skipped; ++skipNoPoints; if (skipNoPoints <= 4) log::info("keyframes: trigger uid {} (animation group {}, target {}) has no keyframe point in its group ({} members)", t->m_uniqueID, t->m_animationID, t->m_targetGroupID, grp ? (int)grp->count() : -1); continue; }
        bool allOk = true;
        std::ostringstream rows;
        rows.precision(10);
        for (const int anim : anims) {
            auto* arr = static_cast<cocos2d::CCArray*>(l->m_keyframeGroups->objectForKey(anim));
            if (!arr) { allOk = false; ++skipNoArr; if (skipNoArr <= 4) log::info("keyframes: trigger uid {}: the game holds no keyframe array for animation {}", t->m_uniqueID, anim); break; }
            const int target = t->m_targetGroupID ? t->m_targetGroupID : targetFromPoint;
            GameObject* center = l->tryGetMainObject(t->m_centerGroupID);
            auto* cmd = em->createKeyframeCommand(target, arr, center, t->m_uniqueID, t->m_controlID, true, t->m_positionXMod, t->m_positionYMod, t->m_rotationMod, t->m_scaleXMod, t->m_scaleYMod, t->m_timeMod, std::vector<int>());
            if (!cmd) { allOk = false; ++skipNoCmd; if (skipNoCmd <= 4) log::info("keyframes: trigger uid {}: createKeyframeCommand made no command for animation {}", t->m_uniqueID, anim); break; }
            int idx = 0;
            const int n = (int)cmd->m_keyframes.size();
            for (const auto& k : cmd->m_keyframes) {
                rows << t->m_uniqueID << ',' << anim << ',' << idx << ',' << n << ',' << k.m_duration << ',' << k.m_easingType << ',' << k.m_easingRate << ',' << (int)k.m_refOnly << ',' << k.m_spawnGroup << ',' << k.m_spawnDelay << ','
                     << (int)k.m_proximity << ',' << (int)k.m_spawned << ',' << (int)k.m_curve << ',' << k.m_curveLength << ',' << k.m_refRunDuration << ',' << k.m_timeMode << ','
                     << k.m_positionDelta.x << ',' << k.m_positionDelta.y << ',' << k.m_scaleX << ',' << k.m_scaleY << ',' << k.m_rotation << ',' << cmd->m_duration << '\n';
                ++idx;
            }
        }
        if (!allOk) { ++skipped; continue; }   // a trigger the game made no command for in full is written not at all (the shadow does not run it)
        kf << rows.str();
        ++tables;
    }
    em->resetTempGroupCommands(false);
    log::info("keyframes: {} table(s) written, {} Keyframe Animate trigger(s) left out ({} of {} seen: {} with no keyframe point in the group, {} with no array, {} with no command)", tables, skipped, skipped, seen3033, skipNoPoints, skipNoArr, skipNoCmd);
#endif
}// (cfg trigext=1) writes trigext.txt once per layer: the trigger objects triggers.txt does not carry (it lists only those with a target group) and the fields it lacks.
// A row per object with GameObject::m_isTrigger set: `uid,id,cx,cy,ord,chan,spawn,touch,target,center,tp1,tp2,mva,ctr,item1,item2,i1mode,i2mode,tgtmode,mod1,mod2,res1,res2,res3,tol,rnd1,rnd2,sgn1,sgn2,actgrp`.
//  - ord / chan / spawn / touch: the crossing array's inputs (m_ordValue, m_channelValue, m_isSpawnTriggered, m_isTouchTriggered), for every trigger object -- a trigger the dump omits (Color 899, Static
//    Camera 2923, Item Compare 3620 ...) still holds the array back when the player has not reached it.
//  - tp1 / tp2: m_targetPlayer1 / m_targetPlayer2 (properties 138 / 200): a Move-To whose destination is a player.
//  - mva / ctr: the object GameObject-side the game takes for the Move-To's two groups (tryGetMainObject: the registered parent of the group first, else its only member; -1 none, 0 no group): mva for the
//    group measured from (m_targetModCenterID when set, else the target group), ctr for the centre group.
//  - the Item trigger columns (ItemTriggerGameObject: Item Edit 3619, Item Compare 3620): item modes, mods, result types, tolerance, rounding, signs; -1 / 0 on any other row. For an Item Compare the
//    true / false groups are target / center.
// With `coll` (the run's dp arguments hold --collevent): the rows end in two more columns, cpp (m_followCPP, property 201: a Collision trigger between the players) and onexit (m_triggerOnExit, property 93), and
// collblocks.txt is written beside it: `uid,blockid` of every Collision Block (object id 1816; the block ID is m_itemID, property 80).
inline void writeTrigExt(GJBaseGameLayer* l, bool coll = false) {
    static GJBaseGameLayer* s_done = nullptr;
    if (s_done == l) return;
    s_done = l;
#if GEODE_COMP_GD_VERSION >= 22090
    std::ofstream tf(std::string(DATA_DIR) + "/trigext.txt", std::ios::trunc);
    tf << "uid,id,cx,cy,ord,chan,spawn,touch,target,center,tp1,tp2,mva,ctr,item1,item2,i1mode,i2mode,tgtmode,mod1,mod2,res1,res2,res3,tol,rnd1,rnd2,sgn1,sgn2,actgrp,itemraw,tfscx,tfscy,tf450,tf451,tfonlymove,tfdivx,tfdivy,tfrelrot,tfrelscale,flxmod,flymod,arprio,aru7d8,arrange,aru7fc,arch,aruse,varidx" << (coll ? ",cpp,onexit" : "") << "\n";
    auto mainObj = [&](int g) -> int {   // tryGetMainObject: the registered parent first, else the group's only member
        if (g <= 0) return 0;
        GameObject* m = nullptr;
        if (l->m_parentGroupsDict)
            if (auto* pa = static_cast<cocos2d::CCArray*>(l->m_parentGroupsDict->objectForKey(g)); pa && pa->count() > 0)
                m = static_cast<GameObject*>(pa->objectAtIndex(0));
        if (!m)
            if (auto* gr = l->getGroup(g); gr && gr->count() == 1) m = static_cast<GameObject*>(gr->objectAtIndex(0));
        return m ? m->m_uniqueID : -1;
    };
    if (coll) {
        std::ofstream cf(std::string(DATA_DIR) + "/collblocks.txt", std::ios::trunc);
        cf << "uid,blockid\n";
        for (auto* obj : CCArrayExt<GameObject*>(l->m_objects))
            if (obj && obj->m_objectID == 1816)
                if (auto* cb = geode::cast::typeinfo_cast<EffectGameObject*>(obj)) cf << obj->m_uniqueID << "," << cb->m_itemID << "\n";
    }
    long long n = 0, nE = 0;
    // Only a level with an Edit Area writes areaedit.txt: an earlier level's is removed, or the shadow reads it as this level's.
    {
        std::error_code ec;
        std::filesystem::remove(std::string(DATA_DIR) + "/areaedit.txt", ec);
    }
    std::ofstream af;   // areaedit.txt, opened by the first Edit Area trigger
    for (auto* obj : CCArrayExt<GameObject*>(l->m_objects)) {
        if (!obj) continue;
        auto* e = geode::cast::typeinfo_cast<EffectGameObject*>(obj);
        if (e) ++nE;
        if (!e || !obj->m_isTrigger) continue;
        auto tr = obj->getObjectRect();
        tf << obj->m_uniqueID << "," << dpObjId(obj) << "," << (tr.origin.x + tr.size.width * 0.5f) << "," << (tr.origin.y + tr.size.height * 0.5f) << ","
           << e->m_ordValue << "," << e->m_channelValue << "," << (e->m_isSpawnTriggered ? 1 : 0) << "," << (e->m_isTouchTriggered ? 1 : 0) << ","
           << e->m_targetGroupID << "," << e->m_centerGroupID << "," << (e->m_targetPlayer1 ? 1 : 0) << "," << (e->m_targetPlayer2 ? 1 : 0) << ",";
        const int ga = e->m_targetModCenterID > 0 ? e->m_targetModCenterID : e->m_targetGroupID;
        tf << (e->m_useMoveTarget ? mainObj(ga) : 0) << "," << mainObj(e->m_centerGroupID) << "," << e->m_itemID << "," << e->m_itemID2 << ",";
        if (auto* it = geode::cast::typeinfo_cast<ItemTriggerGameObject*>(obj))
            tf << it->m_item1Mode << "," << it->m_item2Mode << "," << it->m_targetItemMode << "," << it->m_mod1 << "," << it->m_mod2 << "," << it->m_resultType1 << ","
               << it->m_resultType2 << "," << it->m_resultType3 << "," << it->m_tolerance << "," << it->m_roundType1 << "," << it->m_roundType2 << "," << it->m_signType1 << ","
               << it->m_signType2 << ",";
        else
            tf << "-1,-1,-1,0,0,-1,-1,-1,0,-1,-1,-1,-1,";
        tf << (e->m_activateGroup ? 1 : 0) << ",";
        {   // the Item trigger's words at +0x740 .. +0x770 as the game stores them (hex), so the bindings' member names can be checked against the offsets the game's own code reads (activateItemCompareTrigger 0x33d310)
            if (geode::cast::typeinfo_cast<ItemTriggerGameObject*>(obj) || obj->m_objectID == 3022 || obj->m_objectID == 1817) {   // (a Teleport trigger's words from +0x740 to +0x7a0 too: GJBaseGameLayer::teleportPlayer 0x315f20 reads +0x748 (the exit object), +0x754, +0x759, +0x75c, +0x771/2, +0x774, +0x779..b)
                const char* b = reinterpret_cast<const char*>(obj);
                char buf[16];
                // a Pickup trigger (1817, CountTriggerGameObject::triggerObject 0x65c2b0) reads count +0x740, mode +0x744, override byte +0x749, factor float +0x74c; an Item Persist (3641, activatePersistentItemTrigger 0x33d730)
                // reads the flag bytes +0x774 .. +0x777 (enable, all, reset, timer): the words to +0x750 / +0x774 (T57)
                const int offEnd = obj->m_objectID == 3022 ? 0x7a0 : obj->m_objectID == 1817 ? 0x750 : obj->m_objectID == 3641 ? 0x774 : 0x770;
                for (int off = 0x740; off <= offEnd; off += 4) {
                    std::snprintf(buf, sizeof(buf), "%08x", *reinterpret_cast<const unsigned*>(b + off));
                    tf << (off == 0x740 ? "" : ":") << buf;
                }
            } else tf << "-";
        }
        // the Transform trigger's parameters (TransformTriggerGameObject, id 2067; named members): the object scale (properties 150 / 151), the skew (450 / 451), only-move (133), divide x / y (153 / 154), relative rotation (452),
        // relative scale (577); "-" on every other row. Appended at the end of the row, after itemraw: the earlier columns keep their places.
        if (auto* tt = geode::cast::typeinfo_cast<TransformTriggerGameObject*>(obj))
            tf << "," << tt->m_objectScaleX << "," << tt->m_objectScaleY << "," << tt->m_property450 << "," << tt->m_property451 << "," << (tt->m_onlyMove ? 1 : 0) << ","
               << (tt->m_divideX ? 1 : 0) << "," << (tt->m_divideY ? 1 : 0) << "," << (tt->m_relativeRotation ? 1 : 0) << "," << (tt->m_relativeScale ? 1 : 0);
        else
            tf << ",-,-,-,-,-,-,-,-,-";
        // the Follow trigger (id 1347; EffectGameObject, properties 72 / 73) and the Area triggers' sort words (EnterEffectObject, ids 3006..3010: m_priority = property 341, m_unk7d8 and m_areaRange and m_unk7fc, which of the
        // last three is the second sort key of processAreaEffects' comparator is read off the order file; m_enterChannel 344, m_useEffectID 355) and every object's variance index (GameObject::m_varianceIndex, 0 = none); "-" where
        // the class has none. Appended after the Transform columns: the earlier columns keep their places.
        if (obj->m_objectID == 1347) tf << "," << e->m_followXMod << "," << e->m_followYMod; else tf << ",-,-";
        if (auto* en = geode::cast::typeinfo_cast<EnterEffectObject*>(obj); en && obj->m_objectID >= 3006 && obj->m_objectID <= 3010)
            tf << "," << en->m_priority << "," << en->m_unk7d8 << "," << en->m_areaRange << "," << en->m_unk7fc << "," << en->m_enterChannel << "," << (en->m_useEffectID ? 1 : 0);
        else
            tf << ",-,-,-,-,-,-";
        tf << "," << obj->m_varianceIndex;
        if (coll) tf << "," << (e->m_followCPP ? 1 : 0) << "," << (e->m_triggerOnExit ? 1 : 0);
        tf << "\n";
        ++n;
        if (obj->m_objectID >= 3011 && obj->m_objectID <= 3015) {   // Edit Area (3011..3015): triggerAreaEffect 0x32fe50 -> EnterEffectInstance::loadTransitions 0x209ae0 reads these words
            if (!af.is_open()) {
                af.open(std::string(DATA_DIR) + "/areaedit.txt", std::ios::trunc);
                af << "uid,id,cx,cy,target,effectid,useeffectid,dur,etype,erate,intype,inrate,inbuf,outtype,outrate,outbuf,raw5a0,raw740\n";
            }
            af << obj->m_uniqueID << "," << obj->m_objectID << "," << (tr.origin.x + tr.size.width * 0.5f) << "," << (tr.origin.y + tr.size.height * 0.5f) << "," << e->m_targetGroupID << ",";
            if (auto* en = geode::cast::typeinfo_cast<EnterEffectObject*>(obj))
                af << en->m_effectID << "," << (en->m_useEffectID ? 1 : 0) << "," << e->m_duration << "," << (int)e->m_easingType << "," << e->m_easingRate << "," << (int)en->m_easingInType << ","
                   << en->m_easingInRate << "," << en->m_easingInBuffer << "," << (int)en->m_easingOutType << "," << en->m_easingOutRate << "," << en->m_easingOutBuffer << ",";
            else
                af << "-1,-1," << e->m_duration << ",0,0,0,0,0,0,0,0,";
            const char* b = reinterpret_cast<const char*>(obj);
            char buf[16];
            for (int off = 0x5a0; off <= 0x5d0; off += 4) {
                std::snprintf(buf, sizeof(buf), "%08x", *reinterpret_cast<const unsigned*>(b + off));
                af << (off == 0x5a0 ? "" : ":") << buf;
            }
            af << ",";
            for (int off = 0x740; off <= 0x800; off += 4) {
                std::snprintf(buf, sizeof(buf), "%08x", *reinterpret_cast<const unsigned*>(b + off));
                af << (off == 0x740 ? "" : ":") << buf;
            }
            af << "\n";
        }
    }
    log::info("trigext: {} trigger objects of {} effect objects", n, nE);
#endif
}
// (cfg areadump=1) writes areatargets.txt once per layer: see the note below
inline void writeAreaTargets(GJBaseGameLayer* l) {
    static GJBaseGameLayer* s_done = nullptr;
    if (s_done == l) return;
    s_done = l;
    // ---- areatargets.txt (cfg areadump=1): what the layer holds for an Area that works on parents ----------------------------------------------------------------
    // An Area trigger whose instance has a target-group index (EnterEffectInstance +0xc0, from the layer's key -> (index, count) map) is run by processAreaMoveGroupAction in two calls: the
    // objects that have no parent (array [index - 1]) and the parents (array [index]), each parent carrying along the children its dictionary (array [index + 1], keyed by the parent's
    // m_uniqueID) lists. The arrays are the layer's m_targetGroupsArray, filled when the level opens. Rows: `T trig key id` for every Area trigger (key = its entry in the map),
    // `M key index count` for the map, `A i uid ...` for a CCArray element, `D i parent:kid,kid ...` (one token per parent) for a CCDictionary element. The raw trigger and object flags still use Windows 2.209 offsets.
#ifdef GEODE_IS_WINDOWS
    {
        std::ofstream tf(std::string(DATA_DIR) + "/areatargets.txt", std::ios::trunc);
        tf << "# T trig index | A i uids | D i parent:kids ...\n";
        for (auto* obj : CCArrayExt<GameObject*>(l->m_objects)) {
            if (!obj || obj->m_objectID < 3006 || obj->m_objectID > 3010) continue;
            // the trigger's key into the layer's (key -> index, count) map: GJBaseGameLayer's FUN_140330110 builds it as ((+0x739) + ((+0x738) + 10) * 10) * 1000000 + target group (+0x5c8)
            char* ob = reinterpret_cast<char*>(obj);
            const unsigned key = ((unsigned)(unsigned char)ob[0x739] + ((unsigned)(unsigned char)ob[0x738] + 10u) * 10u) * 1000000u + (unsigned)*reinterpret_cast<int*>(ob + 0x5c8);
            tf << "T " << obj->m_uniqueID << " " << key << " " << obj->m_objectID << "\n";
        }
        // GD Win 2.2091: m_targetGroups at +0x1060; keep the unsigned key and the dump's row limit.
        size_t mapRows = 0;
        for (const auto& [key, range] : l->m_targetGroups) {
            if (mapRows++ == 100000) break;
            tf << "M " << static_cast<unsigned>(key) << " " << range.first << " " << range.second << "\n";
        }
        {   // the three bytes of an object that processAreaMoveGroupAction / moveAreaObject read: +0x2c8 (an x displacement is dropped), +0x520 (a child is not moved), +0x305 (the section range is skipped)
            std::string lx = "X", lk = "K", lp = "P";
            for (auto* obj : CCArrayExt<GameObject*>(l->m_objects)) {
                if (!obj) continue;
                const char* ob = reinterpret_cast<const char*>(obj);
                if (ob[0x2c8]) lx += " " + std::to_string(obj->m_uniqueID);
                if (ob[0x520]) lk += " " + std::to_string(obj->m_uniqueID);
                if (ob[0x305]) lp += " " + std::to_string(obj->m_uniqueID);
            }
            tf << lx << "\n" << lk << "\n" << lp << "\n";
        }
        auto* arr = l->m_targetGroupsArray;
        tf << "# targetGroupsArray " << (arr ? (int)arr->count() : -1) << " elements\n";
        for (unsigned i = 0; arr && i < arr->count(); ++i) {
            cocos2d::CCObject* o = arr->objectAtIndex(i);
            if (auto* a = geode::cast::typeinfo_cast<cocos2d::CCArray*>(o)) {
                tf << "A " << i;
                for (unsigned k = 0; k < a->count(); ++k)
                    if (auto* g = static_cast<GameObject*>(a->objectAtIndex(k))) tf << " " << g->m_uniqueID;
                tf << "\n";
            } else if (auto* d = geode::cast::typeinfo_cast<cocos2d::CCDictionary*>(o)) {
                tf << "D " << i;
                if (auto* keys = d->allKeys()) {
                    for (unsigned q = 0; q < keys->count(); ++q) {
                        auto* ki = geode::cast::typeinfo_cast<cocos2d::CCInteger*>(keys->objectAtIndex(q));
                        if (!ki) continue;
                        const int key = ki->getValue();
                        tf << " " << key << ":";
                        auto* kids = geode::cast::typeinfo_cast<cocos2d::CCArray*>(d->objectForKey(key));
                        if (kids)
                            for (unsigned k = 0; k < kids->count(); ++k) {
                                if (auto* g = static_cast<GameObject*>(kids->objectAtIndex(k))) tf << (k ? "," : "") << g->m_uniqueID;
                            }
                    }
                }
                tf << "\n";
            } else {
                tf << "? " << i << "\n";
            }
        }
    }
#endif
}

// ---- levelflags.txt: the 2.2 changes flag of the level and of its players -------------
// GJBaseGameLayer::resetLevelVariables is what puts the layer's byte and, from it, the players' PlayerObject::m_enable22Changes (+0xc4d in 2.209) in, so the file
// is written after a reset has returned: before the first one every byte read here is still the 0 it was constructed with (seen in the game: a level with
// kA40=0 had 1 on both players while a file written from inside the reset hook, ahead of the reset, said 0).
// The player's value is what ringJump tests before a spawn orb spends the press (dp --hsp22); it is not the level's flag (the official lv22 is forced).
// Its own file and not a line of levelsettings.txt, which dp hashes into the input signature; dp reads it only by --levelflags, which the loop names on
// every call while the file is good (repair.hpp baseArgs).
// spawnGroupBySource is the layer's own byte, which GJBaseGameLayer::spawnGroup (2.2091 RVA 0x3223fb) tests: with it set, the stamp that stops a group
// being spawned twice in a tick also holds the Spawn trigger that asks. dp's trigger shadow takes that line from the same argument.
// g_levelFlagsWritten: the file on disk is known to describe the layer that was last reset -- read back, it holds that layer's values. Cleared when a
// layer is built and while the file is being replaced, and left cleared when the replacement fails. The solver is given the file only while it is set
// (repair.hpp baseArgs), so an older layer's values never stand in; a solve started from inside a layer's first reset waits for it (repair.hpp spawn).
inline std::atomic<bool> g_levelFlagsWritten{false};
inline bool g_layerWasReset = false;   // a reset of this layer has returned (cleared when a layer is built; main thread only)
inline std::string levelFlagsOnDisk(const std::string& path) {
    std::ostringstream s;
    if (std::ifstream in(path); in) s << in.rdbuf();
    return s.str();
}
inline void writeLevelFlags(GJBaseGameLayer* l) {
    const int ls22 = l->m_levelSettings ? (l->m_levelSettings->m_enable22Changes ? 1 : 0) : -1;
    const int p22a = l->m_player1 ? (l->m_player1->m_enable22Changes ? 1 : 0) : -1;
    const int p22b = l->m_player2 ? (l->m_player2->m_enable22Changes ? 1 : 0) : -1;
    std::ostringstream body;
    body << "enable22Changes=" << ls22 << "\nplayer1Enable22Changes=" << p22a << "\nplayer2Enable22Changes=" << p22b
         << "\nspawnGroupBySource=" << (l->m_enable22Changes ? 1 : 0) << "\n";
    // Rewritten only when the contents change: dp's trigger shadow takes the file's size and write time as part of what it was built from.
    const std::string path = std::string(DATA_DIR) + "/levelflags.txt";
    if (levelFlagsOnDisk(path) != body.str()) {
        g_levelFlagsWritten = false;
        std::ofstream(path, std::ios::trunc) << body.str();   // (the temporary is closed, and so flushed, at the end of this statement)
        if (levelFlagsOnDisk(path) != body.str()) {
            std::error_code ec;
            std::filesystem::remove(path, ec);
            writeResult(std::string("levelflags: WRITE FAILED - the file does not hold this layer's values and is not given to the solver")
                        + (ec ? " (it could not be removed either)" : ""));
            return;
        }
        log::info("levelflags: enable22Changes={} player1={} player2={} spawnGroupBySource={}", ls22, p22a, p22b, (int)l->m_enable22Changes);
    }
    g_levelFlagsWritten = true;
}

// Extract orb POIs etc. from the level's live memory (m_objects).
// No parser needed: the real coordinates, with rotation, scale and placement
// already resolved, can be used as-is.
inline void buildPois(GJBaseGameLayer* l, bool obbNoLatch = false, bool areaTargets = false) {
    g_pois.clear();
    g_hazards.clear();
    g_solids.clear();
    g_coins.clear();
    g_hasRotGameplay = false;
    if (!l || !l->m_objects) return;
    for (auto* obj : CCArrayExt<GameObject*>(l->m_objects)) {
        if (!obj) continue;
        // Coin extraction (142=secret, 1329=user)
        if (obj->m_objectID == 142 || obj->m_objectID == 1329) {
            auto p = obj->getPosition();
            // The rect is the bounding box, so for a turned coin this is an over-estimate --
            // the safe side for a "missed" verdict, which must never come early.
            const float hw = obj->getObjectRect().size.width * 0.5f;
            g_coins.push_back({p.x, p.y, obj->m_objectID, false, obj->m_uniqueID, hw});
            // ...and whether GD has it switched OFF at load. A disabled coin is
            // not credited however close the player passes (measured on the rig
            // calib_coingate), so a route planned for one that is disabled is a
            // route the game refuses without saying why -- and the model reads
            // no initial disabled state from the level at all.
            {
                char cb[160];
                snprintf(cb, sizeof(cb),
                         "coinstate: uid=%d id=%d at (%.1f,%.1f) disabled=%d tempdisabled=%d",
                         obj->m_uniqueID, obj->m_objectID, p.x, p.y,
                         obj->m_isGroupDisabled ? 1 : 0,
                         obj->m_isGroupDisabledTemp ? 1 : 0);
                writeResult(cb);
            }
        }
        if (obj->m_objectID == 2900) g_hasRotGameplay = true;   // see the flag
        // Hazard/solid extraction (for the clearance table + diagnostics)
        if (obj->m_objectType == GameObjectType::Hazard) {
            auto p = obj->getPosition();
            g_hazards.push_back({p.x, p.y, obj->m_objectID});
        } else if (obj->m_objectType == GameObjectType::Solid) {
            auto p = obj->getPosition();
            g_solids.push_back({p.x, p.y, obj->m_objectID});
        }
        // Observation targets for moving gates (cfg `gatetrace`). A full scan
        // every tick is expensive, so at entry pick up only the grouped solids
        // inside the window.
        // Hazards are included too (2026-08-10). Moving spikes hurt more than
        // moving gates: what was killing at x=24,843 in lv20 was spike uid 13495
        // of group 37, which never showed up in this window while it looked at
        // Solid only.
        if (g_gateTrace && obj->m_groupCount > 0
            && (obj->m_objectType == GameObjectType::Solid
                || obj->m_objectType == GameObjectType::Hazard)) {
            auto p = obj->getPosition();
            if (p.x >= g_gateX0 && p.x <= g_gateX1) g_gateObjs.push_back(obj);
        }
        switch (obj->m_objectType) {
            case GameObjectType::YellowJumpRing:
            case GameObjectType::PinkJumpRing:
            case GameObjectType::GravityRing:
            case GameObjectType::GreenRing:
            case GameObjectType::RedJumpRing:
            case GameObjectType::CustomRing:
            case GameObjectType::DashRing:
            case GameObjectType::GravityDashRing:
            case GameObjectType::DropRing:
            case GameObjectType::SpiderOrb:
            case GameObjectType::TeleportOrb: {
                auto p = obj->getPosition();
                bool dash = (obj->m_objectType == GameObjectType::DashRing
                          || obj->m_objectType == GameObjectType::GravityDashRing);
                g_pois.push_back({p.x, p.y, obj->m_objectID, dash});
                break;
            }
            default:
                break;
        }
    }
    std::sort(g_pois.begin(), g_pois.end(),
        [](const Poi& a, const Poi& b) { return a.x < b.x; });
    auto byX = [](const Obj& a, const Obj& b) { return a.x < b.x; };
    std::sort(g_hazards.begin(), g_hazards.end(), byX);
    std::sort(g_solids.begin(), g_solids.end(), byX);
    // x, then y: the same order dp's loader gives L.coins, because cfg `coinroute` hands the
    // search a bitmask indexed by it (AnchorRow::coins). x alone would leave a tie unordered.
    std::sort(g_coins.begin(), g_coins.end(), [](const Poi& a, const Poi& b) {
        return a.x < b.x || (a.x == b.x && a.y < b.y);
    });
    g_coinPickupTick.assign(g_coins.size(), -1);
    g_coinGdTick.assign(g_coins.size(), -1);
    g_coinBest = 0;
    g_coinGdUnmatched = 0;
    // g_coinMoveX: the coins' groups, then every Move (901) that is not spawn-fired and targets one.
    g_coinMoveX.assign(g_coins.size(), -1e9f);
    g_coinObjs.assign(g_coins.size(), nullptr);
    g_coinPosLog.assign(g_coins.size(), {});
    if (!g_coins.empty()) {
        std::vector<std::vector<int>> coinGroups(g_coins.size());
        for (auto* obj : CCArrayExt<GameObject*>(l->m_objects)) {
            if (!obj || (obj->m_objectID != 142 && obj->m_objectID != 1329)) continue;
            for (size_t i = 0; i < g_coins.size(); ++i)
                if (g_coins[i].uid == obj->m_uniqueID) g_coinObjs[i] = obj;
            if (obj->m_groupCount <= 0 || !obj->m_groups) continue;
            for (size_t i = 0; i < g_coins.size(); ++i)
                if (g_coins[i].uid == obj->m_uniqueID) {
                    const int ng = std::min((int)obj->m_groupCount, 10);
                    for (int k = 0; k < ng; ++k) coinGroups[i].push_back((int)(*obj->m_groups)[k]);
                }
        }
        for (auto* obj : CCArrayExt<GameObject*>(l->m_objects)) {
            if (!obj || obj->m_objectID != 901) continue;
            auto* e = geode::cast::typeinfo_cast<EffectGameObject*>(obj);
            if (!e || e->m_targetGroupID <= 0 || e->m_isSpawnTriggered) continue;
            for (size_t i = 0; i < g_coins.size(); ++i)
                for (const int g : coinGroups[i])
                    if (g == e->m_targetGroupID)
                        g_coinMoveX[i] = std::max(g_coinMoveX[i], obj->getPositionX());
        }
        for (size_t i = 0; i < g_coins.size(); ++i)
            if (g_coinMoveX[i] > -1e8f) {
                char mb[128];
                snprintf(mb, sizeof(mb), "coinmove: coin %zu uid=%d is moved by a Move up to x=%.0f",
                         i, g_coins[i].uid, (double)g_coinMoveX[i]);
                writeResult(mb);
            }
    }
    g_levelMaxX = 0;
    g_endTriggers = 0;
    for (auto* obj : CCArrayExt<GameObject*>(l->m_objects)) {
        if (!obj) continue;
        g_levelMaxX = std::max(g_levelMaxX, obj->getPositionX());
        if (obj->m_objectID == 3600) ++g_endTriggers;
    }
    g_levelMaxX = std::max(g_levelMaxX, g_dropMaxX);
    if (g_endTriggers > 0) {
        char eb[128];
        snprintf(eb, sizeof(eb), "endtrigger: %d End trigger(s) (id 3600) in the level - GD can "
                 "finish it short of the end portal", g_endTriggers);
        writeResult(eb);
    }
    log::info("solver: levelMaxX={}", g_levelMaxX);
    g_goalX = (l->m_endPortal) ? l->m_endPortal->getPositionX() : 0.f;
    log::info("solver: goalX={} (endPortal), levelMaxX={}", g_goalX, g_levelMaxX);
    log::info("solver: {} orbs, {} hazards, {} solids, {} coins extracted",
        g_pois.size(), g_hazards.size(), g_solids.size(), g_coins.size());
    std::ofstream pf(std::string(DATA_DIR) + "/pois.txt", std::ios::trunc);
    for (auto& p : g_pois) pf << p.x << "," << p.y << "\n";
    // Dump of all objects (objects.txt): id, type, x, y (centre coordinates only)
    std::ofstream of(std::string(DATA_DIR) + "/objects.txt", std::ios::trunc);
    for (auto* obj : CCArrayExt<GameObject*>(l->m_objects)) {
        if (!obj) continue;
        auto p = obj->getPosition();
        of << obj->m_objectID << "," << (int)obj->m_objectType
           << "," << p.x << "," << p.y << "\n";
    }
    {
        // Made once: for this file and for the solve that starts in the same reset (g_objRectsText). The file is
        // opened in text mode, as the stream write was, so the LF ends become CRLF exactly as before.
        g_objRectsText = objRectsText(l);
        g_objRectsLayer = l;
        std::ofstream rf(std::string(DATA_DIR) + "/objrects.txt", std::ios::trunc);
        rf.write(g_objRectsText.data(), (std::streamsize)g_objRectsText.size());
    }
    // ---- obb.txt: GD's own oriented hitboxes ---------------------------------
    // Activation of rotated objects can be explained neither by the bounding box
    // nor by a real-size SAT, so emit the 4 corners of GD's OBB2D as-is (this
    // settles the shape). Objects whose rotation is a multiple of 90 degrees
    // coincide with the bounding box and are not emitted
    {
        std::ofstream bf(std::string(DATA_DIR) + "/obb.txt", std::ios::trunc);
        bf.precision(g_exportDigits);   // cfg exportdigits
        // oob = m_shouldUseOuterOb. A column so that this is not guessed.
        // The hazard test is a dedicated loop in checkCollisions (win 0x2137f0),
        // two-stage: "passes the AABB, and if m_shouldUseOuterOb is set, OBB vs
        // OBB SAT". Objects without the flag kill on the AABB alone, so applying
        // an OBB there makes the model fail to kill. Which one it is can only be
        // learned from the real object.
        bf << "uid,id,type,cx,cy,rot,x0,y0,x1,y1,x2,y2,x3,y3,oob\n";
        long long n = 0;
        for (auto* obj : CCArrayExt<GameObject*>(l->m_objects)) {
            if (!obj) continue;
            const float rot = obj->getRotation();
            const float m = std::fabs(std::fmod(rot, 90.f));
            if (m < 0.5f || m > 89.5f) continue;
            // getOrientedBox() is not a read. When the box is missing or dirty it sets the rect latch
            // (m_shouldUseOuterOb, 0x1a153c), builds the box (OBB2D::create, retained) and recomputes
            // the cached rect through the latch, and the latch is cleared only when an object is added
            // to a layer. So every rotated object of a session that ran this export collided as a
            // latched one, and GD itself latches only the ones a transform action touches: a saw on
            // SubZero 4002 killed 7 ticks later with this export than without it. cfg obbnolatch
            // puts back what the call changed and writes the latch as it was before the call.
            OBB2D* const box0 = obj->m_orientedBox;
            const bool latch0 = obj->m_shouldUseOuterOb;
            const bool boxDirty0 = obj->m_isOrientedBoxDirty;
            const bool rectDirty0 = obj->m_isObjectRectDirty;
            const cocos2d::CCRect rect0 = obj->m_objectRect;
            auto* ob = obj->getOrientedBox();
            if (ob) {
                auto p = obj->getPosition();
                bf << obj->m_uniqueID << "," << obj->m_objectID << ","
                   << (int)obj->m_objectType << "," << p.x << "," << p.y << ","
                   << rot;
                for (int i = 0; i < 4; ++i)
                    bf << "," << ob->m_corners[i].x << "," << ob->m_corners[i].y;
                bf << "," << ((obbNoLatch ? latch0 : obj->m_shouldUseOuterOb) ? 1 : 0) << "\n";
                ++n;
            }
            if (obbNoLatch) {
                obj->m_shouldUseOuterOb = latch0;
                obj->m_isOrientedBoxDirty = boxDirty0;
                obj->m_isObjectRectDirty = rectDirty0;
                obj->m_objectRect = rect0;
                if (!box0 && obj->m_orientedBox) {
                    obj->m_orientedBox->release();
                    obj->m_orientedBox = nullptr;
                }
            }
        }
        log::info("obb: {} rotated objects", n);
    }
    // ---- forceblocks.txt: the force block's own settings ---------------------
    // ForceBlockGameObject (2069, and 3645 which is the same class) carries the
    // push as MEMBERS, and the model had none of them. It ended up with a table
    // keyed on m_uniqueID for the strength and two unrelated special cases for
    // the shape: a flat push for 2069, a linear ramp for 3645. Reading
    // ForceBlockGameObject::calculateForceToTarget (win 0x4c1ec0) they are one
    // formula:
    //     radius    = m_objectRadius > 0 ? m_objectRadius * max(m_scaleX, m_scaleY)
    //                                    : max(rect.w, rect.h) * k
    //     magnitude = m_forceRange ? lerp(m_minForce, m_maxForce, clamp01(t))
    //                              : m_force
    //     angle     = m_relativeForce ? atan2(target - self)   <- why it takes a
    //                                 : from the object's own rotation   target
    // So "the strength is per-instance and there is no scale law" was right about
    // the conclusion and wrong about the reason: it is m_force. And what looked
    // like a per-uid AND per-mode strength (uid17701 measured 0.172 as a ship and
    // 0.330 as a robot) is a magnitude that falls off with distance, sampled
    // wherever the player happened to pass -- 17701 is 154x117, so a ship and a
    // robot cross it at different heights and read different values off the same
    // ramp. The ramp the model already fitted for 3645 IS this lerp; the "no
    // position-linear ramp" concluded for 2069 was looked for across 10 px of a
    // 30 px box, which is where an m_forceRange=0 instance and a ramp too shallow
    // to see look the same.
    // NOTHING READS THIS YET. The dump is the measurement, and the values decide
    // what the formula should be before any of it reaches the model.
    {
        std::ofstream ff(std::string(DATA_DIR) + "/forceblocks.txt",
                         std::ios::trunc);
        ff << "uid,id,type,cx,cy,rot,scalex,scaley,radius,rectw,recth,"
              "force,minforce,maxforce,relative,range,forceid\n";
        long long n = 0;
        for (auto* obj : CCArrayExt<GameObject*>(l->m_objects)) {
            auto* fb = geode::cast::typeinfo_cast<ForceBlockGameObject*>(obj);
            if (!fb) continue;
            const auto p = fb->getPosition();
            const auto r = fb->getObjectRect();
            ff << fb->m_uniqueID << "," << fb->m_objectID << ","
               << (int)fb->m_objectType << "," << p.x << "," << p.y << ","
               << fb->getRotation() << "," << fb->m_scaleX << ","
               << fb->m_scaleY << "," << fb->m_objectRadius << ","
               << r.size.width << "," << r.size.height << ","
               << fb->m_force << "," << fb->m_minForce << ","
               << fb->m_maxForce << "," << (fb->m_relativeForce ? 1 : 0) << ","
               << (fb->m_forceRange ? 1 : 0) << "," << fb->m_forceID << "\n";
            ++n;
        }
        log::info("forceblocks: {} force blocks", n);
    }
    // ---- triggers.txt / objgroups.txt: the trigger mapping -------------------
    // grouptrace only emits "what was where and when". A touch-trigger gate does
    // not move until the player enters its box and so never shows in the
    // recording (a self-confirmation loop), so emit the relation "entering this
    // box releases the constraint on this set of uids".
    // The semantics are emitted too (added 2026-08-09). Previously the stance
    // was "do not implement easing/duration/move; leave verification of the
    // effect to the GD replay", but that was the real cause of the wall at
    // x=28,867 in lv20: of the 6 objects blocking the player's box, 5 had NOT A
    // SINGLE ROW in grouptrace, and the model, seeing the gate still closed,
    // wiped out the frontier in 7 ticks (maxAlive=12, capHits=0 = full
    // enumeration, all dead). GD flies 131px through the same spot.
    // The recording cannot be taken because of the self-confirmation loop: the
    // only way to record the gate opening is to reach it, and a model that sees
    // a closed gate cannot make a plan that reaches it.
    //
    // But 285 of the 292 triggers in lv20 are autonomous (touch=0/spawn=0) and
    // their effect is fully determined by the level data alone (of 62 Moves,
    // only 4 are touch). The culprit of the wall is one of them:
    //   uid=15728 id=901 cx=28545 target=40 dur=0.400185 oy=-105
    // The total displacement of uid 15929, the only one with a real recording,
    // matches at -104.975, and the 93 ticks it took roughly matches dur*240
    // (= GD 2.2 physics steps per second) = 96.
    //
    // Linear is NOT enough, though: matching the same recording against linear
    // interpolation deviates up to 12.4px midway, with residuals antisymmetric,
    // +11 at f=0.25 / -12 at f=0.75 = ease in-out. So the easing kind and rate
    // are emitted. lockToPlayer is emitted too (when set, the movement follows
    // the player, so it cannot be expressed as a static composition = a marker
    // to hand over to the recording side).
    // The activation condition was measured as "a plain overlap of the player's
    // hitbox and the trigger rect" (press / x crossing are irrelevant)
    {
        std::ofstream tf(std::string(DATA_DIR) + "/triggers.txt", std::ios::trunc);
        tf << "uid,id,cx,cy,w,h,target,center,touch,spawn,dur,ox,oy,"
              "ease,erate,lockx,locky,grav,gravmod,"
              // [2026-09-01] Appended, never inserted: a reader that stops at
              // gravmod keeps working, and the model does (nothing reads these
              // yet -- 008/009 do).
              // deg: the Rotate trigger's angle (id 1346). The one thing the
              // dump was missing to close the Rotate+Move composition; without
              // it the rotation has to be inferred from the recording.
              // t360/lockrot: [2026-09-01, second pass] deg ALONE IS NOT THE
              // ANGLE. m_rotationDegrees is only the remainder: whole turns
              // live in m_times360, and a Rotate that turns a group by two full
              // revolutions dumps deg=0. Measured on lv21 uid14789 -- deg=0,
              // while its group's uid15367 is recorded turning from +90 to
              // -629.997, i.e. -720 degrees. Eight of lv21's eighty Rotates are
              // this shape, and they are ALL THREE of the rotates whose group
              // also gets moved, so every subject that could test the
              // composition was uncomputable from the dump. The total is
              // m_times360 * 360 + m_rotationDegrees.
              // m_lockObjectRotation says whether each object's own rotation
              // follows the orbit, which decides its hitbox, not its centre.
              // ord/chan: the 2.2 trigger queue's ordering value and channel
              // (m_ordValue / m_channelValue). The queue's own build order is
              // NOT dumped -- setupLevelStart is not read yet -- so the
              // hypothesis 008/009 start from is "editor order = uid order",
              // and these two columns are what will confirm or refute it.
              // sord/sordd: the spawn ordering pair, same family.
              "deg,ord,chan,sord,sordd,t360,lockrot,"
              // [2026-09-04] Appended, never inserted, same rule as above: a
              // reader that stops at lockrot keeps working and every existing
              // dump stays valid.
              // sdelay: THE SPAWN TRIGGER'S DELAY (SpawnTriggerGameObject::
              // m_spawnDelay, key 63; see the writer). The `dur` column is m_duration, which a Spawn does not
              // use -- lv22's 141 spawns all read dur=0.5 because that is the
              // constructor's default, and the delay that actually schedules
              // the chain was not dumped at all. GD fires the chain
              // ceil(delay * 240) ticks later (0 = the same tick).
              // mvtgt/mvaxis/tmodctr/dirsnap/dirdist/dynmode: MOVE-TO. A Move
              // with m_useMoveTarget does not apply ox,oy at all -- it samples
              // getRealPosition(B) - getRealPosition(A) once, at the tick it
              // fires, so its offset depends on where the groups were by then.
              // lv22's uid18093 is one, and its displacement subtracts the
              // group's own accumulated travel (its source marker uid18094 is
              // itself a member of the group it moves). No static column can
              // express that; these say when to compute it.
              // silent: m_isSilent, which suppresses the trigger's effect.
              // What is still MISSING is the Stop trigger's mode (stop /
              // pause / resume). It is not a named member in the bindings --
              // the disassembly finds the flag on the COMMAND (cmd+0x72), not
              // on the trigger -- so lv22's twelve Stops are dumped without
              // saying which of the three they are.
              "sdelay,mvtgt,mvaxis,tmodctr,dirsnap,dirdist,dynmode,silent,togon,"
              // [2026-09-16] remap: a Spawn's (1268) group remap, property 442
              // (SpawnTriggerGameObject::m_remapObjects). A spawned trigger
              // acts on the REMAPPED group, not the one it names, so a chain
              // walked without this moves the template's group and misses the
              // real one. lv22's touch box uid17771 spawns group 493, whose
              // Moves target group 100 (six decorations) -- remapped to 508,
              // the block row the ball stands on. The level strings of lv1-22
              // hold 45 remaps, all in lv22. Written as the four raw ints of
              // each ChanceObject joined by ':' and entries by ';' ("-" when
              // empty), because which field holds the source and which the
              // target is checked against the level string, not assumed from
              // the member names.
              // [2026-09-20] THE ITEM COUNTERS, appended for the coin gates.
              // Four of the corpus' 66 coins are behind one: lv21's third waits
              // for ten id-1840 pickups (an Instant Count at target 10 spawns
              // the Move that brings it into reach), lv22's first waits for a
              // Count, and lv22's third for an Item Compare fed by a Touch. None
              // of that is visible in the columns above -- a Count trigger looks
              // like any other spawn with a target group -- so the search saw the
              // chain but never what opens it.
              //   item/item2: m_itemID / m_itemID2 (properties 80 / 95)
              //   count:      CountTriggerGameObject::m_pickupCount (77), the
              //               target the counter is compared against
              //   subcount:   m_subtractCount (78), a pickup that counts down
              //   actgrp:     m_activateGroup (56) for EVERY id, not just the
              //               Toggle the `togon` column above reports
              //   thold/ttog/tdual: the Touch trigger's mode (81 / 82 / 89),
              //               which decides whether a tap toggles or holds
              //   cmode:      CountTriggerGameObject::m_pickupTriggerMode (88),
              //               which of equals / larger / smaller the target is
              //               compared with. Exported rather than assumed: every
              //               Count in this corpus reads 0, and a rule written
              //               from that alone would be a guess about the other
              //               two.
              //   the ITEM COMPARE / ITEM EDIT block (id 3620 / 3619,
              //   ItemTriggerGameObject). lv22's third coin is behind one: a
              //   tap chain feeds it and it switches the coin's group on. Every
              //   field is exported rather than the two that look relevant,
              //   because which of them carries the comparison is exactly what
              //   is not known -- the names are the bindings' (properties
              //   476-486, 578/579), the meanings are to be read off the level
              //   this corpus already has.
              "remap,item,item2,count,subcount,actgrp,thold,ttog,tdual,cmode,"
              "i1mode,i2mode,tgtmode,mod1,mod2,res1,res2,res3,tol,rnd1,rnd2,"
              "sgn1,sgn2,"
              //   sponly:     a toggle ring's (1594, RingObject) m_isSpawnOnly
              //               (property 504): PlayerObject::ringJump SPAWNS its target
              //               group instead of toggling it (the second slot of the
              //               layer's +0x198 handler, taken when ring+0x741 is set).
              //               0 on everything that is not a RingObject.
              //   fyspd/fydel/fyoff/fymax: Follow Player Y's (1814) m_followYSpeed,
              //               m_followYDelay, m_followYOffset and m_followYMaxSpeed
              //               (properties 90 / 91 / 92 / 105). triggerObject hands the
              //               four to createPlayerFollowCommand (0x25cbf0), and
              //               processPlayerFollowActions (0x22ded0) moves every object of
              //               the target group toward player 1's y by a share of the gap
              //               each tick. Written on every row (the defaults where the
              //               row is not a 1814).
              //   lockcamx/lockcamy: a Move's m_lockToCameraX / m_lockToCameraY
              //               (properties 141 / 142): the group moves with the camera, as
              //               lockx/locky make it move with the player.
              //   events/evextra: an Event trigger's (EventLinkTrigger, 3604) m_eventIDs
              //               (property 430, ';'-separated GJGameEvent values, '-' on any other
              //               row) and m_extraID:m_extraID2 (447 / 525). Its crossing registers
              //               a listener (activateEventTrigger 0x232110); gameEventTriggered
              //               (0x231ff0) spawns the target group when one of the events happens.
              //   ctrobj: the uid of the object the game takes for m_centerGroupID, the way
              //               tryGetMainObject (0x224520) and processRotationActions (0x22b7f0)
              //               find it: the group's registered parent (m_parentGroupsDict, key 274)
              //               first, else the group's only member. -1 when neither exists (a Rotate
              //               then turns each object about itself), 0 with no centre group.
              //   movemodx/movemody: a Move's m_moveModX / m_moveModY (EffectGameObject): the multiplier on the player's (or camera's) step when the Move is locked
              //               to it -- 1 by default, but a level can set any value (a custom level's parallax thorns use -0.07: the group moves 7% of the player's
              //               step the other way). Written on every row; 1 where it is not set. Read by dp's lock machinery.
              //   tplayer:    a Touch trigger's m_touchPlayerMode (property 198: 0 both, 1 player 1, 2 player 2), the column after advp
              //   resetremap: a Spawn trigger's m_resetRemap (property 581: 1 = its own remap replaces the one it was called with), -1 on any other row; the
              //               last column, after tplayer. Read by dp's trigger shadow.
              //   advp:       an Advanced Follow trigger's (AdvancedFollowTriggerObject, 3016) own save string, GD's writing of the properties it parsed from the level:
              //               "key=value|key=value" over every key it writes (position and layer included), '-' on any other row. Which of those keys the trigger sets decides
              //               what it follows (138 = Target Player 1, 306 = X only, 307 = Y only, 71 = a group, 200 = Player 2, ...), and none of them is a column above.
              //               Read only by dp's Advanced Follow model; a dump without the column leaves it with nothing to act on.
              "sponly,fyspd,fydel,fyoff,fymax,lockcamx,lockcamy,events,evextra,ctrobj,movemodx,movemody,advp,tplayer,resetremap,srange\n";
        // uid → groups it belongs to. One object can belong to several groups,
        // so the mapping is many-to-many
        std::ofstream gf(std::string(DATA_DIR) + "/objgroups.txt", std::ios::trunc);
        gf << "uid,groups\n";
        // ...and the PICKUPS, which are what a Count trigger is waiting for.
        // A collectible carries an item id but no target group, so the trigger
        // filter below drops it -- and it must not be written into triggers.txt
        // instead: dp's chain walk treats every uid in that file as a trigger
        // (the 2899/2900 pair cost lv22 a touch chain that way, see the note
        // there), so this family gets its own file as they did.
        std::ofstream itf(std::string(DATA_DIR) + "/items.txt", std::ios::trunc);
        itf << "uid,id,cx,cy,w,h,item,points,pickup,toggle,subcount\n";
        long long nItem = 0;
        // Is m_isGroupDisabled the byte toggleGroup writes (+0x28e, 0x223cbc)? The
        // bindings carry no offsets, and grouptrace's `on` column reads this field,
        // so whether `on` can witness a toggle depends on the answer. Read off a
        // live object rather than inferred from the member order. Logged once.
        for (auto* obj : CCArrayExt<GameObject*>(l->m_objects)) {
            if (!obj) continue;
            log::info("offsets: GameObject::m_isGroupDisabled=+{:#x} "
                      "m_isGroupDisabledTemp=+{:#x}",
                      (size_t)(reinterpret_cast<char const*>(&obj->m_isGroupDisabled)
                               - reinterpret_cast<char const*>(obj)),
                      (size_t)(reinterpret_cast<char const*>(&obj->m_isGroupDisabledTemp)
                               - reinterpret_cast<char const*>(obj)));
            break;
        }
        long long nTrig = 0, nGrp = 0;
        bool hasOrderedSpawn = false;
        std::array<bool, 10000> seenGroup{};
        for (auto* obj : CCArrayExt<GameObject*>(l->m_objects)) {
            if (!obj) continue;
            if (obj->m_groupCount > 0 && obj->m_groups) {
                gf << obj->m_uniqueID;
                const int ng = std::min((int)obj->m_groupCount, 10);
                for (int i = 0; i < ng; ++i) {
                    const int group = (*obj->m_groups)[i];
                    gf << " " << group;
                    if (group >= 0 && group < (int)seenGroup.size()) seenGroup[group] = true;
                }
                gf << "\n";
                ++nGrp;
            }
            auto* e = geode::cast::typeinfo_cast<EffectGameObject*>(obj);
            // TRIED (2026-08-13): "also emit triggers without a target". The
            // reading was that gravity-changing triggers act on the player, not
            // on a group, and so were dropped by target==0. Could NOT tell them
            // apart: `m_gravityValue` defaults to 1.0 on every EffectGameObject,
            // so it is no criterion, and the row count just swelled from 291 to
            // 1,395. lv22 has no id 2066 (the 2.2 gravity trigger) either.
            // Next: hook `GJBaseGameLayer::flipGravity` (win 0x212b00) and look
            // directly at "who called it" (that settled the rotation sign in one
            // shot).
            // TRIED AND REVERTED (2026-09-01): letting the rotation-gameplay
            // pair (2899/2900) through this filter, so that 009 could read
            // their channel and ordering. They have no target group, so all
            // thirty of lv22's were being dropped -- but putting them in
            // triggers.txt is NOT inert. dp's chain walks resolve a uid by
            // asking whether it is a KNOWN TRIGGER (trig.find) and otherwise
            // treat it as a moved object, so thirty new keys turned thirty
            // objects into triggers, one touch chain came out empty, and lv22
            // went 153 touch triggers to 152 -- quick_regress FAILED (tracked
            // 16,886 -> 16,666). The family gets its own file below instead,
            // which leaves this one byte-identical.
            if (e && e->m_targetGroupID == 0
                && (e->m_collectibleIsPickupItem || e->m_itemID != 0)) {
                auto ir = obj->getObjectRect();
                itf << obj->m_uniqueID << "," << obj->m_objectID << ","
                    << (ir.origin.x + ir.size.width * 0.5f) << ","
                    << (ir.origin.y + ir.size.height * 0.5f) << ","
                    << ir.size.width << "," << ir.size.height << ","
                    << e->m_itemID << "," << e->m_collectiblePoints << ","
                    << (e->m_collectibleIsPickupItem ? 1 : 0) << ","
                    << (e->m_collectibleIsToggleTrigger ? 1 : 0) << ","
                    << (e->m_subtractCount ? 1 : 0) << "\n";
                ++nItem;
            }
            if (!e || e->m_targetGroupID == 0) continue;
            auto tr = obj->getObjectRect();
            // A Spawn's delay is SpawnTriggerGameObject::m_spawnDelay (property 63, +0x780), the float
            // SpawnTriggerGameObject::triggerObject (2.2091 RVA 0x65a240) schedules the group by (plus a draw within
            // m_delayRange, property 556, dumped as srange). EffectGameObject::m_spawnTriggerDelay is another
            // field: it read 0 on every Spawn of the cov126 kits (14,736 rows; the level strings give 5,726 of
            // them a delay) and on all 141 of lv22's (34 with one).
            auto* spawn = geode::cast::typeinfo_cast<SpawnTriggerGameObject*>(obj);
            if (spawn && spawn->m_spawnOrdered) hasOrderedSpawn = true;
            const float sdelay = spawn ? spawn->m_spawnDelay : e->m_spawnTriggerDelay;
            const float srange = spawn ? spawn->m_delayRange : 0.f;
            const int oldPrecision = (int)tf.precision();
            const int delayPrecision = srange != 0.f ? std::numeric_limits<float>::max_digits10 : oldPrecision;
            tf << obj->m_uniqueID << "," << obj->m_objectID << ","
               << (tr.origin.x + tr.size.width * 0.5f) << ","
               << (tr.origin.y + tr.size.height * 0.5f) << ","
               << tr.size.width << "," << tr.size.height << ","
               << e->m_targetGroupID << "," << e->m_centerGroupID << ","
               << (e->m_isTouchTriggered ? 1 : 0) << ","
               << (e->m_isSpawnTriggered ? 1 : 0) << ","
               << e->m_duration << "," << e->m_moveOffset.x << ","
               << e->m_moveOffset.y << ","
               // easing is emitted as the raw integer (GD's EasingType: 0=None,
               // 1=EaseInOut, 2=EaseIn, 3=EaseOut, 4-6=Elastic*, 7-9=Bounce*,
               // 10-12=Exp*, 13-15=Sine*, 16-18=Back*). The curve is identified
               // by matching against real recordings, so pass it through
               // uninterpreted here.
               << (int)e->m_easingType << "," << e->m_easingRate << ","
               << (e->m_lockToPlayerX ? 1 : 0) << ","
               << (e->m_lockToPlayerY ? 1 : 0) << ","
               // Values of triggers that change the player's gravity (the
               // columns are at the end, so old readers keep working)
               << e->m_gravityValue << "," << e->m_gravityMod << ","
               << e->m_rotationDegrees << "," << e->m_ordValue << ","
               << e->m_channelValue << "," << e->m_spawnOrder << ","
               << (e->m_spawnOrdered ? 1 : 0) << ","
               << e->m_times360 << ","
               << (e->m_lockObjectRotation ? 1 : 0) << ","
               << std::setprecision(delayPrecision) << sdelay << std::setprecision(oldPrecision) << ","
               << (e->m_useMoveTarget ? 1 : 0) << ","
               << (int)e->m_moveTargetMode << ","
               << e->m_targetModCenterID << ","
               << (e->m_isDirectionFollowSnap360 ? 1 : 0) << ","
               << e->m_directionModeDistance << ","
               << (e->m_isDynamicMode ? 1 : 0) << ","
               << (e->m_isSilent ? 1 : 0) << ","
               // togon: a Toggle's (1049) m_activateGroup -- 1 turns its target
               // group ON, 0 turns it OFF; -1 on every other id. dp needs it to
               // tell which way a touched toggle moves a group's disabled state
               // (toggleGroup 0x223bc0: +0x28e = counter < 0), because a group
               // switched off makes the rotation queue consume its 2900s without
               // firing them (checkSpawnObjects 0x21aad8). Appended at the end:
               // loadTrigRows reads the first 26 columns by position and nothing
               // else parses this file.
               << (obj->m_objectID == 1049 ? (e->m_activateGroup ? 1 : 0) : -1) << ",";
            {
                std::string rm;
                if (spawn) {
                    for (auto const& c : spawn->m_remapObjects) {
                        if (!rm.empty()) rm += ";";
                        rm += std::to_string(c.m_groupID) + ":"
                            + std::to_string(c.m_oldGroupID) + ":"
                            + std::to_string(c.m_chance) + ":"
                            + std::to_string(c.m_unk00c);
                    }
                }
                tf << (rm.empty() ? std::string("-") : rm) << ",";
            }
            {
                // The item columns (see the header). m_pickupCount lives on the
                // Count subclass only, so it is -1 where the object is not one --
                // never 0, which is a legitimate target.
                int cnt = -1, cmode = -1;
                if (auto* c = geode::cast::typeinfo_cast<CountTriggerGameObject*>(obj)) {
                    cnt = c->m_pickupCount;
                    cmode = c->m_pickupTriggerMode;
                }
                tf << e->m_itemID << "," << e->m_itemID2 << "," << cnt << ","
                   << (e->m_subtractCount ? 1 : 0) << ","
                   << (e->m_activateGroup ? 1 : 0) << ","
                   << (e->m_touchHoldMode ? 1 : 0) << ","
                   << (int)e->m_touchToggleMode << ","
                   << (e->m_isDualMode ? 1 : 0) << "," << cmode;
                if (auto* it = geode::cast::typeinfo_cast<ItemTriggerGameObject*>(obj))
                    tf << "," << it->m_item1Mode << "," << it->m_item2Mode << ","
                       << it->m_targetItemMode << "," << it->m_mod1 << ","
                       << it->m_mod2 << "," << it->m_resultType1 << ","
                       << it->m_resultType2 << "," << it->m_resultType3 << ","
                       << it->m_tolerance << "," << it->m_roundType1 << ","
                       << it->m_roundType2 << "," << it->m_signType1 << ","
                       << it->m_signType2;
                else
                    tf << ",-1,-1,-1,0,0,-1,-1,-1,0,-1,-1,-1,-1";
                auto* ring = geode::cast::typeinfo_cast<RingObject*>(obj);
                tf << "," << ((ring && ring->m_isSpawnOnly) ? 1 : 0) << ","
                   << e->m_followYSpeed << "," << e->m_followYDelay << ","
                   << e->m_followYOffset << "," << e->m_followYMaxSpeed << ","
                   << (e->m_lockToCameraX ? 1 : 0) << "," << (e->m_lockToCameraY ? 1 : 0);
                {
                    std::string evs, evx = "0:0";
                    if (auto* ev = geode::cast::typeinfo_cast<EventLinkTrigger*>(obj)) {
                        for (const int id : ev->m_eventIDs) evs += (evs.empty() ? "" : ";") + std::to_string(id);
                        evx = std::to_string(ev->m_extraID) + ":" + std::to_string(ev->m_extraID2);
                    }
                    tf << "," << (evs.empty() ? "-" : evs) << "," << evx;
                }
                {
                    int ctr = 0;
                    if (e->m_centerGroupID > 0) {
                        ctr = -1;
                        GameObject* m = nullptr;
#if GEODE_COMP_GD_VERSION >= 22090
                        // 2.209: m_parentGroupsDict maps a group to the CCArray of the objects that are its parents (setGroupParent keeps
                        // the main one first). Read as an object it gave a uid taken out of whatever lay 0x39c bytes past the array, and
                        // where that page was not mapped the dump crashed the game.
                        if (l->m_parentGroupsDict)
                            if (auto* pa = static_cast<cocos2d::CCArray*>(l->m_parentGroupsDict->objectForKey(e->m_centerGroupID));
                                pa && pa->count() > 0)
                                m = static_cast<GameObject*>(pa->objectAtIndex(0));
#else
                        // 2.2081: the dictionary holds the parent object itself (measured: the dumps read this way carry real uids, and
                        // the same dump read as an array crashes in CCArray::count).
                        if (l->m_parentGroupsDict)
                            m = static_cast<GameObject*>(l->m_parentGroupsDict->objectForKey(e->m_centerGroupID));
#endif
                        if (!m)
                            if (auto* g = l->getGroup(e->m_centerGroupID); g && g->count() == 1)
                                m = static_cast<GameObject*>(g->objectAtIndex(0));
                        if (m) ctr = m->m_uniqueID;
                    }
                    std::string advp = "-";
                    if (auto* af = geode::cast::typeinfo_cast<AdvancedFollowTriggerObject*>(obj)) {
                        const LentGroups lent(obj, [](const std::string& s) { writeResult(s); });   // (GD reads ten words of m_groups: lend_groups.hpp)
                        const std::string ss = af->getSaveString(l);
                        advp.clear();
                        for (size_t p = 0; p < ss.size();) {
                            const size_t c1 = ss.find(',', p);
                            if (c1 == std::string::npos) break;
                            size_t c2 = ss.find(',', c1 + 1);
                            if (c2 == std::string::npos) c2 = ss.size();
                            if (!advp.empty()) advp += "|";
                            std::string val = ss.substr(c1 + 1, c2 - c1 - 1);
                            // Key 57 (the groups): GD's save string writes more than the object has -- the real groups at both ends and, between them, words that change from one flight to the next
                            // (666.32370.9457.27136.501.666 and 666.488.666 for the one trigger of c<custom>, whose m_groups holds 666), which put a different triggers.txt in every flight and so a different input signature in dp. The object's
                            // own groups (m_groupCount of them, as objgroups.txt reads them) are the value.
                            if (ss.compare(p, c1 - p, "57") == 0 && c1 - p == 2) {
                                val.clear();
                                for (int gi = 0; gi < std::min((int)obj->m_groupCount, 10); ++gi) val += (val.empty() ? "" : ".") + std::to_string((int)lent.words[gi]);
                                if (val.empty()) val = "-";
                            }
                            advp += ss.substr(p, c1 - p) + "=" + val;
                            p = c2 + 1;
                        }
                        if (advp.empty()) advp = "-";
                    }
                    // (a non-empty advp ends in '|': a reader that takes the rest of the line as advp then sees one more empty pair, not a changed value)
                    tf << "," << ctr << "," << e->m_moveModX << "," << e->m_moveModY << "," << advp << (advp != "-" ? "|" : "") << "," << (int)e->m_touchPlayerMode
                       << "," << (spawn ? (int)spawn->m_resetRemap : -1)
                       << "," << std::setprecision(delayPrecision) << srange << std::setprecision(oldPrecision) << "\n";
                }
            }
            ++nTrig;
        }
        for (const auto& gr : g_dropGroupRows) { gf << gr.first << ' ' << gr.second << "\n"; ++nGrp; }
        if (hasOrderedSpawn) {
            // GD Win 2.2091 sortGroups (0x32bf80) qsorts selected group arrays by int(getPosition().x).
            // Record the actual array order, including ties and groups reached through remaps.
            gf << std::setprecision(std::numeric_limits<float>::max_digits10);
            for (int group = 0; group < (int)seenGroup.size(); ++group) {
                if (!seenGroup[group]) continue;
                gf << "#spawnorder " << group;
                if (auto* objects = l->getGroup(group)) {
                    for (auto* obj : CCArrayExt<GameObject*>(objects)) {
                        if (!obj) break;
                        // spawnObjectsInOrder (0x3225fc..0x32263b) picks its X anchor before spawnObject checks m_isSpawnTriggered.
                        bool eligible = false;
                        if (obj->m_classType == GameObjectClassType::Effect) eligible = obj->isSpawnableTrigger();
                        else if (obj->m_objectID == 2065) {
                            if (auto* animated = geode::cast::typeinfo_cast<EnhancedGameObject*>(obj))
                                eligible = animated->m_animateOnTrigger;
                        }
                        if (eligible) gf << ' ' << obj->m_uniqueID << ' ' << obj->getPosition().x;
                    }
                }
                gf << '\n';
            }
        }
        log::info("triggers: {} triggers with a target, {} grouped objects, "
                  "{} pickups", nTrig, nGrp, nItem);
    }
    // ---- rotgameplay.txt: the 2.2 trigger queue's inputs ---------------------
    // 2900 (rotate gameplay) and 2899 carry no target group, so triggers.txt
    // cannot hold them (see the note at that filter -- putting them there
    // changes how dp's chain walks resolve a uid, and it cost lv22 a touch
    // trigger). A file of their own, the way levelsettings.txt is.
    //
    // What the queue needs (checkSpawnObjects, 0x21a8f0): the ACTIVE CHANNEL is
    // layer+0x33c and only rotateGameplay writes it, so each 2900 carries the
    // channel it switches to; each tick the game walks that one channel's array
    // from a per-channel counter and fires everything the player has passed.
    // chan is m_channelValue and ord is m_ordValue; the array's own build order
    // is NOT dumped (setupLevelStart is unread), which is the open question the
    // model has to answer from uid order or from a measurement.
    //
    // spx = m_spawnXPosition, dumped to settle whether the fire point is a
    // stored value or the object's own position: measured 0.000 on all thirty
    // of lv22's, while their cx spans 2,143..22,603, so it is the position.
    {
        std::ofstream rf(std::string(DATA_DIR) + "/rotgameplay.txt",
                         std::ios::trunc);
        // swarm/chanOnly/swch: the flag that gates a channel switch, the
        // "channel only" flag, and THE CHANNEL A 2900 SWITCHES TO.
        //
        // [2026-09-10] These were read raw at +0x754/+0x755/+0x758 because the
        // comment here said "this bindings version has neither m_changeChannel
        // nor m_targetChannelID". That was true of EffectGameObject, which is
        // what the cast below asks for, and FALSE of the class a 2900 actually
        // is: RotateGameplayGameObject declares m_changeChannel, m_channelOnly
        // and m_targetChannelID by name. The fields were missing from the base,
        // not from the bindings.
        //
        // Reading them off the base had one consequence, and it is visible in
        // the file: a 2899 is a GameOptionsTrigger, a DIFFERENT subclass that
        // has none of the three, so those offsets land outside it. Five of
        // lv22's ten 2899 rows came out 255/255/-1 and the other five came out
        // 1/0/1 -- the same three values on five objects sitting on five
        // different channels, which is what reading somebody else's memory
        // looks like rather than a field.
        //
        // Nothing downstream consumed it: every consumer is gated on either
        // `id == 2900` (step.hpp:390) or `rotIdx >= 0` (step.hpp:398,
        // cli.hpp:1825, frames.hpp:386), and rotIdx is -1 for a 2899 because
        // only id 2900 enters g_rotTrig (level_loader.hpp:1038). So this is
        // hygiene, not a behaviour fix -- but the numbers were in a file people
        // read, and one reader did take them for values.
        //
        // Asking for the derived type instead makes the distinction structural:
        // the cast fails for a 2899 and the row says "-", which is neither 0 nor
        // 255 and cannot be mistaken for either.
        rf << "uid,id,cx,cy,chan,ord,sord,sordd,spx,target,"
              "chanChanged,swarm,chanOnly,swch\n";
        long long n = 0;
        for (auto* obj : CCArrayExt<GameObject*>(l->m_objects)) {
            if (!obj || (obj->m_objectID != 2900 && obj->m_objectID != 2899))
                continue;
            auto* e = geode::cast::typeinfo_cast<EffectGameObject*>(obj);
            if (!e) continue;
            auto tr = obj->getObjectRect();
            rf << obj->m_uniqueID << "," << obj->m_objectID << ","
               << (tr.origin.x + tr.size.width * 0.5f) << ","
               << (tr.origin.y + tr.size.height * 0.5f) << ","
               << e->m_channelValue << "," << e->m_ordValue << ","
               << e->m_spawnOrder << "," << (e->m_spawnOrdered ? 1 : 0) << ","
               << e->m_spawnXPosition << "," << e->m_targetGroupID << ","
               << (e->m_channelChanged ? 1 : 0) << ",";
            if (auto* r = geode::cast::typeinfo_cast<RotateGameplayGameObject*>(obj))
                rf << (r->m_changeChannel ? 1 : 0) << ","
                   << (r->m_channelOnly ? 1 : 0) << ","
                   << r->m_targetChannelID << "\n";
            else
                // A 2899 has no such fields. "-" rather than a number: a 0 here
                // would read as "does not switch the channel", which is a claim
                // about a field that does not exist on this object.
                rf << "-,-,-\n";
            ++n;
        }
        if (n) log::info("rotgameplay: {} rotation-gameplay objects", n);
    }
    // ---- areas.txt: the area triggers (3006..3010) and what their effect reads ----------
    // dp's --areamove places an Area Move's objects by GD's formula (src/solver/areaenv.hpp) from the
    // state's own player; triggers.txt holds none of these fields. `special` is m_specialTarget, the centre
    // processAreaEffects (0x2283e0) reads at +0x614 (-1 P1, -2 P2, a group otherwise); `raw614` is that word
    // read raw, so the name can be checked against the offset in the file itself.
    {
        std::ofstream af(std::string(DATA_DIR) + "/areas.txt", std::ios::trunc);
        af << "uid,id,cx,cy,target,special,raw614,center,dirType,xy,inbound,twoDir,len,lenV,off,offV,offY,offYV,"
              "modFront,modBack,deadzone,moveDist,moveDistV,angle,angleV,moveX,moveXV,moveY,moveYV,relative,"
              "relFade,eInType,eInRate,eInBuf,eOut,eOutType,eOutRate,eOutBuf,dur,scaleX,scaleXV,scaleY,scaleYV,"
              "rot,rotV\n";
        long long n = 0;
        for (auto* obj : CCArrayExt<GameObject*>(l->m_objects)) {
            if (!obj || obj->m_objectID < 3006 || obj->m_objectID > 3010) continue;
            auto* e = geode::cast::typeinfo_cast<EnterEffectObject*>(obj);
            if (!e) continue;
            auto tr = obj->getObjectRect();
            af << obj->m_uniqueID << "," << obj->m_objectID << ","
               << (tr.origin.x + tr.size.width * 0.5f) << "," << (tr.origin.y + tr.size.height * 0.5f) << ","
               << e->m_targetGroupID << "," << e->m_specialTarget << ","
               << *reinterpret_cast<int*>(reinterpret_cast<char*>(e) + gdoff::kEffSpecialTarget) << "," << e->m_centerGroupID << ","
               << e->m_directionType << "," << (e->m_xyMode ? 1 : 0) << "," << (e->m_inbound ? 1 : 0) << ","
               << (e->m_twoDirections ? 1 : 0) << "," << e->m_length << "," << e->m_lengthVariance << ","
               << e->m_offset << "," << e->m_offsetVariance << "," << e->m_offsetY << "," << e->m_offsetYVariance
               << "," << e->m_modFront << "," << e->m_modBack << "," << e->m_deadzone << "," << e->m_moveDistance
               << "," << e->m_moveDistanceVariance << "," << e->m_moveAngle << "," << e->m_moveAngleVariance << ","
               << e->m_moveX << "," << e->m_moveXVariance << "," << e->m_moveY << "," << e->m_moveYVariance << ","
               << (e->m_relative ? 1 : 0) << "," << e->m_relativeFade << "," << (int)e->m_easingInType << ","
               << e->m_easingInRate << "," << e->m_easingInBuffer << "," << (e->m_easeOutEnabled ? 1 : 0) << ","
               << (int)e->m_easingOutType << "," << e->m_easingOutRate << "," << e->m_easingOutBuffer << ","
               << e->m_duration << "," << e->m_areaScaleX << "," << e->m_areaScaleXVariance << ","
               << e->m_areaScaleY << "," << e->m_areaScaleYVariance << "," << e->m_areaRotation << ","
               << e->m_areaRotationVariance << "\n";
            ++n;
        }
        if (n) log::info("areas: {} area triggers", n);
    }
    if (areaTargets) writeAreaTargets(l);

    // ---- levelsettings.txt: the level's own compatibility flags -------------
    // Their own file rather than a column: they are ONE value per level, and
    // objrects is per object. Nothing reads it yet.
    //
    // kA39 = m_fixRadiusCollision is the one with a known consequence: it
    // chooses which of the two saw-collision branches GD takes (survey C1), and
    // every official level is expected to leave it and its siblings at 0. The
    // point of writing them down is the day one of them is not -- the same
    // reason the dump carries an out-of-bounds column nobody reads either.
    if (auto* ls = l->m_levelSettings) {
        std::ofstream sf(std::string(DATA_DIR) + "/levelsettings.txt",
                         std::ios::trunc);
        sf << "fixRadiusCollision=" << (ls->m_fixRadiusCollision ? 1 : 0)
           << "\nfixGravityBug=" << (ls->m_fixGravityBug ? 1 : 0)
           << "\nfixNegativeScale=" << (ls->m_fixNegativeScale ? 1 : 0)
           << "\nfixRobotJump=" << (ls->m_fixRobotJump ? 1 : 0)
           << "\nenableImpulseFix=" << (ls->m_enableImpulseFix ? 1 : 0)
           << "\ndynamicLevelHeight=" << (ls->m_dynamicLevelHeight ? 1 : 0)
           << "\nplatformerMode=" << (ls->m_platformerMode ? 1 : 0)
           << "\nreverseGameplay=" << (ls->m_reverseGameplay ? 1 : 0)
           << "\n";
        // kA42 from the header, not from the member (level_entry.hpp levelHeaderReverseSync); no line when the level
        // string was not at hand, which dp reads as "unknown" (the debt is booked, as before the key existed).
        if (g_levelReverseSync >= 0) sf << "reverseSync=" << g_levelReverseSync << "\n";
        // ...and where GD ends the level (the solver's --goalgd): PlayLayer::checkForEnd finishes it when the
        // player reaches EndPortalObject::getSpawnPos, the portal's x - 300 / zoom (+ for a portal flipped in x).
        // 0 = no end portal. The End triggers (id 3600) are counted: they can finish it earlier.
        sf.precision(9);
        sf << "endPortalX=" << (l->m_endPortal ? l->m_endPortal->getPositionX() : 0.f)
           << "\nendPortalFlipX=" << ((l->m_endPortal && l->m_endPortal->m_flippedX) ? 1 : 0)
           << "\nendTriggers=" << g_endTriggers
           << "\n";
        // ...and a two-player level's own mode (kA10), written only then so that every other level's file is the bytes it was:
        // the solver gives the second body a button of its own and takes the gravity link away (dp frames.hpp g_twoPlayer).
        if (ls->m_twoPlayerMode) sf << "twoPlayer=1\n";
        // ...and Enable Player Squeeze (kA31, LevelSettingsObject +0x1c9), likewise only when set: GJBaseGameLayer's level start stores `!(+0x1c9 || layer+0x317e)` into both
        // players' +0xc48 and PlayerObject::postCollision's crush rule runs only while that is 0 (dp speed.hpp g_enablePlayerSqueeze).
        if (ls->m_enablePlayerSqueeze) sf << "enablePlayerSqueeze=1\n";
        g_levelTwoPlayer = ls->m_twoPlayerMode;
        log::info("levelsettings: fixRadiusCollision={} platformer={} "
                  "reverse={}", (int)ls->m_fixRadiusCollision,
                  (int)ls->m_platformerMode, (int)ls->m_reverseGameplay);
    }
}

// Measures which player a death in a dual section came from (destroyPlayer counts)
inline long long g_deathsP1 = 0, g_deathsP2 = 0, g_deathsOther = 0;
// destroyPlayer calls whose object is GD's own anti-cheat spike (GJBaseGameLayer::
// m_anticheatSpike). They kill nobody and are counted instead of logged -- see the destroyPlayer
// hook. Per session: printed and zeroed at the session's end.
inline long long g_anticheatCalls = 0;
// The last `killer:` line's facts (the destroyPlayer hook), for the repair loop's cfg voidband: the tick,
// and the object GD named (-1 = none) with its position.
inline long long g_killTick = -1;
inline int g_killUid = -1;
// cfg wallkeyself: what the mod itself killed the player for. The six places that call destroyPlayer(player1, player1) (the coin cuts, the stall guard,
// the stop directive, the checkpoint probe) set g_selfKillWhy first; the destroyPlayer hook takes it, and g_killSelf is then that reason for a call whose
// object IS the player (what GD's `killer:` line shows as uid=1 id=0 type=0 at the player's own position), empty for any other kill.
inline std::string g_selfKillWhy, g_killSelf;
// ...and the attempt (g_attempt) that call came from: the record is THIS death's when it matches (stage S2 of the wall-key design -- the loop binds a killer to a death by the attempt, not by a tick distance).
inline int g_killAttempt = -1;
// ...and the groups the killer object belongs to (the first ten, comma-joined; empty = none or no killer): a candidate for "the same wall" -- objects one Move trigger carries are one wall (printed in the [wallkey] line).
inline std::string g_killGroups;
inline float g_killX = 0.f, g_killY = 0.f;
inline float g_killPy = 0.f;   // the PLAYER's y at the latched death (g_killY is the killer object's, 0 for a killer-less death); cfg skydeath

// Diagnostics (emitted by cmd `diag`). serve/replay have no onDeath path, so
// lastDeath/groundGap/injAtDeath stay 0
inline long long g_lastDeathTick = 0;
inline long long g_lastGroundGap = 0;
inline long long g_injThisAttempt = 0;   // number of injections applied in this attempt
inline long long g_injAtDeath = 0;       // number of injections at the most recent death

// ============================================================
// Observation of automatic checkpoint placement (cfg `ckpttrace=1`)
// Lines emitted (`ckpt:`): create/mark (checkpoint creation) / store (storage) /
//   flag (transitions of m_shouldTryPlacingCheckpoint / m_checkpointTimeout).
// Each one also lists the tick and the clock candidates (`lastCkptT` `totalT`)
// (so that whether placement is a function of tick or of wall time can be
// decided from the numbers)
// ============================================================
namespace ckpttrace {
inline bool g_on = false;
inline int g_lastTry = -1;      // previous-tick value of m_shouldTryPlacingCheckpoint
                                // (-1=uninitialised)
inline int g_lastTimeout = -1;  // previous-tick value of m_checkpointTimeout
inline long long g_flagLines = 0;        // flag lines emitted (counter against overflow)
constexpr long long kFlagCap = 5000;     // beyond this, flag lines are dropped (the cut-off
                                         // is stated explicitly)
}

} // namespace solver
