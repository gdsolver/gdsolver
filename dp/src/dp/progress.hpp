#pragma once
// Live progress of the layer loop, for whoever is watching from another thread.
//
// The CLI reports progress by printing a line every 500 ticks; in the mod the solver runs on a
// worker thread with the game's own frame carrying on beside it, and a printed line goes
// nowhere. So the same three numbers -- how far the layer loop has got, where the frontier's
// leader is, and how many states are alive -- are published here as well.
//
// Written by the search, read by anyone. Nothing in the search ever reads them back, so the
// stores are relaxed: a UI that samples a tick late is not wrong in any way that matters.
#include <atomic>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "dp/constants.hpp"

namespace dp {

struct SearchProgress {
    // `from` is the layer the search RESUMES AT, not zero. A tail solved from a re-anchor at
    // t=18,656 starts there, so a bar drawn as tick/horizon would open at 36% and a watcher
    // would read it as "already a third of the way". The span is horizon - from.
    std::atomic<long long> from{0};
    std::atomic<long long> tick{0};      // the layer being processed
    // The last layer the loop CAN process, so that tick/horizon is a fraction that reaches 1
    // exactly when the search runs out of layers. It is not `--horizon`: that bounds the PLAN,
    // and the loop deliberately runs on to t0 + 2*horizon before taking a survivor, or stops
    // earlier at the end of the level. A search that solves, empties its frontier or trips the
    // memory budget still ends before this -- the bar is an upper bound, not a promise.
    std::atomic<long long> horizon{0};
    std::atomic<double> x{0.0};          // frontier leader's x
    std::atomic<size_t> alive{0};        // states in the frontier
    std::atomic<bool> running{false};

    void begin(long long f, long long h) {
        from.store(f, std::memory_order_relaxed);
        horizon.store(h, std::memory_order_relaxed);
        tick.store(f, std::memory_order_relaxed);
        x.store(0.0, std::memory_order_relaxed);
        alive.store(0, std::memory_order_relaxed);
        running.store(true, std::memory_order_release);
    }
    void layer(long long t, double leadX, size_t n) {
        tick.store(t, std::memory_order_relaxed);
        x.store(leadX, std::memory_order_relaxed);
        alive.store(n, std::memory_order_relaxed);
    }
    void end() { running.store(false, std::memory_order_release); }
};

inline SearchProgress g_progress;

// ---- checkpoints: candidate lineages for the caller to fly, and the caller's off switch ----
//
// A caller that can fly a plan while the search runs (the mod's repair loop) asks the game early
// whether the model is right, instead of waiting for the whole search and flying its answer.
// At fixed LAYERS of the search (kCheckpointOffsets below, counted from the anchor) the search
// publishes the lineage of its frontier's first state, cut at that layer. The caller flies the
// checkpoints IN ORDER and judges each one: it survived to its last tick, or the game killed it
// strictly inside. A kill means the model was wrong somewhere on that lineage, so the caller
// cancels the search, learns from the death, and solves the same question again.
//
// WHY IT IS DETERMINISTIC. Everything that decides the outcome is a function of the search and
// the game, never of the clock:
//
//   * a checkpoint is a LAYER, not a moment, and its lineage is read on the search thread at that
//     layer -- the same call publishes the same checkpoints every time;
//   * the caller judges checkpoints in order, one flight each, and never skips one because it is
//     behind -- skipping on a backlog is exactly how wall time would get back in;
//   * the search does not finish until every checkpoint it published has been judged
//     (waitForJudgement in cli.hpp). A search that reaches the goal while flights are still in the
//     air waits for them, so "the search finished first" and "the game refuted it first" cannot
//     race. A cancelled search is thrown away whole, so how far it had got when the cancel landed
//     changes nothing but the wall clock.
//
// An earlier version published the frontier's lowest common ancestor instead (every plan the call
// can still emit starts with it, so a death inside it is a death of the call's answer). It was
// sound but slow: on lv22 the frontier stayed forked for 1,450-11,600 ticks past the deaths it
// needed to cover, and a cancelled call had no verdict for the ladder to book (2026-09-17). A
// checkpoint makes the weaker claim -- "the model is wrong on this lineage" -- and the caller acts
// on it by learning and re-solving rather than by standing in for the call's answer.
//
// Rules the publisher keeps:
//
//   * NO ARENA INDEX CROSSES THIS BOUNDARY. The lineage is materialised into `input=` edges on the
//     search thread before the lock is taken; the mark-compact GC renumbers nodes.
//   * `enabled` keeps this free when nobody is listening: with no subscriber the search publishes
//     nothing, waits for nothing and prints nothing, so the CLI's work and output are unchanged.

// Layers past the anchor at which a checkpoint is published: doubling to 4,800, then every 4,800.
// Deaths cluster within a few hundred ticks of the anchor, and every flight replays the level
// from its start, so a dense late schedule would cost game time and buy little.
inline bool isCheckpointLayer(long long d) {
    if (d == 150 || d == 300 || d == 600 || d == 1200 || d == 2400) return true;
    return d >= 4800 && d % 4800 == 0;
}

struct SearchCheckpoints {
    struct Point {
        long long t0 = 0;      // the anchor the search runs from (--start's tick)
        long long tick = 0;    // the checkpoint layer: the last tick the lineage carries
        // `input=press,level`, through the plan writer's own latency conversion (planEdges)
        std::vector<std::pair<long long, int>> edges;
    };
    std::atomic<bool> enabled{false};   // a subscriber exists
    // The caller has stopped caring about this search. Read by the layer loop with or without a
    // subscriber: the mod also raises it when its session ends.
    std::atomic<bool> cancel{false};
    // WHICH CALL OWNS THE CHANNEL. Bumped by reset(), which cliMain runs at the start of every
    // call AND on the way out of it. A judgement names the call it is about, and one for a call
    // that has already returned is refused.
    std::atomic<uint64_t> call{0};
    // How many of this call's checkpoints the caller has judged as surviving. Reset with the call.
    std::atomic<size_t> judged{0};
    std::mutex m;
    std::vector<Point> points;          // this call's checkpoints, in publication order
    uint64_t seq = 0;                   // never restarts, so two calls never share an id

