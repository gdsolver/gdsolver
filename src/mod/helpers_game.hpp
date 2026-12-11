#pragma once
// Audio control and fast-mode predicates shared by the hooks.
#include "mod/tickrate.hpp"
#include "mod/repair.hpp"

using namespace p1;

// Whether fast mode is actually in effect (accounts for the F8 realtime override)
inline bool fastModeActive() {
    return g_cfg.fastdt > 0 && !g_realtimeOverride;
}

// As a PlayLayer leaves its scene (hooks_playlayer.cpp onExit: the slice swap, the next level of a suite, the way out of a level), every sprite that follows
// one of its objects stops its actions. A level object that is touched makes a follower (GameObject::playShineEffect: a sprite that follows the portal, ring
// or pad and fades out under a sequence ending in a call on itself). The action manager keeps that sprite alive, the object goes with the layer, and the
// sprite's m_followingSprite is left pointing at it: the call then runs in the next level's first action update and reads the freed object (2.2091, the
// two-player custom MK2 and three more, 2026-10-20). Measured on MK2: a census of the objects' followers at every reset and just before the swap finds
// none, and the sweep at onExit finds one (the shine of the first speed portal), so the sprite appears between the swap call and the layer leaving.
// Returns the number of followers stopped.
inline int stopFollowerActions(GJBaseGameLayer* l) {
    if (!l || !l->m_objects) return 0;
    int n = 0;
    auto stop = [&n](CCSpritePlus* o) {
        if (!o || !o->m_hasFollower || !o->m_followers) return;
        for (auto* f : geode::cocos::CCArrayExt<cocos2d::CCObject*>(o->m_followers)) {
            if (auto* node = typeinfo_cast<cocos2d::CCNode*>(f)) {
                node->stopAllActions();
                ++n;
            }
        }
    };
    for (auto* obj : geode::cocos::CCArrayExt<cocos2d::CCObject*>(l->m_objects)) stop(typeinfo_cast<GameObject*>(obj));
    stop(l->m_player1);
    stop(l->m_player2);
    return n;
}

// Declared in session_hotkeys.hpp (namespace p1), where probe:: is not in scope yet
namespace p1 {
inline void clearManualPause() {
    probe::g_pause = false;
    probe::g_step = 0;
}
// Whether the manual (F2) stop is on. Declared next to clearManualPause in session_hotkeys.hpp
// because the keys have to ask -- while the game is stopped the arrows are step keys, not seek
// keys, and probe:: is not visible that early in the include chain.
inline bool manualPaused() { return probe::g_pause; }
// ...and whether a frame-step is still waiting to be executed. A backward step finishes with one
// of these (it aims short and walks the last ticks exactly), and asking for another step before
// that has run compounds two half-finished moves.
inline bool manualStepPending() { return probe::g_step > 0; }
}  // namespace p1

