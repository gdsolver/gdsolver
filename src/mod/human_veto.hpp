#pragma once
// The boxes a person puts down for the search to keep out of (cfg `humanveto`): one line each in a text file, the same box
// dp's --deadband takes -- a place in the world, no direction and no time. The solver loop reads the file before every call
// (repair.hpp loadHumanVeto); the replay panel draws the boxes and writes the file when a box is put down or taken away.
// Nothing here is recorded anywhere else, and nothing reads the game.
//
// A line: `x0,x1[,mode[,y0,y1]]` -- 2 to 5 numbers, x0 <= x1 (and y0 <= y1 when given); `#` starts a comment line. mode -1 (the
// default) kills in every mode, >= 0 kills in any mode but that one, <= -2 only in mode -2 - m (search_dp.hpp, "deadband").
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>
#include <vector>

#include "mod/config.hpp"

namespace p1 {
namespace humanveto {

// The loop's own vetoes (repair.hpp g_phantomBands, registered there): the panel draws them beside the person's, never edits them.
inline const std::vector<std::string>* loopBands = nullptr;

// Calls that went out with at least one box in force, this session: a plan filed after one carries `humanveto=N` in its header line.
inline long long calls = 0;

// The box lines that were in force for the last dp call (repair.hpp): a line in the file that is not here was put down since.
inline std::vector<std::string> called;
// The (box line, entry tick) pairs the ladder has already forced a rung for: the same box entered again at about the same tick is an ordinary wall.
inline std::vector<std::pair<std::string, long long>> forced;

// The plan a Replay session plays has a person's hand in it (parts a person played, or solved with their veto boxes in force: plan_io.hpp's `# human=` line and `humanveto=` header word),
// read when the session is configured (session.hpp). The overlay says "Human-assisted" under the bot badge while this holds, and while a solve is running with a veto in force.
inline bool assistedPlan = false;
inline bool assisted() { return assistedPlan || calls > 0; }

struct Box {
    double x0 = 0.0, x1 = 0.0;
    int mode = -1;
    double y0 = -1e18, y1 = 1e18;
};

// Where the boxes are kept: cfg humanvetofile, else DATA_DIR/humanveto_lv<level id>.txt.
inline std::string path() {
    return !g_cfg.humanVetoFile.empty() ? g_cfg.humanVetoFile
                                        : std::string(DATA_DIR) + "/humanveto_lv" + std::to_string(g_cfg.levelId) + ".txt";
}

inline std::string trim(std::string s) {
    while (!s.empty() && (s.back() == '\r' || s.back() == ' ' || s.back() == '\t')) s.pop_back();
    size_t b = 0;
    while (b < s.size() && (s[b] == ' ' || s[b] == '\t')) ++b;
    return s.substr(b);
}

// One line to a box. False for a blank line, a comment, or anything that is not a box (the caller may say so).
inline bool parseLine(const std::string& raw, Box& out, bool* wasContent = nullptr) {
    const std::string ln = trim(raw);
    if (wasContent) *wasContent = !(ln.empty() || ln[0] == '#');
    if (ln.empty() || ln[0] == '#') return false;
    double v[5] = {0, 0, -1, -1e18, 1e18};
    int n = 0;
    const char* p = ln.c_str();
    while (n < 5) {
        char* e = nullptr;
        const double d = std::strtod(p, &e);
        if (e == p) break;
        v[n++] = d;
        p = e;
        if (*p == ',') ++p; else break;
    }
    if (n < 2 || *p != '\0' || v[0] > v[1] || (n >= 5 && v[3] > v[4])) return false;
    out.x0 = v[0]; out.x1 = v[1];
    out.mode = (int)v[2];
    out.y0 = v[3]; out.y1 = v[4];
    return true;
}

// The line a box is written as (round-trips through parseLine).
inline std::string lineOf(const Box& b) {
    char s[160];
    std::snprintf(s, sizeof(s), "%.1f,%.1f,%d,%.1f,%.1f", b.x0, b.x1, b.mode, b.y0, b.y1);
    return s;
}

inline std::vector<std::string> readLines() {
    std::vector<std::string> v;
    std::ifstream f(path());
    std::string ln;
    while (std::getline(f, ln)) v.push_back(ln);
    return v;
}

inline std::vector<Box> read() {
    std::vector<Box> v;
    for (const std::string& ln : readLines()) {
        Box b;
        if (parseLine(ln, b)) v.push_back(b);
    }
    return v;
}

// Put a box down: one line at the end of the file. False when the file cannot be written.
inline bool append(const Box& b) {
    std::ofstream f(path(), std::ios::app);
    if (!f) return false;
    f << lineOf(b) << "\n";
    return (bool)f;
}

// Take away the box the world point (wx, wy) is in -- the one put down last of those that hold it. The other lines (comments, lines
// that are not boxes) are kept as they are. The number of boxes removed: 0 or 1.
inline int removeAt(double wx, double wy) {
    std::vector<std::string> lines = readLines();
    int hit = -1;
    for (size_t i = 0; i < lines.size(); ++i) {
        Box b;
        if (!parseLine(lines[i], b)) continue;
        if (wx >= b.x0 && wx <= b.x1 && wy >= b.y0 && wy <= b.y1) hit = (int)i;
    }
    if (hit < 0) return 0;
    lines.erase(lines.begin() + hit);
    std::ofstream f(path(), std::ios::trunc);
    if (!f) return 0;
    for (const std::string& l : lines) f << l << "\n";
    return 1;
}

}  // namespace humanveto
}  // namespace p1