    void reset() {
        std::lock_guard<std::mutex> g(m);
        points.clear();
        ++seq;
        call.store(seq, std::memory_order_release);
        judged.store(0, std::memory_order_release);
    }
    void publish(Point p) {
        std::lock_guard<std::mutex> g(m);
        points.push_back(std::move(p));
    }
    size_t published() {
        std::lock_guard<std::mutex> g(m);
        return points.size();
    }
    // The caller's verdict that checkpoint `index` of call `c` survived. Accepted only in order and
    // only for the call that owns the channel; returns whether it was accepted.
    bool pass(uint64_t c, size_t index) {
        std::lock_guard<std::mutex> g(m);
        if (call.load(std::memory_order_acquire) != c) return false;
        if (index != judged.load(std::memory_order_acquire) || index >= points.size()) return false;
        judged.store(index + 1, std::memory_order_release);
        return true;
    }
};

inline SearchCheckpoints g_check;
// --phaseprof (cli.hpp): per-phase wall time of the layer loop. Print only.
inline bool g_phaseProf = false;
// KEYOBS=1 (env, collide.hpp g_keyObs; printed with --phaseprof's lines): the angle against the dedupe key (search_dp.hpp, before each group's dedupe; print only): the groups and their live children, the distinct keys, the keys whose children
// carry more than one angle, the ones that still do within a quarter turn (a square's box), the children of those, and the children by mode (cube, ball, the rest).
struct RotKeyObs { long long groups = 0, kids = 0, keys = 0, mixed = 0, mixedQ = 0, kidsQ = 0, byMode[3] = {0, 0, 0}; };
inline RotKeyObs g_rotKeyObs;
// ...and, under KEYOBS too, a dual's second exemption bit against the dedupe key (search_dp.hpp, before each group's dedupe; print only). The bit (+0x95a) is read by a ship / ufo / swing only, and a
// flying body whose vy is inside the plain band has it cleared at the head of its next update, before either reader (upd.hpp updateJump). The dual children; the ones with the bit up, by what
// the second body is: [0] a ship / ufo / swing outside the band (the bit decides its next tick), [1] a ship / ufo / wave / swing inside it (cleared before it is read), [2] a wave outside the
// band or a body that does not fly (not read while it stays so). Then the distinct keys of the dual children: as they are, with the bit's term taken out of every key, and with it taken out
// of the [1] children's only -- the keys the bit splits, and the ones it would still split.
struct Boost2Obs { long long groups = 0, dualKids = 0, up[3] = {0, 0, 0}, keys = 0, keysNoBit = 0, keysCanon = 0; };
inline Boost2Obs g_boost2Obs;
// ...and the first body's bit (State::boost) the same way, over every live child (search_dp.hpp; the `boostobs:` line). Its [1] is the narrower class the second body's write-back clears
// (upd.hpp exemptionClearedNext, as far as the State says: a flying body, not dashing, no touched ring, vy inside the part the upright and the upside-down band share); [0] a ship / ufo /
// swing that is not [1]; [2] the rest.
struct Boost1Obs { long long groups = 0, kids = 0, up[3] = {0, 0, 0}, keys = 0, keysNoBit = 0, keysCanon = 0; };
inline Boost1Obs g_boost1Obs;
// ...and what its `setup` bucket is made of (search_dp.hpp): [0] the autonomous triggers' crossings, [1] the group keys, [2] the rotation triggers and the group's own crossings,
// [3] what model.prepare leaves after its own marks, and prepareGroup's: [4] dyn.seek (the moving geometry placed for the tick), [5] dyn.applyTriggers, [6] the near window (the level's
// static objects and dyn.collect NEAR), [7] the ports/pads/orbs/slopes/speeds windows, [8] the touch boxes, coins and follow lists, [9] the ramp veto index and solidOrderInto.
// Seconds, summed over the layers; print only, filled only under --phaseprof.
inline double g_ppSub[10] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
inline long long g_ppGroups = 0, g_ppParents = 0;   // groups placed, parents stepped (each makes up to two children)
inline std::atomic<long long> g_ppKidNs{0};           // thread-time spent stepping children (the work inside the step)
inline long long g_ppStepNs = 0, g_ppSerialGroups = 0;   // wall time of the step blocks, and how many ran on one thread
// --phaseprof: a child's step by part (thread-ns, summed like g_ppKidNs): 0 the checks before the model's tick, 1 the model's tick (Model::advance: the shadow's step, or the old tick), 2 after the tick up to the
// dedupe key (the input note, the on/off world, the late crossings, the gates, the rules, the tightness), 3 the dedupe key, 4 the rest. g_ppKidStepped: the children that reached the tick.
// g_ppSlGcNs: the shadow block store's gc at the end of a layer (wall; it is inside the `cap` bucket).
inline std::atomic<long long> g_ppKidSeg[5] = {};
inline std::atomic<long long> g_ppKidStepped{0};
inline long long g_ppSlGcNs = 0;
// --phaseprof: prepareGroup's own clock, entry to exit (wall ns, summed over the calls and threads) and the calls. The sub-buckets above run from one mark to the next, so what lies between two
// marks (a walk's step, say) lands in whichever bucket comes next; this one is the function's seconds and nothing else.
inline std::atomic<long long> g_ppPrepNs{0}, g_ppPrepCalls{0};
// ...and its parts, each from the call's entry (or the part before it) to the mark inside prepareGroup that names it, so nothing outside the function is in any of them: 4 seek, 5 applyTriggers, 6 near,
// 7 other windows, 8 touch+coins+follow, 9 veto+solidorder (the same names as g_ppSub, which run from the last mark anywhere).
inline std::atomic<long long> g_ppPrepPartNs[10] = {};
struct PpPrepClock {
    std::chrono::steady_clock::time_point t0, last;
    bool on = g_phaseProf;
    PpPrepClock() { if (on) t0 = last = std::chrono::steady_clock::now(); }
    void mark(int k) { if (!on) return; const auto n = std::chrono::steady_clock::now(); g_ppPrepPartNs[k] += std::chrono::duration_cast<std::chrono::nanoseconds>(n - last).count(); last = n; }
    ~PpPrepClock() { if (on) { g_ppPrepNs += std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t0).count(); ++g_ppPrepCalls; } }
};
inline std::chrono::steady_clock::time_point g_ppSubLast;
// --phaseprof: the setup bucket cut into the stretches of the layer loop that make it, each from the later of the last ppMark and the last of these marks, so their sum is the bucket (print only).
inline constexpr int kPpStretch = 11;
inline double g_ppStretch[kPpStretch] = {};
inline std::chrono::steady_clock::time_point g_ppStretchLast, g_ppAnyMark;
// --phaseprof: the dupbatch pre-pass (the largest of the stretches above on a heavy custom) cut into its parts (search_dp.hpp), and how many timelines were hashed (print only).
// --phaseprof: the copies of the objects as they stood before a step (TrigLive::supPre, a page table), by where they are made: 0 view(), 1 activate(), 2 a memo hit, 3 the memo's store, 4 the step's
// assignNear, 5 the drop of the layer's views (print only).
inline double g_ppPreCopy[6] = {};
struct PpClock { double* sum; std::chrono::steady_clock::time_point t0; explicit PpClock(double* s) : sum(s) { if (sum) t0 = std::chrono::steady_clock::now(); } ~PpClock() { if (sum) *sum += std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(); } };
inline double g_ppPre[6] = {};
inline long long g_ppPreHashed = 0, g_ppPreGroups = 0;
inline void ppStretch(int k) {
    if (!g_phaseProf) return;
    const auto n = std::chrono::steady_clock::now();
    const auto base = g_ppStretchLast > g_ppAnyMark ? g_ppStretchLast : g_ppAnyMark;
    g_ppStretch[k] += std::chrono::duration<double>(n - base).count();
    g_ppStretchLast = n;
}
inline void ppSubMark(int b) {
    if (!g_phaseProf) return;
    const auto n = std::chrono::steady_clock::now();
    g_ppSub[b] += std::chrono::duration<double>(n - g_ppSubLast).count();
    g_ppSubLast = n;
}
// --layerprof FILE (cli.hpp; observation only, turns --phaseprof on): one row per layer of a search with what --phaseprof sums over the whole search, each as the layer's own share (the
// difference of the running totals between two layer tops), beside the layer's tick, x and number of states. Tab-separated; the totals' names are the header row (search_dp.hpp
// layerProfTotals). A `#search` row starts every search of the call (a cap ladder's rungs, the plain and the grid pass).
inline double g_ppMain[7] = {0, 0, 0, 0, 0, 0, 0};   // ppMark's buckets (cli.hpp), mirrored where --layerprof can read them
inline long long g_ppSupplyNs = 0;                    // supplyPlaceMovers (the main thread, between a group's prepare and its step)
struct LayerProf {
    enum { kMax = 40 };
    std::string path;
    std::FILE* f = nullptr;
    long long search = 0, t = 0;
    double x = 0.0, prev[kMax] = {};
    double ex[8] = {};   // the layer's own counts, written by the search while the layer runs: its groups and the distinct values of each part of the group key (search_dp.hpp)
    size_t states = 0;
    bool have = false;
    long long call = 0;
    bool callPending = false;   // the flag was read for a new call (the solver also runs call after call inside the mod: one file then holds every call, each under a `#call` row)
    bool on() const { return !path.empty(); }
    void beginSearch(const char* header) {
        if (!on()) return;
        if (!f) { f = std::fopen(path.c_str(), "w"); if (!f) { path.clear(); return; } std::fprintf(f, "search\tt\tx\tstates\tg_all\tg_dx\tg_trig\tg_frame\tg_fsig\tg_xc\tst_firesig\tst_xcsig\t%s\n", header); }
        if (callPending) { callPending = false; std::fprintf(f, "#call %lld\n", ++call); }
        ++search; have = false;
        std::fprintf(f, "#search %lld\n", search);
    }
    void row(const double* tot, int n) {
        std::fprintf(f, "%lld\t%lld\t%.1f\t%zu", search, t, x, states);
        for (double v : ex) std::fprintf(f, "\t%.0f", v);
        for (int i = 0; i < n && i < kMax; ++i) std::fprintf(f, "\t%.4g", tot[i] - prev[i]);
        std::fputc('\n', f);
        for (double& v : ex) v = 0.0;
    }
    // at the top of layer `tNow`: the layer before it is over
    void top(long long tNow, double xNow, size_t statesNow, const double* tot, int n) {
        if (!f) return;
        if (have) row(tot, n);
        for (int i = 0; i < n && i < kMax; ++i) prev[i] = tot[i];
        t = tNow; x = xNow; states = statesNow; have = true;
    }
    void endSearch(const double* tot, int n) {
        if (!f) return;
        if (have) row(tot, n);
        have = false;
        std::fflush(f);
    }
};
inline LayerProf g_layerProf;

