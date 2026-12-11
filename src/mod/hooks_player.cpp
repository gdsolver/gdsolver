// EnhancedGameObject (pad trace) and PlayerObject hooks: state dump, physics tracing.
#include "mod/gd_raw.hpp"
#include "mod/playlayer_helpers.hpp"
#include <Geode/modify/EndTriggerGameObject.hpp>
#include <Geode/modify/EffectGameObject.hpp>
#include <Geode/modify/SpawnTriggerGameObject.hpp>
#include <Geode/modify/TriggerControlGameObject.hpp>
#include <Geode/modify/TransformTriggerGameObject.hpp>
#include <Geode/modify/CountTriggerGameObject.hpp>
#include <Geode/modify/ItemTriggerGameObject.hpp>
#include <Geode/modify/RandTriggerGameObject.hpp>
#include <Geode/modify/SequenceTriggerGameObject.hpp>
#include <Geode/modify/TimerTriggerGameObject.hpp>
#include <Geode/modify/EventLinkTrigger.hpp>
#include <Geode/modify/ArtTriggerGameObject.hpp>
#include <Geode/modify/CameraTriggerGameObject.hpp>
#include <fstream>

using namespace p1;

class $modify(PadTraceGameObject, EnhancedGameObject) {
    GDSOLVER_HOOK_GUARD()
    void activatedByPlayer(PlayerObject* p) {
        // THE ANCHOR PAYLOAD'S SOURCE. This is the only setter of the flag the
        // spawn queue reads, and triggers reach it because EffectGameObject
        // derives from EnhancedGameObject -- so a touch trigger firing is
        // observable here exactly, with no polling and no threshold.
        // m_isTouchTriggered is EffectGameObject's, and this hook is on its
        // base -- which is exactly why the hook sees triggers at all.
        auto* eff = typeinfo_cast<EffectGameObject*>(this);
        if (eff && eff->m_isTouchTriggered) {
            ++touchseed::g_calls;
            auto* l = GJBaseGameLayer::get();
            const bool isP1 = (l && p == l->m_player1);
            if (isP1) {
                // First wins: the flag latches within an attempt, and dp
                // writes its own fire tick once (markTouched skips a box whose
                // bit is already set), so "first" is the matching convention.
                auto& m = touchseed::g_first;
                if (m.find(this->m_uniqueID) == m.end())
                    m[this->m_uniqueID] = (int)g_tick;
            } else if (l) {
                // Counted, never carried -- see touchseed::g_p2.
                ++touchseed::g_p2;
            }
        }
        {
            // Gravity portals (3 = InverseGravityPortal, 4 = the normal one),
            // for dp's --anchor-state portal mask. See portalseed in sweep.hpp
            // for why this hook may or may not be the right source -- the
            // check is lv22 uid 13833, which the ccl probe put at t=6,300.
            // Unconditional like the touch recorder beside it: carrying nothing
            // must be indistinguishable from not being asked, and a map that is
            // only filled when a cfg flag is on makes the flag part of the
            // physics.
            const int ty = (int)this->m_objectType;
            // ...and teleport portals (28): the payload is the same `portal=` list, and the solver
            // latches a teleport as it does a gravity portal (fixed since the 0.4.0 clean-up removed
            // --tplatch).
            // ...and the gravity TOGGLE portal (42, id 2926; the solver numbers it with the gravity portals under --gravtoggle,
            // on by default). Without it an anchor inside a toggle's box re-fires it: a custom level t=12200, the cube still inside
            // uid 1722 (latched at ~12171), vy halved a tick later where GD's cube falls on.
            if (ty == 3 || ty == 4 || ty == 28 || ty == 42) {
                ++portalseed::g_calls;
                auto* l = GJBaseGameLayer::get();
                auto& m = (l && p == l->m_player1) ? portalseed::g_first
                                                   : portalseed::g_first2;
                if (m.find(this->m_uniqueID) == m.end())
                    m[this->m_uniqueID] = (int)g_tick;
            }
            // ...and pads, for dp's --spentpad (padseed in sweep.hpp). Unconditional for
            // the same reason as the two recorders above.
            // The spider pad (44) too: the solver always loads it (its --spiderpad is always on).
            if (ty == 8 || ty == 9 || ty == 10 || ty == 34 || ty == 44) {
                ++padseed::g_calls;
                auto* l = GJBaseGameLayer::get();
                if (l && p == l->m_player1) {
                    auto& m = padseed::g_first;
                    if (m.find(this->m_uniqueID) == m.end())
                        m[this->m_uniqueID] = (int)g_tick;
                    if (g_cfg.dpEvPre && !l->m_gameState.m_isDualMode) ringseed::noteAll(this->m_uniqueID, (int)g_tick);   // dp --evpre
                }
            }
        }
        if (g_cfg.padTrace) {
            const int ty = (int)this->m_objectType;
            if (ty == 8 || ty == 9 || ty == 10) {
                auto* l = GJBaseGameLayer::get();
                if (l && p == l->m_player1 && ++padtrace::g_lines <= 400) {
                    // ...AND THE PAD'S OWN RECT, which is the one input to the
                    // pad gate that has never been checked against GD. objrects'
                    // w,h are getObjectRect()'s bounding box for most things, but
                    // "the dump is not the hitbox, ask GD" is a standing rule and
                    // pads were never the family it was verified on. It matters
                    // to 0.21 px: with the player half now MEASURED at 9.0 (the
                    // hbox ppre= rect reads 18x18 at size=0.60), lv13's uid 5059
                    // brackets the gate at (19.99, 21.29], so the pad half has to
                    // be in (10.99, 12.29] -- and the dump says 12.5, just
                    // outside. If GD's rect is 24.58 wide or less, that single
                    // number explains why GD stays silent at t=17,406 and fires
                    // at t=17,407, with no new condition anywhere.
                    // ...AND THE PLAYER'S OWN RECT ON THIS PATH. The pad gate has
                    // two boxes and only one of them was ever printed, so a
                    // disagreement could be charged to either. lv20's rotated pad
                    // uid 7030 forced the question: GD reports no contact at
                    // (10835.900,155.308) and fires at (10837.810,153.314), and
                    // the square player half that separates those brackets to
                    // [9.94, 11.89] -- neither the cube's 15.0 nor the mini's 9.0.
                    // That is either a THIRD box on this path
                    // ([[gd-player-box-per-purpose]]: the activate path takes the
                    // one at vtable +0x490) or it is not a box question at all.
                    // Printing the rect GD actually hands the call decides it
                    // instead of bracketing it.
                    auto r = peekObjectRect(this);
                    auto pr = peekObjectRect(p);
                    char buf[384];
                    snprintf(buf, sizeof(buf),
                        "padact: t=%lld id=%d uid=%d ty=%d o=(%.3f,%.3f) "
                        "p=(%.4f,%.4f) vy=%.4f used=%d orect=(%.4f,%.4f,%.4f,%.4f) "
                        // ...AND THE PLAYER'S OWN ROTATION. collisionCheckObjects
                        // builds the player's OBB by turning its 30x30 square by
                        // getRotation() (0x214ba1, via getObjectRotation
                        // 0x3a0670) and runs a two-way SAT whenever the object
                        // is oriented, so the axis-aligned `prect` above is NOT
                        // the shape the gate uses off a quarter turn. Without
                        // this field the padnorm rows were scored against a
                        // square that GD never tested, and 13 of them looked
                        // unexplainable.
                        "prect=(%.4f,%.4f,%.4f,%.4f) rot=%.3f prot=%.3f",
                        (long long)g_tick, this->m_objectID, this->m_uniqueID,
                        ty, this->getPositionX(), this->getPositionY(),
                        p->getPositionX(), p->getPositionY(),
                        (float)p->m_yVelocity,
                        this->m_activatedByPlayer1 ? 1 : 0,
                        r.origin.x, r.origin.y, r.size.width, r.size.height,
                        pr.origin.x, pr.origin.y, pr.size.width, pr.size.height,
                        (float)this->getRotation(), (float)p->getRotation());
                    writeResult(buf);
                }
            }
        }
        EnhancedGameObject::activatedByPlayer(p);
    }
};

