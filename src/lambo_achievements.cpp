// SPDX-License-Identifier: GPL-3.0-or-later
#include "lambo_achievements.h"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <fstream>
#include <memory>
#include <mutex>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <utility>

#if !defined(_WIN32)
#include <fcntl.h>
#include <unistd.h>
#endif

#include "json/json.hpp"
#include "lambo_file.h"
#include "lambo_log.h"
#include "rc_client.h"

namespace lambo::achievements {
namespace {
using Clock = std::chrono::steady_clock;

// RetroAchievements identifies an N64 game by the MD5 of its big-endian ROM.
// Startup accepts only this ROM (main.cpp, rom_hash), so its MD5 is a constant.
constexpr char rom_md5[] = "ec39579f066a9714ff030d07dec3c9d3";
constexpr uint32_t rdram_size = 0x800000;
constexpr auto reconnect_interval = std::chrono::seconds(60);
// Counted progress changes without an event. Look for changes about every two seconds.
constexpr unsigned progress_poll_frames = 120;

// One thread and its queue, so a slow badge never delays an unlock.
class Worker {
public:
    void post(std::function<void()> job) {
        {
            std::lock_guard lock(mutex);
            jobs.push_back(std::move(job));
            // Detached: the process exits without joining its threads (main.cpp).
            if (!std::exchange(started, true)) std::thread([this] { run(); }).detach();
        }
        wake.notify_one();
    }
private:
    void run() {
        for (;;) {
            std::unique_lock lock(mutex);
            wake.wait(lock, [this] { return !jobs.empty(); });
            auto job = std::move(jobs.front());
            jobs.pop_front();
            lock.unlock();
            job();
        }
    }
    std::mutex mutex;
    std::condition_variable wake;
    std::deque<std::function<void()>> jobs;
    bool started = false;
};

struct Session {
    std::string user, token;
};

struct State {
    Options options;
    rc_client_t* client = nullptr;
    Worker api, images;

    // Serialises every entry into the client, including its server callbacks. The
    // VI thread only tries it, so a large response cannot hold up a retrace.
    // Recursive because the client calls back into this file. Lock order:
    // client_mutex, then one of the mutexes below.
    std::recursive_mutex client_mutex;
    Session session;                                  // client_mutex
    uint32_t generation = 0;                          // client_mutex. Drops callbacks of an old sign-in.
    Clock::time_point next_reconnect{};               // client_mutex
    bool offline_announced = false;                   // client_mutex
    bool was_paused = false;                          // VI thread
    unsigned frames = 0;                              // VI thread

    std::atomic<const uint8_t*> rdram{nullptr};
    std::atomic<const char*> paused{nullptr};
    std::atomic<bool> reset_requested{false};
    std::atomic<uint64_t> revision{1};

    std::mutex view_mutex;
    Snapshot view;
    std::deque<Toast> toasts;

    std::mutex badge_mutex;
    std::unordered_map<std::string, std::optional<std::vector<char>>> badges;

