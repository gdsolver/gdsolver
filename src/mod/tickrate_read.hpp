#pragma once

// Reads the physics tick rate off the running game (see tickrate.hpp for what it is used for).
//
// 22091 (Windows) takes its physics step from two literals in .rdata, both read off the game's own code (notes: gd03_tps_constants_2091_1202):
//   - GJBaseGameLayer::update (base+0x3406d0): the sub-steps of a frame are max(1, roundf(dt * 60.0 / min(timewarp, 1) * 4.0)), so the game steps at 60.0 * 4.0 = 240 a second. The 4.0 is the double a
//     `mulsd xmm1, [rip+disp]` reads after `divsd xmm1, xmm0` (base+0x340900, the literal at base+0x8352f0, which slopeYPos, updateMove, hitGround and the achievements check read too); the 60.0 is the
//     `movsd xmm6, [rip+disp]` before `mulsd xmm15, xmm6` (base+0x34083f).
//   - GJBaseGameLayer::getModifiedDelta (base+0x340630): the frame delta is rounded to whole steps of timewarp / 240, the 1/240 a `mulsd xmm7, [rip+disp]` reads (base+0x340671, the literal at
//     base+0x835040, also read by loadUpToPosition and getSavedPosition).
// A mod that changes the tick rate rewrites one of those literals, or repoints the displacement of one of the two instructions. This reads the displacements and then the doubles they lead to, so both are
// seen. It does not see a function replaced outright (a jump at the head of getModifiedDelta) -- that is said as "not read" -- nor one that changes the rate by another route.
//
// Where it cannot read (another executable, an instruction that is not the one expected, another platform) the rate is 240 and the note says it could not be read.

#include "mod/tickrate.hpp"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#include <Geode/Geode.hpp>