// cfg `btraw=t0,t1`: the buttons phase as the game runs it (notes/pushbutton-state-table-2091-1027.md; dp/src/dp/buttons.hpp is its port). One row per call of pushButton / releaseButton / releaseAllButtons /
// enablePlayerControls / resetTouchedRings on player 1 (player 2 with btrawp2=1): the call's arguments, its return value, and a snapshot at entry and at exit -- the player's bytes [0, 0xc80) in hex, then the
// array m_touchingRings (uid:type:reverse:byte740 per ring, in order), the set m_ringRelatedSet (+0x850), the set m_touchedRings (+0xa48) and m_holdingButtons[1..3]. Observation only.
// (the set at +0x850 is reached by gdraw::ringRelatedSet: Geode 6's bindings do not name it)
#ifdef GEODE_IS_WINDOWS   // the snapshot's offsets are the Windows layout's; on Android the cfg is a diagnostic of the Windows build only
static_assert(offsetof(PlayerObject, m_touchingRings) == 0xa40, "btraw: the array pushButton scans");
static_assert(offsetof(PlayerObject, m_touchedRings) == 0xa48, "btraw: the set resetTouchedRings reads");
#endif
// cfg btslots=1: the pointer slots of the image (+0x5e8 slope, +0x5f0 slope B, +0x600 collided, +0x608 ground, +0x610 left, +0x618 right, +0x680 Cd0, +0x890 snapped-to) hold heap addresses; "off:uid" for each
// that is non-null and reads as a GameObject (m_uniqueID, +0x39c), in hex offsets. A guarded read: a slot can outlive the object it named.
static int btSlotUid(const void* ptr) {
    int uid = -2;
#ifdef GEODE_IS_WINDOWS
    __try { uid = *reinterpret_cast<const int*>(reinterpret_cast<const char*>(ptr) + 0x39c); } __except (EXCEPTION_EXECUTE_HANDLER) { uid = -2; }
#else
    (void)ptr;   // no SEH on Android: a slot that may outlive its object is not read
#endif
    return uid;
}
static std::string btSlotsText(PlayerObject* p) {
    static const size_t offs[] = {0x5e8, 0x5f0, 0x600, 0x608, 0x610, 0x618, 0x680, 0x890};
    std::string s;
    for (size_t off : offs) {
        const void* ptr = *reinterpret_cast<void* const*>(reinterpret_cast<const char*>(p) + off);
        if (!ptr || reinterpret_cast<uintptr_t>(ptr) < 0x10000) continue;
        char b[40];
        snprintf(b, sizeof(b), "%zx:%d ", off, btSlotUid(ptr));
        s += b;
    }
    return s;
}
static std::string btRawSnapshot(PlayerObject* p) {
    static const char* H = "0123456789abcdef";
    const auto* pb = reinterpret_cast<const unsigned char*>(p);
    std::string s;
    s.reserve(2 * 0xc80 + 400);
    for (size_t i = 0; i < 0xc80; ++i) { s.push_back(H[pb[i] >> 4]); s.push_back(H[pb[i] & 15]); }
    s.push_back(';');
    if (p->m_touchingRings) {
        for (auto* o : CCArrayExt<GameObject*>(p->m_touchingRings)) {
            if (!o) continue;
            const auto* ob = reinterpret_cast<const unsigned char*>(o);
            char b[64];
            snprintf(b, sizeof(b), "%d:%d:%d:%d ", (int)o->m_uniqueID, (int)o->m_objectType, (int)ob[0x704], (int)ob[0x740]);
            s += b;
        }
    }
    s.push_back(';');
    auto setText = [&](const std::unordered_set<int>& st) {
        std::vector<int> v(st.begin(), st.end());
        std::sort(v.begin(), v.end());
        for (int u : v) { s += std::to_string(u); s.push_back(' '); }
    };
    setText(gdraw::ringRelatedSet(p));
    s.push_back(';');
    setText(p->m_touchedRings);
    s.push_back(';');
    for (int btn = 1; btn <= 3; ++btn) {
        auto it = p->m_holdingButtons.find(btn);
        s.push_back(it == p->m_holdingButtons.end() ? '-' : it->second ? '1' : '0');
    }
    if (g_cfg.btSlots) { s.push_back(';'); s += btSlotsText(p); }
    return s;
}
static bool btRingsIdle(PlayerObject* p) {
    return (!p->m_touchingRings || p->m_touchingRings->count() == 0) && p->m_touchedRings.empty();
}
struct BtScope {
    PlayerObject* p;
    int fn, arg;
    bool on = false;
    bool preIdle = false;
    int ret = -1;
    std::string pre;
    BtScope(PlayerObject* player, int f, int a) : p(player), fn(f), arg(a) {
        auto* l = GJBaseGameLayer::get();
        on = l && g_cfg.btRawT1 >= g_cfg.btRawT0 && g_started && !g_sessionOver && !secsolve::g_active
             && (long long)g_tick >= g_cfg.btRawT0 && (long long)g_tick <= g_cfg.btRawT1
             && (p == l->m_player1 || (g_cfg.btRawP2 && p == l->m_player2));
        if (on) { preIdle = btRingsIdle(p); pre = btRawSnapshot(p); }
    }
    ~BtScope() {
        if (!on) return;
        // resetTouchedRings runs on every step: a call that found nothing in the array or the set and left nothing is not written (the file would be most of its rows)
        if (fn == 5 && preIdle && btRingsIdle(p)) return;
        auto* l = GJBaseGameLayer::get();
        if (!g_bt_raw.is_open()) {
            g_bt_raw.open(std::string(DATA_DIR) + "/btraw.csv", std::ios::trunc);
            g_bt_raw << "attempt,tick,who,fn,arg,ret,pre,post\n";
        }
        g_bt_raw << g_attempt << ',' << g_tick << ',' << ((l && p == l->m_player1) ? 1 : 2) << ',' << fn << ',' << arg << ',' << ret << ',' << pre << ',' << btRawSnapshot(p) << '\n';
    }
};

// cfg trigfire=1: orbfire.csv = tick,uid,player,via -- one row for each PlayerObject::ringJump call that fires (the call sets one of the fire latches 0x98b / 0x98c / 0x98d, the rule the ringseed
// code uses), player 1 / 2, via 0 when the call comes out of GJBaseGameLayer::playerTouchedRing (the contact), 1 otherwise (the button). Observation only.
static bool g_inTouchedRing = false;
static void orbFireRow(PlayerObject* p, GJBaseGameLayer* l, int uid) {
    if (!(g_cfg.trigFire && g_started && !g_sessionOver && l)) return;
    static std::ofstream f;
    static int s_level = -1;
    const int level = suite::active() ? suite::current() : 0;
    if (!f.is_open() || level != s_level) {
        if (f.is_open()) f.close();
        f.open(std::string(DATA_DIR) + (level ? "/orbfire_" + std::to_string(level) + ".csv" : std::string("/orbfire.csv")), std::ios::trunc);
        f << "tick,uid,player,via\n";
        s_level = level;
    }
    f << g_tick << ',' << uid << ',' << (p == l->m_player1 ? 1 : 2) << ',' << (g_inTouchedRing ? 0 : 1) << '\n';
    f.flush();
}
class $modify(OrbTouchLayer, GJBaseGameLayer) {
    GDSOLVER_HOOK_GUARD()
    void playerTouchedRing(PlayerObject* player, RingObject* object) {
        g_inTouchedRing = true;
        GJBaseGameLayer::playerTouchedRing(player, object);
        g_inTouchedRing = false;
    }
    // cfg dpevraised: the game events for dp's --evraised (ringseed::g_events). Every source goes through this one function.
    void gameEventTriggered(GJGameEvent event, int material, int playerID) {
        if (g_cfg.dpEvRaised && material == 0 && playerID == 0) {
            if (!ringseed::g_listenedRead && this->m_objects) {
                ringseed::g_listenedRead = true;
                for (auto* o : CCArrayExt<GameObject*>(this->m_objects))
                    if (o && o->m_objectID == 3604)
                        for (const int id : static_cast<EventLinkTrigger*>(o)->m_eventIDs)
                            if (id >= 0 && id < 128) ringseed::g_listened.set((size_t)id);
            }
            ringseed::noteEvent((int)event, (int)g_tick);
        }
        GJBaseGameLayer::gameEventTriggered(event, material, playerID);
    }
};
// cfg `postcol=t0,t1`: what PlayerObject::postCollision (the slope transition, boostPlayer, the `m_isAccelerating = 1` tail) leaves behind, one row per call in the tick window, both players:
// postcol.csv = attempt,tick,who,dt,between,onSlope,wasSlope,accel,f9bc (+0x9bc as a float), read after the original returns. Observation only: plain byte reads of the player.
static void postColRow(PlayerObject* p, GJBaseGameLayer* l, float dt, bool betweenSteps) {
    if (!(g_cfg.postColT1 >= g_cfg.postColT0 && g_started && !g_sessionOver && !secsolve::g_active
          && (long long)g_tick >= g_cfg.postColT0 && (long long)g_tick <= g_cfg.postColT1)) return;
    if (!l || (p != l->m_player1 && p != l->m_player2)) return;
    static std::ofstream f;
    static int s_level = -1;
    const int level = suite::active() ? suite::current() : 0;
    if (!f.is_open() || level != s_level) {
        if (f.is_open()) f.close();
        f.open(std::string(DATA_DIR) + (level ? "/postcol_" + std::to_string(level) + ".csv" : std::string("/postcol.csv")), std::ios::trunc);
        f << "attempt,tick,who,dt,between,onSlope,wasSlope,accel,f9bc\n";
        s_level = level;
    }
    const unsigned char* b = reinterpret_cast<const unsigned char*>(p);
    f.precision(10);
    f << g_attempt << ',' << g_tick << ',' << (p == l->m_player1 ? 1 : 2) << ',' << dt << ',' << (betweenSteps ? 1 : 0) << ',' << (int)b[gdoff::kPlayerOnSlope] << ',' << (int)b[gdoff::kPlayerOnSlope + 1] << ','
      << (int)b[gdoff::kPlayerAccelerating] << ',' << *reinterpret_cast<const float*>(b + gdoff::kPlayerSlopeVelocity) << '\n';
    f.flush();
}
class $modify(PlayerObject) {
    GDSOLVER_HOOK_GUARD()
    // Death visual effects are not created during fast mode (cfg `deathfx=1` restores the old
    // behaviour). The reason is recorded at the declaration of g_deathFx
    void playDeathEffect() {
        if (!g_deathFx && renderSuppressed()) { ++g_deathFxSkipped; return; }
        PlayerObject::playDeathEffect();
    }

    // cfg `presstrace=t0,t1`: the press latch bytes, the ground flag and vy (see g_pressT0).
    void pressLine(const char* where) {
        if (g_tick < g_pressT0 || g_tick > g_pressT1 || !g_started || g_sessionOver) return;
        const unsigned char* raw = reinterpret_cast<const unsigned char*>(this);
        char b[200];
        snprintf(b, sizeof(b),
                 "press: t=%lld at=%s b985=%d b986=%d b98a=%d onGround=%d vy=%.4f y=%.4f",
                 (long long)g_tick, where, (int)raw[gdoff::kPlayerJumpBuffered],
                 (int)raw[gdoff::kPlayerStateRingJump], (int)raw[gdoff::kPlayerStateRingJump2],
                 (int)raw[gdoff::kPlayerOnGround], (double)this->m_yVelocity, this->getPositionY());
        writeResult(b);
    }