    std::mutex unlock_mutex;
    std::condition_variable unlocks_changed;
    unsigned unlocks_in_flight = 0;
};

// Never destroyed: workers can outlive static destruction.
State& state() {
    static State* instance = new State;
    return *instance;
}

template <typename Change>
void change_view(Change change) {
    State& s = state();
    { std::lock_guard lock(s.view_mutex); change(s.view); }
    s.revision.fetch_add(1, std::memory_order_release);
}

void push_toast(Toast toast) {
    State& s = state();
    std::lock_guard lock(s.view_mutex);
    s.toasts.push_back(std::move(toast));
}

void set_status(Status status, std::string message = {}) {
    change_view([&](Snapshot& view) {
        view.status = status;
        view.message = std::move(message);
    });
}

std::string text(const char* value) { return value ? value : ""; }

Achievement describe(const rc_client_achievement_t& source) {
    Achievement result;
    result.id = source.id;
    result.title = text(source.title);
    result.description = text(source.description);
    result.points = source.points;
    result.unlocked = source.unlocked != RC_CLIENT_ACHIEVEMENT_UNLOCKED_NONE;
    if (!result.unlocked) result.progress = source.measured_progress;
    char url[256];
    if (rc_client_achievement_get_image_url(&source,
            result.unlocked ? RC_CLIENT_ACHIEVEMENT_STATE_UNLOCKED : RC_CLIENT_ACHIEVEMENT_STATE_ACTIVE,
            url, sizeof(url)) == RC_OK)
        result.badge_url = url;
    return result;
}

// client_mutex must be held. Rows keep their places after the first load, so a menu
// that is open does not jump when something is earned.
void refresh_achievements(bool reload) {
    State& s = state();
    std::vector<Achievement> current;
    rc_client_achievement_list_t* list = rc_client_create_achievement_list(s.client,
        RC_CLIENT_ACHIEVEMENT_CATEGORY_CORE, RC_CLIENT_ACHIEVEMENT_LIST_GROUPING_LOCK_STATE);
    if (!list) return;
    for (uint32_t b = 0; b < list->num_buckets; ++b) {
        for (uint32_t a = 0; a < list->buckets[b].num_achievements; ++a)
            current.push_back(describe(*list->buckets[b].achievements[a]));
    }
    rc_client_destroy_achievement_list(list);

    std::vector<Achievement> previous;
    { std::lock_guard lock(s.view_mutex); previous = s.view.achievements; }
    if (reload) {
        std::stable_partition(current.begin(), current.end(), [](const auto& a) { return a.unlocked; });
    } else {
        std::unordered_map<uint32_t, size_t> places;
        for (size_t i = 0; i < previous.size(); ++i) places[previous[i].id] = i;
        const auto place = [&](const Achievement& a) {
            const auto it = places.find(a.id);
            return it == places.end() ? previous.size() : it->second;
        };
        std::stable_sort(current.begin(), current.end(),
            [&](const auto& a, const auto& b) { return place(a) < place(b); });
        if (current == previous) return;
    }
    change_view([&](Snapshot& view) { view.achievements = std::move(current); });
}

// ---- Saved session ----

Session load_session(const std::filesystem::path& path) {
    std::ifstream file(path);
    if (!file) return {};
    const auto json = nlohmann::json::parse(file, nullptr, false);
    if (!json.is_object()) return {};
    const auto read = [&](const char* key) {
        const auto it = json.find(key);
        return it != json.end() && it->is_string() ? it->get<std::string>() : std::string{};
    };
    Session session{read("username"), read("token")};
    return session.user.empty() || session.token.empty() ? Session{} : session;
}

// The token signs in as the player. Nobody else may read the file at any moment, so
// it is created private instead of being restricted afterwards. On Windows the
// profile folder's own permissions do this.
bool write_private(const std::filesystem::path& path, const std::string& content) {
#if defined(_WIN32)
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file << content;
    file.close();
    return bool(file);
#else
    const int file = open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    if (file < 0) return false;
    size_t done = 0;
    while (done < content.size()) {
        const ssize_t count = write(file, content.data() + done, content.size() - done);
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) break;
        done += size_t(count);
    }
    return close(file) == 0 && done == content.size();
#endif
}

void save_session(const std::filesystem::path& path, const Session& session) {
    std::error_code error;
    std::filesystem::create_directories(path.parent_path(), error);
    auto temporary = path;
    temporary += ".tmp";
    std::filesystem::remove(temporary, error);
    std::string problem;
    const std::string content =
        nlohmann::json{{"username", session.user}, {"token", session.token}}.dump(2) + '\n';
    if (!write_private(temporary, content)) problem = "could not write the file";
    if (problem.empty() && lambo::file::atomic_replace(temporary, path, problem)) return;
    std::filesystem::remove(temporary, error);
    LAMBO_LOG_WARN("achievements", "sign-in was not saved: %s\n", problem.c_str());
}

void forget_session() {
    State& s = state();
    s.session = {};
    std::error_code error;
    std::filesystem::remove(s.options.session_file, error);
    if (error) LAMBO_LOG_WARN("achievements", "could not delete the saved sign-in: %s\n", error.message().c_str());
}

// ---- Client callbacks ----

uint32_t read_memory(uint32_t address, uint8_t* buffer, uint32_t size, rc_client_t*) {
    if (address >= rdram_size || size > rdram_size - address) return 0;
    // Achievement addresses are offsets into RDRAM held as little-endian words, which
    // is how the runtime stores it. The bytes are therefore copied as they are, without
    // the ^3 the rest of the port needs. docs/achievements.md has the evidence.
    const uint8_t* rdram = state().rdram.load(std::memory_order_acquire);
    // Before the game starts, report valid but zeroed memory. The client disables
    // every achievement whose address cannot be read when the set loads.
    if (rdram) std::memcpy(buffer, rdram + address, size);
    else std::memset(buffer, 0, size);
    return size;
}

// Whether a form field is present with exactly this value.
bool has_field(std::string_view form, std::string_view field) {
    while (!form.empty()) {
        const size_t end = form.find('&');
        if (form.substr(0, end) == field) return true;
        if (end == std::string_view::npos) break;
        form.remove_prefix(end + 1);
    }
    return false;
}

void server_call(const rc_api_request_t* source, rc_client_server_callback_t callback, void* callback_data, rc_client_t*) {
    State& s = state();
    http::Request request{text(source->url), text(source->post_data), text(source->content_type), s.options.user_agent};
    const bool unlock = has_field(request.post_data, "r=awardachievement");
    if (unlock) {
        std::lock_guard lock(s.unlock_mutex);
        ++s.unlocks_in_flight;
    }
    s.api.post([&s, request = std::move(request), callback, callback_data, unlock] {
        http::Response response;
        // RetroAchievements accepts ports in casual mode only. The client is already
        // set to casual; this keeps a later mistake from reaching the server.
        const bool hardcore = has_field(request.post_data, "h=1");
        if (hardcore) response.error = "Hardcore mode is not supported";
        else response = s.options.transport(request);
        rc_api_server_response_t result{};
        const std::string& body = response.status ? response.body : response.error;
        result.body = body.c_str();
        result.body_length = body.size();
        result.http_status_code = response.status ? response.status
            : hardcore ? RC_API_SERVER_RESPONSE_CLIENT_ERROR : RC_API_SERVER_RESPONSE_RETRYABLE_CLIENT_ERROR;
        {
            std::lock_guard lock(s.client_mutex);
            callback(&result, callback_data);
        }
        if (unlock) {
            { std::lock_guard lock(s.unlock_mutex); --s.unlocks_in_flight; }
            s.unlocks_changed.notify_all();
        }
    });
}

void on_event(const rc_client_event_t* event, rc_client_t* client) {
    switch (event->type) {
    case RC_CLIENT_EVENT_ACHIEVEMENT_TRIGGERED: {
        const Achievement earned = describe(*event->achievement);
        LAMBO_LOG_INFO("achievements", "unlocked %u: %s\n", earned.id, earned.title.c_str());
        push_toast({"Achievement unlocked", earned.title,
                    earned.description + (earned.points ? " (" + std::to_string(earned.points) + " points)" : ""),
                    earned.badge_url, true});
        refresh_achievements(false);
        break;
    }
    case RC_CLIENT_EVENT_GAME_COMPLETED: {
        const rc_client_game_t* game = rc_client_get_game_info(client);
        char url[256] = "";
        if (game && rc_client_game_get_image_url(game, url, sizeof(url)) != RC_OK) url[0] = 0;
        push_toast({"Set complete", game ? text(game->title) : "", "You have earned every achievement.", url, true});
        break;
    }
    case RC_CLIENT_EVENT_DISCONNECTED:
        push_toast({"RetroAchievements", "Connection lost",
                    "Your unlock has not been saved yet. Keep the game open until it reconnects.", {}});
        break;
    case RC_CLIENT_EVENT_RECONNECTED:
        push_toast({"RetroAchievements", "Connected again", "Your unlocks have been saved.", {}});
        break;
    case RC_CLIENT_EVENT_SERVER_ERROR:
        LAMBO_LOG_WARN("achievements", "%s failed: %s\n", text(event->server_error->api).c_str(),
                       text(event->server_error->error_message).c_str());
        push_toast({"RetroAchievements", "Something was not saved", text(event->server_error->error_message), {}});
        break;
    default:
        break;  // Leaderboards need hardcore mode. The rest are optional on-screen hints.
    }
}

void go_offline(const char* message) {
    State& s = state();
    LAMBO_LOG_WARN("achievements", "offline: %s\n", text(message).c_str());
    s.next_reconnect = Clock::now() + reconnect_interval;
    set_status(Status::Offline, text(message));
    if (!std::exchange(s.offline_announced, true))
        push_toast({"RetroAchievements", "Not connected",
                    "Achievements cannot be earned until the game connects. It will keep trying.", {}});
}

void* tag(uint32_t generation) { return reinterpret_cast<void*>(uintptr_t(generation)); }

void on_game_loaded(int result, const char* message, rc_client_t* client, void* generation) {
    State& s = state();
    if (generation != tag(s.generation)) return;
    if (result == RC_NO_GAME_LOADED) {
        set_status(Status::NoSet, "RetroAchievements has no achievements for this game.");
        return;
    }
    if (result != RC_OK) { go_offline(message); return; }
    const rc_client_game_t* game = rc_client_get_game_info(client);
    refresh_achievements(true);
    s.offline_announced = false;
    size_t total = 0, unlocked = 0;
    change_view([&](Snapshot& view) {
        total = view.achievements.size();
        view.status = total ? Status::Ready : Status::NoSet;
        view.message = total ? "" : "RetroAchievements has no achievements for this game yet.";
        view.game = game ? text(game->title) : "";
        unlocked = std::count_if(view.achievements.begin(), view.achievements.end(), [](const auto& a) { return a.unlocked; });
    });
    if (total == 0) return;
    LAMBO_LOG_INFO("achievements", "game %u loaded, %zu of %zu unlocked, casual mode\n",
                   game ? game->id : 0, unlocked, total);
    push_toast({"RetroAchievements", "Signed in as " + s.session.user,
                std::to_string(unlocked) + " of " + std::to_string(total) + " achievements earned", {}});
}

void on_signed_in(int result, const char* message, rc_client_t* client, void* generation) {
    State& s = state();
    if (generation != tag(s.generation)) return;
    if (result != RC_OK) {
        const bool rejected = result == RC_INVALID_CREDENTIALS || result == RC_EXPIRED_TOKEN || result == RC_ACCESS_DENIED;
        if (!s.session.token.empty() && !rejected) { go_offline(message); return; }
        if (rejected) forget_session();
        LAMBO_LOG_WARN("achievements", "sign-in failed (%d)\n", result);
        set_status(Status::SignedOut, message ? message : "Sign-in failed.");
        return;
    }
    const rc_client_user_t* user = rc_client_get_user_info(client);
    s.session = {text(user->username), text(user->token)};
    save_session(s.options.session_file, s.session);
    change_view([&](Snapshot& view) { view.user = text(user->display_name); });
    rc_client_begin_load_game(client, rom_md5, on_game_loaded, tag(s.generation));
}

// client_mutex must be held. Replaces any earlier sign-in, finished or not. Do not use
// rc_client_abort_async for that: when the aborted response arrives, the client logs
// out whoever is signed in by then. The generation tag drops the old callbacks instead.
void start_sign_in(const std::string& password) {
    State& s = state();
    ++s.generation;
    rc_client_logout(s.client);
    set_status(Status::Connecting);
    if (s.session.token.empty())
        rc_client_begin_login_with_password(s.client, s.session.user.c_str(), password.c_str(), on_signed_in, tag(s.generation));
    else
        rc_client_begin_login_with_token(s.client, s.session.user.c_str(), s.session.token.c_str(), on_signed_in, tag(s.generation));
}

void on_client_log(const char* message, const rc_client_t*) {
    LAMBO_LOG_INFO("achievements", "%s\n", message);
}
} // namespace