// ---- Audio ----
// Only the audio API is touched here. Game state, physics and the tick stream are not, so
// nothing in this namespace can change a run.
//
// Two jobs:
//  1. SILENCE WHILE SOLVING [2026-08-23, user decision]. A solve is hundreds of attempts a
//     minute and the physics runs tens of times faster than the song, so the audio is noise
//     at best. cfg `music=mute` silences a session the same way (that is what the workers
//     pass).
//  2. KEEP THE SONG WITH THE REPLAY. Stopping the game stops the song, and the spectating
//     notch retunes it, so what is heard matches what is seen. FMOD's pitch IS its playback
//     rate, so following the notch costs nothing and needs no extra library -- but it shifts
//     the pitch with the speed, and past kPitchMax that is not worth listening to. There the
//     song is paused instead and the needle is put back when the speed drops again.
namespace audio {

// Above this notch the song is paused rather than played (a 8x/16x chipmunk is not music)
constexpr float kPitchMax = 4.f;

inline bool  g_silenced = false;     // the "solving / music=mute" stop has been issued
inline bool  g_musicPaused = false;  // WE paused it (never fight a pause GD itself made)
inline bool  g_pausedForSpeed = false; // ...and it was the speed, not a game pause, that did it
inline float g_pitch = 1.f;          // the pitch currently applied to the music group
// Whether the group has had to be told again since the last real transition. GD taking the song
// back is worth one line; re-asserting it every frame afterwards is worth none.
inline bool  g_reasserted = false;
// A person is playing a takeover: the song follows the tick (see sync)
inline bool  g_followTick = false;

// A session that is driving the game and must not make a sound.
//
// SILENCE FOLLOWS THE SCREEN, not the session. A solve runs dark and fast by default -- hundreds
// of attempts a minute with the physics tens of times faster than the song -- and there sound is
// noise at best; the song restarting the moment the first candidate died was the most jarring
// thing about the panel's Solve mode. But the screen is one keypress away (F5), and a run being
// watched at normal speed is a replay whatever the session is called, so the sound comes back
// with the picture. Anything else means pressing F5 mid-solve gives you a silent film.
//
// The pausing and the pitch are audio::sync's job below. This only decides whether there is
// anything to hear at all -- which is why the frozen level during a search needs no case here:
// sync pauses the song with the game.
// Sound EFFECTS only, and only while the screen is blacked out for a seek. Not silent() below:
// that one stops the music outright, and a seek that stopped the song would arrive at a silent
// level (nothing restarts it mid-attempt). The song is handled properly in sync() -- paused for
// the duration and re-seeked to the tick the game arrived at -- so all that is left to suppress
// is the hundreds of orb, portal and death effects a fast-forward fires behind the cover.
inline bool effectsMuted() { return itermap::seeking(); }

inline bool silent() {
    if (g_cfg.music == "mute") return true;      // what the driver's workers pass
    // The SECTION search, before anything else -- including the showing flag and the screen.
    // It is the one phase that is not a run at all: tens of thousands of restores and swallowed
    // deaths, none of them on the timeline the song belongs to. Whether anybody is looking does
    // not make that audible (the note on g_secSearching in config.hpp).
    if (g_secSearching) return true;
    if (g_dpShowSolution) return false;          // the showing is a replay in every sense
    if (g_cfg.dpSolve) return !renderingOn() || fastModeActive();
    return solvingNow();
}

// Where the song should be, taken from the physics clock: the substep is 1/240s and the song
// starts with the attempt, so the tick counter is the song position -- plus the level's own song
// offset. A level can start its song partway in (Level Settings > Song Offset, kA13, in seconds:
// one of the levels in the 2026-10 report starts at 72 s, another at 3.3 s). The game's own start
// and its own seeks add it; this position is only used for the seek after the song was paused
// while the game ran on (a replay seeked from the panel or taken back from a speed above the pitch
// ceiling, a song the seek held back), and without the offset the song came in that far behind the
// picture. The Steam logs show it: "seeked to 59995ms (tick 14399)" is the tick alone.
inline unsigned songOffsetMs() {
    auto* pl = PlayLayer::get();
    if (!pl || !pl->m_levelSettings) return 0;
    const double s = (double)pl->m_levelSettings->m_songOffset;
    return s > 0.0 ? (unsigned)std::llround(s * 1000.0) : 0u;
}
inline unsigned songPosMs() { return (unsigned)((double)g_tick * (1000.0 / tickrate::kTicksPerSecond)) + songOffsetMs(); }

inline FMOD::ChannelGroup* musicGroup() {
    auto* fe = FMODAudioEngine::sharedEngine();
    return fe ? fe->m_backgroundMusicChannel : nullptr;
}

// ---- what the group is ACTUALLY holding ----
//
// As opposed to what we last asked it for, which is what sync() used to latch on -- and latching
// on our own last request is how the pause and the pitch both went missing.
//
// GD restarts the song whenever it likes, and it does not know we had an opinion about it. The
// render key's return path is the sharpest case: resuming rendering after a blind stretch runs
// resetLevel() to rebuild the visibility state (hooks_gamelayer.cpp), GD starts the song again
// as part of that, and the new song arrives unpaused at pitch 1. The latch then said "already
// done" and nothing touched it again for the rest of the session.
//
// Reported 2026-08-31: Solve, raise the notch with the arrows, F5 to bring the screen back --
// and the song plays on at 1x. The log has the whole bug in two lines: `hotkey: F5 -> render ON`
// followed by `audio: music paused (the game is stopped)`, with the music audible anyway.
//
// The seek branch in sync() already learned this ("FORCED EVERY FRAME rather than latched on a
// transition") and for the same reason. This is that fix with the latch kept honest: ask, and
// write only when it really differs -- so the transition logic, which SEEKS the song on the way
// back, still runs exactly once on the real transition and not every frame.
//
// The out-parameter is seeded with something that is NOT the wanted value, so a query that
// fails cannot read as "already right".
inline bool pausedIs(FMOD::ChannelGroup* grp, bool want) {
    bool cur = !want;
    grp->getPaused(&cur);
    return cur == want;
}
inline bool pitchIs(FMOD::ChannelGroup* grp, float want) {
    float cur = want + 1.f;
    grp->getPitch(&cur);
    return cur == want;
}

// ---- the seek's mute ----
//
// Pausing the group is not enough on its own. A backward seek RESTARTS the level, GD starts the
// song from the top as part of that reset, and sync() -- which runs once a frame -- does not get
// to pause it until the frame after. That gap is audible: the first fraction of a second of the
// track plays on every rewind.
//
// So the volume is taken to zero at the moment the restart is DECIDED, before resetLevel runs,
// and put back when the seek ends. Volume rather than a stop, for the same reason silent() is
// not used here: a stopped song does not come back mid-attempt, and the seek would arrive at a
// silent level.
inline float g_savedVolume = -1.f;   // <0 = we have not taken it

// ---- silence by VOLUME ----
//
// Stopping the individual sounds does not hold, and three rounds of trying taught the same thing
// each time: act once and something acts after you. A stop issued at the moment silence begins
// cannot reach what starts afterwards; hooking the entry points only reaches the doors you know
// about (a whole lv21 solve made a sound while ONE call arrived at the four that were hooked);
// and stopping again on a count only reached the music, so the next run leaked effects instead.
//
// The volume is the one place all of it has to pass. Forced to zero every frame for as long as
// the mod should be quiet, and put back when it should not, so nothing that starts in between has
// anywhere to be audible. This is the engine's live level, not the saved setting, and it is
// restored on the way out of silence and again in neutral() -- but the sentinels matter: capture
// only when we have not already taken it, or a second capture stores the zero we just wrote and
// the user's real level is gone.
inline float g_savedMusicVol = -1.f;
inline float g_savedSfxVol = -1.f;

inline void hushVolumes() {
    auto* fe = FMODAudioEngine::sharedEngine();
    if (!fe) return;
    if (g_savedMusicVol < 0.f) g_savedMusicVol = fe->getBackgroundMusicVolume();
    if (g_savedSfxVol < 0.f) g_savedSfxVol = fe->getEffectsVolume();
    fe->setBackgroundMusicVolume(0.f);
    fe->setEffectsVolume(0.f);
}

inline void restoreVolumes() {
    if (g_savedMusicVol < 0.f && g_savedSfxVol < 0.f) return;
    if (auto* fe = FMODAudioEngine::sharedEngine()) {
        if (g_savedMusicVol >= 0.f) fe->setBackgroundMusicVolume(g_savedMusicVol);
        if (g_savedSfxVol >= 0.f) fe->setEffectsVolume(g_savedSfxVol);
    }
    g_savedMusicVol = -1.f;
    g_savedSfxVol = -1.f;
}

// ---- the song a seek was not allowed to start ----
//
// Muting the channel group before resetLevel does NOT work, and this is why: the reset makes GD
// start the track again, on a channel it creates as part of that, so the volume was taken to zero
// on a group that is then replaced. Pausing it does not work either -- audio::sync runs earlier in
// the frame than the restart does, so the pause lands a whole frame late, and a frame of the
// track's opening is exactly what you hear.
//
// So the call itself is held. While a seek is running, playMusic is not passed through; its
// arguments are kept, and the arrival plays it and seeks it to where the game ended up. Nothing
// is lost -- the song that would have started is the song that starts, one seek later and in the
// right place.
inline bool g_musicHeld = false;
inline std::string g_heldPath;
inline bool g_practiceSong = false;   // the last song the game started is the practice music (hooks_system.cpp playMusic): audio::sync does not hold it to the level's clock
inline bool g_heldLoop = false;
inline float g_heldFade = 0.f;
inline int g_heldChannel = 0;

// What GD asked the music engine for while a seek ran (print only). The seek holds playMusic and
// refuses the queued doors, so a song that does not come back after a seek is a question of which
// door the restart went through -- answered here, and the group's state on arrival in sync().
inline int g_seekMusicCalls = 0;
inline void noteSeekMusic(const char* what, const std::string& path) {
    if (++g_seekMusicCalls <= 4) log::info("audio: {} during a seek: {}", what, path.c_str());
}

inline void holdMusic(const std::string& path, bool loop, float fade, int channel) {
    g_musicHeld = true;
    g_heldPath = path;
    g_heldLoop = loop;
    g_heldFade = fade;
    g_heldChannel = channel;
}

inline void muteForSeek() {
    auto* grp = musicGroup();
    if (!grp) return;
    if (g_savedVolume < 0.f) {
        float v = 1.f;
        grp->getVolume(&v);
        g_savedVolume = v;
    }
    grp->setVolume(0.f);
}

inline void unmuteAfterSeek() {
    if (g_savedVolume < 0.f) return;
    if (auto* grp = musicGroup()) grp->setVolume(g_savedVolume);
    g_savedVolume = -1.f;
}

// Silence the song RIGHT NOW, on whatever channel group exists at this instant. Called straight
// after resetLevel, because that is the one moment sync() cannot cover: sync runs earlier in the
// frame than the restart does, so the fresh song GD starts as part of the reset gets a whole
// frame at full volume before anything else looks at it -- and one frame of the track's opening
// is precisely what a rewind sounded like.
inline void hushNow() {
    auto* grp = musicGroup();
    if (!grp) return;
    if (g_savedVolume < 0.f) {
        float v = 1.f;
        grp->getVolume(&v);
        g_savedVolume = v;
    }
    grp->setVolume(0.f);
    grp->setPaused(true);
    g_musicPaused = true;
    g_pausedForSpeed = true;    // the arrival must put it back where the game ended up
}

// ---- the song's own channels after a seek ----
//
// GD pauses the music CHANNEL itself at a death, and a pause on a channel is not lifted by the
// group's. A plain restart does not care -- GD starts the song again on a new channel -- but a seek
// that restores a checkpoint (cfg seekcp) does not restart the song, so the channel GD had paused
// stayed paused under a group this file had unpaused: the group read playing, the channel read
// paused with audibility 0, and nothing could be heard for the rest of the attempt. Measured
// 2026-10-13 on lv16, a seek straight after a death: channel 0 paused=true audibility=0.00.
// So a seek arms this, and the resume that follows it unpauses every channel of the group too.
inline bool g_seekChannels = false;
inline void unpauseChannels(FMOD::ChannelGroup* grp) {
    int n = 0;
    if (!grp || grp->getNumChannels(&n) != FMOD_OK) return;
    for (int i = 0; i < n; ++i) {
        FMOD::Channel* ch = nullptr;
        if (grp->getChannel(i, &ch) == FMOD_OK && ch) ch->setPaused(false);
    }
}
inline int playingChannels(FMOD::ChannelGroup* grp) {
    int n = 0, playing = 0;
    if (!grp || grp->getNumChannels(&n) != FMOD_OK) return 0;
    for (int i = 0; i < n; ++i) {
        FMOD::Channel* ch = nullptr;
        bool p = false;
        if (grp->getChannel(i, &ch) == FMOD_OK && ch && ch->isPlaying(&p) == FMOD_OK && p) ++playing;
    }
    return playing;
}

// Put the engine back the way GD expects to find it. Called when no session is driving and
// on the way out of a level -- a leftover pitch would follow the player into the menu.
inline void neutral() {
    unmuteAfterSeek();   // ...and a leftover mute would follow them in silence
    restoreVolumes();    // ...as would a volume the mod took to zero and never gave back
    // A song held for a seek that never landed (the session ended first) belongs to the level
    // that is being left. Dropping it here stops it being played into the next one.
    g_musicHeld = false;
    if (auto* grp = musicGroup()) {
        if (g_pitch != 1.f) grp->setPitch(1.f);
        if (g_musicPaused) grp->setPaused(false);
    }
    g_pitch = 1.f;
    g_musicPaused = false;
    g_pausedForSpeed = false;
    g_silenced = false;
}

// One pass, called once per frame from the game layer's update. Everything is latched: the
// audio API is only touched when the state actually changes.
inline void sync() {
    auto* fe = FMODAudioEngine::sharedEngine();
    if (!fe) return;
    // (print only) a seek's start and end, for the line at the end of this function
    static bool s_seekWas = false;
    const bool seekNow = itermap::seeking();
    if (seekNow && !s_seekWas) g_seekMusicCalls = 0;
    const bool seekEnded = !seekNow && s_seekWas;
    s_seekWas = seekNow;
    if (!g_started || g_sessionOver) { neutral(); return; }
    if (silent()) {
        if (!g_silenced) {
            g_silenced = true;
            g_musicPaused = false;
            g_pitch = 1.f;
            fe->stopAllMusic(false);
            fe->stopAllEffects();
            log::info("audio: silent ({})", solvingNow() ? "solving"
                                          : (g_cfg.dpSolve ? "solve session" : "music=mute"));
        }
        // ...and the volume held at zero for as long as this lasts. See hushVolumes: the stop
        // above is a one-shot and cannot reach anything that starts after it, which is what kept
        // leaking -- first the music, then, once the music was stopped again, the effects.
        hushVolumes();
        ++g_silenceReasserts;
        return;
    }
    restoreVolumes();   // out of silence: give the levels back before anything else runs
    g_silenced = false;
    // The seek's mute is TAKEN here and RELEASED at the very end of this function, after the song
    // has been put back where the game arrived. Releasing it up here played the track from its
    // beginning on every rewind: a rewind restarts the level, GD starts the song at zero, and the
    // resume below unpauses before it seeks -- so with the volume already back, the first moment
    // of the track got out between the two.
    if (itermap::seeking()) muteForSeek();
    auto* grp = fe->m_backgroundMusicChannel;
    if (!grp) return;
    if (g_t285) {   // T290: what the music group holds, once a second -- across a death in Practice
        static std::chrono::steady_clock::time_point s_prev{};
        const auto nowT = std::chrono::steady_clock::now();
        if (nowT - s_prev >= std::chrono::seconds(1)) {
            s_prev = nowT;
            float vol = -1.f;
            grp->getVolume(&vol);
            log::info("T290 fmod: playing channels={} paused={} volume={:.2f} songMs={} tick={} dead={} practiceSong={}", playingChannels(grp), pausedIs(grp, true), vol,
                      (int)fe->getMusicTimeMS(0), (long long)g_tick,
                      PlayLayer::get() ? (int)(PlayLayer::get()->m_player1 && PlayLayer::get()->m_player1->m_isDead) : -1, g_practiceSong);
        }
    }
    // The game is stopped (F2, or the driver's pause) -> the song stops with it. Above the
    // pitch ceiling it stops too, but for the opposite reason: there the game runs on
    const bool gameStopped = g_paused || probe::g_pause;
    // A SEEK is the same case as the pitch ceiling and is handled by the same branch: the level is
    // running at hundreds of batches a frame while the song plays at one, so leaving it alone
    // leaves the two hundreds of seconds apart by the time the seek lands. Pausing it here means
    // the resume below re-seeks the song to the tick the game actually arrived at, which is the
    // whole reason g_pausedForSpeed exists.
    // WHILE A SEEK RUNS, FORCED EVERY FRAME rather than latched on a transition.
    //
    // Two attempts failed before this one, and both failed the same way: they acted once and
    // something else acted after them. Zeroing the volume before resetLevel zeroed a group the
    // reset then replaced; pausing through the latch below never fired twice, so whatever the
    // reset did to the song afterwards simply stood. The song is GD's to restart at any point in
    // its own reset, so the only thing that holds is re-asserting it on the group as it is NOW,
    // every frame, for as long as the seek lasts.
    if (itermap::seeking()) {
        muteForSeek();              // re-fetches the group, so a replaced one is caught
        grp->setPaused(true);
        g_seekChannels = true;      // the resume after it unpauses the channels too (see above)
        if (!g_musicPaused) {
            g_musicPaused = true;
            g_pausedForSpeed = !gameStopped;   // the arrival must re-seek it
            log::info("audio: music held for the seek");
        }
        return;
    }
    const bool tooFast = g_watchSpeed > kPitchMax;
    const bool wantPaused = gameStopped || tooFast;
    if (wantPaused != g_musicPaused) {
        g_musicPaused = wantPaused;
        g_reasserted = false;
        if (wantPaused) {
            grp->setPaused(true);
            // Remember WHY. Only the speed stop lets the game run on without the song, and
            // only that one needs a seek on the way back; a game pause stopped both together
            // and resumes in step
            g_pausedForSpeed = !gameStopped;
            log::info("audio: music paused ({})",
                      gameStopped ? "the game is stopped"
                                  : (itermap::seeking() ? "seeking"
                                                        : "above the pitch ceiling"));
        } else if (g_pausedForSpeed) {
            // SEEK FIRST, THEN UNPAUSE. The other order lets the track play from wherever it
            // was parked -- position zero, after a rewind restarted the level -- for however
            // long FMOD takes to act on the seek.
            g_pausedForSpeed = false;
            fe->setMusicTimeMS(songPosMs(), false, 0);
            grp->setPaused(false);
            if (g_seekChannels) unpauseChannels(grp);
            g_seekChannels = false;
            log::info("audio: music resumed, seeked to {}ms (tick {}, song offset {}ms)",
                      songPosMs(), (long long)g_tick, songOffsetMs());
        } else {
            grp->setPaused(false);
            // (a seek that landed with the game stopped -- a frame-step back -- resumes here)
            if (g_seekChannels) unpauseChannels(grp);
            g_seekChannels = false;
            log::info("audio: music resumed");
        }
    } else if (wantPaused && !pausedIs(grp, true)) {
        // The song was replaced under a pause this had already latched. Put it back on the group
        // as it is NOW -- the note at pausedIs has the case that produced it.
        grp->setPaused(true);
        if (!g_reasserted) {
            g_reasserted = true;
            log::info("audio: the song came back unpaused (GD restarted it) - pause re-asserted");
        }
    }
    // A PERSON'S RUN: a channel GD paused at a death stays paused after the checkpoint restore that brings the player back (GD starts no new song for a restore -- see g_seekChannels above), while the group reads
    // playing and unpaused and the song position goes on (reported 2026-12-10: "in a takeover Practice the song stops the first time I die"; the probe read playing 1 / paused false / volume 1.00 and the person heard nothing).
    // With the player alive again and the mod not holding the game, every paused channel of the music group is let go, once per episode (logged).
    if (g_followTick && !wantPaused && !g_musicHeld && !itermap::seeking() && !g_paused) {
        auto* pl = PlayLayer::get();
        if (pl && pl->m_player1 && !pl->m_player1->m_isDead && !pl->m_playerDied) {
            int n = 0, freed = 0;
            float aud = -1.f;
            if (grp->getNumChannels(&n) == FMOD_OK) {
                for (int i = 0; i < n; ++i) {
                    FMOD::Channel* ch = nullptr;
                    bool p = false;
                    if (grp->getChannel(i, &ch) == FMOD_OK && ch && ch->getPaused(&p) == FMOD_OK && p) {
                        ch->getAudibility(&aud);
                        ch->setPaused(false);
                        ++freed;
                    }
                }
            }
            static int s_said = 0;
            if (freed && ++s_said <= 40) log::info("audio: {} paused channel(s) of the music group let go in a person's run (audibility was {:.2f}, practice {}, tick {})", freed, (double)aud, (int)pl->m_isPracticeMode, (long long)g_tick);
        }
    }
    // THE OTHER WAY ROUND (T290, user report 12-10: "in a takeover Practice the song stops when I die"; the log's probe read "channels playing 1 paused true" with the mod believing it was not paused): the song
    // is paused on the group, nothing the mod asked for. Someone else paused it -- GD, on a death or on leaving Practice's own track -- and nothing resumes it, because every resume above waits for the mod's own pause
    // to end. Says so once per episode, with what the mod could see; and when it has lasted 0.7 s with no pause menu open and the window focused, puts the song back playing (once per episode).
    {
        static unsigned long long s_extSince = 0;
        static bool s_extLogged = false;
        const bool ext = !wantPaused && !g_musicHeld && !itermap::seeking() && !g_paused && pausedIs(grp, true);
        if (!ext) { s_extSince = 0; s_extLogged = false; }
        else {
            const auto nowMs = (unsigned long long)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
            if (!s_extSince) s_extSince = nowMs;
            bool pauseMenu = false;
            if (auto* sc = cocos2d::CCDirector::sharedDirector()->getRunningScene()) {
                for (auto* node : sc->getChildrenExt()) if (geode::cast::typeinfo_cast<PauseLayer*>(node)) pauseMenu = true;
            }
            bool focused = true;
#ifdef GEODE_IS_WINDOWS
            { DWORD pid = 0; HWND fg = GetForegroundWindow(); if (fg) GetWindowThreadProcessId(fg, &pid); focused = fg && pid == GetCurrentProcessId(); }
#endif
            auto* pl = PlayLayer::get();
            if (!s_extLogged) {
                s_extLogged = true;
                log::info("audio: the song is paused on the group and the mod did not ask for it (pause menu {}, window focused {}, practice {}, dead {}, takeover live {}, practice song {}, song at {} ms)", pauseMenu, focused,
                          pl ? (int)pl->m_isPracticeMode : -1, pl && pl->m_player1 ? (int)pl->m_player1->m_isDead : -1, (int)takeover::g_live, g_practiceSong, (int)fe->getMusicTimeMS(0));
            }
            if (nowMs - s_extSince > 700 && !pauseMenu && focused) {
                grp->setPaused(false);
                s_extSince = 0;   // looks again: a pause that comes straight back is logged as a new episode
                s_extLogged = false;
                log::info("audio: the song put back playing (nobody the mod knows paused it)");
            }
        }
    }
    // ...and the pitch, checked against the group rather than against our own record of what we
    // asked for.
    if (!wantPaused && !pitchIs(grp, g_watchSpeed)) {
        if (g_watchSpeed != g_pitch) {
            g_reasserted = false;     // a new intent, not a re-assert
            log::info("audio: pitch {:g}x (follows the spectating speed)", (double)g_watchSpeed);
        } else if (!g_reasserted) {
            g_reasserted = true;
            log::info("audio: the song came back at pitch 1 (GD restarted it) - {:g}x re-applied",
                      (double)g_watchSpeed);
        }
        g_pitch = g_watchSpeed;
        grp->setPitch(g_watchSpeed);
    }
    // A PERSON'S RUN in a takeover (set each frame by takeoverTestHooks). Its deaths put the level back
    // without GD starting the song again, so the song runs on from where it was while the level starts
    // over: after a few deaths it is minutes ahead of the picture and, past the end of the track, gone
    // for good (reported 2026-12-08: "after dying a few times, or changing the speed, it stops
    // sounding"; the probe showed the song at 13.9 s with the level at 1.1 s). The tick is the song's
    // clock (songPosMs), so put the song back on it when they part, and start it when it has ended.
    // Not when the song is the practice music (T290): Practice mode swaps the level's track for the game's own practice track, which is not the level's song and has no place on the level's clock -- putting it at the tick's position
    // every time the two part (the level stands still while a person has yet to press) loops a second of it for as long as the wait lasts.
    // Not in Practice either (T290, 12-10): with practice music sync on GD seeks the level's song to the checkpoint itself at every restore (setMusicTimeMS, seen in the log), and the song then reads a steady ~400 ms behind the tick's
    // clock -- over the 400 ms bar below -- so this put it back again every half second, a seek on top of GD's own for as long as the run lasted.
    const bool inPractice = PlayLayer::get() && PlayLayer::get()->m_isPracticeMode;
    if (g_followTick && !g_practiceSong && !inPractice && !wantPaused && !itermap::seeking() && !g_musicHeld) {
        const int want = (int)songPosMs();
        const int at = (int)fe->getMusicTimeMS(0);
        const bool none = playingChannels(grp) == 0;
        if (none || std::abs(at - want) > 400) {
            if (none) {
                if (auto* pl = PlayLayer::get()) pl->startMusic();
            }
            fe->setMusicTimeMS((unsigned)want, false, 0);
            static int s_said = 0;
            if (++s_said <= 20)
                log::info("audio: the song was at {}ms with the level at {}ms{} - put back (a person's run)", at, want, none ? " (it had ended; started again)" : "");
        }
    }
    // The song the seek held back (see holdMusic). Started here, at the end, once the game has
    // stopped moving -- and seeked straight to where it stopped, so it comes in on the beat
    // rather than from the top of the track.
    bool startedHeld = false;
    if (!itermap::seeking() && g_musicHeld) {
        g_musicHeld = false;
        startedHeld = true;
        fe->playMusic(g_heldPath, g_heldLoop, g_heldFade, g_heldChannel);
        fe->setMusicTimeMS(songPosMs(), false, 0);
        g_musicPaused = false;
        g_pausedForSpeed = false;
        log::info("audio: the held song started at {}ms (tick {}, song offset {}ms)",
                  songPosMs(), (long long)g_tick, songOffsetMs());
    }
    // ...and a seek that landed with no song playing at all: one the level had already stopped
    // (its end, or a stop GD made at a death), which a checkpoint restore does not start again the
    // way a plain restart does. Started here the way GD starts it, seeked to where the game is.
    if (seekEnded && !wantPaused && !startedHeld && playingChannels(fe->m_backgroundMusicChannel) == 0) {
        if (auto* pl = PlayLayer::get()) {
            pl->startMusic();
            fe->setMusicTimeMS(songPosMs(), false, 0);
            log::info("audio: no song after the seek - started it at {}ms (tick {}, song offset {}ms)", songPosMs(),
                      (long long)g_tick, songOffsetMs());
        }
    }
    // LAST. Everything above has put the song where the game is; only now is it safe to be
    // audible again (see muteForSeek).
    if (!itermap::seeking()) unmuteAfterSeek();
    // (print only) what the music group holds once a seek has landed.
    if (seekEnded) {
        auto* g = fe->m_backgroundMusicChannel;
        bool playing = false, paused = false;
        float vol = -1.f;
        int nch = -1;
        if (g) {
            g->isPlaying(&playing);
            g->getPaused(&paused);
            g->getVolume(&vol);
            g->getNumChannels(&nch);
        }
        float aud = -1.f;
        if (g) g->getAudibility(&aud);
        log::info("audio: after the seek: music group playing={} paused={} volume={:.2f} audibility={:.2f} "
                  "channels={} engine music volume={:.2f} ({} music call(s) during the seek)", playing,
                  paused, vol, aud, nch, fe->getBackgroundMusicVolume(), g_seekMusicCalls);
        // ...and each channel: a fade GD put on the channel itself (a death's) is invisible at the
        // group, and audibility is the one number that folds every volume and fade together.
        for (int i = 0; g && i < nch && i < 4; ++i) {
            FMOD::Channel* ch = nullptr;
            if (g->getChannel(i, &ch) != FMOD_OK || !ch) continue;
            bool cp = false, cpz = false;
            float cv = -1.f, ca = -1.f;
            unsigned pos = 0;
            ch->isPlaying(&cp);
            ch->getPaused(&cpz);
            ch->getVolume(&cv);
            ch->getAudibility(&ca);
            ch->getPosition(&pos, FMOD_TIMEUNIT_MS);
            log::info("audio:   channel {}: playing={} paused={} volume={:.2f} audibility={:.2f} at {}ms", i,
                      cp, cpz, cv, ca, pos);
        }
    }
}

}  // namespace audio
