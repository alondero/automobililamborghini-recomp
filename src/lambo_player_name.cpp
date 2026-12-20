#include "lambo_player_name.h"
#include "lambo_settings_revision.h"

#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <optional>
#include <string>

#include "json/json.hpp"
#include "lambo_config.h"
#include "lambo_log.h"
#include "lambo_paths.h"
#include "recomp.h"

namespace {

// Verified against the ROM's name editor (func_8003CD84 setup and the append /
// delete helpers at 0x8003F3C0-0x8003F4E8). Driver indices are one-based and
// each name occupies 13 bytes: up to 12 keyboard characters plus a NUL.
constexpr uint32_t kCurrentDriverAddr = 0x800CE6A6u;
constexpr uint32_t kDriverNamesBase = 0x800A4819u;
constexpr int kPlayerOne = 1;
constexpr int kNameStride = 13;
constexpr int kMaxNameLength = 12;
constexpr const char* kPlayerConfigFile = "player.json";

gpr name_addr(int driver) {
    return (gpr)(int32_t)(kDriverNamesBase + uint32_t(driver * kNameStride));
}

bool valid_name(const std::string& name) {
    if (name.empty() || name.size() > kMaxNameLength) return false;
    for (unsigned char ch : name) {
        if (ch != ' ' && (ch < 'A' || ch > 'Z')) return false;
    }
    return true;
}

// Normalise free input to the ROM keyboard vocabulary: surrounding whitespace
// trimmed, lowercase uppercased. Internal runs of whitespace collapse to a
// single space so gamepad/keyboard entry agree.
std::string normalize_input(const std::string& name) {
    size_t begin = 0;
    while (begin < name.size() && std::isspace((unsigned char)name[begin])) ++begin;
    size_t end = name.size();
    while (end > begin && std::isspace((unsigned char)name[end - 1])) --end;
    std::string result;
    result.reserve(end - begin);
    bool pending_space = false;
    for (size_t i = begin; i < end; ++i) {
        char ch = name[i];
        if (std::isspace((unsigned char)ch)) {
            pending_space = true;
            continue;
        }
        if (pending_space && !result.empty()) result.push_back(' ');
        pending_space = false;
        if (ch >= 'a' && ch <= 'z') ch = static_cast<char>(ch - 'a' + 'A');
        result.push_back(ch);
    }
    return result;
}

// player.json is touched from both the UI thread (options page) and the guest
// CPU thread (name-editor hooks), so every file access takes this.
std::mutex g_player_file_mutex;
std::string g_cached_name;
bool g_name_loaded = false;

std::filesystem::path player_config_path() {
    if (const char* path = lambo::paths::profile_environment("LAMBO_PLAYER_CONFIG")) {
        return std::filesystem::path{path};
    }
    return lambo::config::app_config_dir() / kPlayerConfigFile;
}

std::string read_saved_name_file() {
    const std::filesystem::path path = player_config_path();
    std::ifstream in{path};
    if (!in.good()) return {};
    try {
        nlohmann::json json;
        in >> json;
        const auto field = json.find("name");
        if (field == json.end() || !field->is_string()) return {};
        // player.json can be hand-edited outside the ROM's uppercase-only
        // keyboard, so it goes through the same normalisation as typed input.
        const std::string name = normalize_input(field->get<std::string>());
        return valid_name(name) ? name : std::string{};
    } catch (const nlohmann::json::exception& e) {
        LAMBO_LOG_WARN("name", "%s unparseable (%s); keeping ROM default\n",
                  path.string().c_str(), e.what());
        return {};
    }
}

// The presentation thread asks for the current name while refreshing the
// settings model. Keep that path entirely in memory: player.json is loaded
// once and is invalidated only by an explicit reload or a successful write.
std::string load_saved_name() {
    std::lock_guard<std::mutex> lock(g_player_file_mutex);
    if (!g_name_loaded) {
        g_cached_name = read_saved_name_file();
        g_name_loaded = true;
        lambo::settings::changed();
    }
    return g_cached_name;
}

bool save_name(const std::string& name) {
    std::lock_guard<std::mutex> lock(g_player_file_mutex);
    const std::filesystem::path path = player_config_path();
    const std::filesystem::path tmp = path.string() + ".tmp";
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);

