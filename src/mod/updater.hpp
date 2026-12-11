#pragma once
// Self-update from the GitHub releases (Windows and Android). Geode's own update check reads its Index only, and this
// mod is not listed there, so the check, the download, the verification and the swap of the .geode are done
// here (updater.cpp). Nothing is downloaded or replaced without a press of the play menu's Update button,
// and the check itself is the mod setting `check-updates` (on by default; off, nothing is sent).
//
// The restart is Geode's: the new file is put where the loaded one is, then the hidden-in-spirit setting
// `update-flip` (mod.json, requires-restart) is flipped, which makes Geode show its own "restart required"
// notice; the play menu's button then restarts the game (geode::utils::game::restart).
#include <string>

namespace p1::updater {

enum class State { Idle, Checking, UpToDate, Available, Downloading, Staged, Failed };

// For tests only (cfg updateurl): the folder (a URL ending in /) the check reads gdsolver.solver.version, gdsolver.solver.geode and its .sha256 from, instead of GitHub's.
inline std::string g_urlOverride;
// For tests only (cfg updatetest): 1 / 0 forces the test channel on / off, whatever the setting test-channel says (-1: the setting).
inline int g_testOverride = -1;
// For tests only (cfg `updateauto`): the install starts by itself as soon as a newer release is known (no menu to press).
inline bool g_autoInstall = false;

// The first 8 hex digits of the SHA-256 of the .geode in use (computed once at the start, off the main thread); "" until then.
std::string buildId();
// "v0.10.0-beta.1, 1a2b3c4d" (", test" added when the test channel put the file there): the menu's line.
std::string selfTag();
// The HUD's version: "v0.10.0-beta.1", then "v0.10.0-beta.1 (1a2b3c4d)", or "... test (1a2b3c4d)" for a file the test channel installed.
std::string hudVersion();
// Starts the hash (called by checkOnce, which is the first menu's; safe to call again).
void startHash();
State state();
// "v0.9.1" once a newer release is known (Available and after), else "".
std::string latestVersion();
// What the play menu says when something is offered: "v0.9.1 is available", "test 1a2b3c4d is available", or "release v0.9.0: go back to it" (after a test build).
std::string availableText();
// A one-line reason after a failure or what happened ("restart the game to finish"), else "".
std::string message();
// The first menu of a session asks once; later calls do nothing.
void checkOnce();
// The Check button: asks again now (the test channel when the setting test-channel is on); the answer is State::UpToDate or Available, or Failed with message().
void checkNow();
// Whether the Update button can install something (a release is known and carries its file).
bool canInstall();
// The Update button: download, verify, swap. One at a time.
void startInstall();
// The Restart button after Staged.
void restartGame();

}  // namespace p1::updater
