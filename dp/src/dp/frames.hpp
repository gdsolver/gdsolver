#pragma once
#include "dp/ever_payload.hpp"
#include "dp/object.hpp"
#include <atomic>
#include <unordered_set>

namespace dp {

// ---- MOVING GEOMETRY ------------------------------------------------------
//
// Everything above is a STATIC grid: the objrects dump is one snapshot taken at
// level entry, and the whole model treats it as the truth for all 30,000 ticks.
// That holds for lv1-18, which contain exactly ZERO moving objects
// (scripts/mechanic_census.ps1, "movable" column), and it collapses at lv19,
// where the same column reads 820 / 1,015 / 1,731 / 761 for lv19-22.
//
// The failure is not subtle. lv19's cold DP dies at x=1,459 because the static
// grid has nothing to stand on there -- while GD, replaying a working plan, has
// the player GROUNDED at (1,352, 131.6). The thing it is standing on is
// `id 470 type 0 groups=1`, which the dump lists at (1,365, **45**), i.e. below
// the floor: it rises into place before the player arrives. lv22 is the same
// shape at x=525 and it is what stops that level at x=604.
//
// Rather than implement GD's trigger system (move / rotate / toggle / spawn,
// with easing), the MOD records what actually happened: `grouptrace=1` writes
// `tick,uid,cx,cy,w,h` for every grouped object, every tick it changes. That
// makes rotation and scaling fall out for free -- they change the rect, and the
// rect is all the model ever asks for.
//
// Between two samples an object holds its last rect, and past the final sample
// it holds it forever. That is exactly right for a platform that has finished
// moving, which is the common case: the trigger fires when the object comes on
// SCREEN, so a platform is normally already in place by the time the player
// reaches it.
// `on` is GD's own toggle state (GameObject::m_isGroupDisabled). A toggle does
// NOT move the object, so a recorder that watched positions alone would report
// a wall that never changes -- which is exactly what lv19 x=27,705 looked like:
// two 30x30 blocks filling the only 60 px gap in a wall the player flies
// straight through.
// ---- ROTATED GAMEPLAY (id 2900) --------------------------------------------
//
// GD 2.2 turns the whole gameplay frame: the world does not move, the player's
// travel direction and gravity do. lv22 has 20 of these (no other level in the
// suite has any, so all of this is inert there).
//
// Measured on lv22 with the reference replay (2026-08-13):
//   - `rot` is the ABSOLUTE screen angle, not a delta. Eight of lv22's twenty
//     are rot=0, i.e. "turn it back".
//   - travel = R(-rot) * xhat:  0 -> +X,  90 -> -Y,  180 -> -X,  270 -> +Y.
//     uid 1343 (2265,316, rot=90): from t=1,747 x freezes at 2,266.5 and y
//     falls 1.2982/tick (= the section's dx). uid 6286 (16125,489, rot=-90):
//     x freezes at 16,131 and y RISES 1.298/tick.
//   - it fires on the tick AFTER the player's forward coordinate crosses the
//     object's -- the same crossing+1 rule every autonomous trigger uses. The
//     boxes overlap for ~15 ticks before that and nothing happens.
//   - the world VELOCITY carries over: the forward speed becomes the new
//     perpendicular one, and the old perpendicular is dropped (the forward
//     speed is the section's, not a free variable).
//
// The model keeps its state in the CURRENT frame's coordinates, so every
// physics rule stays written as "x is the clock, y is height"; what changes is
// the geometry handed to it. (u,v) = R(-rot)*(X,Y), which for 90-degree
// multiples is a pure index swap with signs -- an AABB stays an AABB with
// hw/hh swapped.
struct DynSample;   // dynamics.hpp
struct RotTrig {
    double cx, cy;     // WORLD position of the trigger
    int frame;         // rot/90 mod 4
    // ONE SHOT, like every other trigger GD activates from the level: the tick
    // it fired, -1 while it is still live. Measured on lv22 (2026-08-13): the
    // player leaves the first rotated section at world x=2,143.5 heading +X and
    // re-crosses uid 1343 (2265,316) at t=1,911 -- injected back up to y=315.9,
    // i.e. INSIDE the trigger's own box -- and GD does nothing at all.
    // Without this the model turns again, exits at 2,143.5, walks back to
    // 2,265, turns again: a closed loop the frontier can never leave (x pinned
    // at <=2,266 for 1,000 ticks). It only looked like progress before because
    // the broken frame floor dropped the player 700 px out of the section.
    int firedT = -1;
    // A separate one-shot for the reverse run (a 2900 pointing at the same
    // frame). **Must NOT be shared with firedT**: if shared, a trigger consumed
    // at the entrance as a reverse-run toggle can no longer be used later as its
    // real frame change. Measured 2026-08-15: lv22's cold run could no longer
    // get out of x=2,343 (the old exe was at 2,441 by iter 11).
    int revT = -1;
    // The gravity direction this trigger sets (from mvdir), in the model's local
    // convention. -1 = an old export without the column, in which case flip is
    // carried over as before.
    int setFlip = -1;
    // The reverse run this trigger sets (from gnddir). -1 = an old export
    // without the column; only then does it fall back to the old "toggle if it
    // is the same frame" rule.
    int setRev = -1;
    // objrects' uid. Used only to match --spentrot (the driver naming the 2900s
    // that had already fired before the anchor).
    int uid = -1;
    // Effective multiplier on vy [2026-08-19]: m_velocityModY(583, member
    // default 0.0) if m_editVelocity(169) is set, 1.0 (pass-through) if not.
    // Folded at parse time. An old export (no column) falls back to 1.0 -- lv22
    // is the only level with a 2900, and its objrects was re-dumped the same day.
    float vmodY = 1.0f;
    // m_overrideVelocity(584). When set, vmodY is an absolute assignment, not a
    // multiplier. lv22 has no instance (carried only).
    uint8_t ovrVel = 0;
    // m_dontSlide(585): rotateGameplay lowers the velocity-limit exemption its axis swap raised
    // (--rotboost). Read by name from the objrects `dontslide` column; 0 when the dump has none.
    uint8_t dontSlide = 0;
    // The object's RAW rotation and flipX, kept because the queue's sort order
    // is a function of them and of nothing else. `frame` above cannot serve:
    // it is overridden from gnddir, and GD's own sort reads the rotation.
    // `determineSlopeDirection` truncates the rotation to an int before its
    // exact comparisons against 0 / +-180 / 90 / 270, so a non-cardinal
    // rotation matches no branch and the direction stays x-ascending.
    double rawRot = 0.0;
    uint8_t flipX = 0;
    // The raw gnddir, for the reverse predicate. The frame table above folds
    // this into (frame, setRev) through a FITTED mapping; the queue needs the
    // value itself, because GD's reverse flag is the pure predicate
    // `gnddir - 2 <u 2` (i.e. gnddir is 2 or 3) and no mapping is involved.
    int gndDir = 0;
    // A touch-activated trigger (objrects `touch`) and its half-box, for --rottouch.
    uint8_t touch = 0;
    double hw = 15.0, hh = 15.0;
    // --rotrecbox: this touch trigger's own rows in the recording (set per call, cli.hpp); null = tested where the level places it
    const std::vector<DynSample>* rec = nullptr;
};
inline std::vector<RotTrig> g_rotTrig;
// --rotrecbox (default off; --no-rotrecbox): a touch Rotate Gameplay whose group moves is met where the recording has it on the tick, not where the level
// places it. GD moves the objects before the collision pass reads their boxes: a custom level's channel switch (a 2900 that only changes the channel) rides
// 100 px down from its placed spot, the player meets it there and the Teleport trigger of the new channel fires; the placed box is 98 px from the player's path.
// The rows are the recorded attempt's, so a trigger whose motion depends on the route is where that attempt had it.
inline bool g_rotRecBox = false;
// --rottouch (on by default since 2026-10-14): a touch-activated 2900 also fires when the player's box overlaps its own,
// not only when the travel coordinate crosses it. The game activates such a trigger in the collision
// pass's object loop, so a teleport that lands the player on it turns it on that very tick. SubZero
// 4003 t=12,468: teleport uid 4687 lands a reversed cube on touch 2900 uid 4928 (9363, 1561), which
// sets forward travel; GD moves right from the next tick, the model only once the cube had walked
// back across the trigger's x four ticks later.
inline bool g_rotTouch = true;
// The test is the player's centre inside the trigger's box, not the two boxes overlapping. The
// overlap fired a custom level's touch 2900 (15,645, 1,755) at x 15,625 with the player 23 px above
// its centre, where GD never fires along that pass (dy 23..34); the 4003 landing fires at (4.9, 8.0).
// So the bracket for the perpendicular reach is (8, 23), and the trigger's own half (15) sits in it.
inline bool rotTouchHit(const RotTrig& r, double wx, double wy, double pad = 0.0) {
    return r.touch && std::fabs(wx - r.cx) <= r.hw + pad && std::fabs(wy - r.cy) <= r.hh + pad;
}
// --rotwatch <lo>,<hi>: print, per search tick in [lo, hi], the rotations the
// search's stepKid actually applied (uid, frame before/after, children). Print
// only: applyRotation writes the uid it adopted into the thread-local below
// when the window is set, and nothing reads it for a decision. -1 = off.
inline long long g_rotWatchLo = -1, g_rotWatchHi = -1;
inline thread_local int g_rotWatchUid = -1;
// --qfoldwatch <lo>,<hi>: print, per search tick in [lo, hi], how wide the
// frontier is and how many rotation-queue states (rotSpent, rotChan, rotRev)
// the dedupe merged away. keyOf does not include the queue, so two children
// that differ only in it land in one cell. Print only. -1 = off.
inline long long g_qfoldLo = -1, g_qfoldHi = -1;
// --rotqtoggle: a queue entry whose object sits in a group a touched Toggle
// (1049, togon=0) has switched off is consumed without firing -- the cursor
// advances, no channel switch, no rotation. GD does exactly this: toggleGroup
// (0x223bc0) sets the object's +0x28e when its toggle counter goes negative,
// and checkSpawnObjects (0x21aad8) then skips triggerObject while still moving
// the cursor on (0x21ab62). Per state, because the touch is: the off/on
// masks below are over State::trig. Off by default.
inline bool g_rotQToggle = false;
// --rottouchoff (needs --rotqtoggle): the --rottouch pass (step_shared.hpp applyRotation) leaves a touch 2900 alone while this state has switched its group off (the same off / on masks and autonomous Toggles the queue walk reads). GD's grouptrace shows such an object (on=0) is not hit at all: a custom level's touch 2900 is switched off at t=1,736 and never fires, while the model's touch pass fired it at t=1,973. Off by default.
inline bool g_rotTouchOff = false;
// ...its masks, built once the queue and the touch boxes are both loaded
// (cli.hpp): for queue entry k (and pre-queue trigger k), the touch-box bits
// whose Toggle switches that object's group off (togOn 0) or on (togOn 1). An
// entry counts as disabled for a state when it has entered more "off" boxes
// than "on" ones -- GD's per-object toggle counter below zero.
inline std::vector<uint32_t> g_rotQOff, g_rotQOn, g_rotTrigOff, g_rotTrigOn;
// ...and the AUTONOMOUS Toggles' part of the same rule (an x-crossing Toggle, 1049 with touch = 0 and spawn = 0, is not a touch box, so it has no bit in
// State::trig): for queue entry k, the g_autoTrig entries whose Toggle chain switches that object, which way, and how many ticks after the entry's fireT.
// GD's counter is the same one (toggleGroup, +0x4c0): an off counts one against, an on one for, and the entry is skipped while the count is negative. The date
// is the autonomous trigger's own (AutoTrig::fireT, dated by the crossing as every other autonomous Toggle is), so the skip reads the same clock as the
// objects the Toggle switches. a custom level:16601, queue entry uid 32481 (group 568, switched off by the Toggle uid 32480 at x 22290): GD's cursor passed it at 16607
// (the dump's rotidx 0 -> 1, rotch and gframe unchanged) and fired the next entry, uid 1995, at 16625; without this the model fires 32481 at 16607 and turns the wrong way.
struct RotQAutoTog { int autoIdx; uint8_t on; double delay; };
inline std::vector<std::vector<RotQAutoTog>> g_rotQAutoTog;
// the uids of the level's 2899 / 2900 objects (rotgameplay.txt), read before the autonomous triggers are loaded: an x-crossing Toggle that switches ONLY such objects
// moves nothing the model places, so loadAutoTriggers would drop it (no ctl) -- it is kept (triggers.hpp keepForRotQ) so that g_rotQAutoTog has its fireT to read.
inline std::unordered_set<int> g_rotQUidSet;
// --touchseed uid:tick,...: touch boxes the anchored attempt had already
// entered by t0, from the mod's geometric test on its own recorded positions.
// OR-ed into the anchor state's trig/fireB without claiming ownership, so the
// recording-derived seeding still runs. Exists because GD's touch recorder
// (activatedByPlayer) never sees a touch Toggle: 0 of lv22's three.
inline std::string g_touchSeedArg;
// --touchcensus: print every touch-box entry markTouched makes (step.hpp),
// labelled by which test admitted it -- the player's y this tick, or only the
// `preY` its callers pass (the parent state's y, which the comment there calls
// "before this tick's button effects"). For --replay: a search would print once
// per child, from the worker threads. Print only. Off by default.
inline bool g_touchCensus = false;
// (--nofreeside, which dropped --slopelaw's one empirical conjunct, is gone since the flag clean-up.)
// --escrotahead: do not escapee-prune a body in a turned frame while a rotation
// is still ahead on the active queue channel. See the prune in step.hpp. Always
// on; the switch is gone since the flag clean-up.
inline thread_local bool g_preBtnSet = false;
inline thread_local double g_preBtnY = 0.0;

// ---- THE 2.2 TRIGGER QUEUE (channel / ord) ---------------------------------
//
// GD does not fire these on proximity. Every trigger with m_objectType==1 sits
// in a per-channel bucket, sorted once at load, and `checkSpawnObjects` walks
// ONE channel per tick from a per-channel cursor, stopping at the first element
// whose firing point the player has not passed. So an unconsumed element blocks
// everything behind it, and a channel switch can release several at once -- not
// because bulk firing is a rule, but because the loop keeps going until it
// breaks.
//
// The model had none of this: it tested "did the player cross this trigger's
// axis coordinate" against every 2900, with a perpendicular window standing in
// for channel separation. That is why lv22's t=6,315 is missing -- uid5957 is
// released by channel 3's REVERSE flag, which uid5809 set 335 ticks earlier.
struct RotQEntry {
    int uid = -1;
    // 2900 or 2899. Both are queue residents -- they carry m_channelValue and
    // m_ordValue and are consumed the same way -- but ONLY a 2900 touches the
    // channel machinery: EffectGameObject::triggerObject sends 2900 to
    // rotateGameplay and 2899 to processOptionsTrigger, and the writers of the
    // active channel (+0x33c) are rotateGameplay, resetSpawnChannelIndex,
    // loadUpToPosition, createCheckpoint and init -- no Options path. Ten of
    // lv22's thirty are 2899, so reading that field without checking the id
    // would switch the channel on objects that cannot switch it.
    //
    // [2026-09-10] This used to say "two of those carry m_changeChannel". None
    // of them do -- a 2899 is a GameOptionsTrigger, which has no such field.
    // The dumper read the offset off EffectGameObject, the common base, so the
    // column held whatever memory happened to sit past the end of a 2899: five
    // rows of 1/0/1 and five of 255/255/-1, on objects spread over five
    // channels. The id check was right; the number in the comment was reading
    // that garbage back.
    int id = 0;
    int chan = 0;     // m_channelValue: the bucket this object lives in
    int ord = 0;      // m_ordValue: the first sort key, stronger than position
    double px = 0.0, py = 0.0;   // the firing point: the LOAD position, frozen
    int swarm = 0;    // m_changeChannel: only these switch the active channel
    int swch = 0;     // m_targetChannelID
    // 1 = switches the channel WITHOUT rotating the player.
    //
    // 0 MEANS "ROTATES", NOT "ABSENT". A 2899 has no such field at all (it is a
    // GameOptionsTrigger), and the loader gives it 0 here because there is no
    // third value to give -- unlike swarm, whose 0, and swch, whose -1, are
    // refused by every consumer on their own. What actually keeps a 2899 out of
    // the rotation branch is `rotIdx >= 0`, and the authoritative predicate is
    // `id != 2900`; chanOnly is not carrying that and cannot.
    //
    // So a NEW consumer of chanOnly has to sit behind `id == 2900` or
    // `rotIdx >= 0`. Reading it alone would take "does not switch the channel
    // only" from an object that has no opinion on the question.
    int chanOnly = 0;
    int rotIdx = -1;  // index into g_rotTrig
    uint8_t skip = 0;   // not a resident of GD's crossing array (--rotqgdarray, and a spawn-triggered one no Spawn targets: g_rotSpawnOnly)
    std::vector<int> orbBoxes;   // g_rotSpawnOnly: the touch boxes (State::trig bits) of the Toggle Orbs that spawn this one; one of them set fires it
};
inline std::vector<RotQEntry> g_rotQ;      // grouped by channel, sorted in it
// channel -> [beg, end) in g_rotQ. Two arrays rather than one of size 17,
// because the channels a level uses are not consecutive (lv22 uses 15 of them
// but not 0..14), so "the next channel's begin" is not this one's end.
// --rotchanwide (default off): a swarm channel above 15 (State::rotChan is a byte). The queue's per-channel arrays are 16 wide and State::rotRev is one bit a channel, so a channel is
// indexed through its SLOT: a channel 0..15 is its own slot (a level that never left that range is untouched), a channel 16..255 takes a slot no channel of 0..15 in the queue uses. A level with more
// channels than slots keeps the old behaviour (the channel above 15 is not followed).
inline bool g_rotChanWide = false;
inline std::array<int16_t, 256> g_rotSlot = [] { std::array<int16_t, 256> a; a.fill(-1); for (int i = 0; i < 16; ++i) a[(size_t)i] = (int16_t)i; return a; }();
inline int rotSlotOf(int ch) { return (ch < 0 || ch > 255) ? -1 : g_rotChanWide ? (int)g_rotSlot[(size_t)ch] : (ch <= 15 ? ch : -1); }
inline std::array<int, 16> g_rotQBeg{};
inline std::array<int, 16> g_rotQEnd{};
// Bits of State::rotSpent that belong to each channel, so "how many of this
// channel have been consumed" is one popcount.
inline std::array<uint64_t, 16> g_rotQChanMask{};
// --rotqueue: consume rotations from the queue instead of the pre-queue
// selection (the travel-axis crossing, the perpendicular window, the
// last/nearest rule). OPT-IN, and the reason is measured rather than cautious:
//
// the queue is right from t=0 and WRONG AT AN ANCHOR. State::rotSpent /
// rotChan / rotRev are built up tick by tick, so a state handed to --start
// mid-level begins on channel 0 with nothing consumed and re-fires everything
// the run had already passed. Measured: from t=0 the queue fixes the
// transition it was built for (lv22 t=6,315, frame AND gravity, 191 of 192
// transitions agreeing), while quick_regress -- which is anchored sections
// throughout -- loses tracking in 12 of lv22's, worst 400 -> 17 at t=1,800.
//
// This is the third instance today of the same hole: a per-state value the
// anchor scan does not seed (State::fireB, State::lockOff, and now these).
// The old path had --spentrot for exactly it, fed from the GD dump's frame
// transitions before t0; the queue needs the equivalent before it can be the
// default, and until then it is what the flag turns on.
inline bool g_rotQueue = false;
// --rotqgdarray (off): the queue's x walk and the channel directions hold what GD's crossing array holds. PlayLayer::addObject (22091 base+0x50c690) puts a trigger in that array only when
// it is neither touch (+0x5d0) nor spawn (+0x5d1) triggered, and orderSpawnObjects sorts the channels and reads their directions from the array alone, so GD's walk never meets a touch Rotate
// Gameplay (checkSpawnObjects has a branch that would stop on one; nothing reaches it). Without the flag the walk stops on an untouched touch 2900 and the channel behind it is never consumed.
// A queue entry of this kind stays in g_rotQ -- the object pass (--rottouch) still fires a touch one -- and is marked `skip`: the walk passes over it WITHOUT setting its State::rotSpent bit, so that
// the bit of a touch 2900 means one thing, "this timeline has touched its box" (--camtouchrot reads it that way). Of the spawn-triggered ones only those in no group are marked: nothing can spawn
// them (a Spawn starts the members of the group it names). A spawn-triggered one in a group keeps the old answer (the x walk stands in for the spawn chain: a custom level turns on them).
inline bool g_rotQGdArray = false;
// The spawn-triggered 2899 / 2900 that no Spawn trigger (1268) targets, by uid, each with the boxes of the Toggle Orbs that can spawn it (step_shared.hpp
// rotSpawnOnly). PlayLayer::addObject (2.2091 RVA 0x50c690, 0x50c9c2..0x50ca00) puts a touch (+0x5d0) or spawn (+0x5d1) triggered trigger into the crossing
// array only if its vtable +0x600 says so, and RotateGameplayGameObject, EffectGameObject and GameOptionsTrigger answer false (xor al,al): GD never fires a
// spawn-triggered one by x. The walk passes these over; a spawn-triggered one a Spawn does target is still fired by the walk, as the stand-in for the spawn
// chain the queue does not model.
inline std::unordered_map<int, std::vector<int>> g_rotSpawnOnly;
inline bool g_rotQDirPlain = true;   // --chandirplain (trigshadow.hpp g_chanDirPlain, set with it): a spawn-triggered 2900 that IS in a group names no channel's direction either (the walk still reads it: skip stays as it is)
inline std::unordered_set<int> g_rotSpawnType;   // uids of the level's spawn-triggered, not touch-triggered 2899 / 2900 (level_loader.hpp)
inline std::unordered_set<int> g_rotNotInArray;   // uids of the level's 2899 / 2900 that are touch triggered, or spawn triggered and in no group (level_loader.hpp)
// --camtouchrot (cam_model.hpp g_camTouchRot), set by the CLI per call when the queue is on: the queue's touch Rotate Gameplay entries (their boxes; `seeded` = spent in the anchor's seed, which says
// the entry was passed, not that it was touched), the State::rotSpent bits of the ones not spent there (a state that sets one has touched it after the anchor) and how far behind a group's x a member may be.
struct CamTouchEnt { double cx = 0.0, cy = 0.0, hw = 15.0, hh = 15.0; bool seeded = false; };
inline std::vector<CamTouchEnt> g_camTouchEnts;
inline uint64_t g_camTouchNew = 0;
inline double g_camTouchSpan = 0.0;
// --startrotq <chan>,<revHex>[,<uid>...]: the queue's equivalent of --spentrot,
// which is the thing the paragraph above says is missing. It seeds the three
// per-state values the anchor scan does not: the active channel, the per-channel
// reverse bits, and WHICH QUEUE ENTRIES the run had already consumed before t0.
//
// The consumed set is given as UIDs, not as a raw rotSpent mask, for the reason
// this campaign spent a day learning: a bit index is a proxy that depends on the
// order buildRotQueue happened to produce, while a uid is the identity of the
// object itself. A mask handed to a differently-ordered queue is wrong in a way
// nothing can detect; a uid that is not in the queue can be reported, and is.
// --spentrot names uids for the same reason.
//
// -1 = not given, which is not the same as "given as channel 0": the anchor
// starting on channel 0 with nothing consumed is precisely the broken state
// described above, so it must be distinguishable from an explicit seed.
inline int g_startRotChan = -1;
inline unsigned g_startRotRev = 0;
inline std::vector<int> g_startRotSpent;
// --seeddump <t>: print the state's accumulated fields at tick t. The
// self-check for anchor seeding -- see the print site in cli.hpp.
inline int g_seedDump = -1;
// --seedevery <n>: print them every n ticks instead. The check needs the truth
// at MANY ticks and the seed at one each, and the truth comes from a single
// whole run -- so this turns the expensive half into one run rather than one
// per tick.
inline int g_seedEvery = 0;
// --p2touch: count the touch boxes the SECOND player enters. Diagnostic only.
// markTouched reads p1's position alone, so a box only p2 reaches is one the
// model can never fire -- see the print site in step.hpp.
inline bool g_p2Touch = false;

// ---- THE ANCHOR PAYLOAD ----------------------------------------------------
//
// `--start` carries the physics state. It does NOT carry the values whose
// worth at tick t depends on the ticks before t, so an anchor begins those at
// their defaults and unmakes what the run had already done: State::fireB read
// as "fired at tick 0", State::lockOff as "never rode anything", the rotation
// queue's three as "channel 0, nothing consumed". Three defects on 2026-09-04,
// one shape.
//
// Seeding them from the recording goes as far as the recording goes and no
// further -- 768 unexpected differences on lv22 became 163, and the remainder
// is boxes whose objects have no recording at all. Those have to come from GD,
// which knows.
//
// NAMED, NOT POSITIONAL. The positional --start fields (30 today, 26 when this was written) cannot take another
// one without every reader changing, and appending after an optional field is
// its own trap. So: `--anchor-state key=value;key=value`.
//
// TRIGGERS ARE NAMED BY UID, NOT BY BIT. Bit numbering is a property of this
// build's 32-box window; a bit index crossing the boundary would mean a
// different box whenever the window moved.
//
// AND THE TOUCH IS p1's ONLY. markTouched reads p1's position, so a bit set
// from "either player entered it" would be one the step function can never set
// going forward -- an anchor claiming what a whole run of the same plan would
// not. The payload's meaning is fixed as "what GD observed under the model's
// own convention", which on today's corpus is the same set (p2 enters no box)
// and is the safe side if that ever stops being true.
// EVERY VALUE IS THE STATE AT t0, like every other --start field. The first
// simulated tick is t0+1, so a payload written at t0+1 is one tick of motion
// too far along -- measured while testing this: lockOff handed in at t0+1 came
// out a whole dx (1.615 px) high at the first compared tick.
inline std::string g_anchorState;
// Which keys this build understands. A payload naming anything else is a
// payload from a different build, and the run stops rather than quietly
// dropping it -- see the refusal in cliMain.
//
// NO VERSION FIELD: the key set IS the version. Printing both sides' keys
// diagnoses the mismatch and says which is older (the shorter one), with no
// build-stamp plumbing to keep in step. If a human-readable identity is ever
// wanted, the mod version and the exe's mtime are already free.
// A PAYLOAD DECLARES THE SUBSYSTEMS IT OWNS, not a bag of keys. `owns=touch`
// means the touch seeding (trig + fireB) comes from GD and everything else is
// left to the path that already seeds it.
//
// The reason is a property this code's own first test established: a payload
// REPLACES the recording-derived seed rather than topping it up, so a key it
// omits is set by nobody -- three fire ticks perfect, the ride at zero, dead
// 45 ticks later. If the payload were just a key list, dropping a key would
// mean either that death by default, or a silent fall back to the recording
// for that one value -- a hybrid seed, and the opposite of what the refusal
// says. Declaring ownership keeps "replaces wholesale" true WITHIN a
// subsystem and leaves the others honestly alone.
inline const char* const kAnchorKeys[] = {"owns", "touch", "portal", "portal2",
                                          "hist", "ever", "ever2"};
// `owns=ever` -> `ever=<uid>,<uid>,...` (player 1) and `ever2=<uid>,...` (player 2): the uids whose activated-by-player flag GD had set at the anchor's tick (`-1` for none); ever_payload.hpp.
// `owns=hist` -> the per-body history values that --start does not carry, as
// ONE versioned value: `hist=<version>|<count>|name:value,name:value`. The
// version and the count are checked, and a name this build does not know is
// refused like an unknown key (every new history value goes
// through this one transport, never another positional --start field).
// Version 1 knows pressSpent and pressSpent2 (GD's +0x986 negated, per body).
inline bool g_ownsHist = false;
inline const char* const kHistNames[] = {"pressSpent", "pressSpent2"};
// Version 2 adds `freeMode`: GD's [layer+0x311], the Free Mode byte each mode
// portal copies in and checkCollisions reads before it clamps anything to the
// band (see kBandFreeKnown in bands.hpp). A version carries every name it knows,
// so a version-1 payload is still complete and leaves the byte unknown.
// nullptr pads the shorter version.
// Version 3 adds `spiderJumpT`: ticks since GD's spider teleport stamp
// (player+0x820 against the clock at +0xaa0), State::spiderJumpT. An anchor
// taken inside that window otherwise starts saturated and kills on the solid
// side GD spares.
// Version 4 adds p1's slope ride as GD's raw facts: `slopeOn` (+0x9b0),
// `slopeUnder` (+0x9b8), `slopeUid` (the ramp at +0x678), `slopeAge` (ticks
// since the ride's clock +0x598 was stamped, read against +0xaa0) and
// `slopeLanded` (a grounded row since then). -1 = not said. Parsed always,
// seeded only under --anchorride (cli.hpp maps them onto the ride fields).
// Version 5 adds the second body's dash: `dashing2` (p2's m_isDashing) and
// `dashRing2` (the uid of the ring p2 dashes from, -1 for none). --start carries
// p1's dash (its 17th/18th fields) and nothing carried p2's, so an anchor taken
// while both bodies of a dual dash started State::dashing2 at 0 and p2 fell. The
// slope is rebuilt from the ring's angle as the dash's own start does (step.hpp),
// so the value stays an integer.
// Version 6 adds the press latch's first byte itself, per body: `jumpBuf` (GD's
// m_jumpBuffered, +0x985) and `jumpBuf2` (-1 = no second body). pressSpent is
// +0x985 && !+0x986, which cannot tell "the button is up" from "the button is down
// and a ball's tap cleared +0x985", and the second is State::holdDead (the hold
// latch): a ship entered on that hold does not thrust. Seeded under --holdseed.
// Version 7 adds `ball728`: GD's ground-stake byte for the ball (player+0x728 on 2.2081, 0x730 on 2.209), seeded into
// State::ball728 under --ballstakeseed. Written by the mod under cfg `histball728`.
inline std::array<const char*, 14> histNamesFor7(int version) {
    if (version == 7)
        return {"pressSpent", "pressSpent2", "freeMode", "spiderJumpT", "slopeOn",
                "slopeUnder", "slopeUid", "slopeAge", "slopeLanded", "dashing2", "dashRing2",
                "jumpBuf", "jumpBuf2", "ball728"};
    if (version == 6)
        return {"pressSpent", "pressSpent2", "freeMode", "spiderJumpT", "slopeOn",
                "slopeUnder", "slopeUid", "slopeAge", "slopeLanded", "dashing2", "dashRing2",
                "jumpBuf", "jumpBuf2", nullptr};
    if (version == 5)
        return {"pressSpent", "pressSpent2", "freeMode", "spiderJumpT", "slopeOn",
                "slopeUnder", "slopeUid", "slopeAge", "slopeLanded", "dashing2", "dashRing2",
                nullptr, nullptr, nullptr};
    if (version == 4)
        return {"pressSpent", "pressSpent2", "freeMode", "spiderJumpT", "slopeOn",
                "slopeUnder", "slopeUid", "slopeAge", "slopeLanded", nullptr, nullptr,
                nullptr, nullptr, nullptr};
    if (version == 3)
        return {"pressSpent", "pressSpent2", "freeMode", "spiderJumpT", nullptr,
                nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr};
    if (version == 2)
        return {"pressSpent", "pressSpent2", "freeMode", nullptr, nullptr,
                nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr};
    return {kHistNames[0], kHistNames[1], nullptr, nullptr, nullptr,
            nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr};
}
// Version 8 adds `spin`: player 1's rotation rate (m_rotationSpeed, player+0x728 on 2.209) in 1/1000 degree a second, with its switch byte (+0x730, the `ball728` byte). The seed of an airborne cube runs runNormalRotation, a
// standard spin (+1.73 a tick); after a ramp exit GD turns the cube the other way and slower (-207.692 = -0.865 a tick), and the wrong rotation turns its OBB off a thin rotated portal (a custom level t=7000). Seeded under --spinseed. Written by the mod under cfg
// `histseed2` (version 8 also carries `ball728`, -1 when cfg `histball728` is off: not said).
// Version 9 adds `dashAge`: the ticks since the first row of the dash player 1 is in (0 = the anchor's own tick is that row, -1 = not dashing / not said), see --shadowdashage. Written by the mod under cfg `histseed2`.
// Version 10 adds `gmod2`: the second body's m_gravityMod in 1/1000 (-1 = no second body), seeded into player 2's +0xb8c under --shadowp2grav (a gravity trigger for player 2 only that was touched before the anchor). Written by the mod under cfg `histseed2`.
// Version 11 adds the second body's slope ride, the words version 4 carries for player 1: `slopeOn2`, `slopeUnder2`, `slopeUid2`, `slopeAge2`, `slopeLanded2` (-1 = no second body / not said), seeded into player 2's ride fields and the shadow's
// second body under --seedslope2 (16:7800: both bodies of a dual cube leave their ramps together). Written by the mod under cfg `histslope2` (with `histseed2`).
// Version 12 adds `ctrlOff` and `ctrlOff2`: GD's m_controlsDisabled of player 1 and of the second body at the anchor's tick (0 / 1; -1 = no second body / not said). dp starts the run with State::ctrlT = ctrlOff when the run starts in frame 0 with one body
// (the window a rotation-gameplay level's Options trigger opens used to be learnt from the recording: --ctrlwin). Written by the mod under cfg `histctrl` (with `histseed2`, `histslope2`).
// Version 13 adds `rng`: the low 32 bits of the game's trigger LCG (22091: the global at base+0x90bf68) at the anchor's tick as a signed int. dp compares it with the trigger shadow's own stream after the replay up to the anchor
// (trigshadow_live.hpp anchorRngCheck) and, with --trigshadowopts random*, takes it in. Written by the mod under cfg `histrng` (with `histctrl`).
inline bool g_anchorRngKnown = false;
inline uint32_t g_anchorRng = 0;
inline std::vector<const char*> histNamesFor(int version) {
    if (version == 13) {
        std::vector<const char*> v = histNamesFor(12);
        v.push_back("rng");
        return v;
    }
    if (version == 12) {
        std::vector<const char*> v = histNamesFor(11);
        v.push_back("ctrlOff");
        v.push_back("ctrlOff2");
        return v;
    }
    if (version == 11) {
        const auto v7 = histNamesFor7(7);
        std::vector<const char*> v(v7.begin(), v7.end());
        v.push_back("spin");
        v.push_back("dashAge");
        v.push_back("gmod2");
        v.push_back("slopeOn2");
        v.push_back("slopeUnder2");
        v.push_back("slopeUid2");
        v.push_back("slopeAge2");
        v.push_back("slopeLanded2");
        return v;
    }
    if (version == 10) {
        const auto v7 = histNamesFor7(7);
        std::vector<const char*> v(v7.begin(), v7.end());
        v.push_back("spin");
        v.push_back("dashAge");
        v.push_back("gmod2");
        return v;
    }
    if (version == 9) {
        const auto v7 = histNamesFor7(7);
        std::vector<const char*> v(v7.begin(), v7.end());
        v.push_back("spin");
        v.push_back("dashAge");
        return v;
    }
    if (version == 8) {
        const auto v7 = histNamesFor7(7);
        std::vector<const char*> v(v7.begin(), v7.end());
        v.push_back("spin");
        return v;
    }
    const auto a = histNamesFor7(version);
    return std::vector<const char*>(a.begin(), a.end());
}
// --anchorride / --no-anchorride (default on since 2026-09-30): seed the anchor's
// slope-ride fields from the hist payload's version-4 values (cli.hpp, after the
// geometric guess rideAtAnchor). A payload before version 4 seeds nothing, so a
// run without the recording keeps the guess. On together with the mod's cfg
// histride, which writes version 4 and passes one of the two flags on every
// anchored call (config.hpp).
inline bool g_anchorRide = true;
// Which subsystems this payload claims. The lock and the rotation queue keep
// their own seeding until someone measures a reason to move them.
inline bool g_ownsTouch = false;
// `owns=portal` -> State::portalLatch / portalLatch2 come from GD. The mask is
// per player, so the subsystem takes TWO keys and claiming it requires both:
// a single-player level writes `portal2=` empty, which says "p2 spent nothing"
// out loud instead of leaving it to a default that means the same thing by
// accident. Uids rather than bit indices, for the reason the touch payload
// gives -- a bit index is this build's ordinal and a uid is the level's.
inline bool g_ownsPortal = false;

// Split `a=1;b=2` into pairs, rejecting a key this build does not know. The
// rejection is the point: a payload naming an unknown key was written by a
// build that carries something this one would silently drop, and dropping it
// is how a run degrades without saying so.
inline bool parseAnchorState(const std::string& s,
                             std::vector<std::pair<std::string, std::string>>& out,
                             std::string& unknown) {
    size_t i = 0;
    while (i < s.size()) {
        size_t semi = s.find(';', i);
        if (semi == std::string::npos) semi = s.size();
        const std::string tok = s.substr(i, semi - i);
        i = semi + 1;
        if (tok.empty()) continue;
        const size_t eq = tok.find('=');
        if (eq == std::string::npos) { unknown = tok; return false; }
        const std::string k = tok.substr(0, eq);
        bool known = false;
        for (const char* kk : kAnchorKeys) if (k == kk) { known = true; break; }
        if (!known) { unknown = k; return false; }
        out.emplace_back(k, tok.substr(eq + 1));
    }
    return true;
}
// `uid:tick,uid:tick` -> pairs. Uids, not bit indices: see g_anchorState.
inline std::vector<std::pair<int, int>> parseTouchPayload(const std::string& v) {
    std::vector<std::pair<int, int>> out;
    size_t i = 0;
    while (i < v.size()) {
        size_t comma = v.find(',', i);
        if (comma == std::string::npos) comma = v.size();
        const std::string tok = v.substr(i, comma - i);
        i = comma + 1;
        const size_t colon = tok.find(':');
        if (colon == std::string::npos) continue;
        out.emplace_back(std::atoi(tok.substr(0, colon).c_str()),
                         std::atoi(tok.substr(colon + 1).c_str()));
    }
    return out;
}
// `uid,uid,uid` -> uids. The portal payload carries no tick: a spent portal is
// spent, and unlike a touch box nothing downstream asks WHEN.
inline std::vector<int> parseUidList(const std::string& v) {
    std::vector<int> out;
    size_t i = 0;
    while (i < v.size()) {
        size_t comma = v.find(',', i);
        if (comma == std::string::npos) comma = v.size();
        const std::string tok = v.substr(i, comma - i);
        i = comma + 1;
        if (!tok.empty()) out.push_back(std::atoi(tok.c_str()));
    }
    return out;
}
// std::popcount is C++20 and this tree builds as C++17.
inline int popCount32(uint32_t v) {
    int n = 0;
    while (v) { v &= v - 1; ++n; }
    return n;
}
inline int popCount64(uint64_t v) {
    int n = 0;
    while (v) { v &= v - 1; ++n; }
    return n;
}
inline int g_rotQChans = 0;                // how many channels actually appear

// GD's `getObjectDirection`, which is what decides a bucket's sort axis:
// 1 = y ascending, 2 = y descending, 3 = x descending, 4/default = x ascending.
// flipY does not reach the result and is not read here. The rotation is
// truncated to an int and then compared for exact equality, so 89.5 degrees
// matches nothing and falls through to x-ascending -- deliberately, that is
// GD's own behaviour rather than a tolerance this code chose.
inline int rotQDirection(double rot, bool flipX) {
    const int r = ((int)rot) % 360;
    if (r == 0)                  return flipX ? 3 : 4;   // x desc : x asc
    if (r == 180 || r == -180)   return flipX ? 4 : 3;
    if (r == 90 || r == -270)    return flipX ? 1 : 2;   // y asc : y desc
    if (r == 270 || r == -90)    return flipX ? 2 : 1;
    return 4;
}

// The signed coordinate a bucket is ordered along.
inline double rotQAxis(int dir, double px, double py) {
    switch (dir) {
        case 1:  return  py;    // y ascending
        case 2:  return -py;    // y descending
        case 3:  return -px;    // x descending
        default: return  px;    // x ascending
    }
}

// Sort each channel's bucket the way LevelTools::sortChannelOrderObjects does:
// ord first, then the axis coordinate TRUNCATED TO AN INT (so two objects in
// the same integer bucket are not separated by position at all), then uid.
// The direction comes from the FIRST 2900 in uid order that switches TO this
// channel -- not from the objects in it, and not from the level's rotation.
inline void buildRotQueue() {
    g_rotQBeg.fill(0);
    g_rotQEnd.fill(0);
    g_rotQChans = 0;
    if (g_rotChanWide) {   // --rotchanwide: the slots (see rotSlotOf)
        g_rotSlot.fill(-1);
        for (int i = 0; i < 16; ++i) g_rotSlot[(size_t)i] = (int16_t)i;
        bool used[16] = {};
        std::vector<int> high;
        auto note = [&](int c) { if (c < 0 || c > 255) return; if (c <= 15) used[c] = true; else if (std::find(high.begin(), high.end(), c) == high.end()) high.push_back(c); };
        for (const RotQEntry& e : g_rotQ) { note(e.chan); if (e.swarm && e.id == 2900) note(e.swch); }
        std::sort(high.begin(), high.end());
        int freeSlot = 0;
        for (int c : high) { while (freeSlot < 16 && used[freeSlot]) ++freeSlot; if (freeSlot >= 16) break; g_rotSlot[(size_t)c] = (int16_t)freeSlot; used[freeSlot] = true; }
    }
    if (g_rotQ.empty()) return;
    // Pass 1: the direction of each channel, from the first switcher that
    // names it. "First" is array order, which is uid order.
    std::array<int, 17> dir{};
    dir.fill(0);
    std::vector<const RotQEntry*> byUid;
    byUid.reserve(g_rotQ.size());
    for (const RotQEntry& e : g_rotQ) byUid.push_back(&e);
    std::sort(byUid.begin(), byUid.end(),
              [](const RotQEntry* a, const RotQEntry* b) { return a->uid < b->uid; });
    for (const RotQEntry* e : byUid) {
        if (!e->swarm || rotSlotOf(e->swch) < 0) continue;
        if (e->skip) continue;                            // --rotqgdarray: not in the array the game reads the direction from
        if (g_rotQDirPlain && (g_rotSpawnType.count(e->uid) || g_rotNotInArray.count(e->uid))) continue;   // --chandirplain: the game's array holds no touch / spawn trigger at all
        if (dir[(size_t)rotSlotOf(e->swch)]) continue;    // first one wins
        if (e->rotIdx < 0 || (size_t)e->rotIdx >= g_rotTrig.size()) continue;
        const RotTrig& rt = g_rotTrig[(size_t)e->rotIdx];
        dir[(size_t)rotSlotOf(e->swch)] = rotQDirection(rt.rawRot, rt.flipX != 0);
    }
    // Pass 2 + 3: bucket by channel, then sort inside each bucket.
    std::stable_sort(g_rotQ.begin(), g_rotQ.end(),
                     [](const RotQEntry& a, const RotQEntry& b) {
                         return a.chan < b.chan;
                     });
    size_t i = 0;
    while (i < g_rotQ.size()) {
        size_t j = i;
        const int ch = g_rotQ[i].chan;
        while (j < g_rotQ.size() && g_rotQ[j].chan == ch) ++j;
        const int chSlot = rotSlotOf(ch);
        const int d = (chSlot >= 0 && dir[(size_t)chSlot]) ? dir[(size_t)chSlot] : 4;
        std::sort(g_rotQ.begin() + (long long)i, g_rotQ.begin() + (long long)j,
                  [d](const RotQEntry& a, const RotQEntry& b) {
                      if (a.ord != b.ord) return a.ord < b.ord;
                      const int ka = (int)((float)a.ord
                                           + (float)rotQAxis(d, a.px, a.py));
                      const int kb = (int)((float)b.ord
                                           + (float)rotQAxis(d, b.px, b.py));
                      if (ka != kb) return ka < kb;
                      return a.uid < b.uid;
                  });
        if (chSlot >= 0) {
            g_rotQBeg[(size_t)chSlot] = (int)i;
            g_rotQEnd[(size_t)chSlot] = (int)j;
            // `k < 32` is the same 32-bit cursor limit step.hpp's `idx < 32`
            // obeys. A queue longer than that is REFUSED before it is used
            // (cli.hpp, right after loadRotQueue), so the truncation here is
            // unreachable rather than merely unlikely.
            uint64_t m = 0;
            for (size_t k = i; k < j && k < 64; ++k) m |= (uint64_t)1 << k;
            g_rotQChanMask[(size_t)chSlot] = m;
            ++g_rotQChans;
        }
        i = j;
    }
}

// Read the MOD's rotgameplay.txt (solver.hpp has written it for a while; until
// now nothing read it). Joins to g_rotTrig by uid, so it runs AFTER the level.
inline bool loadRotQueue(const std::string& path) {
    std::ifstream in(path);
    if (!in) return false;
    std::unordered_map<int, int> byUid;
    for (size_t k = 0; k < g_rotTrig.size(); ++k)
        byUid[g_rotTrig[k].uid] = (int)k;
    std::string line;
    std::getline(in, line);                       // header
    g_rotQ.clear();
    while (std::getline(in, line)) {
        RotQEntry e{};
        int sord = 0, sordd = 0, spx = 0, target = 0, chanChanged = 0;
        const int n = std::sscanf(
            line.c_str(), "%d,%d,%lf,%lf,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d",
            &e.uid, &e.id, &e.px, &e.py, &e.chan, &e.ord, &sord, &sordd, &spx,
            &target, &chanChanged, &e.swarm, &e.chanOnly, &e.swch);
        // The last three columns are "-,-,-" for an object that HAS no such
        // fields -- a 2899 is a GameOptionsTrigger and carries none of
        // m_changeChannel / m_channelOnly / m_targetChannelID (the dumper wrote
        // whatever memory sat at those offsets until 2026-09-10). Such a row is
        // still a queue resident and must not be dropped: `n < 14` alone would
        // silently remove all ten of lv22's 2899s from the queue, which is a
        // behaviour change and not the hygiene this was.
        //
        // The sentinels are the values every consumer already refuses --
        // swarm 0 (frames.hpp:384, cli.hpp:1825), swch -1 (step.hpp:390's
        // `swch >= 0`) -- so an absent field cannot be read as a present one.
        static const std::string kAbsent = ",-,-,-";
        const bool absent = line.size() >= kAbsent.size()
                            && line.compare(line.size() - kAbsent.size(),
                                            kAbsent.size(), kAbsent) == 0;
        if (n == 11 && absent) {
            e.swarm = 0;
            e.chanOnly = 0;
            e.swch = -1;
        } else if (n < 14) {
            continue;
        }
        const auto it = byUid.find(e.uid);
        e.rotIdx = (it == byUid.end()) ? -1 : it->second;
        e.skip = (g_rotQGdArray && g_rotNotInArray.count(e.uid)) ? 1 : 0;
        e.orbBoxes.clear();
        if (const auto so = g_rotSpawnOnly.find(e.uid); so != g_rotSpawnOnly.end()) { e.skip = 1; e.orbBoxes = so->second; }
        g_rotQ.push_back(e);
    }
    buildRotQueue();
    return true;
}
// --spentrot uid,uid,...: the uids of the 2900s this run had already fired
// before the anchor (--start's t0). The one-shot (firedT) cannot be carried
// through --start, so re-anchoring behind the maze re-fires a spent trigger at
// the next crossing and only the model turns (lv22 t=14,321 uid6337: GD had
// consumed it at t=12,795 and passes straight through; the model turned into
// frame 3 and the whole world broke. A fixup cannot carry the frame, so the
// driver re-stacked the same fixup for 30 iterations and marked time). The
// driver derives it from the gframe transitions (t<t0) in the GD dump and
// passes it in.
inline std::vector<int> g_spentRot;
// --spentpad uid,uid,...: the uids of the PADS this run had already fired
// before the anchor. The same hole one shape down: GD's activatedByPlayer latch
// is permanent for the attempt (collisionCheckObjects drops a latched object at
// the vf560 test, before any shape test), the model keeps it in
// State::usedPad, and --start cannot carry a pointer table. The seeding that
// was there read the boxes the player OVERLAPS at t0, which catches a contact
// still in progress and nothing else; a pad fired earlier and stepped off comes
// back live, and the anchored arm fires it a second time where GD never does.
//
// Measured on lv18 x~25,000, a six blue-pad zig-zag the player re-enters about
// 32 ticks after each first contact: anchoring at t0=18,200 lands between uid
// 12805's two contact runs (18,184 and 18,216-217), the fresh anchor re-fires
// it at 18,216 and edvy closes exactly on kPadBlueVy (0.215 - (-15.595) =
// +15.810). Corpus-wide: 502 static pads, 18 re-entries (lv13/14/18/21, all id
// 67 / type 10), GD fires the second run 0 of 18 and the WHOLE-RUN model 0 of
// 18 -- so this is an instrument defect and not a physics one, and the only
// thing that may move is an anchored comparison.
//
// The producer walks the recording rather than the geometry (py/gdtas/
// padhistory.py). Overlap is the portal latch's rule and NOT a pad's: the blue
// pad's polarity gate in step.hpp runs BEFORE `c.usedPad[slot] = pd`, so a
// gravity pad met with the wrong gravity is neither fired nor consumed, and
// seeding it would suppress a firing GD performs.
inline std::vector<int> g_spentPad;
// A/B switch (--no-spentpad): ignore the list above, i.e. seed only from the
// boxes overlapped at t0, which is what every build before 2026-09-06 did.
inline bool g_spentPadSeed = true;
// (--norevtoggle, which turned off the reverse-run toggle of a same-frame 2900,
// is gone since the flag clean-up.)

// ---- CONTROL-DISABLED WINDOWS (--ctrlwin t0:t1,...) -------------------------
//
// **id 2899 is not a reverse run but an Options trigger** (GD's
// GameOptionsTrigger). All 10 of lv22's raise/lower m_disableP1Controls, and
// while it is raised **the button is ignored entirely** -- neither a press nor
// the cube's held-button re-jump happens. The windows measured in GD
// (2026-08-18, cfg endtrace=1) are four:
//   t=13,461..14,224 / 18,259..18,612 / 19,152..19,576 / 20,110..20,487
// 1,921 ticks in total. The model thought it could jump there, and this was the
// identity of fixcensus's `m0/mini0/g1/gdg1/sp0.9/air/in1` family (edy=0.000 /
// edvy=-11.180, only the model jumps).
//
// **Why not derive it from the triggers ourselves**: which x crossing makes GD
// raise it is still unsolved. Crossing the same x of the same trigger many times
// fires it only once, and that once is not necessarily the first crossing
// (uid 18316 on the 5th, uid 18086 on the 3rd). Nor is it the distance to the
// player's y (no fire at Δ=1,236, fires at Δ=1,324). The gate is GD's camera or
// something like it, which the current model does not have. **Firing on a guess
// does more harm than good** (burning uid 18315 at its first crossing t=10,673
// creates 393 ticks of control loss that GD does not have, and on top of that
// misses the real window). So the windows are passed only "when GD knows them":
// section-anchor replays (fixcensus / quick_regress / the driver's re-anchor)
// already receive gframe and pmin/pmax from the GD dump, so this fits the same
// scheme. A cold run from the head has no such information and the model jumps
// as before (an unresolved hole).
inline std::vector<std::pair<long long, long long>> g_ctrlWin;

// --ctrlwinrelease (on by default, --no-ctrlwinrelease is the off arm): the controls flag an anchor carries (hist ctrlOff, State::ctrlT) is let go where the recorded windows say the game let it go. The Options trigger that closes a window
// can be one nobody here runs (a Collision trigger that activates the Options' group: the trigger shadow has no collision blocks there), so the carried flag stood after the window and every press was ignored (a custom
// level, the window 3135..4004 closed in the game on 4005; the UFO's press at 4042 flapped in the game on 4044 and not in the model). Only inside the recording's reach (g_ctrlTrigFrom), only for a window that
// was open at the anchor's tick or later, and only on a tick whose neighbour is out of every window.
inline bool g_ctrlWinRelease = true;   // on by default; --no-ctrlwinrelease is the off arm
inline std::atomic<long long> g_ctrlWinReleasedN{0};   // --ctrlwinrelease: the state steps (one per searched state and tick, not per tick) that let the carried flag go; printed once per call
inline bool ctrlOffAt(long long t) {
    for (const auto& w : g_ctrlWin)
        if (t >= w.first && t <= w.second) return true;
    return false;
}
// --ctrlwinlag: the window's first tick still takes the button as it is; the window holds it at 0
// from the second tick on. A custom level's ship, its window 7,271..7,331 (the ctrlOff column), five
// plans in GD that differ only in the press:
//   held from 7,270, released by the plan on 7,272  thrust 7,270-7,271, falls from 7,272
//   held from 7,270, released by the plan on 7,292  the same rows: the window released it on 7,272
//   held from 7,269                                  thrust 7,269-7,271, falls from 7,272
//   a fresh press reaching 7,271                     thrust on 7,271, falls from 7,272
//   a fresh press reaching 7,272                     no thrust at all
// So the flag the column shows is raised after the tick's own buttons. The model zeroed 7,271 too.
// `heldBefore` is kept for the callers; the measurement does not need it.
// On by default since 2026-10-06; --no-ctrlwinlag is the off arm.
inline bool g_ctrlWinLag = true;
inline bool ctrlInputOffAt(long long t, bool heldBefore) {
    (void)heldBefore;
    // (always on: the switch --ctrlliftlag is removed)
    // --ctrlliftlag (removed): ...and the lift lags the same tick: the button the model's input at t stands for is
    // GD's at the end of t - 1, which a flag still raised then refuses, so t is refused while t - 1 is in the window,
    // whatever t is. The custom level of --ctrlwintrig (removed): a ship held across its window's lift (window 13,404..13,551)
    // thrusts from 13,553 in GD (vy -4.732 on 13,552, -4.624 on 13,553); the model, refusing only inside the window,
    // thrust from 13,552.
    if (g_ctrlWinLag) return ctrlOffAt(t - 1);
    if (!ctrlOffAt(t)) return false;
    return !g_ctrlWinLag || ctrlOffAt(t - 1);
}
// --ctrlwin2 / --ctrlwinp2 (--ctrlwinp2 on by default since 2026-10): the windows above are player 1's m_controlsDisabled, and
// the Options trigger switches the two players separately (processOptionsTrigger 0x223d50: +0x754
// calls disable/enablePlayerControls on player 1, +0x758 on player 2). --ctrlwin2 carries the second
// body's own windows (the dump's p2ctrlOff). A custom level's dual robot: an Options trigger with
// only the player-1 box set raises ctrlOff at 7,012, and on the plan's press at 7,035 GD's second
// body jumps (vy +5.615) while the first, held on its band, does not; the model held both. With the
// flag the second half of a dual tick (the removed old tick's stepBoth's second stepOne) read --ctrlwin2 instead of
// --ctrlwin. The replay's window re-push (cli.hpp) is still built from --ctrlwin alone: a second-body
// window that lifts under a held button is not measured.
inline std::vector<std::pair<long long, long long>> g_ctrlWin2;
inline bool ctrlOff2At(long long t) {
    for (const auto& w : g_ctrlWin2)
        if (t >= w.first && t <= w.second) return true;
    return false;
}
// Whether the body being stepped takes no button at t: the second half reads its own windows
// under --ctrlwinp2.
inline bool ctrlWinReleasedAt(long long t, long long seedT) {   // --ctrlwinrelease: a recorded window that reached the anchor's tick has closed before t
    if (g_ctrlWin.empty() || seedT < 0 || ctrlOffAt(t) || ctrlOffAt(t - 1)) return false;
    for (const auto& w : g_ctrlWin)
        if (w.second >= seedT && w.second < t - 1) return true;
    return false;
}
inline bool ctrlBodyInputOffAt(long long t, bool secondHalf) {
    if (!secondHalf) return !g_ctrlWin.empty() && ctrlInputOffAt(t, false);
    if (g_ctrlWinLag) return ctrlOff2At(t - 1);
    if (!ctrlOff2At(t)) return false;
    return !g_ctrlWinLag || ctrlOff2At(t - 1);
}
// --ctrlwintrig (removed): past what the recorded windows cover (g_ctrlTrigFrom, the recording's reach), player
// 1's controls follow the Options triggers the player's x has crossed, on a level with no gameplay rotation (lv22's
// rotated crossings are the unresolved gate above). A custom level's five windows all come out of its ten optp1
// 2899s that way: from the tick x reaches a raising one's cx to the tick before it reaches the lowering one's
// (2,737..3,094, 4,264..4,494, 10,910..11,032, 13,404..13,551); the fifth, raised by a spawn-triggered 2899, starts
// 11 ticks after its crossing, so a touch- or spawn-triggered row makes the state unknown (no window). The window
// at 13,404 began past the 12,483 the search call's recording reached, and the model's wave turned on a press GD
// ignored. The column's raise-after-buttons lag (--ctrlwinlag) is the test at both x and the previous tick's x.
struct CtrlTrig {
    double cx;      // world x
    int8_t v;       // 1 disables player 1's controls, -1 enables them
    uint8_t gated;  // touch- or spawn-triggered: not fired by the crossing
    int chan = 0;   // --ctrlwinx (removed): the rotation channel whose bucket holds it (the objrects `chan` column)
};
inline std::vector<CtrlTrig> g_ctrlTrigs;   // sorted by cx at load
// The Options triggers of the body's own rotation channel (always on since F8): on a level that turns its gameplay (lv22) an Options trigger fires from the rotation channel's queue, not from the player's x alone
// (ctrlWinXOffNow stands aside there). Measured on lv22's ten optp1 2899s over every attempt of one cold: every tick GD's ctrlOff changed is a tick whose x crossing took a trigger whose `chan` is the channel the player
// is in (the dump's rotch; the same x crossed in another channel changes nothing), 9 of 9 events, 2 channel-matching crossings left the flag as it was (already raised). So the rule is the x crossing AND chan == the
// body's channel, and what it leaves is a STATE (a trigger of another channel does not undo it): the crossing a tick takes raises / lowers State::ctrlT -- the same "the controls are refused from the next tick on"
// that a touched Options trigger sets (--ctrltouch), read by the same gates (step.hpp's no-control gate, the shadow's head). Without it the window's start past the recording's reach (lv22 t=18206, uid 18084) is
// unknown, and the model jumps on a button GD ignores (iterations 12 and 13 of the 14-iteration cold).
// the last non-gated Options trigger the x moving from xp to xn crosses in channel `chan`: 1 raises, 0 lowers, -1 none. A reversed run (State::rev: x falls) crosses leftward, trigger by trigger from the
// right (lv22 t=19098: a window opens at x 21434.4 on the crossing of 21435 from the right, and closes at 19521 on the way right through 21465 -- both tick's channel matches the trigger's)
inline int ctrlChanCrossed(double xp, double xn, int chan, bool back) {
    int r = -1;
    if (!back) {
        for (const CtrlTrig& t : g_ctrlTrigs) {
            if (t.cx > xn) break;
            if (t.cx <= xp || t.gated || t.chan != chan) continue;
            r = t.v == 1 ? 1 : 0;
        }
    } else {
        for (size_t i = g_ctrlTrigs.size(); i-- > 0;) {
            const CtrlTrig& t = g_ctrlTrigs[i];
            if (t.cx < xn) break;
            if (t.cx >= xp || t.gated || t.chan != chan) continue;
            r = t.v == 1 ? 1 : 0;
        }
    }
    return r;
}
inline long long g_ctrlTrigFrom = -1;        // the tick past which they answer (cli.hpp)
// --ctrlcrossdual (default off): the x-crossed Options triggers of the body's channel also set the controls flags in a DUAL section: player 1's (State::ctrlT, which ctrlCrossedApply left alone while dual)
// and the second body's (State::ctrlT2, from the optp2 column: 1 raises, -1 lowers). GD's ctrlOff / p2ctrlOff columns are the two flags and are independent: in a custom level's dual section the second body takes a press exactly
// when its own p2ctrlOff is 0 (14 of 14 presses, p1's ctrlOff either way), and each of them changes on the tick whose x crosses an optp1 / optp2 Options trigger (objrects optp1 / optp2).
inline bool g_ctrlCrossDual = false;
struct CtrlTrig2 { double cx; int8_t v; uint8_t gated; int chan = 0; };   // optp2 of an Options trigger: 1 disables the second body's controls, -1 enables them
inline std::vector<CtrlTrig2> g_ctrlTrigs2;   // sorted by cx at load
// the last non-gated optp2 Options trigger of channel chan that the x moving from xp to xn crosses: 1 raises, 0 lowers, -1 none (ctrlChanCrossed's rule)
inline int ctrlChanCrossed2(double xp, double xn, int chan, bool back) {
    int r = -1;
    if (!back) {
        for (const CtrlTrig2& t : g_ctrlTrigs2) {
            if (t.cx > xn) break;
            if (t.cx <= xp || t.gated || t.chan != chan) continue;
            r = t.v == 1 ? 1 : 0;
        }
    } else {
        for (size_t i = g_ctrlTrigs2.size(); i-- > 0;) {
            const CtrlTrig2& t = g_ctrlTrigs2[i];
            if (t.cx < xn) break;
            if (t.cx >= xp || t.gated || t.chan != chan) continue;
            r = t.v == 1 ? 1 : 0;
        }
    }
    return r;
}
// 1 off, 0 on, -1 unknown (the last trigger at or behind x is gated)
inline int ctrlTrigStateAt(double x) {
    int st = 0;
    for (const CtrlTrig& t : g_ctrlTrigs) {
        if (t.cx > x) break;
        st = t.gated ? -1 : (t.v == 1 ? 1 : 0);
    }
    return st;
}
inline bool ctrlTrigInputOff(long long t, double x, double xPrev) {
    if (g_ctrlTrigs.empty() || t <= g_ctrlTrigFrom) return false;
    if (g_ctrlWinLag) return ctrlTrigStateAt(xPrev) == 1;
    return ctrlTrigStateAt(x) == 1 && (!g_ctrlWinLag || ctrlTrigStateAt(xPrev) == 1);
}
inline long long g_ctrlOpenT0 = -1;
inline double g_ctrlOpenX0 = 0.0;
inline double g_ctrlOpenEnd = std::nan("");   // NaN: not resolved yet; -1e18: the level names no end
inline double ctrlOpenEndX() {
    if (!std::isnan(g_ctrlOpenEnd)) return g_ctrlOpenEnd;
    g_ctrlOpenEnd = -1e18;
    int raise = -1;
    for (size_t i = 0; i < g_ctrlTrigs.size(); ++i)
        if (g_ctrlTrigs[i].v == 1 && !g_ctrlTrigs[i].gated && g_ctrlTrigs[i].cx <= g_ctrlOpenX0 + 0.5) raise = (int)i;
    if (raise < 0) return g_ctrlOpenEnd;
    for (size_t i = (size_t)raise + 1; i < g_ctrlTrigs.size(); ++i)
        if (g_ctrlTrigs[i].v == -1 && !g_ctrlTrigs[i].gated && g_ctrlTrigs[i].chan == g_ctrlTrigs[(size_t)raise].chan
            && g_ctrlTrigs[i].cx > g_ctrlTrigs[(size_t)raise].cx) {
            g_ctrlOpenEnd = g_ctrlTrigs[i].cx;
            break;
        }
    return g_ctrlOpenEnd;
}
// the button at t is refused: the window was open at the end of t - 1 and the body had not reached the lowering trigger by then
inline bool ctrlWinXInputOff(long long t, double xPrev) {
    // (always on: the switch --ctrlwinx is removed)
    // --ctrlwinx (removed), with the caller's --ctrlwinopen t0:x0: a window GD's recording left OPEN at its last tick closes at the Options trigger that
    // lowers it. --ctrlwin carries only what the recorded attempt saw, and an attempt that dies inside a window ends it there (repair.hpp windows()), so the
    // model owned the tick the window began and not where it ends: past the recording it let the button through again, planned a turn GD ignores, and died
    // at the next zig-zag of the same corridor a few ticks later, once per iteration -- a custom level's 30 px wave corridor, window 18,097..18,319, died
    // at 18,098, 18,100, 18,104, 18,108, 18,110, ... and every iteration's death was recorded as one more tick of the window. The level says where it ends: the
    // raising trigger is the last optp1 2899 behind x0 (the player's x on the tick the window opened), and the lowering one is the next trigger of the same
    // channel that lowers it. This is the rotated-level answer to --ctrlwintrig (removed), which stands aside whenever the level turns its gameplay (its gate, which
    // crossing raises a trigger, is the rotation queue's cursor there); the window's START stays the recording's, and only its END is taken from the level.
    // One body in a plain frame moving right, the lag as --ctrlwin's own (the button at t is refused when t - 1 is inside the window).
    // On since 2026-10-27: the custom level with the corridor goes from 7 handoffs to 0, every other level unchanged.
    if (g_ctrlOpenT0 < 0 || t - 1 < g_ctrlOpenT0) return false;
    const double e = ctrlOpenEndX();
    return e > -1e17 && xPrev < e;
}
// a wave's button with no lag (--ctrlwavenow (removed)): the window is open on t itself
inline bool ctrlWinXOffNow(long long t, double x) {
    if (g_ctrlOpenT0 < 0 || t < g_ctrlOpenT0) return false;
    const double e = ctrlOpenEndX();
    return e > -1e17 && x < e;
}
inline bool ctrlOffNowAt(long long t, bool secondHalf, double x) {
    if (secondHalf) {
        if (ctrlOff2At(t)) return true;
    } else if (!g_ctrlWin.empty() && ctrlOffAt(t)) {
        return true;
    }
    return !secondHalf && !g_ctrlTrigs.empty() && t > g_ctrlTrigFrom && g_rotTrig.empty()
           && ctrlTrigStateAt(x) == 1;
}

inline void toFrame(int f, double X, double Y, double& u, double& v) {
    switch (f & 3) {
        case 0:  u =  X; v =  Y; break;
        case 1:  u = -Y; v =  X; break;   // rot 90:  travel -Y
        case 2:  u = -X; v = -Y; break;   // rot 180: travel -X (the reverse runs)
        default: u =  Y; v = -X; break;   // rot 270 (= -90): travel +Y
    }
}
inline void fromFrame(int f, double u, double v, double& X, double& Y) {
    switch (f & 3) {
        case 0:  X =  u; Y =  v; break;
        case 1:  X =  v; Y = -u; break;
        case 2:  X = -u; Y = -v; break;
        default: X = -v; Y =  u; break;
    }
}
struct UnlinkTrig {
    double cx;   // world x
    int8_t v;    // 1 unlinks, -1 links again
};
inline std::vector<UnlinkTrig> g_unlinkTrigs;   // sorted by cx at load
// The level is in two-player mode (levelsettings `twoPlayer=1`, the mod writes it only then): the second body is a
// player of its own with a button of its own (a plan's input bit 1), and no gravity portal either one crosses flips
// the other -- the link a dual portal makes does not exist. 0 on every level without the key.
inline int g_twoPlayer = 0;
// Solving ONE body of a two-player level against the other's plan. `--ghostlevels <file>` (lines `tick,level`) names the button the OTHER body
// (the second slot of the State) takes at each tick -- the effect level, as a `--replay` of its plan writes in the `act`/`act2` column -- and makes
// that body a ghost: it is stepped with its plan (its speed portals still count) but its death ends nothing. The search then branches the first
// slot's button only. `--swapbodies` puts the level's SECOND player into the first slot (and the first into the second) before the call begins, so
// that every rule of the search, which reads the first slot, serves the other player; `--bodybit N` writes the plan's levels as bit N-1 of the mask
// (`input=<press>,<level << (N-1)>`), 2 for the second player. All three are off (0 / empty / 1) and change nothing without a two-player level.
inline bool g_ghostOn = false;
inline long long g_ghostBase = 0;
inline std::vector<uint8_t> g_ghostLvl;
inline bool g_swapBodies = false;
inline int g_bodyBit = 1;
inline int g_startAct2 = -1;   // --startact2 <0|1>: the second player's button as the anchor's tick left it (-1 = not said)
// Set by a SEARCH call on a two-player level that has both bodies (cli.hpp, before the search): the call searched the first body against a ghost that holds
// nothing, and cliMain then searches the second against the first's plan (cliMain's second pass) and writes the two as one mask plan.
inline bool g_twoBodyCall = false;
// The level has a dual-ON portal (objrects type 23: GJBaseGameLayer::toggleDualMode can birth the second body inside a call). Set by the loader, cleared by the reset
// with every other level-derived global, so a second level in one process does not read the last one's.
inline bool g_levelHasDualOn = false;
// ...and this call is a two-player level's search from an anchor that has ONE body (init.dual = 0) in such a level: the first body is searched against an idle
// ghost, and cliMain starts the second body's pass at the first body's BIRTH (the first tick of its walk with the second body present), from the walk's State
// there. Plan masks stay shared (bit 0 and 1 together) until a birth is found.
inline bool g_twoBodyBirthMode = false;
// --pinrows <file> (lines `tick,x,y`): the ticks where GD holds PLAYER 1 on a spot the physics does not give it -- a Teleport trigger (3022) that a Spawn
// loop fires again every tick, onto a target a Move trigger is carrying, with the controls off: x stays where the teleport put it, y follows the target, and
// vy reads 0 (measured on a custom two-player level, t=3..168: x 644.5 throughout, y 2085 -> 2055, the button of either player doing nothing). The model
// fires a teleport trigger once, at the crossing, so from the next tick it lets the body fall and run on. With the rows the caller recorded (the pinned ticks
// of GD's own attempt: x did not move), the first player's body is put at the recorded (x, y) at the end of each such tick, vy 0, off the ground.
// Player 1 only: in a two-player level's swapped pass that is the second slot. Empty (every call that was not given the file) changes nothing.
// A row with only `tick,x` (y = NaN) pins x alone: GD re-sets the player's x every tick (a Spawn/Item Compare loop firing an ignore-Y
// teleport -- custom level, x 435.000 for 3,000 ticks while y fell and landed under the physics), and the body's y, vy and contacts stay the model's own.
struct PinRow {
    long long t;
    float x, y;
};
inline std::vector<PinRow> g_pinRows;   // sorted by t
inline int ghostLevelAt(long long t) {
    const long long i = t - g_ghostBase;
    return (i >= 0 && i < (long long)g_ghostLvl.size()) ? (int)g_ghostLvl[(size_t)i] : 0;
}
// --p2taps (default OFF): in a two-player level a Tap trigger (1595) is fired by the SECOND player's press edge and armed by the first
// player's x (cli.hpp itemGates). The second player's button by tick for a walk of a plan (--replay: the plan's bit 1, set before the walk);
// the search's own passes read the ghost's levels (ghostLevelAt) instead.
inline bool g_p2Taps = false;
// --p2tappress (default OFF, two-player levels, the per-body wrapper): a Tap trigger (1595) of a two-player level that player 1's plan arms
// (its x passes the Tap's) gets a press of the SECOND player's a few ticks later, forced into the second body's pass -- the one thing a search that
// holds the other body on nothing cannot ask for. The model does not know what the Tap opens (its chain is not in the level data), so the press is
// made blind, once, and the game's own recording of that attempt (the moving geometry the loop keeps) shows the door open to every later call.
// `--mustpress t0:t1,...` (set by the wrapper for its second pass, or by hand): the searched body's button is 1 on ticks t0..t1 and 0 on t1+1,
// whatever the search would have chosen.
inline bool g_p2TapPress = false;
inline std::vector<std::pair<long long, int>> g_mustPress;   // (tick, level), sorted by tick
inline int mustPressAt(long long t) {
    if (g_mustPress.empty()) return -1;
    size_t lo = 0, hi = g_mustPress.size();
    while (lo < hi) {
        const size_t m = (lo + hi) / 2;
        if (g_mustPress[m].first < t) lo = m + 1;
        else hi = m;
    }
    return (lo < g_mustPress.size() && g_mustPress[lo].first == t) ? g_mustPress[lo].second : -1;
}
inline std::vector<uint8_t> g_p2ReplayLvl;
inline long long g_p2ReplayBase = 0;
inline int secondLevelAt(long long t) {
    if (g_ghostOn) return ghostLevelAt(t);
    const long long i = t - g_p2ReplayBase;
    return (i >= 0 && i < (long long)g_p2ReplayLvl.size()) ? (int)g_p2ReplayLvl[(size_t)i] : 0;
}
// --tapbyplayer (default off): a Touch trigger (1595) hears the buttons its own columns name (triggers.hpp tapByOf), as the game's playerButton does. [M] rig calib_p2tap, the mod's package of 2026-11-29: in a
// two-player level, dual or not, a trigger with neither "dual mode" (89) nor "player" (198) counts the press edges of both buttons; 198 = 1 / 2 only that player's; 89 only the second player's; 89 with 198 = 1
// none. A press of one button while the other is held counts; both on one tick are one. Without the flag every Tap is player 1's (--p2taps: the second player's, for all of them).
inline bool g_tapByPlayer = false;
// The edges of tick t, from the searched body's button (`own`, `ownPrev`). In a two-player level the other button is read as the shadow's pass reads it (shadow_step.hpp in2e): the ghost's plan in a swapped pass
// (the searched body is player 2) and in a search against a ghost; the plan's bit 1 in a walk (--replay); else the one plan drives both buttons (a two-player level's search with one body writes mask 3).
inline ButtonEdges buttonEdges(int own, int ownPrev, long long t) {
    int a = own != 0, ap = ownPrev != 0, b = 0, bp = 0;
    if (g_twoPlayer) {
        if (g_swapBodies) { b = a; bp = ap; a = ghostLevelAt(t) != 0; ap = ghostLevelAt(t - 1) != 0; }
        else if (g_ghostOn && !g_twoBodyBirthMode) { b = ghostLevelAt(t) != 0; bp = ghostLevelAt(t - 1) != 0; }
        else if (!g_ghostOn && !g_p2ReplayLvl.empty()) { b = secondLevelAt(t) != 0; bp = secondLevelAt(t - 1) != 0; }
        else { b = a; bp = ap; }
    }
    ButtonEdges e;
    e.press = ((a && !ap) ? 1 : 0) | ((b && !bp) ? 2 : 0);
    e.release = ((!a && ap) ? 1 : 0) | ((!b && bp) ? 2 : 0);
    return e;
}
// Whether the pair is unlinked during a tick that starts at (u, v) in `frame`: a gravity portal of one body flips the other
// (step 5's partner call) only while it is not. A two-player level is unlinked throughout, with or without --dualbornlinked (removed).
inline bool unlinkTrigAt(int frame, double u, double v) {
    if (g_unlinkTrigs.empty()) return false;
    double X = u, Y = v;
    if (frame & 3) fromFrame(frame, u, v, X, Y);
    int8_t st = -1;
    for (const UnlinkTrig& t : g_unlinkTrigs) {
        if (t.cx > X) break;
        st = t.v;
    }
    return st == 1;
}
inline bool dualUnlinkedAt(int frame, double u, double v) {
    if (g_twoPlayer) return true;
    return unlinkTrigAt(frame, u, v);
}
// The travel coordinate of a world point in this frame (what `cx` becomes).
inline double frameU(int f, double X, double Y) {
    double u, v;
    toFrame(f, X, Y, u, v);
    return u;
}
// ...and the PERPENDICULAR one (what `cy` becomes). A 2900 fires only when the
// player's box overlaps it on this axis -- see the gate in applyRotation.
inline double frameV(int f, double X, double Y) {
    double u, v;
    toFrame(f, X, Y, u, v);
    return v;
}

// ---- turning one object into a frame's coordinates -------------------------
//
// What has to come along:
//   - the box: centre through toFrame, hw/hh swapped on the odd frames
//   - `rot`: the object's own turn is measured against the screen, so it moves
//     with the frame (used by the oriented rings and the dash angle)
//   - the slope line (sy0/sy1 are absolute heights at the box's left/right
//     edge): a turned slope is a different line, so the two endpoints are
//     carried as points and re-read
//   - tpY (an absolute target y for a teleport) becomes the target's v
inline void turnObj(Obj& o, int f) {
    if ((f & 3) == 0) return;
    const double cx = o.cx, cy = o.cy;
    double u, v;
    toFrame(f, cx, cy, u, v);
    // the slope's two surface points, in world, before the box moves
    const double sxL = cx - o.hw, sxR = cx + o.hw;
    const double syL = o.sy0, syR = o.sy1;
    o.cx = u; o.cy = v;
    if (f & 1) std::swap(o.hw, o.hh);
    o.rot += 90.0 * (f & 3);
    if (o.slope) {
        double uL, vL, uR, vR;
        toFrame(f, sxL, syL, uL, vL);
        toFrame(f, sxR, syR, uR, vR);
        if (uL <= uR) { o.sy0 = vL; o.sy1 = vR; }
        else          { o.sy0 = vR; o.sy1 = vL; }
    }
    if (o.tpY != 0.0) {
        double tu, tv;
        toFrame(f, cx, o.tpY, tu, tv);
        o.tpY = tv;
    }
    // the exit half is a POINT of its own (its x is not the portal's cx), so
    // it turns as one -- the teleport block reads its v as the target
    if (o.tpEx != 0.0 || o.tpEy != 0.0) {
        double eu, ev;
        toFrame(f, o.tpEx, o.tpEy, eu, ev);
        o.tpEx = eu; o.tpEy = ev;
    }
}

}  // namespace dp
