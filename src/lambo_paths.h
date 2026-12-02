#ifndef LAMBO_PATHS_H
#define LAMBO_PATHS_H

#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#if defined(_WIN32)
#include <cwchar>
#endif

// One platform-aware authority for per-user application data. The public
// lambo::config::app_config_dir() forwards here for existing callers, while
// logging/crash reporting can use the state sibling without depending on the
// full graphics-config implementation.
//
// Portable mode keeps everything next to the game instead of in the platform
// user directory. An empty portable.txt next to the executable, the
// --portable flag, or the LAMBO_PORTABLE environment variable forces the
// executable directory. A portable.txt in the
// launch working directory is still honoured as a fallback so developer and
// test runs from a build tree keep working.
namespace lambo::paths {

namespace detail {

inline std::optional<std::filesystem::path>& executable_dir_slot() {
    static std::optional<std::filesystem::path> slot;
    return slot;
}

inline bool& portable_forced_slot() {
    static bool forced = false;
    return forced;
}

inline std::filesystem::path& data_dir_slot() {
    static std::filesystem::path dir;
    return dir;
}

inline bool env_portable_requested() {
    if (const char* value = std::getenv("LAMBO_PORTABLE");
        value != nullptr && value[0] != '\0') {
        std::string text{value};
        for (auto& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return !(text == "0" || text == "false" || text == "no" || text == "off");
    }
    return false;
}

inline std::optional<std::filesystem::path> env_recomp_data_dir() {
#if defined(_WIN32)
    if (const wchar_t* value = _wgetenv(L"RECOMPLAUNCHER_DATA");
        value != nullptr && value[0] != L'\0') {
        return std::filesystem::path{value};
    }
#else
    if (const char* value = std::getenv("RECOMPLAUNCHER_DATA");
        value != nullptr && value[0] != '\0') {
        const std::string_view utf8{value};
        return std::filesystem::path{std::u8string(utf8.begin(), utf8.end())};
    }
#endif
    return std::nullopt;
}

inline std::optional<std::filesystem::path> active_data_dir() {
    if (!detail::data_dir_slot().empty()) return detail::data_dir_slot();
    if (!detail::portable_forced_slot()) {
        if (auto env_dir = env_recomp_data_dir()) return env_dir;
    }
    return std::nullopt;
}

inline bool marker_in(const std::filesystem::path& dir) {
    std::error_code ec;
    return std::filesystem::exists(dir / "portable.txt", ec);
}

} // namespace detail

inline std::filesystem::path path_from_utf8(std::string_view path) {
    return std::filesystem::path{std::u8string(path.begin(), path.end())};
}

inline std::string path_to_utf8(const std::filesystem::path& path) {
    const auto text = path.u8string();
    return {text.begin(), text.end()};
}

inline void set_data_dir(std::filesystem::path dir) {
    detail::data_dir_slot() = std::move(dir);
}

// Individual file overrides are for the default/portable profile. A data
// directory selected by --data-dir or RECOMPLAUNCHER_DATA owns those files.
inline const char* profile_environment(const char* name) {
    return detail::active_data_dir().has_value() ? nullptr : std::getenv(name);
}

// Startup seam: main() records the executable directory before logging
// initialises (the log directory itself depends on portable resolution).
// Tests use this plus the forced flag to control resolution hermetically.
inline void set_executable_dir(const std::filesystem::path& dir) {
    detail::executable_dir_slot() = dir;
}
inline const std::optional<std::filesystem::path>& executable_dir() {
    return detail::executable_dir_slot();
}
inline void clear_executable_dir() { detail::executable_dir_slot().reset(); }
inline void set_portable_forced(bool forced) { detail::portable_forced_slot() = forced; }

// Directory selected by a portable.txt marker: the executable directory wins
// over the launch working directory. Empty when no marker is present.
inline std::optional<std::filesystem::path> portable_marker_dir() {
    const auto& exe = detail::executable_dir_slot();
    if (exe.has_value() && detail::marker_in(*exe)) return exe;
    std::error_code ec;
    if (std::filesystem::exists("portable.txt", ec)) {
        std::error_code cwd_ec;
        std::filesystem::path cwd = std::filesystem::current_path(cwd_ec);
        if (!cwd_ec) return cwd;
        return std::filesystem::path{"."};
    }
    return std::nullopt;
}

inline bool portable_mode() {
    if (detail::active_data_dir().has_value()) return false;
    if (detail::portable_forced_slot() || detail::env_portable_requested()) return true;
    return portable_marker_dir().has_value();
}

// Directory portable mode keeps files in: the marker that triggered it, or
// the executable directory (forced mode), falling back to the launch
// directory when the executable directory is unknown (tests).
inline std::filesystem::path portable_root() {
    const auto& exe = detail::executable_dir_slot();
    if (!detail::portable_forced_slot()) {
        if (const auto marker = portable_marker_dir()) return *marker;
    }
    if (exe.has_value()) return *exe;
    return std::filesystem::current_path();
}

// Short human-readable reason for the startup log line. Only meaningful when
// portable_mode() is true.
inline const char* portable_mode_source() {
    if (detail::portable_forced_slot()) return "--portable flag";
    if (detail::env_portable_requested()) return "LAMBO_PORTABLE";
    const auto& exe = detail::executable_dir_slot();
    if (exe.has_value() && detail::marker_in(*exe)) return "portable.txt next to executable";
    return "portable.txt in launch directory";
}

inline std::filesystem::path app_config_dir() {
    if (const auto data_dir = detail::active_data_dir()) return *data_dir;
    if (portable_mode()) return portable_root();
#if defined(_WIN32)
    if (const wchar_t* localappdata = _wgetenv(L"LOCALAPPDATA");
        localappdata != nullptr && localappdata[0] != L'\0')
        return std::filesystem::path{localappdata} / "LamborghiniRecomp";
#else
    // Runtime history such as logs belongs in the state hierarchy rather than
    // the config hierarchy, which users commonly synchronize as dotfiles.
    if (const char* xdg = std::getenv("XDG_CONFIG_HOME");
        xdg != nullptr && xdg[0] != '\0')
        return std::filesystem::path{xdg} / "LamborghiniRecomp";
    if (const char* home = std::getenv("HOME"); home != nullptr && home[0] != '\0')
        return std::filesystem::path{home} / ".config" / "LamborghiniRecomp";
#endif
    return std::filesystem::current_path();
}

inline std::filesystem::path app_state_dir() {
    if (const auto data_dir = detail::active_data_dir()) return *data_dir;
    if (portable_mode()) return portable_root();
#if defined(_WIN32)
    return app_config_dir();
#else
    if (const char* state = std::getenv("XDG_STATE_HOME");
        state != nullptr && state[0] != '\0')
        return std::filesystem::path{state} / "LamborghiniRecomp";
    if (const char* home = std::getenv("HOME"); home != nullptr && home[0] != '\0')
        return std::filesystem::path{home} / ".local" / "state" / "LamborghiniRecomp";
    return std::filesystem::current_path();
#endif
}

} // namespace lambo::paths

#endif // LAMBO_PATHS_H