    void update(float dt) {
        auto* l = GJBaseGameLayer::get();
        bool isP1 = l && this == l->m_player1;
        if (isP1) ev("PO_update_pre", dt);
        if (isP1) pressLine("update-in");
        // cfg `ctupd=t0,t1`: the player's bytes [0, 0xc80) in hex at the entry and at the exit of PlayerObject::update (ctupd.csv), for porting the update phase as a pure
        // function of the image and dt. Read-only: nothing here writes the player.
        const bool rawUpd = g_cfg.ctUpdT1 >= g_cfg.ctUpdT0 && g_started && !g_sessionOver && !secsolve::g_active
                            && (long long)g_tick >= g_cfg.ctUpdT0 && (long long)g_tick <= g_cfg.ctUpdT1
                            && l && (this == l->m_player1 || (g_cfg.ctRawP2 && this == l->m_player2));
        std::string updPre;
        auto updSnap = [this]() {
            static const char* H = "0123456789abcdef";
            const auto* pb = reinterpret_cast<const unsigned char*>(this);
            std::string s;
            s.reserve(2 * 0xc80);
            for (size_t i = 0; i < 0xc80; ++i) { s.push_back(H[pb[i] >> 4]); s.push_back(H[pb[i] & 15]); }
            return s;
        };
        if (rawUpd) updPre = updSnap();
        PlayerObject::update(dt);
        if (rawUpd) {
            if (!g_ct_upd.is_open()) {
                g_ct_upd.open(std::string(DATA_DIR) + "/ctupd.csv", std::ios::trunc);
                g_ct_upd << "attempt,tick,who,dt,pre,post\n";
            }
            g_ct_upd << g_attempt << ',' << g_tick << ',' << (this == l->m_player1 ? 1 : 2) << ',' << dt << ',' << updPre << ',' << updSnap() << '\n';
        }
        if (isP1) pressLine("update-out");
        if (isP1) traceModifierCounters(this);
        // cfg nodedbg=t0,t1 (print only): the node stopDashing (0x4f4cc7 in the 2.2091 exe) reads its rotation from, this+0x740.
        // One line a tick: the update-call counter, the player's and the node's rotation, the node's running actions and vtable.
        if (isP1 && g_nodeDbg1 >= g_nodeDbg0 && (long long)g_tick >= g_nodeDbg0 && (long long)g_tick <= g_nodeDbg1 && botDriving()) {
            auto* node = *reinterpret_cast<cocos2d::CCNode**>(reinterpret_cast<char*>(this) + gdoff::kPlayerIconSprite);
            char b[320];
            if (node) {
                const uintptr_t vt = *reinterpret_cast<uintptr_t*>(node);
                snprintf(b, sizeof(b),
                         "nodedbg: t=%lld frame=%lld prot=%.4f node=%p nrot=%.4f nrotx=%.4f nroty=%.4f acts=%u scale=%.3f vis=%d parent=%p vt=base+0x%llx",
                         (long long)g_tick, (long long)g_frame, this->getRotation(), (void*)node, node->getRotation(), node->getRotationX(), node->getRotationY(),
                         node->numberOfRunningActions(), node->getScale(), node->isVisible() ? 1 : 0, (void*)node->getParent(),
                         (unsigned long long)(vt - (uintptr_t)geode::base::get()));
            } else {
                snprintf(b, sizeof(b), "nodedbg: t=%lld node=null", (long long)g_tick);
            }
            writeResult(b);
        }
    }

    // cfg `sticktrace=t0,t1`: postCollision's ground-object bookkeeping (see g_stickT0).
    // g608 = +0x608 (the ground object), s600 = +0x600 (checkCollisions' pre-registered
    // fallback), f658 = +0x658 (set when the stick re-lands), slope = +0x5e8, ax = +0x9c3
    // (the vertical-axis byte of a rotated frame), og = +0x9c1. q5b8 is the raw difference
    // of the two qwords at +0x5b8 and +0x5c0 -- the bottom collision log whose emptiness the
    // stick tests (0x38e841); read as a vector that is 8 bytes per entry, unverified.
    void stickLine(const char* where) {
        if (g_tick < g_stickT0 || g_tick > g_stickT1 || !g_started || g_sessionOver) return;
        const unsigned char* raw = reinterpret_cast<const unsigned char*>(this);
        auto uidAt = [raw](size_t off) -> int {
            auto* o = *reinterpret_cast<GameObject* const*>(raw + off);
            return o ? o->m_uniqueID : -1;
        };
        const long long q0 = *reinterpret_cast<const long long*>(raw + gdoff::kPlayerCollisionLogBottom);
        const long long q1 = *reinterpret_cast<const long long*>(raw + gdoff::kPlayerCollisionLogLeft);
        // The ground object's stored last position (GameObject::m_lastPosition, +0x4d0 on 2.209) against its position, the two values postCollision's "ground moved" branch compares (GD 0x4eb830 L1288-1400): lx / ly / gx / gy.
        // Observation only, in the same line; -1e9 without a ground object. Added 11-04 for a custom level:11800 (a mover's previous position read per move action or per frame?).
        float lxg = -1e9f, lyg = -1e9f, pxg = -1e9f, pyg = -1e9f;
        if (auto* go = *reinterpret_cast<GameObject* const*>(raw + gdoff::kPlayerLastGroundObject)) {
            lxg = go->m_lastPosition.x; lyg = go->m_lastPosition.y; pxg = (float)go->m_positionX; pyg = (float)go->m_positionY;
        }
        char b[384];
        snprintf(b, sizeof(b),
                 "stick: t=%lld dt=%lld at=%s g608=%d s600=%d f658=%d slope=%d q5b8=%lld "
                 "ax=%d og=%d x=%.4f y=%.4f vy=%.4f lx=%.4f ly=%.4f gx=%.4f gy=%.4f",
                 (long long)g_tick, (long long)g_tick + 1, where, uidAt(gdoff::kPlayerLastGroundObject),
                 uidAt(gdoff::kPlayerCollidedObject), (int)raw[gdoff::kPlayerCollidingWithSlope],
                 uidAt(gdoff::kPlayerCurrentSlope2), q1 - q0, (int)raw[gdoff::kPlayerSideways],
                 (int)raw[gdoff::kPlayerOnGround],
                 this->getPositionX(), this->getPositionY(), (double)this->m_yVelocity,
                 (double)lxg, (double)lyg, (double)pxg, (double)pyg);
        writeResult(b);
    }

    void postCollision(float dt, bool betweenSteps) {
        auto* l = GJBaseGameLayer::get();
        const bool isP1 = l && this == l->m_player1;
        if (isP1) { stickLine("post-in"); g_inPostCollP1 = true; }
        PlayerObject::postCollision(dt, betweenSteps);
        if (isP1) { g_inPostCollP1 = false; stickLine("post-out"); }
        postColRow(this, l, dt, betweenSteps);
    }

    // cfg standtrace=1: the body's actual position at the end of the spider search.
    // GD Win 2.2091 PlayerObject::bumpPlayer calls the internal directly (0x4fdb6d -> 0x4f25f0),
    // so a hook on spiderTestJump (0x4f2540) misses pads. The internal's bool denotes the widened retry.
    void spiderTestJumpInternal(bool again) {
        auto* l = GJBaseGameLayer::get();
        if (!l || this != l->m_player1 || !g_cfg.standTrace || !g_started || g_sessionOver) {
            PlayerObject::spiderTestJumpInternal(again);
            return;
        }
        const float x0 = this->getPositionX();
        const float y0 = this->getPositionY();
        PlayerObject::spiderTestJumpInternal(again);
        // The legacy slope and collision fields are not the query's chosen target.
        auto* tg = *reinterpret_cast<GameObject**>((char*)this + gdoff::kPlayerCurrentSlope2);
        const double lo = *reinterpret_cast<double*>((char*)this + gdoff::kPlayerCollidedBottomMaxY);
        const double hi = *reinterpret_cast<double*>((char*)this + gdoff::kPlayerCollidedLeftMaxX);
        char tb[192] = "-";
        if (tg) {
            auto q = tg->getPosition();
            auto r = peekObjectRect(tg);
            snprintf(tb, sizeof(tb),
                     "uid%d id%d type%d @%.2f,%.2f %.2fx%.2f",
                     tg->m_uniqueID, tg->m_objectID, (int)tg->m_objectType,
                     q.x, q.y, r.size.width, r.size.height);
        }
        char b[320];
        snprintf(b, sizeof(b),
                 "spidertp: t=%lld dyn=%d y %.3f -> %.3f up=%d lo=%.3f hi=%.3f "
                 "tgt=[%s] x %.3f -> %.3f",
                 (long long)g_tick, (int)again, y0, this->getPositionY(),
                 (int)this->m_isUpsideDown, lo, hi, tb, x0, this->getPositionX());
        writeResult(b);
    }

    // When, and with which sign, the player's rotation speed gets written (cfg
    // `hitboxtrace=1`).
    //
    // Why this is needed: the hit test of a rotated portal is not an AABB but a SAT of
    // player OBB x object OBB (collisionCheckObjects 0x214960), so the model must reproduce
    // the player's rotation angle. The magnitude is closed by measurement
    // (full 1.730769 / mini 2.25 °/tick), but the SIGN ALONE cannot be determined.
    // Sweeps tested 3 hypotheses (flip-dependent / inverts on every gravity flip /
    // direction-dependent) and refuted all of them. Measuring by reading raw offsets took
    // the whole worker down (0xC0000005). Looking at the arguments directly is the only
    // safe and reliable way.
    // When, and by which trigger, a rotation trigger fired (cfg `hitboxtrace=1`, `rot:`
    // lines).
    //
    // The model's crossing test runs in the progress coordinate of the rotation frame, and
    // in frame 3 that becomes "the trigger's world Y", so uid5957 (8297,423), 1,500px away
    // in world space, fires spuriously at u=423 (lv22 t=4,688).
    // Replacing it with "cross on world X" broke the first section, so DO NOT GUESS THE
    // TEST AXIS — ASK GD. Once this line appears, the tick and the partner are settled.
    // RECORD THE RISING EDGE of the modifier counters
    // (m_stateNoAutoJump/DartSlide/HitHead/FlipGravity/Force). collisionCheckObjects
    // writes a 2 according to the id of the object it touched, and the tail of
    // PlayerObject::update decrements unconditionally, so "a 2 was read = touching it on
    // that tick" should hold. Yet at lv22 t=2,748 a 2 was read 40px away from the 2866 box
    // (fixed at 3735,255). Without measuring WHICH TICK and WHO raised it, the box cannot
    // be identified.
    // The source of the gravity flip at t=2,749. xref narrowed it to 23 sites, and the
    // caller was confirmed to be PlayerObject::didHitHead (win 0x393c30). The real thing is:
    //   if ((int)this[+0xb80] > 0) {
    //       flipGravity(!m_isUpsideDown, true);
    //       setYVelocity(m_isUpsideDown ? +2 : -2);
    //       this[+0xa1c] = 1; this[+0xa0c] = 0;
    //       if ((int)this[+0xb74] > 0) { this[+0x9c1] = 0; *(u16*)&this[+0x985] = 0; }
    //   }
    // The callers are 3 sites in collidedWithObjectInternal = when the head hits a solid.
    // In other words, a "hitting the ceiling flips gravity" path EXISTS, and it only takes
    // effect when [+0xb80] > 0. Its identity is measured here ([+0xb84] has already
    // appeared as the multiplier in runNormalRotation; they are adjacent).
    void didHitHead() {
        auto* l = GJBaseGameLayer::get();
        const bool watch = g_cfg.hitboxTrace && l && this == l->m_player1
                           && g_started && !g_sessionOver;
        if (watch) {
            static int lines = 0;
            if (++lines <= 400) {
                const char* pb = reinterpret_cast<const char*>(this);
                int b80 = 0, b74 = 0; float b84 = 0.f;
                memcpy(&b80, pb + gdoff::kPlayerStateFlipGravity, 4);
                memcpy(&b74, pb + gdoff::kPlayerStateNoAutoJump, 4);
                memcpy(&b84, pb + gdoff::kPlayerGravityMod, 4);
                // Pin down what b80/b74 are by name. From the raw offset values alone it
                // cannot be decided what the "2" is a 2 of
                const char* self = pb;
                char o[160];
                snprintf(o, sizeof(o),
                         "dhhoff: stateFlipGravity=0x%X gravityMod=0x%X "
                         "gravity=0x%X isUpsideDown=0x%X",
                         (unsigned)((const char*)&this->m_stateFlipGravity - self),
                         (unsigned)((const char*)&this->m_gravityMod - self),
                         (unsigned)((const char*)&this->m_gravity - self),
                         (unsigned)((const char*)&this->m_isUpsideDown - self));
                writeResult(o);
                char b[224];
                snprintf(b, sizeof(b),
                         "dhh: t=%lld x=%.3f y=%.3f vy=%.3f up=%d gate[b80]=%d "
                         "[b74]=%d [b84]=%.4f topMinY=%.3f",
                         (long long)g_tick, this->getPositionX(),
                         this->getPositionY(), this->m_yVelocity,
                         (int)this->m_isUpsideDown, b80, b74, b84,
                         this->m_collidedTopMinY);
                writeResult(b);
            }
        }
        PlayerObject::didHitHead();
    }