// What the search concluded, for a caller that has no pipe to read.
//
// The CLI says this in three printed lines -- `PARTIAL: frontier died at ...`, `FAILED: ...`,
// `SOLVED at ...` -- and the Python driver parses them back out of stdout. Inside the game the
// solver is a function call on a worker thread and its printf goes to a console nobody reads,
// so the same facts are published here, written at exactly the sites that print them. Neither
// the wording nor the order of the printed lines changes: this is a second copy of what is
// already said, not a replacement.
//
// Read after the call returns (the worker thread's completion flag is the synchronisation), so
// plain fields are enough -- unlike SearchProgress above, nothing samples these while the
// search is running.
// VerdictCancelled is not a failure: the caller asked for the search to stop (g_check.cancel)
// because the game refuted one of its checkpoints. No plan file is written for it, and a caller
// must not read it as "this anchor has nothing".
enum Verdict {
    VerdictFailed = 0,
    VerdictPartial = 1,
    VerdictSolved = 2,
    VerdictCancelled = 3
};

struct SearchOutcome {
    int verdict = VerdictFailed;
    // VerdictSolved because the frontier outlived --horizon (cli.hpp's horizon rule), not because
    // it reached the end. Such a plan survives; it claims nothing about the goal -- and under
    // --coins the goal includes every coin, which a horizon survivor may not have taken.
    bool horizonCut = false;
    long long deepT = -1;    // where the frontier died (PARTIAL / FAILED); -1 = never reported
    double deepX = -1.0;
    // The coin whose miss prune the frontier died at (index into the level's coins; -1 = none):
    // deepX lies at the far edge of a coin whose passing is final (cli.hpp coinPruneOk), i.e. the
    // last states were the ones that passed it without it. Read by --ladderenv (cliMain).
    int coinWall = -1;
    long long capHits = -1;  // -1 = no capstat line, i.e. the layer loop never ran
    // The x the first layer that the alive cap thinned stood at (the leader's x the layer's cap was read at; -1 = the cap never bound). The cap ladder's windows read it: a window that
    // begins after it has not reached the first prune of the search, and "the same cap hits" says nothing about the stretch before it (cli.hpp backSame, --ladderfirsthit).
    double capHitX0 = -1.0;
    // The search's own work: the states its layers carried forward (each layer's frontier after
    // the alive cap, summed). Deterministic, printed nowhere -- the mod weighs a repair round's
    // cost with it (cfg dpsecrent), where a wall clock would make the loop's decisions depend on
    // the machine's load.
    long long workStates = 0;
    // VerdictCancelled only: the layer the search was on when it noticed the cancel. -1 = the
    // call was never cancelled. The caller logs it so a cancelled round says how much of the
    // search was paid for before the game refuted it.
    long long cancelT = -1;
    // Ticks of the emitted plan on which the model fired a kill, counted on the
    // witness resim -- the ONE walk of the final plan (cli.hpp). -1 means the
    // walk never ran, which is not the same as 0 and must not read as clean.
    // The CLI prints this as `resimdie:` and the Python driver parses it back
    // out of stdout; the mod has no pipe (dp_bridge.hpp:57), so a plan that
    // dies in its own walk is invisible to the repair loop unless it travels
    // here. Same reason capHits is in this struct.
    long long resimDead = -1;
    long long resimFirst = -1;   // first such tick, -1 = none
    const char* resimWhy = nullptr;  // cause at that tick; a string literal
    int resimKind = -1;              // its DIE kind (step.hpp kDeath*), -1 = no death
    // ...and WHICH object, at that same tick. The cause is a category --
    // `cube/hazard` is true of every hazard on the level -- so two walks that
    // die at different ticks for the same reason cannot be told apart from the
    // cause alone, and neither can "the same object, moved" be told from "a
    // different object". That distinction is the whole question on lv20 (same
    // mask, different position) and it is now the question on lv22, where the
    // loop's walk dies at 1813 and a rebuild of the same solve dies at 1837.
    // stdout already carries it as `resimwho:`, but the mod has no pipe
    // (dp_bridge.hpp:57), so without this the loop's own rows cannot be joined
    // to an object at all.
    int resimUid = -1;               // the LEVEL's uid, not this build's ordinal
    float resimObjX = 0.f, resimObjY = 0.f;
    TouchMask resimTrig{};         // the walk's trigger mask at that tick
    int resimFrame = -1;             // the frame resimObjX/Y are expressed in
    // --replay only: the tick the model died on, or -1 if it survived the plan. The fixup
    // recorder needs it for the case where the two agree all the way and only the MODEL kills:
    // there is no divergence to scan for, and the record to make is a revival of the last
    // common transition.
    long long replayDiedT = -1;
    // --rejoinuse: the tick the search joined the old plan at, -1 = it did not.
    long long rejoinT = -1;
    // ...and the first tick past the join where the joined plan's walk stops retracing the old
    // plan's (a field differs, or it dies where the old walk did not). -1 = it never does.
    long long rejoinBadT = -1;
    const char* rejoinBadWhy = nullptr;   // string literal
    // --rejoinprobe: this call's answer was searched again without the join because the joined plan's walk died at or past the join (cli.hpp): the
    // tick of the join that was refused and the tick its walk died on, -1 = no join was refused. (Of the attempt whose outcome this is.)
    long long rejoinRefusedT = -1, rejoinRefusedDieT = -1;
    long long rejoinRefusedN = 0;   // ...and how many joins the call refused (cliMain: over every attempt of the ladder; the two above are then the last one)
    // --rejoinuse: the first tick a state came back onto the old plan and the join was NOT taken because the old plan's inputs end short of the goal and of
    // this call's end (refwatch.hpp rejoinTailReaches), the tick those inputs end at, and the number of layers that declined one; -1 / -1 / 0 = none.
    long long rejoinShortT = -1, rejoinShortEndT = -1, rejoinShortN = 0;
    // Touch boxes this call REQUIRED the route to enter, and which of them the anchor is
    // already past. A requirement the anchor cannot possibly satisfy empties the frontier
    // before a single tick runs, and from outside that is indistinguishable from a physics
    // wall -- so the caller needs to be able to tell the two apart and drop the box.
    TouchMask needTrigMask{};    // bit b = box b was required
    TouchMask needTrigPassed{};  // bit b = the anchor starts past box b
    // --seeddump only: the ready-made `--startrotq` argument for the dumped
    // tick, exactly as stdout carries it on the `seedrotq:` line. The mod has
    // no pipe (dp_bridge.hpp:57), so a caller in-process cannot read that line;
    // without this the loop would have to re-derive the seed, and the only
    // derivation available to it (spentRotArg's gframe walk) cannot see the
    // entries that change no frame -- 11 of lv22's 30. One producer, one
    // string, whichever side is reading.
    std::string seedRotQ;
    // The rotation queue exactly as buildRotQueue ordered it, for a caller that
    // derives its own --startrotq (the mod's cfg dprotseed). The mod cannot
    // re-sort it without keeping a second copy of the ordering rule, which only
    // dp should hold. One queue slot per `;`-separated entry, each
    // `ch,uid,px,py,swarm,swch,chanOnly,gnddir,id`; empty when no queue was
    // loaded. Printed nowhere, so no existing output changes.
    std::string rotQOrder;
    // --coins: where a coin that only a counting tap's gate switches on is lost
    // for good -- the Stop that shuts the tap's window, in GD's own terms -- so
    // the mod can end an attempt there the way it ends one at a missed coin.
    // One `;`-separated entry per such coin:
    // `coinUid,chan,x,y,dir,item,need` (dir as the queue print: 1 y+, 2 y-,
    // 3 x-, else x+). Empty when there is none or the coin is --coinskip'd.
    std::string coinGates;
    // --coins: the coins this call does NOT treat as missed when passed (cli.hpp coinPruneOk ==
    // 0 -- something past them turns the player round, or the frame comes back behind them),
    // as `;`-separated uids, so the mod's own attempt cut can make the same call (cfg
    // coinmissrev). Empty without --coins.
    std::string coinNoPrune;
    // --startrotq's own read-back, for the same caller: how many of the seed's
    // uids bound to a queue slot, out of how many were given, and the ones that
    // did not. -1/-1 = this call carried no --startrotq.
    int startRotHit = -1, startRotGiven = -1;
    std::string startRotMiss;
    // WHAT THE TOUCH WINDOW DID ON THIS CALL. The five coverage numbers exist
    // (triggers.hpp) but are only PRINTED, and dp's stdout does not reach the
    // mod (dp_bridge.hpp:57). That is not a theoretical gap: grepping the
    // loop's result.txt for the gate's own printf returned 0 for a line that
    // fires on every load, and the 0 was nearly read as "the gate never
    // fired".
    //   trigWinTouch  1 = the auto-window fired and the box set is windowed
    //                 from the anchor instead of the level's head. -1 = this
    //                 call had no touch boxes at all, which is not the same
    //                 as 0 and must not be printed as one
    //   trigTotal..MaxKeptX  the coverage line's five numbers
    //   trigMapSig    a hash over the KEPT boxes' uids IN BIT ORDER. A bit
    //                 index is a property of this window, so two calls that
    //                 disagree here planned against different bit->uid maps.
    //                 One number instead of sixty pairs, which is what "the
    //                 first call where the mapping diverges" actually needs.
    int trigWinTouch = -1;
    long long trigTotal = 0, trigRelevantN = 0, trigKept = 0,
              trigDroppedRelevant = 0;
    // ...split by side. Only `Ahead` is a world this call cannot see; `Behind`
    // is the window doing its job.
    long long trigDroppedBehind = 0, trigDroppedAhead = 0;
    double trigMaxKeptX = 0.0;
    unsigned long long trigMapSig = 0;
    // Level::unsupported, when the load refused the level (cliMain returned 2 before
    // searching). Empty otherwise.
    std::string unsupported;
    // The cap ladder's own account of the call (cli.hpp cliMain), written as it returns; empty
    // for a call that was not a ladder. `attempts=N idle=K plain=<hash> chosen=<hash> via=<how>`:
    // idle = the attempts whose alive cap never bound, the hashes FNV-1a over the plan file's
    // bytes (`-` = that search did not run, `none` = it wrote no plan), via = which search the
    // answer is (attempt, plain, again; gamble = the plain search taken early under
    // PlainElsewhere::ready, cli.hpp). A change to the ladder can show from these that what
    // it chose did not move, call by call.
    std::string ladder;
    std::string mixed;   // --touchretimemixed: what it read in this call, one line (dynamics.hpp mixedSummary), for the mod to relay
    std::string camy;   // --camy: the call's camera counters, one line (cam_y_obs.hpp camySummary), for the mod to relay (dp's printf does not reach result.txt)
    std::string shstep;   // --shadowstep: the call's tick counts (eligible / stepped / declined by cause), one line (shadow_step.hpp shadowStepSummary), for the mod to relay; observation only
    // This call wrote its plan file (--out), and the trace beside it. An early return and a
    // cancelled search write neither, and a ladder's files then still hold the search before.
    bool planWritten = false;
    // --dumpstate (statefile.hpp): the tick the replay wrote its state at (-1 = none written) and the
    // --start a call taking it up passes beside --start-state, as stdout's `dumpstate-start:` line
    // carries it (the mod has no pipe). --start-state: the tick the call took its state from (-1 = not
    // applied).
    long long dumpT = -1;
    std::string dumpStart;
    long long startStateT = -1;