void initialize(Options options) {
    State& s = state();
    std::lock_guard lock(s.client_mutex);
    if (s.client || !options.transport) return;
    s.options = std::move(options);
    s.client = rc_client_create(read_memory, server_call);
    if (!s.client) return;
    char clause[64];
    rc_client_get_user_agent_clause(s.client, clause, sizeof(clause));
    s.options.user_agent += std::string(" ") + clause;
    rc_client_set_hardcore_enabled(s.client, 0);
    rc_client_set_event_handler(s.client, on_event);
    rc_client_enable_logging(s.client, RC_CLIENT_LOG_LEVEL_WARN, on_client_log);
    if (!s.options.host.empty()) rc_client_set_host(s.client, s.options.host.c_str());
    s.session = load_session(s.options.session_file);
    if (s.session.token.empty()) { set_status(Status::SignedOut); return; }
    change_view([&](Snapshot& view) { view.user = s.session.user; });
    start_sign_in({});
}

void sign_in(const std::string& user, const std::string& password) {
    State& s = state();
    std::lock_guard lock(s.client_mutex);
    if (!s.client) return;
    if (user.empty() || password.empty()) {
        set_status(Status::SignedOut, "Enter your user name and password.");
        return;
    }
    s.session = {user, {}};
    start_sign_in(password);
}