    // The EXECUTOR of gravity flips. GJBaseGameLayer::flipGravity is only the "via portal"
    // entry point, and the flip at lv22 t=2,749 did not go through it (hooked and
    // measured). This is what actually sets m_isUpsideDown.
    // The slope-derived flags are emitted as well — the flip happened in a slope section,
    // and GD has m_maybeUpsideDownSlope / m_slopeFlipGravityRelated.
    void flipGravity(bool flip, bool noEffects) {
        auto* l = GJBaseGameLayer::get();
        const bool watch = g_cfg.hitboxTrace && l && this == l->m_player1
                           && g_started && !g_sessionOver;
        const int before = watch ? (int)this->m_isUpsideDown : 0;
        PlayerObject::flipGravity(flip, noEffects);
        if (!watch) return;
        static int lines = 0;
        if (++lines > 2000) return;
        // Name the caller by RVA. flipGravity has 23 xrefs, and static reading alone cannot
        // decide "which one took effect on this tick".
        // Only frames inside the GD binary itself are picked up and printed (Geode's
        // trampolines live in another module, so they drop out naturally). Windows only.
#ifdef GEODE_IS_WINDOWS
        {
            void* fr[24];
            const USHORT n = RtlCaptureStackBackTrace(0, 24, fr, nullptr);
            const auto base = (uintptr_t)GetModuleHandleA(nullptr);
            std::string cs;
            for (USHORT i = 0; i < n; ++i) {
                const uintptr_t a = (uintptr_t)fr[i];
                char t[32];
                if (a >= base && a - base < 0x600000)
                    snprintf(t, sizeof(t), " gd:%llX",
                             (unsigned long long)(a - base));
                else
                    snprintf(t, sizeof(t), " ?%llX", (unsigned long long)a);
                cs += t;
            }
            writeResult(("pfgstk: t=" + std::to_string((long long)g_tick)
                         + " n=" + std::to_string((int)n)
                         + " base=" + std::to_string((long long)base)
                         + cs).c_str());
        }
#endif
        char b[224];
        snprintf(b, sizeof(b),
                 "pfg: t=%lld flip=%d noFx=%d up %d->%d x=%.3f y=%.3f vy=%.3f "
                 "slopeUp=%d slopeRel=%d onSlope=%d grav=%.3f",
                 (long long)g_tick, flip ? 1 : 0, noEffects ? 1 : 0,
                 before, (int)this->m_isUpsideDown,
                 this->getPositionX(), this->getPositionY(), this->m_yVelocity,
                 (int)this->m_maybeUpsideDownSlope,
                 (int)this->m_slopeFlipGravityRelated,
                 (int)this->m_isOnSlope, (double)this->m_gravity);
        writeResult(b);
    }

    void runNormalRotation(bool notNormalMode, float speed) {
        auto* l = GJBaseGameLayer::get();
        const bool watch = g_cfg.hitboxTrace && l && this == l->m_player1
                           && g_started && !g_sessionOver;
        const float before = watch ? this->m_rotationSpeed : 0.f;
        PlayerObject::runNormalRotation(notNormalMode, speed);
        if (!watch) return;
        static int lines = 0;
        if (++lines > 4000) return;
        char b[192];
        snprintf(b, sizeof(b),
                 "rnr: t=%lld nnm=%d speed=%.4f rspd %.4f -> %.4f "
                 "flip=%d grounded=%d size=%.3f",
                 (long long)g_tick, notNormalMode ? 1 : 0, speed,
                 before, this->m_rotationSpeed,
                 (int)this->m_isUpsideDown, (int)this->m_isOnGround,
                 this->m_vehicleSize);
        writeResult(b);
    }

    // Stair snap observation (cfg `snaptrace=1`). The identity of the extra dx on the
    // landing tick. Called only from the cube landing branch of collidedWithObjectInternal.
    // "Called but did not move" cases are emitted too (otherwise the non-firing conditions
    // become unknowable)
    void checkSnapJumpToObject(GameObject* object) {
        auto* l = GJBaseGameLayer::get();
        // cfg snapnodesync (on by default; =0 is the off arm). GD's snap (0x393cb0) reads the object's NODE position
        // (getPosition): it nudges x to node.x + m_snapDistance and then stores
        // m_snapDistance = player x - node.x. A move trigger moves only the real position
        // (m_positionX/Y); the node follows in the visibility pass, which in play runs every frame
        // and covers whatever is on screen -- an object the player lands on always is. With that
        // pass skipped the node stays where the object was when the pass last saw it, so a landing
        // on a moved object snaps against an old x (SubZero 4003 t=6,238: node 5,175 screen off,
        // 5,235 at 1x, and the solve's plan dies at 1x real time at t=6,444). Putting this one
        // object's node at its real position is what the pass would have done; an object whose
        // node is already there is left alone, so nothing changes where nothing moved.
        // GameObject::setPosition (0x197b60) moves the node and its child sprites; it does not
        // write m_positionX/Y.
        // cfg snapnodelog=1 (print only): every snap whose object's node is not at its real
        // position, before any sync -- with the visibility pass on, that is an object still moving
        // since the last pass, the case where 1x reads a node up to one frame old.
        if (g_cfg.snapNodeLog && object && l && this == l->m_player1) {
            const CCPoint node = object->getPosition();
            const float rx = (float)object->m_positionX, ry = (float)object->m_positionY;
            if (node.x != rx || node.y != ry) {
                char b[200];
                snprintf(b, sizeof(b), "snapnode: t=%lld uid=%d node=(%.3f,%.3f) real=(%.3f,%.3f) dx=%+.3f "
                         "vis=%s sync=%d", (long long)g_tick, object->m_uniqueID, node.x, node.y, rx, ry,
                         rx - node.x, visibilityPassOff() ? "off" : "on",
                         (g_cfg.snapNodeSync && visibilityPassOff()) ? 1 : 0);
                writeResult(b);
            }
        }
        if (g_cfg.snapNodeSync && object && visibilityPassOff()) {
            const CCPoint real((float)object->m_positionX, (float)object->m_positionY);
            const CCPoint node = object->getPosition();
            if (node.x != real.x || node.y != real.y) object->setPosition(real);
        }
        bool watch = g_cfg.snapTrace && l && this == l->m_player1 && object;
        if (!watch) { PlayerObject::checkSnapJumpToObject(object); return; }
        GameObject* prev = this->m_objectSnappedTo;
        CCPoint pp = prev ? prev->getRealPosition() : CCPoint(0, 0);
        CCPoint op = object->getRealPosition();
        float x0 = this->getPositionX();
        double sd0 = this->m_snapDistance;
        PlayerObject::checkSnapJumpToObject(object);
        float x1 = this->getPositionX();
        static int lines = 0;
        if (++lines > 40000) return;
        char b[320];
        snprintf(b, sizeof(b),
            "snap: t=%lld y=%.3f spd=%.1f size=%.2f flip=%d "
            "prev=%d,type=%d,(%.2f,%.2f) obj=%d,type=%d,(%.2f,%.2f) "
            "dx=%.2f dy=%.2f x=%.4f->%.4f d=%+.4f sd=%.4f->%.4f",
            (long long)g_tick, this->getPositionY(), (float)this->m_playerSpeed,
            this->m_vehicleSize, this->m_isUpsideDown ? 1 : 0,
            prev ? prev->m_uniqueID : -1, prev ? (int)prev->getType() : -1, pp.x, pp.y,
            object->m_uniqueID, (int)object->getType(), op.x, op.y,
            prev ? op.x - pp.x : 0.f, prev ? op.y - pp.y : 0.f,
            x0, x1, x1 - x0, sd0, this->m_snapDistance);
        writeResult(b);
    }

