#pragma once
// The game's uid counter, for the slice that leaves objects out (cfg slicedrop, mod/level_slice.hpp, solver/slice.hpp).
//
// GameObject::commonSetup numbers every object it sets up: `m_uniqueID = counter; counter++` (the same value goes to the node's tag at +0x34), and
// the counter is one global of the executable that GameObject::resetMID sets to 10 when a layer starts. A level's objects are numbered in string order,
// each followed by the companions the game builds behind it, so a string with objects left out numbers everything after them differently, and the game
// reads those numbers (a trigger's commands carry the uid of the trigger that issued them, the player remembers the object it touched by it). The
// slice used to keep every uid by putting a placeholder in the place of each dropped object. With cfg slicedrop the unread decorations are not built at
// all, and this global is set to the level's own uid before each object the copy does build -- the companions that follow it take the numbers behind it
// as they did -- and, after the last of them, to what it was after the level's last object, so what the game builds later is numbered as in the level.
//
// An address of the executable, so only where the build knows it (gd_offsets.hpp kGlobalUidCounter: the three Windows builds and the android64 2.2091
// library, there after androidCodeOk), only in a game the mod was built for (exe_guard.hpp), and only after the global has shown itself to be the
// counter: right after the level has been built it must stand just beyond the highest uid of the objects (plausible()).
#include "mod/exe_guard.hpp"
#include "mod/gd_offsets.hpp"

namespace p1 {
namespace sliceuid {

#if !defined(GEODE_IS_WINDOWS)
// android64 has no exe_guard: the library is checked by its code. The first words of GameObject::assignUniqueID, resetMID and objectFromVector of the
// 2.2091 libcocos2dcpp.so (the one the offsets were measured on) must stand at their addresses, or the two globals are not touched and the hook is not made
// (slicedrop stays off, the copy keeps its placeholders, one log line says why). The words are the instructions that load / store the counter, so a build
// that moved the globals cannot pass by chance.
inline int g_androidState = 0;   // 0 unchecked, 1 ok, -1 no (also set to -1 when the hook could not be made: the globals are only set by the hook)
inline void androidOff() { g_androidState = -1; }
inline bool androidCodeOk() {
    int& state = g_androidState;
    if (state) return state > 0;
    static const std::uint32_t kAssign[7] = {0xf0006ec2, 0xb9401841, 0xb9039401, 0x11000423, 0xb9003401, 0xb9001843, 0xd65f03c0};
    static const std::uint32_t kReset[4] = {0xf0006ec0, 0x52800141, 0xb9001801, 0xd65f03c0};
    static const std::uint32_t kOfv[4] = {0xa9a87bfd, 0x910003fd, 0x6d0627e8, 0xa90573fb};
    auto same = [](std::size_t rva, const std::uint32_t* w, int n) {
        const auto* p = reinterpret_cast<const std::uint32_t*>(geode::base::get() + rva);
        for (int i = 0; i < n; ++i) if (p[i] != w[i]) return false;
        return true;
    };
    bool ok = same(gdoff::kAndAssignUniqueIdRva, kAssign, 7) && same(gdoff::kAndResetMidRva, kReset, 4) && same(gdoff::kAndObjectFromVectorRva, kOfv, 4);
    state = ok ? 1 : -1;
    if (!ok) geode::log::warn("slicedrop: the code at GameObject::assignUniqueID / resetMID / objectFromVector is not the 2.2091 libcocos2dcpp.so the uid counter and the seed were found in, so slicedrop is off (the slice keeps its placeholders)");
    return ok;
}
#endif

// The counter, or null where this build does not know it.
inline int* counter() {
    if (gdoff::kGlobalUidCounter == 0) return nullptr;
#if defined(GEODE_IS_WINDOWS)
    if (!gdsolver::exeguard::allowed()) return nullptr;
#else
    if (!androidCodeOk()) return nullptr;
#endif
    return reinterpret_cast<int*>(geode::base::get() + gdoff::kGlobalUidCounter);
}

// The seed commonSetup draws each object's number from (gd_offsets.hpp kGlobalObjSeed), or null. Same conditions as counter().
inline std::uint32_t* seed() {
    if (gdoff::kGlobalObjSeed == 0) return nullptr;
#if defined(GEODE_IS_WINDOWS)
    if (!gdsolver::exeguard::allowed()) return nullptr;
#else
    if (!androidCodeOk()) return nullptr;
#endif
    return reinterpret_cast<std::uint32_t*>(geode::base::get() + gdoff::kGlobalObjSeed);   // android: the low half of a 64-bit global (little endian)
}
inline std::uint32_t seedStep(std::uint32_t s) { return s * 0x343fdu + 0x269ec3u; }

// The int the game stores beside the uid (+0x34 of the object, the same counter value: assignUniqueID writes both, on android64 too: 0x76da84).
inline int companionOfUid(GameObject* o) {
    return *reinterpret_cast<int*>(reinterpret_cast<char*>(o) + 0x34);
}

// Does `value` look like the counter of a level whose objects' highest uid is `maxUid`? The game has numbered the objects (all of them are in the
// layer's array) and a few it keeps outside it (the anti-cheat spike, the collision block, the players), so the counter is past the highest and not
// far past it.
inline bool plausible(int value, int maxUid) {
    return value > maxUid && value - maxUid <= 64;
}

}  // namespace sliceuid
}  // namespace p1
