#pragma once
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdio>
#include <string>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#endif

namespace solver {

// GD's GameObject::getSaveString (2.2091: win 0x29c200) writes key 57 by reading all ten words of GameObject::m_groups whenever m_groupCount > 0.
// The array is not always ten words long: Advanced Follow triggers were seen with one group in a heap block of two bytes, and on one custom level the
// read past such a block reached an unmapped page and crashed the game while the mod was dumping the level. So for the length of such a call the
// object is lent ten words of the mod's own: its first m_groupCount groups, then zeros. The object gets its pointer back when this goes out of scope.
//
// Of the object's own array only the first m_groupCount words are read, here and in the report: what lies past them may be anyone's memory. An object
// whose count is outside 0..10, or whose groups under the count cannot be read (no array, or not in readable memory), is reported on a `savegroups:`
// line to `say`, the first kLines of a game run.
//
// Object: anything with m_groups (a std::array<short, 10>*), m_groupCount, m_uniqueID and m_objectID (GameObject; a stand-in in a test).
template <class Object>
class LentGroups {
public:
    template <class Say>
    LentGroups(Object* o, Say&& say) : m_obj(o), m_held(o->m_groups) {
        const int count = (int)o->m_groupCount;
        const int used = std::clamp(count, 0, 10);
        const short* const own = m_held ? m_held->data() : nullptr;
        const int readable = readableWords(own, used);
        for (int i = 0; i < readable; ++i) words[i] = own[i];
        if (count < 0 || count > 10 || readable < used) {
            static int s_seen = 0;
            if (s_seen < kLines) {
                std::string held;
                for (int i = 0; i < readable; ++i) held += (i ? "." : "") + std::to_string((int)words[i]);
                char ptr[32];
                std::snprintf(ptr, sizeof(ptr), "%p", static_cast<const void*>(own));
                ++s_seen;
                say("savegroups: uid=" + std::to_string(o->m_uniqueID) + " id=" + std::to_string(o->m_objectID) + " groupCount=" + std::to_string(count)
                    + " m_groups=" + ptr + " readableWords=" + std::to_string(readable) + " of " + std::to_string(used) + " words=" + (held.empty() ? "-" : held)
                    + (s_seen == kLines ? " (further ones are not printed)" : ""));
            }
        }
        o->m_groups = &words;
    }
    ~LentGroups() { m_obj->m_groups = m_held; }
    LentGroups(LentGroups const&) = delete;
    LentGroups& operator=(LentGroups const&) = delete;

    std::array<short, 10> words{};

private:
    static constexpr int kLines = 20;

    // how many of the `want` words at p lie in committed, readable pages (the words are not read: the pages are asked about)
    static int readableWords(const short* p, int want) {
        if (!p) return 0;
#ifdef _WIN32
        int n = 0;
        while (n < want) {
            MEMORY_BASIC_INFORMATION mbi{};
            if (VirtualQuery(p + n, &mbi, sizeof(mbi)) != sizeof(mbi) || mbi.State != MEM_COMMIT
                || (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)))
                break;
            const auto* end = reinterpret_cast<const char*>(mbi.BaseAddress) + mbi.RegionSize;
            const auto here = (end - reinterpret_cast<const char*>(p + n)) / (std::ptrdiff_t)sizeof(short);
            if (here <= 0) break;
            n = (int)std::min<std::ptrdiff_t>(want, n + here);
        }
        return n;
#else
        return want;
#endif
    }

    Object* const m_obj;
    std::array<short, 10>* const m_held;
};

} // namespace solver