    // Orb fire observation (cfg `orbtrace=1`). Records the offset between the player
    // position and the orb centre at fire time. addToTouchedRings is defined inline and
    // cannot be hooked, but the difference between press tick and fire tick tells whether
    // "the press was buffered and fired at the moment of contact"
    //
    // READ `lag` WITH `pend`, NEVER ALONE. A tick runs update -> collisions -> buttons,
    // and the mod queues row T's input at the END of tick T, so this hook (a collision
    // path) runs BEFORE this tick's press exists. A fire caused by the press ON THIS TICK
    // therefore reports the PREVIOUS press and an arbitrarily large lag: measured on lv11
    // 2026-09-04, the orb at t=8,548 printed `press=8395 lag=153` while the plan holds
    // `input=8548,1` -- a one-tick tap on the firing tick itself. Read as it stood, the
    // lv11 lines say orbs routinely fire 78 to 287 ticks after a press, which would make
    // hold-firing look ordinary; every one of those was this off-by-one instead.
    // `pend=1` means "this tick's own press has not been injected yet", i.e. lag is one
    // press stale and the true lag is 0. Measured on lv11 the same day: 25 firings,
    // `pend=1` on all 25, raw lag 60..287 on every one of them.
    //
    // The same ordering shifts the TICK: an analysis that counts the fire on the tick
    // after the press reports 8,549 where this line says 8,548. Neither is wrong; they
    // are one step apart in the same tick. `lag` is left as it always was so that old
    // logs keep meaning what they meant -- when the meaning changes, the name changes.
    void ringJump(RingObject* object, bool skipCheck) {
        auto* l = GJBaseGameLayer::get();
        bool isP1 = object && l && this == l->m_player1;
        // ...and p2 (ringseed::g_fired2, dp --spentorb2): the same latches on its own object
        const bool isP2 = object && l && !isP1 && this == l->m_player2;
        // ringseed (sweep.hpp), for dp --spentorb: a call that fires sets one of the per-tick
        // fire latches 0x98b / 0x98c / 0x98d; one that returns early leaves them alone.
        const unsigned char* const fireLatch = (const unsigned char*)this + gdoff::kPlayerTouchedRing;
        auto latchBits = [&]() {
            return (fireLatch[0] ? 1 : 0) | (fireLatch[1] ? 2 : 0) | (fireLatch[2] ? 4 : 0);
        };
        const int latchBefore = (isP1 || isP2) ? latchBits() : 0;
        auto noteRingFire = [&]() {
            if (isP2) {
                if ((latchBits() & ~latchBefore) == 0) return;
                const int uid = object->m_uniqueID;
                for (const auto& f : ringseed::g_fired2)
                    if (f.first == uid) return;
                ringseed::g_fired2.push_back({uid, (int)g_tick});
                return;
            }
            if (!isP1) return;
            ++ringseed::g_calls;
            if ((latchBits() & ~latchBefore) == 0) return;
            const int uid = object->m_uniqueID;
            if (g_cfg.dpEvPre && !l->m_gameState.m_isDualMode) ringseed::noteAll(uid, (int)g_tick);   // dp --evpre: every firing, before the first-only list below
            for (const auto& f : ringseed::g_fired)
                if (f.first == uid) return;
            ringseed::g_fired.push_back({uid, (int)g_tick});
        };
        // SUBSTITUTION PROBE (cfg `subringspent=1` + the hbfrom/hbto window, default off).
        // Observation answers "what differs"; this answers "what does changing the RULE do",
        // in GD's own arithmetic. 0x389f18 copies 0x986 ("this press has not been consumed")
        // into 0x98a once per tick and ringJump early-returns on it, so forcing 0x98a to 1
        // for the duration of one call makes GD run the MODEL's rule -- "a held press still
        // fires" -- and the three-way GD / substituted-GD / model comparison says whether
        // that rule is the whole of the difference or only part of it.
        // Only the per-tick MIRROR is written, never 0x986 itself, so GD's own consumption
        // bookkeeping is untouched and the forced bit dies with the call.
        // THE RESULTING RUN IS NOT GD: every application prints `subst:`, and a dump made
        // this way must never reach gdref or a baseline.
        const bool inWin = g_tick >= g_cfg.hbFrom
                        && (g_cfg.hbTo <= 0 || g_tick <= g_cfg.hbTo);
        unsigned char* const spentMirror = (unsigned char*)this + gdoff::kPlayerStateRingJump2;
        const bool subst = g_cfg.subRingSpent && isP1 && inWin;
        const unsigned char savedSpent = subst ? *spentMirror : (unsigned char)0;
        if (subst) {
            *spentMirror = 1;
            if (orbtrace::g_lines < 400) {
                char sb[128];
                snprintf(sb, sizeof(sb),
                         "subst: t=%lld uid=%d 0x98a %d->1 NOT-GD",
                         (long long)g_tick, object->m_uniqueID,
                         (int)savedSpent);
                writeResult(sb);
                ++orbtrace::g_lines;
            }
        }
        bool watch = g_cfg.orbTrace && isP1;
        if (!watch) {
            PlayerObject::ringJump(object, skipCheck);
            if (subst) *spentMirror = savedSpent;
            noteRingFire();
            if ((isP1 || isP2) && (latchBits() & ~latchBefore)) orbFireRow(this, l, object->m_uniqueID);
            return;
        }
        // This function is a test path called every tick for the whole contact, not the
        // fire point. Whether it actually fired is decided by whether vy jumped
        float ox = object->getPositionX(), oy = object->getPositionY();
        float vyBefore = (float)this->m_yVelocity;
        // EVERY CALL, not just the ones that move vy. The `orb:` line below is
        // gated on a velocity change, so "one orb: line" only ever meant "one
        // ringJump changed vy" -- it never showed whether a second ring was
        // offered and rejected. lv14 t=13,363 needs exactly that distinction:
        // the yellow orb 4934 and the gravity orb 4938 are BOTH inside the gate
        // (32.545 and 31.455 against 18+15=33, measured from the rect centre,
        // which equals getPositionX()), yet only 4938 ever appears. Three
        // readings fit and they need different fixes -- 4934 called first and
        // rejected (a gate inside ringJump), 4934 called second (scan order is
        // not ascending uid), or 4934 never called at all (GD's contact set does
        // not contain it, and the question goes back to geometry).
        // The early returns are inside GD's ringJump and cannot be hooked, so
        // print the bits they test instead: 0x989 / 0x98a (the buffered-press
        // mirror), 0x98b (set by a successful fire -- this is the one-press-one-
        // fire latch), 0x98c, 0x98d, 0x9e4, and the ring's own 0x740 claim bit.
        // Windowed with hbfrom/hbto so a whole level does not flood the cap (`inWin` is
        // computed at the top of the function, where the substitution probe also needs it).
        // Under `subringspent=1` the b98a printed here is the FORCED value; the bit as GD
        // left it is on the `subst:` line.
        if (inWin && orbtrace::g_lines < 400) {
            auto bit = [&](int off) {
                return (int)*((unsigned char*)this + off);
            };
            char cb[256];
            snprintf(cb, sizeof(cb),
                "orbcall: t=%lld uid=%d id=%d vy=%.4f "
                "b989=%d b98a=%d b98b=%d b98c=%d b98d=%d b9e4=%d claim=%d",
                (long long)g_tick, object->m_uniqueID, object->m_objectID,
                vyBefore, bit(gdoff::kPlayerStateJumpBuffered), bit(gdoff::kPlayerStateRingJump2),
                bit(gdoff::kPlayerTouchedRing), bit(gdoff::kPlayerTouchedRing + 1),
                bit(gdoff::kPlayerTouchedRing + 2), bit(gdoff::kPlayerDashing),
                (int)*((unsigned char*)object + gdoff::kRingClaimTouch));
            writeResult(cb);
            ++orbtrace::g_lines;
        }
        PlayerObject::ringJump(object, skipCheck);
        if (subst) *spentMirror = savedSpent;
        noteRingFire();
        if ((isP1 || isP2) && (latchBits() & ~latchBefore)) orbFireRow(this, l, object->m_uniqueID);
        float vyAfter = (float)this->m_yVelocity;
        if (std::abs(vyAfter - vyBefore) < 1e-4f) return; // did not fire
        // Log-flood guard: only near the targeted x + a total cap
        if (g_cfg.orbTraceX > 0 && std::abs(ox - g_cfg.orbTraceX) > 300.f) return;
        if (++orbtrace::g_lines > 400) return;
        long long lag = (orbtrace::g_lastPress >= 0)
                      ? (long long)g_tick - orbtrace::g_lastPress : -1;
        // ...and whether THIS tick's press is still queued behind us (see above).
        const int pend = (g_nextInput < g_cfg.inputs.size()
                          && g_cfg.inputs[g_nextInput].step == g_tick
                          && g_cfg.inputs[g_nextInput].down
                          && !g_cfg.inputs[g_nextInput].p2) ? 1 : 0;
        // `uid` names WHICH orb, and the line is unusable without it wherever more
        // than one is in reach. Two open questions both need exactly this field:
        //   - lv14 t=13,363 has a yellow and a gravity orb bracketing the player,
        //     both inside the contact box; GD takes the gravity one and the model
        //     takes the yellow. Corpus-wide there is exactly ONE firing with two
        //     kinds touched, so the selection rule cannot be measured from
        //     positions alone -- it needs GD to name its own choice.
        //   - kOrbRadius (19.5) is an unfalsified upper bound. lv6 t=15,297 fires
        //     in the model at a clamped distance of 17.808 where GD does not, and
        //     level.hpp records GD firing at 17.53, so the true value is inside
        //     [17.53, 17.808). Bracketing it over all ~270 firings needs the
        //     firing orb identified, because nearest-orb attribution is wrong
        //     often enough to produce nonsense (it reported a 64.49 px "firing
        //     distance" on lv18).
        // dxx/dyy are centre-to-centre; the clamped distance is computed offline
        // from them plus the player half, so no geometry is duplicated here.
        // ...and the ring's OWN rect, for the same reason the pad line carries
        // one: the model derives its gate half from objrects' w,h, and "the dump
        // is not the hitbox, ask GD" is a standing rule that rings were never
        // checked against. lv14 t=13,363 turns on 0.4 px -- the yellow orb sits
        // at |dx| 32.6 against a gate of 18+15=33, so the model counts it as
        // touched and takes it (lowest uid) while GD fires only the gravity orb.
        // A ring rect of 35.2 or less would settle that with no rule change.
        // The pad family was measured this way on 2026-09-05 and came back
        // EXACTLY equal to the dump (25x4), so this is a real question, not a
        // foregone one.
        auto rr = peekObjectRect(object);
        // ...and the PLAYER's rect, because `dxx` above is a difference of
        // getPositionX() and the gate compares RECT CENTRES. getObjectRect runs
        // the size through getBoxOffset(), so the two need not coincide, and
        // lv14 t=13,363 turns on 0.4 px: with dxx the yellow orb sits at 32.5
        // against a gate of 18+15=33 and should be touched, yet GD fires only
        // the gravity orb. If the rect centre is offset from the position, that
        // gap is arithmetic rather than a missing rule.
        auto pr = peekObjectRect(this);
        char buf[352];
        snprintf(buf, sizeof(buf),
            "orb: id=%d uid=%d mode=%d size=%.2f flip=%d spd=%.1f "
            "t=%lld press=%lld lag=%lld pend=%d dxx=%.1f dyy=%.1f "
            "orect=(%.4f,%.4f) prc=(%.4f,%.4f) px=%.4f orc=%.4f "
            "orb=(%.0f,%.0f) vy=%.4f->%.4f",
            object->m_objectID, object->m_uniqueID, (int)solver::modeOf(this),
            this->m_vehicleSize, this->m_isUpsideDown ? 1 : 0,
            (float)this->m_playerSpeed,
            (long long)g_tick, (long long)orbtrace::g_lastPress, lag, pend,
            this->getPositionX() - ox, this->getPositionY() - oy,
            rr.size.width, rr.size.height,
            pr.origin.x + pr.size.width * 0.5f,
            pr.origin.y + pr.size.height * 0.5f,
            this->getPositionX(),
            rr.origin.x + rr.size.width * 0.5f,
            ox, oy, vyBefore, vyAfter);
        writeResult(buf);
    }

