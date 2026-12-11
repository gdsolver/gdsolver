// GameManager / FMODAudioEngine / AppDelegate / GameStatsManager hooks: achievement and stat blocking, music, focus.
#include "mod/playlayer_helpers.hpp"

using namespace p1;

// ---- Achievement / statistics blocking ----
// Blocked while the mod is DRIVING the game -- solving or replaying -- and only then
// (spec §9: a design that cannot be used to fake records). A replay is not human play, so
// nothing it does may be recorded; a human playing with the mod merely loaded is playing, so
// everything they do is recorded as usual. [2026-08-23, user decision -- it was unconditional
// before that.]
//
// The gate is `botDriving()`, which asks "is an automated session open", not "which mode is
// this". See the note on it in config.hpp: gating on a list of modes is what leaked last time.
// The blocked counts are printed at the end of every session, so whether it is working can
// always be confirmed
inline bool statBlockActive() { return recordsHeld(); }
// The level's record written for an attempt the bot flew after its session was torn down (config.hpp, recordsHeld): named in result.txt, the first few times, with what became of it, so that a run which
// leaves the level mid-attempt shows the gate held (or not)
inline void noteHeld(const char* what, bool refused) {
    static int s_said = 0;
    if (g_botAttempt && !g_started && ++s_said <= 20) writeResult(std::string("held attempt: ") + what + (refused ? " refused after the session ended" : " let through after the session ended"));
}

// ---- Level-progress blocking ----
// Achievements and statistics are only half of what a run records. GD writes the LEVEL's own
// record -- the percentage, the attempt count, the rewards -- from PlayLayer::destroyPlayer and
// PlayLayer::levelComplete, through the functions hooked below. Measured on the 2.2081 binary
// with py/gddisasm.py:
//   PlayLayer::destroyPlayer  calls  GJGameLevel::savePercentage,
//                                    GameManager::reportPercentageForLevel
//   PlayLayer::levelComplete  calls  savePercentage, saveNewScore x2,
//                                    reportPercentageForLevel, completedLevel,
//                                    awardCurrencyForLevel, awardDiamondsForLevel,
//                                    awardSecretKey, checkCoinAchievement, commitJumps
// commitJumps goes through GameStatsManager::incrementStat, which is already blocked below.
//
// Both call sites are guarded in GD itself by `m_isTestMode` (GJBaseGameLayer +0x3230): when it
// is set, GD skips the whole recording block. The mod raises that flag around the two originals
// (NoRecordGuard in playlayer_helpers.hpp), which covers every path inside them -- including any
// this list has missed. The hooks here are the second layer and the audit: if one of them ever
// counts, a recording path escaped the flag, and the session-end line says so.
//
// `progressBlockActive()` (config.hpp) is the same gate as statBlockActive plus a switch, and
// the switch exists only so that the session-end audit can be shown to be non-vacuous: with cfg
// `progblock=0` the same run reports the fields GD wrote.

class $modify(GJGameLevel) {
    GDSOLVER_HOOK_GUARD()
    void savePercentage(int percent, bool isPracticeMode, int clicks, int attempts,
                        bool isChkValid) {
        noteHeld("GJGameLevel::savePercentage", progressBlockActive());
        if (progressBlockActive()) { ++g_blockedProgress; return; }
        GJGameLevel::savePercentage(percent, isPracticeMode, clicks, attempts, isChkValid);
    }
    void saveNewScore(int value, int type, int ticks, int clicks, int coins,
                      std::string inputs, bool save) {
        noteHeld("GJGameLevel::saveNewScore", progressBlockActive());
        if (progressBlockActive()) { ++g_blockedProgress; return; }
        GJGameLevel::saveNewScore(value, type, ticks, clicks, coins, inputs, save);
    }
#if GEODE_COMP_GD_VERSION >= 22090 && defined(GEODE_IS_WINDOWS)
    // 2.209's death-data bookkeeping: every PlayLayer::resetLevel asks the level to close its previous
    // play session if the last play was long enough ago. That rewrites the PLAYER's record -- the
    // pending death data moves into the history string, the new session's start is stamped -- and a
    // driven session's first reset is enough to trigger it (measured: a driven run on a level that
    // already had a record changed five of its keys, none of them the run's own). It is the player's
    // data being filed away, not the run's, but filed at the bot's time; it is not done while driving
    // and happens at the player's own next reset. Its one caller is resetLevel and it returns nothing.
    // Not counted in g_blockedProgress: that counter is "a recording path escaped the flag", and this
    // one is not behind it, as expected.
    void rollSession(int now, int gapSeconds) {
        if (timeBlockActive()) { ++g_rolloverSkipped; return; }
        GJGameLevel::rollSession(now, gapSeconds);
    }
#endif
};