    void reset() {
        verdict = VerdictFailed;
        horizonCut = false;
        deepT = -1; deepX = -1.0; capHits = -1; capHitX0 = -1.0; replayDiedT = -1; cancelT = -1; rejoinT = -1;
        coinWall = -1;
        workStates = 0;
        rejoinBadT = -1; rejoinBadWhy = nullptr;
        rejoinRefusedT = -1; rejoinRefusedDieT = -1; rejoinRefusedN = 0;
        rejoinShortT = -1; rejoinShortEndT = -1; rejoinShortN = 0;
        resimDead = -1; resimFirst = -1; resimWhy = nullptr; resimKind = -1;
        resimUid = -1; resimObjX = 0.f; resimObjY = 0.f; resimTrig = TouchMask{};
        resimFrame = -1;
        needTrigMask = TouchMask{}; needTrigPassed = TouchMask{};
        seedRotQ.clear();
        rotQOrder.clear();
        coinGates.clear();
        coinNoPrune.clear();
        startRotHit = -1; startRotGiven = -1;
        startRotMiss.clear();
        trigWinTouch = -1;
        trigTotal = trigRelevantN = trigKept = trigDroppedRelevant = 0;
        trigDroppedBehind = trigDroppedAhead = 0;
        trigMaxKeptX = 0.0;
        trigMapSig = 0;
        unsupported.clear();
        ladder.clear();
        camy.clear();
    shstep.clear();
        dumpT = -1;
        dumpStart.clear();
        startStateT = -1;
        planWritten = false;
    }
};

inline SearchOutcome g_outcome;

}  // namespace dp