    // Pad launch measurement (cfg `padtrace=1`). Pads have no hook that carries the target
    // the way ringJump does; the effect converges here (propellPlayer). The partner is
    // identified by matching against the padact: line of the same tick (activatedByPlayer
    // side)
    void propellPlayer(float yVelocity, bool noEffects, int objectType) {
        auto* l = GJBaseGameLayer::get();
        bool watch = g_cfg.padTrace && l && this == l->m_player1;
        if (!watch) {
            PlayerObject::propellPlayer(yVelocity, noEffects, objectType); return;
        }
        float vyBefore = (float)this->m_yVelocity;
        PlayerObject::propellPlayer(yVelocity, noEffects, objectType);
        if (++padtrace::g_lines > 400) return;
        char buf[224];
        snprintf(buf, sizeof(buf),
            "padfire: t=%lld p=(%.4f,%.4f) arg=%.4f otype=%d "
            "vy=%.4f->%.4f flip=%d mode=%d spd=%.1f",
            (long long)g_tick, this->getPositionX(), this->getPositionY(),
            yVelocity, objectType, vyBefore, (float)this->m_yVelocity,
            this->m_isUpsideDown ? 1 : 0, (int)solver::modeOf(this),
            (float)this->m_playerSpeed);
        writeResult(buf);
    }

    // WHICH HALF THIS IS, for the collision traces. `hbox`/`hbin`/`slp` were all
    // gated on `this == m_player1`, so the instrument that names what GD
    // resolved the player against could not see the SECOND BODY at all -- and
    // the second body is exactly what every dual investigation ends up asking
    // about. A custom level is the case in point: its second body is held
    // two ticks past box overlap at an edge its first body leaves on time, and
    // with only p1 traced there is no way to ask GD what is holding it.
    //
    // Returns nullptr for anything that is neither half (the trace stays off
    // for those, as before).
    const char* hbWho() const {
        auto* l = GJBaseGameLayer::get();
        if (!l) return nullptr;
        if (this == l->m_player1) return "p1";
        if (this == l->m_player2) return "p2";
        return nullptr;
    }

    bool collidedWithObject(float dt, GameObject* obj, cocos2d::CCRect rect, bool skip) {
        auto* l = GJBaseGameLayer::get();
        const char* who = hbWho();
        // The player rect BEFORE resolution. This function pushes the player out in the
        // hit branch, so reading getObjectRect() after the call only shows the state AFTER
        // resolution. How deep, and along which axis, the player penetrated exists only in
        // the pre-resolution rect, and without it the gate for "which axis GD resolves on"
        // cannot be decided (the swing push-out at lv22 t=3,670 would not close because of
        // that).
        const bool hbWatch = g_cfg.hitboxTrace && who && obj
                             && g_tick >= g_cfg.hbFrom
                             && (g_cfg.hbTo <= 0 || g_tick <= g_cfg.hbTo);
        CCRect prePr = hbWatch ? peekObjectRect(this) : CCRect();
        // cfg `hbstate=1`: the gates' inputs at the call, read before the function can change them (see config.hpp hbState).
        char stBuf[200] = "";
        if (hbWatch && g_cfg.hbState) {
            const char* me = reinterpret_cast<const char*>(this);
            const char* ob = reinterpret_cast<const char*>(obj);
            snprintf(stBuf, sizeof(stBuf),
                     " st=(b84=%d b88=%d s9b9=%d up=%d plat=%d fly=%d%d%d%d%d pass=%d inact=%d vy=%.4f)",
                     *reinterpret_cast<const int*>(me + gdoff::kPlayerStateHitHead), *reinterpret_cast<const int*>(me + gdoff::kPlayerStateFlipGravity),
                     (int)*reinterpret_cast<const unsigned char*>(me + gdoff::kPlayerWasOnSlope), (int)*reinterpret_cast<const unsigned char*>(me + gdoff::kPlayerUpsideDown),
                     (int)*reinterpret_cast<const unsigned char*>(me + gdoff::kPlayerPlatformer),
                     (int)*reinterpret_cast<const unsigned char*>(me + gdoff::kPlayerIsShip), (int)*reinterpret_cast<const unsigned char*>(me + gdoff::kPlayerIsBird),
                     (int)*reinterpret_cast<const unsigned char*>(me + gdoff::kPlayerIsDart), (int)*reinterpret_cast<const unsigned char*>(me + gdoff::kPlayerIsSwing),
                     (int)*reinterpret_cast<const unsigned char*>(me + gdoff::kPlayerIsBall),
                     (int)*reinterpret_cast<const unsigned char*>(ob + gdoff::kObjPassable), (int)*reinterpret_cast<const unsigned char*>(ob + gdoff::kObjGroupDisabled),
                     (double)this->m_yVelocity);
        }        // cfg `sticktrace`: a dt = 0 collision inside P1's postCollision is the stick
        // re-land (see g_stickT0).
        if (g_inPostCollP1 && dt == 0.f && obj && g_tick >= g_stickT0 && g_tick <= g_stickT1) {
            char sb[160];
            snprintf(sb, sizeof(sb), "stick: t=%lld dt=%lld at=reland uid=%d y=%.4f vy=%.4f",
                     (long long)g_tick, (long long)g_tick + 1, obj->m_uniqueID,
                     this->getPositionY(), (double)this->m_yVelocity);
            writeResult(sb);
        }
        bool r = PlayerObject::collidedWithObject(dt, obj, rect, skip);
        // Hitbox observation (cfg `hitboxtrace=1`). Emits the partner rect exactly as GD
        // passed it, plus the player rect of the same tick and the test result (without
        // both, it cannot be told whether the shrunk side is the partner or the player)
        if (hbWatch) {
            static int lines = 0;
            if (++lines <= 40000) {
                CCRect pr = peekObjectRect(this);
                CCRect orr = peekObjectRect(obj);
                // The slope state AT THE SOLID PASS, which is the only place it
                // can be read honestly: checkCollisions zeroes m_isOnSlope at the
                // top of every tick and the slope pass sets it again, so the
                // per-tick dump always shows 0 and the `slp:` line only fires when
                // collidedWithSlopeInternal is called at all. The veto's x-filter
                // bypass is `m_isOnSlope || m_wasOnSlope || partner == NULL ||
                // ramp == m_currentSlope`, so these three are what decides it.
                GameObject* cs = static_cast<GameObject*>(this->m_currentSlope);
                char b[640];
                snprintf(b, sizeof(b),
                    // dt is the DUMP tick this row belongs to. The hooks run in
                    // the collision pass and the recorder writes a tick later,
                    // so a row at t lines up with the dump's t+1 -- checked both
                    // ways (an hbox player rect's centre equals the dump y at
                    // t+1; an slp's post-y likewise). Printed because adding the
                    // 1 by hand got it wrong three times in one night, each time
                    // producing a confident and wrong conclusion.
                    "hbox: t=%lld dt=%lld who=%s obj=%d type=%d hit=%d size=%.2f "
                    "arg=(%.2f,%.2f,%.2f,%.2f) objrect=(%.2f,%.2f,%.2f,%.2f) "
                    "player=(%.2f,%.2f,%.2f,%.2f) ppre=(%.2f,%.2f,%.2f,%.2f) "
                    "onslp=%d wasslp=%d curslp=%d%s",
                    (long long)g_tick, (long long)g_tick + 1, who,
                    obj->m_uniqueID, (int)obj->getType(),
                    r ? 1 : 0, this->m_vehicleSize,
                    rect.origin.x, rect.origin.y, rect.size.width, rect.size.height,
                    orr.origin.x, orr.origin.y, orr.size.width, orr.size.height,
                    pr.origin.x, pr.origin.y, pr.size.width, pr.size.height,
                    prePr.origin.x, prePr.origin.y,
                    prePr.size.width, prePr.size.height,
                    (int)this->m_isOnSlope, (int)this->m_wasOnSlope,
                    cs ? cs->m_uniqueID : -1, stBuf);
                writeResult(b);
            }
        }
        return r;
    }

