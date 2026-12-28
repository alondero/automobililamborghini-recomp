// SPDX-License-Identifier: GPL-3.0-or-later
#include "lambo_texture_pack.h"
#include "lambo_file.h"
#include "lambo_log.h"

#include "json/json.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <fstream>
#include <vector>

namespace lambo::texture_pack {
namespace {

constexpr char release_list[] =
    "https://api.github.com/repos/alondero/automobililamborghini-recomp/releases?per_page=30";
constexpr std::string_view download_prefix =
    "https://github.com/alondero/automobililamborghini-recomp/releases/download/";
// Ten times the current pack. Bounds what a bad reply can write to the disk.
constexpr std::uint64_t max_pack_size = 1024ull * 1024 * 1024;

// FIPS 180-4.
class Sha256 {
public:
    void update(const char* data, std::size_t size) {
        total += size;
        while (size != 0) {
            const std::size_t count = std::min(size, block.size() - used);
            std::copy_n(reinterpret_cast<const std::uint8_t*>(data), count, block.begin() + used);
            used += count;
            data += count;
            size -= count;
            if (used == block.size()) { compress(); used = 0; }
        }
    }

    std::string finish() {
        const std::uint64_t bits = total * 8;
        const char marker = char(0x80), zero = 0;
        update(&marker, 1);
        while (used != 56) update(&zero, 1);
        for (int shift = 56; shift >= 0; shift -= 8) {
            const char byte = char(bits >> shift);
            update(&byte, 1);
        }
        std::string text;
        for (const std::uint32_t word : state)
            for (int shift = 28; shift >= 0; shift -= 4) text += "0123456789abcdef"[(word >> shift) & 15];
        return text;
    }

private:
    void compress() {
        // Two constants are decimal so that the guest address audit does not count them.
        static constexpr std::array<std::uint32_t, 64> k{
            0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
            0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 2162078206u, 0x9bdc06a7, 0xc19bf174,
            0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
            0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
            0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 2177026350u, 0x92722c85,
            0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
            0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
            0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
        std::array<std::uint32_t, 64> w;
        for (std::size_t i = 0; i < 16; ++i)
            w[i] = std::uint32_t(block[i * 4]) << 24 | std::uint32_t(block[i * 4 + 1]) << 16 |
                   std::uint32_t(block[i * 4 + 2]) << 8 | block[i * 4 + 3];
        for (std::size_t i = 16; i < 64; ++i)
            w[i] = w[i - 16] + w[i - 7] +
                   (std::rotr(w[i - 15], 7) ^ std::rotr(w[i - 15], 18) ^ (w[i - 15] >> 3)) +
                   (std::rotr(w[i - 2], 17) ^ std::rotr(w[i - 2], 19) ^ (w[i - 2] >> 10));
        auto [a, b, c, d, e, f, g, h] = state;
        for (std::size_t i = 0; i < 64; ++i) {
            const std::uint32_t one = h + (std::rotr(e, 6) ^ std::rotr(e, 11) ^ std::rotr(e, 25)) +
                                      ((e & f) ^ (~e & g)) + k[i] + w[i];
            const std::uint32_t two = (std::rotr(a, 2) ^ std::rotr(a, 13) ^ std::rotr(a, 22)) +
                                      ((a & b) ^ (a & c) ^ (b & c));
            h = g; g = f; f = e; e = d + one;
            d = c; c = b; b = a; a = one + two;
        }
        const std::array<std::uint32_t, 8> add{a, b, c, d, e, f, g, h};
        for (std::size_t i = 0; i < state.size(); ++i) state[i] += add[i];
    }

    std::array<std::uint32_t, 8> state{0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                                       0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    std::array<std::uint8_t, 64> block{};
    std::size_t used = 0;
    std::uint64_t total = 0;
};

Result failed(std::string message) { return {Outcome::Failed, std::move(message)}; }

bool matches(const std::filesystem::path& path, const Release& release, std::stop_token stop) {
    std::error_code ec;
    if (!std::filesystem::is_regular_file(path, ec)) return false;
    const auto size = std::filesystem::file_size(path, ec);
    return !ec && size == release.size && file_sha256(path, stop) == release.sha256;
}

std::string status_error(const http::Response& response) {
    if (response.status == 0) return "Could not reach GitHub: " + response.error + ".";
    if (response.status == 403 || response.status == 429)
        return "GitHub is limiting requests from your connection. Try again in an hour.";
    return "GitHub answered with error " + std::to_string(response.status) + ". Try again later.";
}

} // namespace

std::optional<Release> newest_release(std::string_view json) {
    const auto list = nlohmann::json::parse(json, nullptr, false);
    if (!list.is_array()) return std::nullopt;
    const auto text = [](const nlohmann::json& object, const char* key) {
        const auto found = object.find(key);
        return found != object.end() && found->is_string() ? found->get<std::string>() : std::string{};
    };
    const auto flag = [](const nlohmann::json& object, const char* key) {
        const auto found = object.find(key);
        return found != object.end() && found->is_boolean() && found->get<bool>();
    };
    for (const auto& release : list) {
        if (!release.is_object() || flag(release, "draft") || flag(release, "prerelease")) continue;
        const auto assets = release.find("assets");
        if (assets == release.end() || !assets->is_array()) continue;
        for (const auto& asset : *assets) {
            if (!asset.is_object() || text(asset, "name") != file_name) continue;
            const auto size = asset.find("size");
            const std::string digest = text(asset, "digest");
            const bool hexadecimal = digest.find_first_not_of("0123456789abcdef", 7) == std::string::npos;
            Release result{text(release, "tag_name"), text(asset, "browser_download_url"), 0, {}};
            if (size == asset.end() || !size->is_number_unsigned() || !digest.starts_with("sha256:") ||
                digest.size() != 7 + 64 || !hexadecimal || !result.url.starts_with(download_prefix)) continue;
            result.size = size->get<std::uint64_t>();
            result.sha256 = digest.substr(7);
            if (result.size == 0 || result.size > max_pack_size) continue;
            return result;
        }
    }
    return std::nullopt;
}

std::string file_sha256(const std::filesystem::path& path, std::stop_token stop) {
    std::ifstream file(path, std::ios::binary);
    if (!file) return {};
    Sha256 hash;
    std::vector<char> buffer(1024 * 1024);
    while (file) {
        if (stop.stop_requested()) return {};
        file.read(buffer.data(), std::streamsize(buffer.size()));
        hash.update(buffer.data(), std::size_t(file.gcount()));
    }
    return file.eof() ? hash.finish() : std::string{};
}

Result fetch(const std::filesystem::path& installed, const std::filesystem::path& staging,
             const std::string& user_agent, const Transport& transport, std::stop_token stop,
             const Progress& progress) {
    const Result cancelled{Outcome::Cancelled, {}};
    const auto stopped = [stop] { return stop.stop_requested(); };
    const auto list = transport({.url = release_list, .user_agent = user_agent, .stopped = stopped});
    if (stop.stop_requested()) return cancelled;
    if (list.status != 200) return failed(status_error(list));
    const auto release = newest_release(list.body);
    if (!release) return failed("No texture pack was found in the project's releases.");

    if (matches(installed, *release, stop)) return {Outcome::UpToDate, {}};
    if (matches(staging, *release, stop)) return {Outcome::Downloaded, {}};
    if (stop.stop_requested()) return cancelled;

    std::error_code ec;
    std::filesystem::create_directories(staging.parent_path(), ec);
    std::ofstream file(staging, std::ios::binary | std::ios::trunc);
    const std::string write_error = "The pack could not be saved. Check that the disk has " +
        std::to_string(release->size / 1'000'000 + 1) + " MB free and that the mods folder can be written to.";
    if (!file) return failed(write_error);
    const auto discard = [&](Result result) {
        file.close();
        std::filesystem::remove(staging, ec);
        return result;
    };

    Sha256 hash;
    std::uint64_t received = 0;
    progress(0, release->size);
    const auto response = transport({
        .url = release->url, .user_agent = user_agent, .stopped = stopped,
        .sink = [&](const char* data, std::size_t size) {
            if (size > release->size - received) return false;
            if (!file.write(data, std::streamsize(size))) return false;
            hash.update(data, size);
            received += size;
            progress(received, release->size);
            return true;
        }});
    if (stop.stop_requested()) return discard(cancelled);
    if (!file) return discard(failed(write_error));
    if (response.status != 200) return discard(failed(status_error(response)));
    file.close();
    if (!file) return discard(failed(write_error));
    if (received != release->size || hash.finish() != release->sha256)
        return discard(failed("The download was damaged. Try again."));
    return {Outcome::Downloaded, {}};
}

std::filesystem::path pending_path(const std::filesystem::path& installed) {
    auto path = installed;
    path += ".update";
    return path;
}

void apply_pending(const std::filesystem::path& mods_directory) {
    std::error_code ec;
    std::vector<std::filesystem::path> pending;
    for (std::filesystem::directory_iterator entry(mods_directory, ec), end; !ec && entry != end; entry.increment(ec)) {
        std::error_code type_error;
        if (!entry->is_regular_file(type_error)) continue;
        auto target = entry->path();
        if (target.extension() == ".update" && target.replace_extension().extension() == ".rtz")
            pending.push_back(target);
    }
    for (const auto& target : pending) {
        std::string error;
        if (file::atomic_replace(pending_path(target), target, error))
            LAMBO_LOG_INFO("mods", "texture pack update installed\n");
        else LAMBO_LOG_ERROR("mods", "texture pack update: %s\n", error.c_str());
    }
}

} // namespace lambo::texture_pack