void sign_out() {
    State& s = state();
    std::lock_guard lock(s.client_mutex);
    if (!s.client) return;
    ++s.generation;
    rc_client_logout(s.client);
    forget_session();
    s.offline_announced = false;
    change_view([](Snapshot& view) {
        const std::string paused = std::move(view.paused);
        view = {};
        view.status = Status::SignedOut;
        view.paused = paused;
    });
}

void retry() {
    State& s = state();
    std::lock_guard lock(s.client_mutex);
    if (s.client && !s.session.token.empty()) start_sign_in({});
}

uint64_t revision() { return state().revision.load(std::memory_order_acquire); }

Snapshot snapshot() {
    State& s = state();
    std::lock_guard lock(s.view_mutex);
    return s.view;
}

std::optional<Toast> take_toast() {
    State& s = state();
    std::lock_guard lock(s.view_mutex);
    if (s.toasts.empty()) return {};
    auto next = std::find_if(s.toasts.begin(), s.toasts.end(), [](const Toast& toast) { return toast.earned; });
    if (next == s.toasts.end()) next = s.toasts.begin();
    Toast toast = std::move(*next);
    s.toasts.erase(next);
    return toast;
}

bool earned_toast_waiting() {
    State& s = state();
    std::lock_guard lock(s.view_mutex);
    return std::any_of(s.toasts.begin(), s.toasts.end(), [](const Toast& toast) { return toast.earned; });
}