    // Which ramp the player is riding (cfg `hitboxtrace=1`, `slp:` lines).
    // `hbox` does NOT pass type 25, so the slope partner can only be learned here.
    // At lv22 t=4,584 GD reports `onSlope=1`, but none of the nearby ramps is within reach
    // of the player's 15px half-width, and the work stalled because the partner could not
    // be identified.
    void collidedWithSlopeInternal(float dt, GameObject* obj, bool forced) {
        const char* who = hbWho();
        const bool watch = g_cfg.hitboxTrace && who && obj
                           && g_started && !g_sessionOver
                           && g_tick >= g_cfg.hbFrom
                           && (g_cfg.hbTo <= 0 || g_tick <= g_cfg.hbTo);
        const double yBefore = watch ? this->getPositionY() : 0.0;
        // vy across THIS call. If the +-2.000 nudge appears as vy_out - vy_in
        // here, it is written inside the contact function and its gate can be
        // read from the flags below; if it does not, the nudge is placed
        // somewhere else (the exit or the update path) and the two asm sites are
        // a different quantity.
        const double vyBefore = watch ? (double)this->m_yVelocity : 0.0;
        // ...AND THE STATE THE CALL IS GIVEN, not only what it leaves behind.
        // Everything after the call is an OUTPUT. lv21 t=19,724 was read the
        // wrong way round because of that: `top` (m_isCurrentSlopeTop) reads 0
        // for twelve ticks and 1 from the acquisition onwards, so it is the
        // acquisition's own result -- and it was compared against the model's
        // per-tick `ridesTop`, which is a candidate test. Two quantities with
        // similar names, one a state and one a predicate. A gate derived from
        // that comparison would have been derived from its own conclusion.
        // The player's rect is taken here too: GD acquires on the tick the rects
        // first overlap (0.70px there), and the rect after the call is the
        // seated one.
        const int oS0 = watch ? (int)this->m_isOnSlope : 0;
        const int top0 = watch ? (int)this->m_isCurrentSlopeTop : 0;
        const int was0 = watch ? (int)this->m_wasOnSlope : 0;
        const int jb0 = watch ? (int)this->m_jumpBuffered : 0;
        const int ud0 = watch ? (int)this->m_maybeUpsideDownSlope : 0;
        const double st0 = watch ? this->m_slopeStartTime : 0.0;
        CCRect prr = watch ? peekObjectRect(this) : CCRect();
        const double syAtX0 = watch ? obj->slopeYPos(this->getPositionX()) : 0.0;
        PlayerObject::collidedWithSlopeInternal(dt, obj, forced);
        if (!watch) return;
        static int lines = 0;
        if (++lines > 4000) return;
        CCRect orr = peekObjectRect(obj);
        // THREE press-ish quantities, because they are not the same thing and a
        // gate written against the wrong one is inverted rather than merely off:
        //   held  -- the raw button, from the handleButton hook (g_btnDown)
        //   p986  -- the +0x986 latch, "a press not yet consumed"; every consumer
        //            clears it, so it reads 0 while the button is still down
        //   p9b8  -- m_maybeUpsideDownSlope, GD's own "this contact is the
        //            underside branch" flag (the side the nudge's sign follows)
        const unsigned char* raw = reinterpret_cast<const unsigned char*>(this);
        const unsigned char p986 = *(raw + gdoff::kPlayerStateRingJump);
        // The two the nudge's gate is said to read: +0x68c (bVar22, saved) and
        // +0x985. m_jumpBuffered is printed beside +0x985 because they are
        // supposed to be the same byte -- if they disagree the offset is wrong,
        // and the rest of the row would be read against the wrong field.
        const unsigned char b68c = *(raw + gdoff::kPlayerSlopeFlipGravity);
        const unsigned char b985 = *(raw + gdoff::kPlayerJumpBuffered);
        // 640, not 416: the IN block above adds about 130 characters and
        // snprintf TRUNCATES SILENTLY -- the new fields sit at the end of the
        // line, so an undersized buffer would drop exactly the ones this trace
        // was extended for, with nothing to say it had happened.
        char b[640];
        snprintf(b, sizeof(b),
                 "slp: t=%lld dt=%lld who=%s uid=%d id=%d forced=%d onSlope=%d up=%d top=%d "
                 "y %.3f->%.3f "
                 "vy=%.3f rect=(%.2f,%.2f,%.2f,%.2f) rot=%.1f syAtX=%.3f "
                 "held=%d p986=%d p9b8=%d vyin=%.3f dvy=%.3f "
                 "b68c=%d b985=%d jb=%d "
                 "| IN oS0=%d top0=%d was0=%d jb0=%d ud0=%d st0=%.3f "
                 "prect=(%.2f,%.2f,%.2f,%.2f) syAtX0=%.3f",
                 (long long)g_tick, (long long)g_tick + 1, who,
                 obj->m_uniqueID, obj->m_objectID,
                 forced ? 1 : 0, (int)this->m_isOnSlope,
                 (int)this->m_isUpsideDown, (int)this->m_isCurrentSlopeTop,
                 yBefore, this->getPositionY(), this->m_yVelocity,
                 orr.origin.x, orr.origin.y, orr.size.width, orr.size.height,
                 obj->getRotation(), obj->slopeYPos(this->getPositionX()),
                 g_btnDown ? 1 : 0, (int)p986,
                 (int)this->m_maybeUpsideDownSlope,
                 vyBefore, (double)this->m_yVelocity - vyBefore,
                 (int)b68c, (int)b985, (int)this->m_jumpBuffered,
                 oS0, top0, was0, jb0, ud0, st0,
                 prr.origin.x, prr.origin.y, prr.size.width, prr.size.height,
                 syAtX0);
        writeResult(b);
    }

    // Hazards do not go through collidedWithObject; the actual test is here. The rect GD
    // passes in is the hitbox itself, so comparing it with getObjectRect() exposes the
    // shrink directly
    bool collidedWithObjectInternal(float dt, GameObject* obj, cocos2d::CCRect rect,
                                    bool skip) {
        bool r = PlayerObject::collidedWithObjectInternal(dt, obj, rect, skip);
        const char* who = hbWho();
        if (g_cfg.hitboxTrace && who && obj
            && g_tick >= g_cfg.hbFrom
            && (g_cfg.hbTo <= 0 || g_tick <= g_cfg.hbTo)) {
            static int lines = 0;
            if (++lines <= 40000) {
                CCRect pr = peekObjectRect(this);
                CCRect orr = peekObjectRect(obj);
                char b[640];
                snprintf(b, sizeof(b),
                    "hbin: t=%lld who=%s obj=%d type=%d hit=%d size=%.2f "
                    "arg=(%.2f,%.2f,%.2f,%.2f) objrect=(%.2f,%.2f,%.2f,%.2f) "
                    "player=(%.2f,%.2f,%.2f,%.2f)",
                    (long long)g_tick, who, obj->m_uniqueID, (int)obj->getType(),
                    r ? 1 : 0, this->m_vehicleSize,
                    rect.origin.x, rect.origin.y, rect.size.width, rect.size.height,
                    orr.origin.x, orr.origin.y, orr.size.width, orr.size.height,
                    pr.origin.x, pr.origin.y, pr.size.width, pr.size.height);
                writeResult(b);
            }
        }
        // The three fields that decide this call's return value (cfg `fieldprobe=1`).
        //
        // Why a separate line and not more columns on `hbin:`: that format is parsed by every
        // downstream script and its buffer is already near full at 416 bytes. Widening a line
        // everything reads is how a "print-only" change stops being print-only.
        //
        // Why here, after the call: the question is which of the four sufficient causes produced
        // THIS return value, so the row is worthless unless it carries `r` from the same call.
        // Measured so far: cause (4), the 0.3-scaled crush box, is excluded for uid 4705 (its
        // 9x9 inner box was fully inside and GD still returned 0), and "a resolution that moved
        // the player" is excluded for 4705 and 4681 while firing 5 times on 5755. What remains is
        // (1) [rsp+0x3a], (2) the platformer flag and (3) [obj+0x515] -- and (1) is a stack slot,
        // so this print separates (2) and (3) only. If both come back clear, (1) survives by
        // elimination and needs a different instrument (which of 0x392895 / 0x392cca / 0x392ebe
        // was reached), NOT a stronger reading of this line.
        //
        // The offsets are literal because the bindings carry no offset annotations for them and
        // inferring a position from an `m_unkNNN` name has already produced a wrong answer once
        // (m_unk28c -> +0x28a, actual +0x28e). `ofsUp` is the canary: the layout the compiler
        // gives must agree with the binary's 0x9bf, or every raw read on this line is suspect.
        if (g_cfg.fieldProbe && who && obj
            && g_tick >= g_cfg.hbFrom
            && (g_cfg.hbTo <= 0 || g_tick <= g_cfg.hbTo)) {
            static int fpLines = 0;
            if (++fpLines <= 40000) {
                const char* ob = reinterpret_cast<const char*>(obj);
                const char* pb = reinterpret_cast<const char*>(this);
                const int o515 = (int)(unsigned char)ob[gdoff::kObjPassable];
                float s394 = 0.f, s398 = 0.f;
                memcpy(&s394, pb + gdoff::kPlayerSpriteWidthScale, sizeof(float));
                memcpy(&s398, pb + gdoff::kPlayerSpriteHeightScale, sizeof(float));
                const int plat = (int)(unsigned char)pb[gdoff::kPlayerPlatformer];
                // +0xc44 is the escape hatch in collidedWithSlopeInternal's kill
                // gate: `(m_slopeIsHazard == 0 && (A||B)) || player+0xc44` means
                // a SPIKED ramp kills unless this byte is set. The model kills
                // unconditionally there, which was justified by "+0xc44 is a
                // dead field" -- and that was wrong (scan_field_offset.py misses
                // writes; it fails a known-answer control). It has two writers
                // besides the constructor, both named by the 2.2081 bindings:
                //   GJBaseGameLayer::createPlayer  0x20b310 -- sets PLAYER 2's
                //     to 1 when layer+0x309c and layer+0x886 are both non-zero
                //   updateOptions                  0x2d2f60 -- mirrors
                //     layer+0x886 into BOTH players' copy
                // So whether the model over-kills is one empirical question:
                // does this byte ever read 1 on the corpus? Printed here rather
                // than guessed, under the same runtime layout canary.
                const int c44 = (int)(unsigned char)pb[gdoff::kPlayerIgnoreDamage];
                // The canary is a RUNTIME layout measurement, not offsetof: it needs no header,
                // and it checks the object in front of us rather than a compile-time constant.
                const unsigned ofsUp = (unsigned)(
                    reinterpret_cast<const char*>(&this->m_isUpsideDown) - pb);
                // The column names keep the Windows offsets (o515, p394, ...) so that logs from
                // both platforms parse alike; ofs=() prints the offsets this build read.
                char fb[288];
                snprintf(fb, sizeof(fb),
                    "fprobe: t=%lld who=%s obj=%d id=%d hit=%d size=%.2f "
                    "o515=%d p394=%.4f p398=%.4f plat=%d c44=%d "
                    "ofs=(0x%x,0x%x,0x%x,0x%x,0x%x) canary_up=0x%x want=0x%x %s",
                    (long long)g_tick, who, obj->m_uniqueID, obj->m_objectID,
                    r ? 1 : 0, this->m_vehicleSize,
                    o515, (double)s394, (double)s398, plat, c44,
                    (unsigned)gdoff::kObjPassable, (unsigned)gdoff::kPlayerSpriteWidthScale,
                    (unsigned)gdoff::kPlayerSpriteHeightScale, (unsigned)gdoff::kPlayerPlatformer,
                    (unsigned)gdoff::kPlayerIgnoreDamage, ofsUp,
                    (unsigned)gdoff::kPlayerUpsideDown,
                    ofsUp == gdoff::kPlayerUpsideDown ? "LAYOUT-OK" : "LAYOUT-MISMATCH");
                writeResult(fb);
            }
        }
        return r;
    }

