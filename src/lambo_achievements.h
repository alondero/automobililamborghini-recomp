// SPDX-License-Identifier: GPL-3.0-or-later
// RetroAchievements session: sign-in, the player's unlocks, and the per-frame
// checks that earn new ones. The rules live in RetroAchievements' own rcheevos
// library and in the set the server sends. Player guide and evidence:
// docs/achievements.md.
//
// Threads. The VI thread checks guest memory once per retrace. The game thread
// reports whether a race counts. The UI thread reads snapshots and signs in or
// out. Two workers own all network waits. Nothing here blocks a caller on the
// network, except flush() at exit, which has a deadline.
#ifndef LAMBO_ACHIEVEMENTS_H
#define LAMBO_ACHIEVEMENTS_H

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "lambo_http.h"

namespace lambo::achievements {

enum class Status {
    Unavailable,  // Not started on this platform or run.
    SignedOut,
    Connecting,
    Offline,      // Signed in before, but the server cannot be reached. Retried.
    NoSet,        // Signed in; the server has no set for this game.
    Ready,
};

struct Achievement {
    uint32_t id = 0;
    std::string title;
    std::string description;
    std::string progress;     // Such as "3/10". Empty when it is not counted.
    std::string badge_url;    // The colour or grey badge that matches `unlocked`.
    uint32_t points = 0;
    bool unlocked = false;
    bool operator==(const Achievement&) const = default;
};

struct Snapshot {
    Status status = Status::Unavailable;
    std::string message;      // Player-facing detail, such as why a sign-in failed.
    std::string user;
    std::string game;
    std::string paused;       // Why nothing can be earned right now. Empty when it can.
    std::vector<Achievement> achievements;  // Order is fixed until the set is loaded again.
};

struct Toast {
    std::string heading;
    std::string title;
    std::string detail;
    std::string badge_url;
    bool earned = false;      // Something was earned: play the sound, and do not wait behind a notice.
};

using Transport = std::function<http::Response(const http::Request&)>;

struct Options {
    std::filesystem::path session_file;  // Holds the user name and login token, never a password.
    std::string user_agent;              // "Product/version (system)". The library adds its clause.
    std::string host;                    // Empty for retroachievements.org.
    Transport transport;                 // Called on worker threads.
};

// Call once, before the VI thread starts. Signs in with the saved token, if any.
void initialize(Options options);

void sign_in(const std::string& user, const std::string& password);
void sign_out();
void retry();

// Changes whenever snapshot() would return something new.
uint64_t revision();
Snapshot snapshot();
// Earned toasts come before notices.
std::optional<Toast> take_toast();
bool earned_toast_waiting();
// Badge PNG. Returns nothing until it has been downloaded; the first call starts
// that. An empty vector means the download failed.
std::optional<std::vector<char>> badge(const std::string& url);

// VI thread, once per retrace. `rdram` is the 8 MiB guest image, or null before it exists.
void vi_frame(const uint8_t* rdram, bool game_started);
// Game thread. Explains why unlocks are paused, or null when the game counts. The
// text must be a string literal. Progress towards an unlock restarts afterwards.
void set_paused(const char* reason);
// Any thread. Guest memory jumped, so partial progress is no longer valid.
void request_progress_reset();

// Waits for unlocks that are being sent. Returns false when the deadline passed.
bool flush(std::chrono::milliseconds deadline);

} // namespace lambo::achievements

#endif