class $modify(GameManager) {
    GDSOLVER_HOOK_GUARD()
    // The percentage GD records for the level (and reports for the leaderboard).
    void reportPercentageForLevel(int levelID, int percentage, bool isPlatformer) {
        noteHeld("GameManager::reportPercentageForLevel", progressBlockActive());
        if (progressBlockActive()) { ++g_blockedProgress; return; }
        GameManager::reportPercentageForLevel(levelID, percentage, isPlatformer);
    }
    void reportAchievementWithID(char const* key, int percent, bool dontNotify) {
        if (statBlockActive()) {
            ++g_blockedAch;
            // Log only the first time: GD re-reports every still-unachieved achievement on
            // each statistics update, so logging every time floods the log and can freeze
            static std::set<std::string> s_seen;
            if (key && s_seen.insert(key).second)
                log::info("achievement blocked during solve session: {}", key);
            return;
        }
        GameManager::reportAchievementWithID(key, percent, dontNotify);
    }
};

// ---- Audio while the mod is driving ----
// A solving session makes no sound at all: it runs hundreds of attempts a minute with the
// physics tens of times faster than the song, so every note and every death effect is in the
// wrong place. The stop side is never blocked -- letting a stop through is always safe, and
// blocking one is how a track gets left playing over a silent session.
// A replay is left audible and is kept in step with the game in audio::sync (helpers_game.hpp).
class $modify(FMODAudioEngine) {
    GDSOLVER_HOOK_GUARD()
    // Count what got through while the session was still solving, and name the first few. A
    // report of "it still makes a sound while solving" is otherwise unactionable: silent() lets
    // the song back in on purpose when the screen goes on (the note there), so the question is
    // always WHICH call, from which phase -- and a leak that only happens in one phase is
    // invisible to anything but a tally that outlives it.
    static void notedSound(const char* what, const std::string& path) {
        if (!solveSession() || g_dpShowSolution) return;
        if (++g_soundWhileSolving <= 5)
            writeResult(std::string("audio: ") + what + " played while solving: "
                        + std::string(path.c_str())
                        + " (screen=" + (renderingOn() ? "on" : "off")
                        + " fast=" + (fastModeActive() ? "1" : "0") + ")");
    }
    // ...and the other half of the tally: what was ASKED FOR and refused.
    //
    // Reported 2026-08-28 -- a solve made a sound with the screen off, and the passed-tally above
    // was empty, which says the sound did not come through any of these three. That is only
    // actionable if the refused side is counted too: if GD is calling them and being refused, the
    // sound has another way out of the engine; if it is not calling them at all, these hooks are
    // not the ones that matter for it.
    static void notedBlocked(const char* what, const std::string& path) {
        if (!solveSession() || g_dpShowSolution) return;
        if (++g_soundBlockedWhileSolving <= 5)
            writeResult(std::string("audio: ") + what + " REFUSED while solving: "
                        + std::string(path.c_str()));
    }
    void playMusic(std::string path, bool shouldLoop, float fadeInTime, int channel) {
        audio::g_practiceSong = std::string(path.c_str()).find("StayInsideMe") != std::string::npos;   // the game's practice music (T290)
        if (g_t285) log::info("T290 audio call: playMusic {} loop={} silent={} muted={}", std::string(path.c_str()), shouldLoop, audio::silent(), audio::effectsMuted());
        if (audio::silent()) { notedBlocked("music", path); return; }
        // A seek restarts the level, and the restart starts the song from the top. Hold the call
        // instead of making it; audio::sync plays it when the seek lands, seeked to where the
        // game arrived. Muting or pausing after the fact is a frame too late -- that frame is the
        // blip of the track's opening you hear on every rewind.
        if (audio::effectsMuted()) {
            audio::noteSeekMusic("playMusic held", path);
            audio::holdMusic(path, shouldLoop, fadeInTime, channel);
            return;
        }
        notedSound("music", path);
        FMODAudioEngine::playMusic(path, shouldLoop, fadeInTime, channel);
    }
    // THE OTHER DOORS. Measured 2026-08-28: a whole lv21 solve with the screen off made a sound,
    // and the three hooks below it counted two calls in total (both refused). So GD 2.2 does not
    // reach the engine this way for most of what it plays -- it queues. These are the queued and
    // async siblings of the same calls, gated identically. Refusing a call that starts a sound is
    // the same contract the originals have, and outside a driven session both gates are false, so
    // ordinary play is untouched.
    void loadAndPlayMusic(std::string path, unsigned int time, int musicID) {
        audio::g_practiceSong = std::string(path.c_str()).find("StayInsideMe") != std::string::npos;   // (T290)
        if (g_t285) log::info("T290 audio call: loadAndPlayMusic {} t={} silent={} muted={}", std::string(path.c_str()), time, audio::silent(), audio::effectsMuted());
        if (audio::silent() || audio::effectsMuted()) {
            if (audio::effectsMuted()) audio::noteSeekMusic("loadAndPlayMusic refused", path);
            notedBlocked("loadAndPlayMusic", path);
            return;
        }
        notedSound("loadAndPlayMusic", path);
        FMODAudioEngine::loadAndPlayMusic(path, time, musicID);
    }
    void queueStartMusic(std::string path, float pitch, float unk, float volume, bool loop,
                         int start, int end, int fadeIn, int fadeOut, int musicID, bool p10,
                         int channelID, bool noPrepare, bool dontReset) {
        audio::g_practiceSong = std::string(path.c_str()).find("StayInsideMe") != std::string::npos;   // (T290)
        if (g_t285) log::info("T290 audio call: queueStartMusic {} start={} silent={} muted={}", std::string(path.c_str()), start, audio::silent(), audio::effectsMuted());
        if (audio::silent() || audio::effectsMuted()) {
            if (audio::effectsMuted()) audio::noteSeekMusic("queueStartMusic refused", path);
            notedBlocked("queueStartMusic", path);
            return;
        }
        notedSound("queueStartMusic", path);
        FMODAudioEngine::queueStartMusic(path, pitch, unk, volume, loop, start, end, fadeIn,
                                         fadeOut, musicID, p10, channelID, noPrepare, dontReset);
    }
    int queuePlayEffect(std::string path, float speed, float unk, float volume, float pitch,
                        bool fft, bool reverb, int start, int end, int fadeIn, int fadeOut,
                        bool loop, int effectID, bool override, int uniqueID, float minInterval,
                        int group) {
        if (audio::silent() || audio::effectsMuted()) { notedBlocked("queuePlayEffect", path); return 0; }
        notedSound("queuePlayEffect", path);
        return FMODAudioEngine::queuePlayEffect(path, speed, unk, volume, pitch, fft, reverb,
                                                start, end, fadeIn, fadeOut, loop, effectID,
                                                override, uniqueID, minInterval, group);
    }
    // A section search steps and restores the level tens of thousands of times, and every step
    // runs GJBaseGameLayer::processActivatedAudioTriggers -> processSongState, which seeks the
    // song to where the game is. With the player's own save that seek dominated the search:
    // sampled on a worker given the Steam game's save, ~64% of the main thread sat under
    // setMusicTimeMS (channelForChannelID, into fmod and the heap), and a rung that took 6.7 s
    // with a worker's save took 59 s (the Steam game's 59.5 s). The search plays nothing -- the
    // screen and the sound are off -- so while it runs the seek is skipped. Nothing physical
    // reads the song position.
    // (T290, cfg testtiming) the game's other music calls, passed through untouched, so a restore's way through the engine can be read: what GD asks for when a death is undone.
    void stopAllMusic(bool clear) {
        if (g_t285) log::info("T290 audio call: stopAllMusic clear={}", clear);
        FMODAudioEngine::stopAllMusic(clear);
    }
    void resumeAllMusic() {
        if (g_t285) log::info("T290 audio call: resumeAllMusic");
        FMODAudioEngine::resumeAllMusic();
    }
    void setMusicTimeMS(unsigned int time, bool dontWait, int musicID) {
        if (g_t285) log::info("T290 audio call: setMusicTimeMS {} dontWait={} id={} (secsearching {})", time, dontWait, musicID, (int)secsolve::g_active);
        if (secsolve::g_active) { ++g_secSongSeeksSkipped; return; }
        FMODAudioEngine::setMusicTimeMS(time, dontWait, musicID);
    }
    // (playEffectAsync is inline on Windows and cannot be hooked. It forwards into the queued
    // path above, which is hooked, so nothing is lost by not having it.)
    int playEffect(std::string path, float speed, float unknown, float volume) {
        if (audio::silent() || audio::effectsMuted()) { notedBlocked("effect", path); return 0; }
        notedSound("effect", path);
        return FMODAudioEngine::playEffect(path, speed, unknown, volume);
    }
    int playEffectAdvanced(std::string path, float speed, float unknown, float volume,
                           float pitch, bool fft, bool reverb, int startMillis, int endMillis,
                           int fadeIn, int fadeOut, bool loopEnabled, int effectID,
                           bool override, bool noPreload, int channelID, int uniqueID,
                           float minInterval, int sfxGroup) {
        if (audio::silent() || audio::effectsMuted()) {
            notedBlocked("effectAdv", path);
            return 0;
        }
        notedSound("effectAdv", path);
        return FMODAudioEngine::playEffectAdvanced(path, speed, unknown, volume, pitch, fft,
            reverb, startMillis, endMillis, fadeIn, fadeOut, loopEnabled, effectID,
            override, noPreload, channelID, uniqueID, minInterval, sfxGroup);
    }
};