    std::ofstream out{tmp};
    if (!out.good()) {
        LAMBO_LOG_ERROR("name", "cannot write %s\n", tmp.string().c_str());
        return false;
    }
    out << nlohmann::json{{"name", name}}.dump(4) << '\n';
    out.flush();
    if (!out.good()) {
        LAMBO_LOG_ERROR("name", "write to %s failed\n", tmp.string().c_str());
        return false;
    }
    out.close();

    std::filesystem::rename(tmp, path, ec);
#if defined(_WIN32)
    if (ec) {
        ec.clear();
        std::filesystem::remove(path, ec);
        ec.clear();
        std::filesystem::rename(tmp, path, ec);
    }
#endif
    if (ec) {
        LAMBO_LOG_ERROR("name", "cannot publish %s\n", path.string().c_str());
        return false;
    }
    g_cached_name = name;
    g_name_loaded = true;
    lambo::settings::changed();
    return true;
}

int current_driver(uint8_t* rdram) {
    return (int16_t)MEM_H(0, (gpr)(int32_t)kCurrentDriverAddr);
}

void clear_saved_name_file() {
    std::lock_guard<std::mutex> lock(g_player_file_mutex);
    const std::filesystem::path path = player_config_path();
    std::error_code ec;
    std::filesystem::remove(path, ec);
    g_cached_name.clear();
    g_name_loaded = true;
    lambo::settings::changed();
}

} // namespace

namespace lambo {
namespace player {

std::string saved_name() {
    return load_saved_name();
}

std::optional<std::string> normalize_saved_name(const std::string& name) {
    const std::string normalized = normalize_input(name);
    if (!valid_name(normalized)) return std::nullopt;
    return normalized;
}

bool set_saved_name(const std::string& name) {
    const std::optional<std::string> normalized = normalize_saved_name(name);
    if (!normalized) return false;
    return save_name(*normalized);
}

void clear_saved_name() {
    clear_saved_name_file();
}

void reload_saved_name() {
    std::lock_guard<std::mutex> lock(g_player_file_mutex);
    g_cached_name = read_saved_name_file();
    g_name_loaded = true;
    lambo::settings::changed();
}

} // namespace player
} // namespace lambo

extern "C" void lambo_player_name_seed(uint8_t* rdram) {
    if (current_driver(rdram) != kPlayerOne) return;

    lambo_player_name_restore_for_record(rdram, 0);
}

extern "C" void lambo_player_name_restore_for_record(uint8_t* rdram, int player_index) {
    // Record writers use zero-based player indices, independently of the name
    // editor's current-driver selector (which may never have been initialized).
    if (player_index != 0) return;

    const std::string saved = load_saved_name();
    if (!valid_name(saved)) return;

    const gpr dst = name_addr(kPlayerOne);
    for (int i = 0; i < kNameStride; ++i) {
        MEM_B(i, dst) = i < (int)saved.size() ? saved[(size_t)i] : 0;
    }
    LAMBO_LOG_INFO("name", "restored player name for record: %s\n", saved.c_str());
}

extern "C" void lambo_player_name_save(uint8_t* rdram) {
    if (current_driver(rdram) != kPlayerOne) return;

    const gpr src = name_addr(kPlayerOne);
    std::string name;
    for (int i = 0; i < kMaxNameLength; ++i) {
        const unsigned char ch = MEM_BU(i, src);
        if (ch == 0) break;
        name.push_back((char)ch);
    }
    if (!valid_name(name)) return;

    save_name(name);
    LAMBO_LOG_INFO("name", "saved player name: %s\n", name.c_str());
}
