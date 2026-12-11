// Self-update from the GitHub releases: see updater.hpp.
#include <Geode/Geode.hpp>
#include <Geode/loader/Dirs.hpp>
#include <Geode/loader/ModMetadata.hpp>

#include <Geode/utils/file.hpp>
#include <Geode/utils/general.hpp>
#include <Geode/utils/web.hpp>
#include <array>
#include <chrono>
#include <cstdlib>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <thread>
#include <vector>

#include "mod/updater.hpp"

using namespace geode::prelude;

namespace p1::updater {
namespace {

// Where the check reads (see decideCheck). The final release is GitHub's `latest`: its download URLs need no API call; the test channel (setting test-channel, off by default)
// is one fixed pre-release, tag "test".
constexpr const char* kLatestBase = "https://github.com/gdsolver/gdsolver/releases/latest/download/";
constexpr const char* kTestBase = "https://github.com/gdsolver/gdsolver/releases/download/test/";
constexpr const char* kVersionName = "gdsolver.solver.version";bool g_test = false;
constexpr const char* kAssetName = "gdsolver.solver.geode";   // the Windows .geode; the release carries its SHA-256 as <name>.sha256

State g_state = State::Idle;
bool g_asked = false;
bool g_revert = false;   // the offer is the final release as the way back from a test build
constexpr const char* kMarkKey = "test-installed-sha";   // saved value: the SHA-256 of a file the test channel installed
bool g_manual = false;
std::atomic<bool> g_idReady{false}, g_fromTest{false};   // the hash of the file in use is known / the test channel put it there
std::string g_id;   // its first 8 hex digits (written before g_idReady)
std::string g_markAtStart;   // the check in progress was asked for by the button: its answer is always said (an automatic one stays quiet when nothing is wrong)
std::string g_latest;       // "v0.9.1"
std::string g_assetUrl;
std::string g_shaUrl;
std::string g_message;

// The end of a check: UpToDate and a line saying so; or, when nothing could be learned, Failed after a manual check and Idle (silent) after the automatic one.
void endCheck(State s, const std::string& msg) {
    g_message = msg;
    g_state = (s == State::Idle && g_manual) ? State::Failed : s;
}

void setFailed(const std::string& why) {
    g_state = State::Failed;
    g_message = why;
    log::warn("updater: {}", why);
}

// ---- SHA-256 (FIPS 180-4), small and self-contained: Geode's public headers carry no hash ----
struct Sha256 {
    uint32_t h[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    uint8_t buf[64];
    size_t bufLen = 0;
    uint64_t total = 0;
    static uint32_t rotr(uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }
    void block(const uint8_t* p) {
        static const uint32_t k[64] = {
            0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be,
            0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa,
            0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967, 0x27b70a85,
            0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3,
            0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f,
            0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
        uint32_t w[64];
        for (int i = 0; i < 16; ++i) w[i] = (uint32_t)p[i * 4] << 24 | (uint32_t)p[i * 4 + 1] << 16 | (uint32_t)p[i * 4 + 2] << 8 | p[i * 4 + 3];
        for (int i = 16; i < 64; ++i) {
            const uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
            const uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
        for (int i = 0; i < 64; ++i) {
            const uint32_t S1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
            const uint32_t ch = (e & f) ^ (~e & g);
            const uint32_t t1 = hh + S1 + ch + k[i] + w[i];
            const uint32_t S0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
            const uint32_t mj = (a & b) ^ (a & c) ^ (b & c);
            const uint32_t t2 = S0 + mj;
            hh = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
    }
    void update(const uint8_t* p, size_t n) {
        total += n;
        while (n) {
            const size_t take = std::min(n, 64 - bufLen);
            std::copy(p, p + take, buf + bufLen);
            bufLen += take; p += take; n -= take;
            if (bufLen == 64) { block(buf); bufLen = 0; }
        }
    }
    std::string hex() {
        const uint64_t bits = total * 8;
        const uint8_t one = 0x80, zero = 0;
        update(&one, 1);
        while (bufLen != 56) update(&zero, 1);
        uint8_t len[8];
        for (int i = 0; i < 8; ++i) len[i] = (uint8_t)(bits >> (56 - 8 * i));
        update(len, 8);
        static const char* d = "0123456789abcdef";
        std::string out;
        for (uint32_t v : h)
            for (int s = 28; s >= 0; s -= 4) out += d[(v >> s) & 15];
        return out;
    }
};

std::string sha256File(const std::filesystem::path& p) {
    std::ifstream f(p, std::ios::binary);
    if (!f) return {};
    Sha256 s;
    std::vector<uint8_t> chunk(1 << 16);
    while (f) {
        f.read(reinterpret_cast<char*>(chunk.data()), (std::streamsize)chunk.size());
        s.update(chunk.data(), (size_t)f.gcount());
    }
    return s.hex();
}

// The first 64 hex digits of a `.sha256` file ("<hash>  <name>" or the hash alone), lower case; "" if there is none.
std::string firstHash(const std::string& text) {
    std::string h;
    for (char c : text) {
        if (std::isxdigit((unsigned char)c)) { h += (char)std::tolower((unsigned char)c); if (h.size() == 64) return h; }
        else if (!h.empty()) break;
    }
    return {};
}

// Whether `tag` ("v0.9.1") is a version newer than the running one.
bool newer(const std::string& tag) {
    auto v = VersionInfo::parse(tag);
    if (!v) return false;
    return Mod::get()->getVersion() < v.unwrap();
}

}  // namespace
void startInstall();
namespace {

std::filesystem::path stdPath(std::string const& utf8);
web::WebRequest makeRequest();

// A reason a person can act on, for a request that did not get an answer (code <= 0 is the transport's: curl's error number, negated) or got a refusal.
std::string whyFailed(const web::WebResponse& res) {
    const int code = res.code();
    switch (code) {
        case -6: return "could not reach GitHub (name lookup failed: check the network, or a VPN / DNS filter)";
        case -7: return "could not reach GitHub (the connection was refused: check the network or a firewall)";
        case -28: return "could not reach GitHub (the name lookup timed out: check the network)";
        case -35: case -51: case -58: case -60: return "could not reach GitHub (a secure connection could not be made: check the date and time, or a VPN / proxy)";
        case 403: case 429: {   // GitHub's limit on requests from one address: when it lifts, from the headers
            long long secs = -1;
            if (auto h = res.header("retry-after")) secs = std::atoll(std::string(h->data(), h->size()).c_str());
            else if (auto r = res.header("x-ratelimit-reset")) {
                const long long at = std::atoll(std::string(r->data(), r->size()).c_str());
                secs = at - (long long)std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
            }
            if (secs >= 0) return "GitHub's request limit was reached (try again in " + std::to_string((secs + 59) / 60) + " min)";
            return "GitHub's request limit was reached (try again later)";
        }
        case 404: return "GitHub has no such file (HTTP 404)";
        default: break;
    }
    if (code <= 0) return "could not reach GitHub (network error " + std::to_string(code) + ")";
    return "could not reach GitHub (HTTP " + std::to_string(code) + ")";
}

// A transient failure (no answer: the name lookup, the connection, a timeout; or a 5xx) is tried again, up to three times in all, a few seconds apart. Off the main thread only.
web::WebResponse getRetrying(const std::string& url) {
    web::WebResponse res = makeRequest().getSync(url);
    for (int attempt = 1; attempt < 3 && (res.code() <= 0 || res.code() >= 500); ++attempt) {
        log::info("updater: {} failed ({}), trying again in 3 s ({}/2)", url, res.code(), attempt);
        std::this_thread::sleep_for(std::chrono::seconds(3));
        res = makeRequest().getSync(url);
    }
    return res;
}

// What a check found, worked out off the main thread and applied on it.
struct Verdict {
    State state = State::Idle;
    std::string msg, latest, asset, shaUrl;
    bool revert = false, dropMark = false;
};

// The check reads three small files from one place (no GitHub API: its limit is 60 requests an hour per address, which a mobile network shares):
//   <base>gdsolver.solver.version      the final release's version, one line ("v0.9.1"); the test build has none
//   <base>gdsolver.solver.geode.sha256 the file's SHA-256
//   <base>gdsolver.solver.geode        the file
// The test channel is decided by the hash alone (a test build carries the same mod.json version as the release it was made from). A final release is offered when its version is newer
// than the running one -- or, after a test build (the mark), as the way back, whatever its version: then the hash decides.
Verdict decideCheck(const std::string& base, bool test, const std::string& mark) {
    Verdict v;
    const std::string geodeUrl = base + kAssetName, shaUrl = geodeUrl + ".sha256", verUrl = base + kVersionName;
    const std::string have = sha256File(stdPath(Mod::get()->getPackagePath().string()));
    auto text = [](const web::WebResponse& r) { std::string s; if (r.ok()) if (auto t = r.string()) s = t.unwrap(); return s; };
    if (test) {
        auto r = getRetrying(shaUrl);
        const std::string want = firstHash(text(r));
        if (want.empty()) { v.msg = r.ok() ? "the test build's hash file is unreadable" : whyFailed(r); return v; }
        if (want == have) { v.state = State::UpToDate; v.msg = "up to date (this is the test build)"; return v; }
        v.state = State::Available; v.latest = "test " + want.substr(0, 8); v.asset = geodeUrl; v.shaUrl = shaUrl;
        return v;
    }
    auto vr = getRetrying(verUrl);
    std::string tag;
    for (char ch : text(vr)) { if (ch == '\r' || ch == '\n') break; if (ch != ' ' && ch != '\t') tag += ch; }
    if (tag.empty()) {
        // No version file (the release is older than this check, or the files are not there): nothing can be said, so nothing is offered.
        v.msg = vr.ok() ? "the release has no version file: cannot check" : (vr.code() == 404 ? std::string("the release has no version file: cannot check") : whyFailed(vr));
        return v;
    }
    const bool markActive = !mark.empty() && have == mark;
    if (!mark.empty() && !markActive) v.dropMark = true;   // the file in use is not the one the test channel put there
    if (!markActive) {
        if (!newer(tag)) { v.state = State::UpToDate; v.msg = std::string("up to date (") + selfTag() + ")"; return v; }
        v.state = State::Available; v.latest = tag; v.asset = geodeUrl; v.shaUrl = shaUrl;
        return v;
    }
    auto r = getRetrying(shaUrl);
    const std::string want = firstHash(text(r));
    if (want.empty()) { v.msg = r.ok() ? "the release's hash file is unreadable" : whyFailed(r); return v; }
    if (want == have) { v.dropMark = true; v.state = State::UpToDate; v.msg = std::string("up to date (") + selfTag() + ")"; return v; }
    v.state = State::Available; v.latest = tag; v.revert = true; v.asset = geodeUrl; v.shaUrl = shaUrl;
    return v;
}

void applyVerdict(const Verdict& v) {
    if (v.dropMark) { Mod::get()->setSavedValue<std::string>(kMarkKey, ""); (void)Mod::get()->saveData(); log::info("updater: the test-build mark is dropped"); }
    g_revert = v.revert;
    if (v.state == State::Available) {
        g_latest = v.latest;
        g_assetUrl = v.asset;
        g_shaUrl = v.shaUrl;
        g_message.clear();
        g_state = State::Available;
        log::info("updater: {} is available{} (running {})", v.latest, v.revert ? " as the way back from a test build" : "", Mod::get()->getVersion().toVString());
        if (g_autoInstall) startInstall();
    } else {
        endCheck(v.state, v.msg);
        log::info("updater: check done: {}", v.msg);
    }
}
web::WebRequest makeRequest() {
    web::WebRequest r;
    r.userAgent("gdsolver-updater");
    r.header("Accept", "application/vnd.github+json");
    return r;
}

// The swap, on the main thread once both downloads are in: verify, back the loaded file up, put the new one in its place, ask Geode for its restart notice.
// Paths: Geode 6 hands out UTF-8 strings (asp::fs::Path); the file work below is std::filesystem on the same bytes.
std::filesystem::path stdPath(std::string const& utf8) { return std::filesystem::path(std::u8string(utf8.begin(), utf8.end())); }

std::string utf8(std::filesystem::path const& p) { auto s = p.u8string(); return std::string(s.begin(), s.end()); }

void finishInstall(const std::filesystem::path& tmp, const std::string& shaText) {
    std::error_code ec;
    auto cleanup = [&] { std::filesystem::remove(tmp, ec); };
    const std::string want = firstHash(shaText);
    if (want.empty()) { cleanup(); setFailed("the hash file has no SHA-256"); return; }
    const std::string got = sha256File(tmp);
    if (got != want) { cleanup(); setFailed("the download does not match its SHA-256 (not installed)"); return; }
    auto meta = ModMetadata::createFromGeodeFile(utf8(tmp));
    if (meta.hasErrors()) { cleanup(); setFailed("the download is not a valid mod file (not installed)"); return; }
    if (meta.getID() != Mod::get()->getID()) { cleanup(); setFailed("the download is another mod (not installed)"); return; }
    // The file must carry this platform's binary and list this platform: a .geode made for another one (a Windows-only release on Android) would stop Geode loading the mod at the next
    // start, and with it this updater. Nothing is replaced if it does not.
#if defined(GEODE_IS_ANDROID64)
    const char* kPlatformName = "Android (64-bit)";
    const std::string binName = Mod::get()->getID() + ".android64.so";
#elif defined(GEODE_IS_ANDROID32)
    const char* kPlatformName = "Android (32-bit)";
    const std::string binName = Mod::get()->getID() + ".android32.so";
#elif defined(GEODE_IS_WINDOWS)
    const char* kPlatformName = "Windows";
    const std::string binName = Mod::get()->getID() + ".dll";
#else
    const char* kPlatformName = "this platform";
    const std::string binName;
#endif
    if (auto ok = meta.checkPlatformSupported(); !ok) { cleanup(); setFailed(std::string("this version does not support ") + kPlatformName + " (not installed)"); return; }
    if (!binName.empty()) {
        bool has = false;
        if (auto zip = file::Unzip::create(utf8(tmp))) has = zip.unwrap().hasEntry(binName);
        if (!has) { cleanup(); setFailed(std::string("this version does not support ") + kPlatformName + " (not installed)"); return; }
    }
    auto ver = VersionInfo::parse(g_latest);
    if (!g_test && (!ver || meta.getVersion() != ver.unwrap())) { cleanup(); setFailed("the download's version is not the release's (not installed)"); return; }   // (a test build is judged by its hash, above, not by a version)
    if (auto ok = meta.checkTargetVersions(); !ok) { cleanup(); setFailed("the new version needs another game or Geode version: " + ok.unwrapErr()); return; }
    const std::filesystem::path dst = stdPath(Mod::get()->getPackagePath().string());
    const std::filesystem::path bak = stdPath(Mod::get()->getPackagePath().string() + ".bak");
    if (dst.empty() || !std::filesystem::exists(dst, ec)) { cleanup(); setFailed("the installed file was not found"); return; }
    std::filesystem::copy_file(dst, bak, std::filesystem::copy_options::overwrite_existing, ec);
    if (ec) { cleanup(); setFailed("could not keep a copy of the current file: " + ec.message()); return; }
    std::filesystem::copy_file(tmp, dst, std::filesystem::copy_options::overwrite_existing, ec);
    if (ec) {
        const std::string why = ec.message();
        std::filesystem::copy_file(bak, dst, std::filesystem::copy_options::overwrite_existing, ec);   // the old file back
        cleanup();
        setFailed("could not replace the file: " + why);
        return;
    }
    cleanup();
    // Geode's restart notice: a requires-restart setting whose value changes (mod.json). The value is flipped, never reset, so the notice is not raised again at the next start.
    Mod::get()->setSavedValue<std::string>(kMarkKey, g_test ? got : std::string());
    (void)Mod::get()->saveData();   // now: a game that is closed the hard way must not forget what is installed   // a test build leaves its mark; anything else clears it`n    Mod::get()->setSettingValue<bool>("update-flip", !Mod::get()->getSettingValue<bool>("update-flip"));
    g_state = State::Staged;
    g_message = "installed " + g_latest + ": restart the game to finish";
    log::info("updater: {} installed over {} (the previous file is kept as {}); restart to finish", g_latest, utf8(dst), utf8(bak));
}

}  // namespace

State state() { return g_state; }
std::string latestVersion() { return (g_state == State::Available || g_state == State::Downloading || g_state == State::Staged || g_state == State::Failed) ? g_latest : std::string(); }
std::string message() { return g_message; }
std::string availableText() {
    if (g_revert) return "release " + g_latest + ": go back to it";
    return g_latest + " is available";
}

namespace {
void startCheck() {
    g_state = State::Checking;
    g_message.clear();
    g_latest.clear();
    g_assetUrl.clear();
    g_shaUrl.clear();
    g_revert = false;
    g_test = g_testOverride >= 0 ? g_testOverride != 0 : Mod::get()->getSettingValue<bool>("test-channel");
    const std::string base = !g_urlOverride.empty() ? g_urlOverride : std::string(g_test ? kTestBase : kLatestBase);
    const std::string mark = g_test ? std::string() : Mod::get()->getSavedValue<std::string>(kMarkKey, "");
    const bool test = g_test;
    log::info("updater: checking {} (running {}{})", base, Mod::get()->getVersion().toVString(), test ? ", test channel" : "");
    // A thread of its own with Geode's blocking request: the coroutine form (async::spawn) crashes the MSVC compiler this tree is built with.
    std::thread([base, test, mark] {
        Verdict v = decideCheck(base, test, mark);
        geode::queueInMainThread([v = std::move(v)] { applyVerdict(v); });
    }).detach();
}
}  // namespace

std::string selfTag() {
    std::string s = Mod::get()->getVersion().toVString();
    if (g_idReady.load()) { s += ", " + g_id; if (g_fromTest.load()) s += ", test"; }
    return s;
}

// The hash of the file in use, once, off the main thread (a 15 MB file: a few tens of ms), kept for the menu and the HUD and said in the log.
void startHash() {
    static bool s_started = false;
    if (s_started) return;
    s_started = true;
    const std::string mark = Mod::get()->getSavedValue<std::string>(kMarkKey, "");
    const std::string path = Mod::get()->getPackagePath().string();
    const std::string ver = Mod::get()->getVersion().toVString();
    std::thread([mark, path, ver] {
        const std::string h = sha256File(stdPath(path));
        if (h.empty()) { log::info("build: {} (the file in use could not be read for its hash)", ver); return; }
        g_id = h.substr(0, 8);
        g_fromTest = !mark.empty() && mark == h;
        g_idReady = true;
        log::info("build: {} sha256 {}{}", ver, h, g_fromTest.load() ? " (installed from the test channel)" : "");
    }).detach();
}
std::string buildId() { return g_idReady.load() ? g_id : std::string(); }
std::string hudVersion() {
    std::string s = Mod::get()->getVersion().toVString();
    if (!g_idReady.load()) return s;
    return s + (g_fromTest.load() ? " test (" : " (") + g_id + ")";
}

void checkOnce() {
    startHash();
    if (g_asked) return;
    g_asked = true;
    if (!Mod::get()->getSettingValue<bool>("check-updates")) { log::info("updater: the check is off (setting check-updates)"); return; }
    g_manual = false;
    startCheck();
}

// The play menu's Check button (any time but while a download or a restart is pending): the same check, its answer always said, whatever the setting check-updates.
void checkNow() {
    if (g_state == State::Checking || g_state == State::Downloading || g_state == State::Staged) return;
    g_asked = true;
    g_manual = true;
    startCheck();
}

bool canInstall() { return (g_state == State::Available || g_state == State::Failed) && !g_assetUrl.empty() && !g_shaUrl.empty(); }

void startInstall() {
    if (g_state != State::Available && g_state != State::Failed) return;
    if (g_assetUrl.empty() || g_shaUrl.empty()) return;
    g_state = State::Downloading;
    g_message = "downloading " + g_latest + "...";
    const std::filesystem::path tmp = stdPath(dirs::getTempDir().string()) / "gdsolver-update.geode";
    std::error_code ec;
    std::filesystem::create_directories(tmp.parent_path(), ec);
    std::filesystem::remove(tmp, ec);
    const std::string tmpUtf8 = utf8(tmp), shaUrl = g_shaUrl, assetUrl = g_assetUrl;
    std::thread([tmpUtf8, shaUrl, assetUrl] {
        std::string why, shaText;
        web::WebResponse shaRes = getRetrying(shaUrl);
        if (!shaRes.ok()) why = "could not read the release's hash file: " + whyFailed(shaRes);
        else if (auto t = shaRes.string(); !t) why = "the release's hash file is unreadable";
        else shaText = t.unwrap();
        if (why.empty()) {
            web::WebResponse res = getRetrying(assetUrl);
            if (!res.ok()) why = "the download failed: " + whyFailed(res);
            else if (auto w = res.into(tmpUtf8); !w) why = "could not write the download: " + w.unwrapErr();
        }
        geode::queueInMainThread([why, shaText, tmpUtf8] {
            if (!why.empty()) { setFailed(why); return; }
            finishInstall(stdPath(tmpUtf8), shaText);
        });
    }).detach();
}
void restartGame() {
    if (g_state != State::Staged) return;
    log::info("updater: restarting the game for {}", g_latest);
    utils::game::restart(true);
}

}  // namespace p1::updater