// ---- Do not stop the worker on focus loss ----
// cocos2d-x's applicationDidEnterBackground calls CCDirector::stopAnimation()
// = the whole main loop stops (blocking pauseGame alone is not enough).
// During an automated session the backgrounding itself is ignored. Outside a session it
// passes through untouched
// Windows only. On Android the exported AppDelegate::applicationWillResignActive (libcocos2dcpp.so 2.2091, 0x6e6c08) is a 4-byte function and pauseSound starts 8 bytes behind it: a hook's 16-byte jump
// overwrites the start of pauseSound, which the game runs when the app goes to the background (SIGILL at pauseSound+4). A phone has no worker whose window loses the focus, so neither focus hook is installed there.
class $modify(AppDelegate) {
    GDSOLVER_HOOK_GUARD()
#ifdef GEODE_IS_WINDOWS
    void applicationDidEnterBackground() {
        if (g_started && !g_sessionOver) {
            ++g_bgBlocked;
            if (g_bgBlocked <= 3)
                writeResult("focus: ignored applicationDidEnterBackground (n="
                    + std::to_string(g_bgBlocked) + ")");
            return;
        }
        AppDelegate::applicationDidEnterBackground();
    }
    void applicationWillResignActive() {
        if (g_started && !g_sessionOver) {
            ++g_resignBlocked;
            if (g_resignBlocked <= 3)
                writeResult("focus: ignored applicationWillResignActive (n="
                    + std::to_string(g_resignBlocked) + ")");
            return;
        }
        AppDelegate::applicationWillResignActive();
    }
#endif
    // The mod holds the engine's volume at zero while it is driving quietly (audio::hushVolumes),
    // and gives it back when the session ends. If the app goes away first -- a crash, an exit
    // mid-solve -- it has to be given back here, or the player's next launch is silent for a
    // reason nothing on screen explains.
    void trySaveGame(bool p0) {
        gate::memaudit::runPending();   // the session-end / leave audit, if an interactive run put it off a few frames: the app is going away first
        audio::restoreVolumes();
        AppDelegate::trySaveGame(p0);
    }
};

