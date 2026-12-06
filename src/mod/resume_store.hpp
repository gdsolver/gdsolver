#pragma once
// A Solve that stops before it clears -- the level left, the game closed, the player's own stop -- leaves the deepest plan
// the game has flown behind it, one file per level, so the next Solve of the same level can go on from there instead of
// from the start. Only a Solve started from the play menu saves; a cfg-driven (cold) session never reads or writes it.
//
// What is kept is the plan the game flew to its deepest death (g_best): a verified prefix plus the stretch that died. A
// continued Solve flies it first through the seeded-plan job (cfg dpseedplan: the game still verifies every tick of it), and the
// loop goes on from where it lands. That is an explicit resume of the same lineage, so the result file says `resumed`, and
// nothing about it is called a cold solve.
//
// The file is reused only if everything that shaped the plan is the same: the level (id and a hash of its string), the mod's
// version, and the Solve settings (the input grid, Coins, Avoid glitches, section search, the search). Otherwise it is
// dropped, and the reason is shown.
#include "mod/plan_io.hpp"
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace p1::resumestore {

inline uint64_t g_uiLevelHash = 0;   // the play menu's Start: the level string's hash (0 = not known, nothing is saved)
inline bool g_uiContinue = false;    // ...and the player's answer: go on from the saved partial
inline bool g_active = false;        // this session saves its deepest plan
inline bool g_resumed = false;       // this session started from a saved partial
inline std::string g_key;            // this session's key (below)

inline uint64_t hashText(const std::string& s) {
    uint64_t h = 1469598103934665603ull;
    for (unsigned char c : s) { h ^= c; h *= 1099511628211ull; }
    return h;
}

inline std::string dir() { return std::string(DATA_DIR) + "/resume"; }
inline std::string planFile(int levelId) { return dir() + "/lv" + std::to_string(levelId) + "_partial.txt"; }
inline std::string metaFile(int levelId) { return dir() + "/lv" + std::to_string(levelId) + "_partial.meta"; }

inline std::string keyText(int levelId, uint64_t levelHash, const std::string& modVersion, const std::string& settings) {
    char h[32];
    snprintf(h, sizeof(h), "%016llx", (unsigned long long)levelHash);
    return "level=" + std::to_string(levelId) + "\nlevelhash=" + h + "\nmod=" + modVersion + "\nsettings=" + settings + "\n";
}

// Kept as the plan was flown to its deepest death at `deathT`. Written beside the final name and renamed over it, so a
// game closed in the middle of the write leaves the earlier partial, not half of one.
inline bool save(int levelId, const std::string& key, const std::vector<InputCmd>& plan, long long deathT) {
    if (levelId <= 0 || plan.empty() || key.empty()) return false;
    std::error_code ec;
    std::filesystem::create_directories(dir(), ec);
    const std::string pf = planFile(levelId), mf = metaFile(levelId);
    if (!writeInputsFile(pf + ".tmp", plan)) return false;
    {
        std::ofstream f(mf + ".tmp", std::ios::trunc);
        if (!f) return false;
        f << key << "death=" << deathT << "\n";
        if (!f) return false;
    }
    std::filesystem::rename(pf + ".tmp", pf, ec);
    if (ec) return false;
    std::filesystem::rename(mf + ".tmp", mf, ec);
    return !ec;
}

inline void discard(int levelId) {
    std::error_code ec;
    std::filesystem::remove(planFile(levelId), ec);
    std::filesystem::remove(metaFile(levelId), ec);
}

enum class Found { None, Usable, Stale };

// Whether a saved partial exists for the level and is the one this key describes. `why` names what differs when it is stale.
inline Found find(int levelId, const std::string& key, long long& deathT, std::string& why) {
    std::ifstream f(metaFile(levelId));
    std::error_code ec;
    if (!f || !std::filesystem::exists(planFile(levelId), ec)) return Found::None;
    std::string saved, line;
    deathT = -1;
    while (std::getline(f, line)) {
        if (line.rfind("death=", 0) == 0) { deathT = std::atoll(line.c_str() + 6); continue; }
        saved += line + "\n";
    }
    if (saved == key) return Found::Usable;
    auto field = [](const std::string& s, const char* name) {
        const std::string n = std::string(name) + "=";
        const size_t p = s.find(n);
        if (p == std::string::npos) return std::string();
        const size_t e = s.find('\n', p);
        return s.substr(p + n.size(), e == std::string::npos ? std::string::npos : e - p - n.size());
    };
    why.clear();
    for (const char* name : {"level", "levelhash", "mod", "settings"}) {
        if (field(saved, name) != field(key, name)) {
            if (!why.empty()) why += ", ";
            why += std::string(name == std::string("levelhash") ? "the level's data" : name == std::string("settings") ? "the Solve settings" : name == std::string("mod") ? "the mod version" : "the level");
        }
    }
    if (why.empty()) why = "the key";
    return Found::Stale;
}

}  // namespace p1::resumestore