namespace tickrate {

struct Reading {
    bool read = false;        // the two literals were found and are whole steps a second
    int tps = kDefaultTicksPerSecond;
    double stepsPerFrameBase = 4.0;     // the double update multiplies by (240 / 60)
    double frameHz = 60.0;              // the double update multiplies the frame delta by
    double quantum = 1.0 / 240.0;       // the double getModifiedDelta rounds to
    bool consistent = true;             // the two agree
    bool fourShared = false;            // the 4.0 was read at the address every reader of that literal shares
    std::string why;                    // not read: why
};

// What 22091's code looks like: the three places. Offsets from the function's start, where the pattern must begin inside [lo, hi).
struct Site {
    const unsigned char* pre; size_t npre;      // the bytes before the disp32
    const unsigned char* post; size_t npost;    // the bytes after it (must follow at once)
    size_t lo, hi;
};

// The target of the rip-relative operand of the pattern in `fn` (an address), or 0.
inline uintptr_t findRipTarget(const unsigned char* fn, const Site& s) {
    for (size_t i = s.lo; i < s.hi; ++i) {
        if (std::memcmp(fn + i, s.pre, s.npre) != 0) continue;
        if (s.npost && std::memcmp(fn + i + s.npre + 4, s.post, s.npost) != 0) continue;
        int32_t disp;
        std::memcpy(&disp, fn + i + s.npre, 4);
        return (uintptr_t)(fn + i + s.npre + 4) + (intptr_t)disp;
    }
    return 0;
}

inline double readDouble(uintptr_t a) { double d; std::memcpy(&d, (const void*)a, 8); return d; }

// The reading of a game whose image starts at `base` (22091 offsets). The functions' bytes are read where they stand.
inline Reading readGameAt(const unsigned char* base) {
    Reading r;
#if defined(GEODE_IS_WINDOWS) && GEODE_COMP_GD_VERSION >= 22091
    constexpr uintptr_t kModifiedDelta = 0x340630, kUpdate = 0x3406d0, kSharedFour = 0x8352f0;
    static const unsigned char kMulsdXmm7[] = {0xf2, 0x0f, 0x59, 0x3d};                    // mulsd xmm7, [rip+disp]
    static const unsigned char kDivMulXmm1[] = {0xf2, 0x0f, 0x5e, 0xc8, 0xf2, 0x0f, 0x59, 0x0d};   // divsd xmm1, xmm0 ; mulsd xmm1, [rip+disp]
    static const unsigned char kMovsdXmm6[] = {0xf2, 0x0f, 0x10, 0x35};                    // movsd xmm6, [rip+disp]
    static const unsigned char kMulsdXmm15Xmm6[] = {0xf2, 0x44, 0x0f, 0x59, 0xfe};        // ...then mulsd xmm15, xmm6
    const unsigned char* gmd = base + kModifiedDelta;
    const unsigned char* upd = base + kUpdate;
    // A function replaced by a jump at its head: what follows is not what runs.
    if (gmd[0] == 0xe9 || gmd[0] == 0xeb || (gmd[0] == 0xff && gmd[1] == 0x25) || (gmd[0] == 0x48 && gmd[1] == 0xb8)) {
        r.why = "getModifiedDelta starts with a jump (another mod replaced it)";
        return r;
    }
    const uintptr_t aQ = findRipTarget(gmd, {kMulsdXmm7, sizeof kMulsdXmm7, nullptr, 0, 0x20, 0x70});
    const uintptr_t a4 = findRipTarget(upd, {kDivMulXmm1, sizeof kDivMulXmm1, nullptr, 0, 0x180, 0x300});
    const uintptr_t a60 = findRipTarget(upd, {kMovsdXmm6, sizeof kMovsdXmm6, kMulsdXmm15Xmm6, sizeof kMulsdXmm15Xmm6, 0x100, 0x200});
    if (!aQ || !a4 || !a60) {
        r.why = std::string("the instructions it reads are not where 22091 has them (") + (aQ ? "" : "getModifiedDelta ") + (a4 ? "" : "update's sub-step count ") + (a60 ? "" : "update's frame rate") + ")";
        return r;
    }
    r.quantum = readDouble(aQ);
    r.stepsPerFrameBase = readDouble(a4);
    r.frameHz = readDouble(a60);
    r.fourShared = (a4 - (uintptr_t)base) == kSharedFour;
    const double fromUpdate = r.frameHz * r.stepsPerFrameBase;
    const double fromDelta = r.quantum > 0.0 ? 1.0 / r.quantum : 0.0;
    const double w = std::round(fromUpdate);
    if (!(std::fabs(fromUpdate - w) < 1e-6) || w < 30.0 || w > 100000.0) {
        r.why = "update's step rate (" + std::to_string(fromUpdate) + " a second) is not a whole number of steps";
        return r;
    }
    r.read = true;
    r.tps = (int)w;
    r.consistent = std::fabs(fromDelta - w) < 1e-6 * w;
#else
    (void)base;   // no reader for this build: the rate stays 240 and nothing is said (r.why is empty)
#endif
    return r;
}

// The sentence for a reading ("" when the game steps at 240 and the two literals agree). The caller logs it and puts it on the screen.
inline std::string describe(const Reading& r) {
    char b[640];
    if (!r.read && r.why.empty()) return {};
    if (!r.read) {
        std::snprintf(b, sizeof b, "tickrate: not read (%s): the project's %d steps a second is assumed. NOT VERIFIED: if another mod changed the game's tick rate, solving is not guaranteed", r.why.c_str(), kDefaultTicksPerSecond);
        return b;
    }
    if (r.tps == kDefaultTicksPerSecond && r.consistent && r.frameHz == 60.0 && r.stepsPerFrameBase == 4.0) return {};
    std::string s;
    std::snprintf(b, sizeof b, "tickrate: the game steps its physics %d times a second (update: %g x %g), not %d", r.tps, r.frameHz, r.stepsPerFrameBase, kDefaultTicksPerSecond);
    s = b;
    if (!r.consistent) {
        std::snprintf(b, sizeof b, "; getModifiedDelta rounds to 1/%g s steps, which does not agree: the two literals are inconsistent", 1.0 / r.quantum);
        s += b;
    }
    if (r.fourShared && r.stepsPerFrameBase != 4.0)
        s += "; the 4.0 was rewritten where it is, and slopes and the other physics that read the same 4.0 changed with it, not only the rate";
    s += ". NOT VERIFIED: the model's per-tick values were measured at 240 and solving is not guaranteed";
    return s;
}

// Reads the running game once per call and sets the rate and the note; returns the note ("" at a verified 240). Cheap: three short scans of code.
inline std::string refresh() {
    const Reading r = readGameAt(reinterpret_cast<const unsigned char*>(geode::base::get()));
    set(r.read ? r.tps : kDefaultTicksPerSecond);
    g_note = describe(r);
    g_verified = g_note.empty();
    return g_note;
}

}  // namespace tickrate