    bool pushButton(PlayerButton button) {
        auto* l = GJBaseGameLayer::get();
        if (l && this == l->m_player1) ev("PO_pushButton", (int)button);
        BtScope bt(this, 1, (int)button);
        const bool r = PlayerObject::pushButton(button);
        bt.ret = r ? 1 : 0;
        if (l && this == l->m_player1) pressLine("pushButton-out");
        return r;
    }

    bool releaseButton(PlayerButton button) {
        auto* l = GJBaseGameLayer::get();
        if (l && this == l->m_player1) ev("PO_releaseButton", (int)button);
        BtScope bt(this, 2, (int)button);
        const bool r = PlayerObject::releaseButton(button);
        bt.ret = r ? 1 : 0;
        return r;
    }

    // cfg btraw: the other calls of the buttons phase (the window lifting, every button let go, the ring array trimmed)
    void releaseAllButtons() {
        BtScope bt(this, 3, 0);
        PlayerObject::releaseAllButtons();
    }
    void enablePlayerControls() {
        BtScope bt(this, 4, 0);
        PlayerObject::enablePlayerControls();
    }
    void resetTouchedRings(bool removeAll) {
        BtScope bt(this, 5, removeAll ? 1 : 0);
        PlayerObject::resetTouchedRings(removeAll);
    }
};

// cfg trigfire=1: when GD calls a trigger's triggerObject (checkSpawnObjects for the ones the player's x reaches, a Spawn / Count / touch chain for the others), with the tick the mod is on and the
// player's x at that moment. The reader that dates a trigger's fire (the shadow's `c`) from this instead of from the dump's x. Observation only; the call is made unchanged.
// The base class's triggerObject is hooked (via 0); a class that overrides it is NOT called through that hook, so each override is hooked and logged here too (via = the class: 1 Spawn, 2 TriggerControl
// (Stop), 3 Transform (Scale), 4 Count, 5 Item, 6 Rand, 7 Sequence, 8 Timer, 9 EventLink, 10 Art, 11 Camera, 12 End). Before this the record held none of them (0 of 571,155 rows were a Spawn or a Stop).
// cfg trigfirestack=<uid>: who calls that trigger's triggerObject. One `trigstack:` line per call (the first 60) with the tick, the player's x and the values on the stack that lie inside the game module,
// in stack order (candidates, not a call chain: Geode's trampoline has no unwind info, so the stack is scanned the way the `killsite:` line does). Observation only.
static void trigStackLine(EffectGameObject* o, GJBaseGameLayer* layer, int via) {
    if (g_cfg.trigFireStack <= 0 || o->m_uniqueID != g_cfg.trigFireStack || !g_started || g_sessionOver) return;
    static int lines = 0;
    if (++lines > 60) return;
#ifdef GEODE_IS_WINDOWS
    static uintptr_t base = 0, size = 0;
    if (!base) {
        base = (uintptr_t)GetModuleHandleW(nullptr);
        auto* dos = (IMAGE_DOS_HEADER*)base;
        auto* nt = (IMAGE_NT_HEADERS*)(base + dos->e_lfanew);
        size = nt->OptionalHeader.SizeOfImage;
    }
    char sb[480];
    int kept = 0;
    int n = snprintf(sb, sizeof sb, "trigstack: t=%lld uid=%d id=%d via=%d px=%.3f rva=", (long long)g_tick, (int)o->m_uniqueID, (int)o->m_objectID, via,
                     (layer && layer->m_player1) ? (double)layer->m_player1->getPositionX() : -1.0);
    ULONG_PTR sp = (ULONG_PTR)&kept;
    MEMORY_BASIC_INFORMATION mbi{};
    if (VirtualQuery((LPCVOID)sp, &mbi, sizeof mbi)) {
        ULONG_PTR end = (ULONG_PTR)mbi.BaseAddress + mbi.RegionSize;
        if (end > sp + 0x2000) end = sp + 0x2000;
        for (ULONG_PTR p = sp; p + 8 <= end && kept < 14 && n < (int)sizeof sb - 20; p += 8) {
            const ULONG_PTR v = *(ULONG_PTR*)p;
            if (v < base || v - base >= size) continue;
            n += snprintf(sb + n, sizeof sb - (size_t)n, "%s%llx", kept++ ? "," : "", (unsigned long long)(v - base));
        }
    }
    if (!kept) snprintf(sb + n, sizeof sb - (size_t)n, "(none in module)");
    writeResult(sb);
#endif
}
static void trigFireRow(EffectGameObject* o, GJBaseGameLayer* layer, int via) {
    trigStackLine(o, layer, via);
    // cfg touchenteredeffect: the first triggerObject call per uid in the attempt (effectfire, sweep.hpp); p1's attempt, one map entry per trigger
    if (g_cfg.touchEnteredEffect && g_started && !g_sessionOver) {
        auto& m = effectfire::g_first;
        if (m.find((int)o->m_uniqueID) == m.end()) m[(int)o->m_uniqueID] = (int)g_tick;
    }
    if (!(g_cfg.trigFire && g_started && !g_sessionOver)) return;
    // a game that plays several levels (a suite) opens a file for each: trigfire_<level>.csv, the single level's trigfire.csv as before
    static std::ofstream f;
    static int s_level = -1;
    const int level = suite::active() ? suite::current() : 0;
    if (!f.is_open() || level != s_level) {
        if (f.is_open()) f.close();
        f.open(std::string(DATA_DIR) + (level ? "/trigfire_" + std::to_string(level) + ".csv" : std::string("/trigfire.csv")), std::ios::trunc);
        // cfg trigfirey=1 adds the player's y and mode: a record of another flight of the level has the same x at every tick (x is the tick's), so the x alone cannot say whose flight a row belongs to
        // (measured 2026-10-31: 13 rows of a custom level were another flight's). Off by default: a reader that wants the header to end in `,via` (trig_replay's recordComplete test) is not told anything new.
        f << (g_cfg.trigFireY ? "attempt,tick,uid,id,px,spawnTriggered,via,py,mode\n" : "attempt,tick,uid,id,px,spawnTriggered,via\n");
        s_level = level;
    }
    const double px = (layer && layer->m_player1) ? (double)layer->m_player1->getPositionX() : -1.0;
    f.precision(10);
    f << g_attempt << ',' << g_tick << ',' << o->m_uniqueID << ',' << o->m_objectID << ',' << px << ',' << (int)o->m_isSpawnTriggered << ',' << via;
    if (g_cfg.trigFireY) {
        PlayerObject* p1 = layer ? layer->m_player1 : nullptr;
        const double py = p1 ? (double)p1->getPositionY() : -1.0;
        const int md = !p1 ? -1 : p1->m_isShip ? 1 : p1->m_isBall ? 2 : p1->m_isBird ? 3 : p1->m_isDart ? 4 : p1->m_isRobot ? 5 : p1->m_isSpider ? 6 : p1->m_isSwing ? 7 : 0;   // the mode numbering of the mode-change line (cube 0 .. swing 7)
        f << ',' << py << ',' << md;
    }
    f << '\n';
    f.flush();
}
class $modify(TrigFireHook, EffectGameObject) {
    GDSOLVER_HOOK_GUARD()
    void triggerObject(GJBaseGameLayer* layer, int uniqueID, std::vector<int> const* remapKeys) {
        trigFireRow(this, layer, 0);
        EffectGameObject::triggerObject(layer, uniqueID, remapKeys);
    }
};
#define GDSOLVER_TRIGFIRE_VIA(NAME, CLS, VIA) \
    class $modify(NAME, CLS) { \
        GDSOLVER_HOOK_GUARD() \
        void triggerObject(GJBaseGameLayer* layer, int uniqueID, std::vector<int> const* remapKeys) { \
            trigFireRow(this, layer, VIA); \
            CLS::triggerObject(layer, uniqueID, remapKeys); \
        } \
    };
GDSOLVER_TRIGFIRE_VIA(TrigFireSpawn, SpawnTriggerGameObject, 1)
GDSOLVER_TRIGFIRE_VIA(TrigFireControl, TriggerControlGameObject, 2)
GDSOLVER_TRIGFIRE_VIA(TrigFireTransform, TransformTriggerGameObject, 3)
GDSOLVER_TRIGFIRE_VIA(TrigFireCount, CountTriggerGameObject, 4)
GDSOLVER_TRIGFIRE_VIA(TrigFireItem, ItemTriggerGameObject, 5)
GDSOLVER_TRIGFIRE_VIA(TrigFireRand, RandTriggerGameObject, 6)
GDSOLVER_TRIGFIRE_VIA(TrigFireSequence, SequenceTriggerGameObject, 7)
GDSOLVER_TRIGFIRE_VIA(TrigFireTimer, TimerTriggerGameObject, 8)
GDSOLVER_TRIGFIRE_VIA(TrigFireEvent, EventLinkTrigger, 9)
GDSOLVER_TRIGFIRE_VIA(TrigFireArt, ArtTriggerGameObject, 10)
GDSOLVER_TRIGFIRE_VIA(TrigFireCamera, CameraTriggerGameObject, 11)
// An End trigger fired: the level finishes here, wherever "here" is (cfg dpendtrigclear reads the
// tick at the clear). SubZero 4002 ends this way on the way back through its reversal, 6,278 px short
// of its end portal.
class $modify(EndTrigHook, EndTriggerGameObject) {
    GDSOLVER_HOOK_GUARD()
    void triggerObject(GJBaseGameLayer* layer, int uniqueID, std::vector<int> const* remapKeys) {
        trigFireRow(this, layer, 12);
        if (g_started && solver::g_endTriggerFiredTick < 0) {
            solver::g_endTriggerFiredTick = (long long)g_tick;
            writeResult("endtrigger: uid " + std::to_string(this->m_uniqueID) + " fired at t="
                        + std::to_string(g_tick));
        }
        EndTriggerGameObject::triggerObject(layer, uniqueID, remapKeys);
    }
};
