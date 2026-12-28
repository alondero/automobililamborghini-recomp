// SPDX-License-Identifier: GPL-3.0-or-later
// Finds, downloads and checks the HD texture pack published with this
// project's GitHub releases. Blocking; call fetch() from a worker thread.
#ifndef LAMBO_TEXTURE_PACK_H
#define LAMBO_TEXTURE_PACK_H

#include "lambo_http.h"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <stop_token>
#include <string>
#include <string_view>

namespace lambo::texture_pack {

inline constexpr char mod_id[] = "automobili-lamborghini-rt64-hd";
inline constexpr char file_name[] = "automobili-lamborghini-rt64-hd.rtz";
inline constexpr char releases_page[] =
    "https://github.com/alondero/automobililamborghini-recomp/releases";

struct Release {
    std::string tag;
    std::string url;
    std::uint64_t size = 0;
    std::string sha256;  // Lowercase hexadecimal.
};

// Reads GitHub's release list, newest first. Not every release carries the
// pack, so this returns the newest published one that does.
std::optional<Release> newest_release(std::string_view json);

// Empty when the file cannot be read or the stop is requested.
std::string file_sha256(const std::filesystem::path& path, std::stop_token stop = {});

enum class Outcome { Failed, Cancelled, UpToDate, Downloaded };
struct Result {
    Outcome outcome = Outcome::Failed;
    std::string error;  // For the player. Set when the outcome is Failed.
};
using Transport = std::function<http::Response(const http::Request&)>;
using Progress = std::function<void(std::uint64_t received, std::uint64_t total)>;

// Leaves a checked copy of the newest pack at `staging`, unless `installed` is
// already that pack. A checked copy from an earlier call is used again.
Result fetch(const std::filesystem::path& installed, const std::filesystem::path& staging,
             const std::string& user_agent, const Transport& transport, std::stop_token stop,
             const Progress& progress);

// An installed pack stays open during play, so a checked update waits beside
// it. apply_pending() moves it into place; call it before mods are scanned.
std::filesystem::path pending_path(const std::filesystem::path& installed);
void apply_pending(const std::filesystem::path& mods_directory);

} // namespace lambo::texture_pack

#endif