std::optional<std::vector<char>> badge(const std::string& url) {
    State& s = state();
    if (!s.options.transport) return std::vector<char>{};
    std::lock_guard lock(s.badge_mutex);
    const auto [it, first] = s.badges.try_emplace(url);
    if (first) {
        s.images.post([&s, url] {
            const http::Response response = s.options.transport({url, {}, {}, s.options.user_agent});
            std::vector<char> bytes;
            // Only a PNG may reach the image decoder.
            if (response.status == 200 && response.body.starts_with("\x89PNG\r\n\x1a\n"))
                bytes.assign(response.body.begin(), response.body.end());
            else
                LAMBO_LOG_WARN("achievements", "a badge could not be downloaded (status %d)\n", response.status);
            std::lock_guard badge_lock(s.badge_mutex);
            s.badges[url] = std::move(bytes);
        });
    }
    return it->second;
}

void vi_frame(const uint8_t* rdram, bool game_started) {
    State& s = state();
    s.rdram.store(rdram, std::memory_order_release);
    const std::unique_lock lock(s.client_mutex, std::try_to_lock);
    if (!lock || !s.client) return;
    const char* paused = s.paused.load(std::memory_order_acquire);
    const bool resumed = s.was_paused && !paused;
    if (bool(paused) != s.was_paused) {
        s.was_paused = paused != nullptr;
        change_view([&](Snapshot& view) { view.paused = text(paused); });
    }
    if (s.reset_requested.exchange(false, std::memory_order_acq_rel) || resumed) rc_client_reset(s.client);
    // Idle keeps the session and delayed retries going without checking memory.
    if (rdram && game_started && !paused) rc_client_do_frame(s.client);
    else rc_client_idle(s.client);
    if (++s.frames % progress_poll_frames) return;
    if (rc_client_is_game_loaded(s.client)) refresh_achievements(false);
    if (Clock::now() < s.next_reconnect) return;
    bool offline;
    { std::lock_guard view_lock(s.view_mutex); offline = s.view.status == Status::Offline; }
    if (offline) start_sign_in({});
}

void set_paused(const char* reason) { state().paused.store(reason, std::memory_order_release); }
void request_progress_reset() { state().reset_requested.store(true, std::memory_order_release); }

bool flush(std::chrono::milliseconds deadline) {
    State& s = state();
    std::unique_lock lock(s.unlock_mutex);
    return s.unlocks_changed.wait_for(lock, deadline, [&s] { return s.unlocks_in_flight == 0; });
}

} // namespace lambo::achievements