class $modify(GameStatsManager) {
    GDSOLVER_HOOK_GUARD()
    void incrementStat(char const* key, int amount) {
        if (statBlockActive()) {
            ++g_blockedStat;
            static std::set<std::string> s_seen;
            if (key && s_seen.insert(key).second)
                log::info("stat increment blocked during solve session: {} (+{})", key, amount);
            return;
        }
        GameStatsManager::incrementStat(key, amount);
    }
    // Coin persistence is also blocked while solving (bot runs must not earn coin
    // achievements. The solver's pickup detection is its own (coordinate collision), so it
    // does not depend on GD's records)
    void storeSecretCoin(char const* key) {
        if (statBlockActive()) { ++g_blockedCoin; return; }
        GameStatsManager::storeSecretCoin(key);
    }
    void storeUserCoin(char const* key) {
        if (statBlockActive()) { ++g_blockedCoin; return; }
        GameStatsManager::storeUserCoin(key);
    }
    // storePendingUserCoin cannot be hooked because its binding is defined inline.
    // The real work is covered by the block on the storeUserCoin side (pending → store path)

    // ---- the rewards levelComplete hands out ----
    void completedLevel(GJGameLevel* level) {
        if (progressBlockActive()) { ++g_blockedProgress; return; }
        GameStatsManager::completedLevel(level);
    }
    void awardCurrencyForLevel(GJGameLevel* level) {
        if (progressBlockActive()) { ++g_blockedProgress; return; }
        GameStatsManager::awardCurrencyForLevel(level);
    }
    void awardDiamondsForLevel(GJGameLevel* level) {
        if (progressBlockActive()) { ++g_blockedProgress; return; }
        GameStatsManager::awardDiamondsForLevel(level);
    }
    bool awardSecretKey() {
        if (progressBlockActive()) { ++g_blockedProgress; return false; }
        return GameStatsManager::awardSecretKey();
    }
    void checkCoinAchievement(GJGameLevel* level) {
        if (progressBlockActive()) { ++g_blockedProgress; return; }
        GameStatsManager::checkCoinAchievement(level);
    }
};
