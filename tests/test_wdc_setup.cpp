#include "lambo_wdc.h"
#include "lambo_wdc_track.h"
#include "lambo_log.h"
#include "recomp.h"

#define XXH_INLINE_ALL
#include "xxHash/xxhash.h"

#include <cstdlib>
#include <fstream>
#include <iostream>
#include <vector>

extern "C" void func_8004CCB4(uint8_t*, recomp_context*) {}
volatile int g_log_threshold = -1;
void lambo_log_write(LamboLogLevel, const char*, const char*, ...) {}

namespace {
struct Span { int kind, row; uint32_t address, size; uint64_t hash; };
constexpr Span baseline[]{
#include "lambo_wdc_baseline.inc"
};

// Smallest structurally valid catalog in the old profile-root format.
bool write_legacy_cache(const std::filesystem::path& path) {
    auto catalog = std::make_unique<lambo::wdc::Catalog>();
    for (auto& course : *catalog) {
        course.title[0] = 'A';
        for (size_t offset = 23; offset < course.grid.size(); offset += 28) course.grid[offset] = 36;
    }
    constexpr char header[] = {'L', 'A', 'W', 'D', 'C', 1, 0, 0, 0};
    XXH128_canonical_t hash;
    XXH128_canonicalFromHash(&hash, XXH3_128bits_withSeed(catalog.get(), sizeof(*catalog), 0));
    std::ofstream out(path, std::ios::binary);
    out.write(header, sizeof(header));
    out.write(reinterpret_cast<const char*>(&hash), sizeof(hash));
    out.write(reinterpret_cast<const char*>(catalog.get()), sizeof(*catalog));
    out.close();
    return bool(out);
}
}

int main(int argc, char** argv) {
    namespace fs = std::filesystem;
    using namespace lambo::wdc;
    const fs::path profile = argv[1];
    fs::create_directories(profile);
    auto check = [](bool condition, const char* message) {
        if (!condition) {
            std::cerr << message << '\n';
            std::exit(1);
        }
    };

    const auto legacy = profile / cache_filename;
    const auto cache = profile / "mod_config" / "wdc" / cache_filename;
    fs::remove(legacy);
    fs::remove(cache);
    check(read_profile(profile).state == State::Missing, "empty profile offers import");
    { std::ofstream out(legacy, std::ios::binary); out << "invalid"; }
    check(read_profile(profile).state == State::Invalid && fs::exists(legacy) && !fs::exists(cache),
          "a damaged legacy file stays in place");
    check(write_legacy_cache(legacy), "write the old profile format");
    check(read_profile(profile).state == State::Disabled && !fs::exists(legacy) && fs::exists(cache),
          "a valid cache moves to mod storage with its selection intact");
    check(set_enabled(profile, true).empty(), "enable a migrated cache without the ROM");
    check(write_legacy_cache(legacy), "write a second old profile file");
    check(read_profile(profile).state == State::Enabled && fs::exists(legacy),
          "the current cache takes precedence over the old profile file");
    fs::remove(legacy);
    fs::remove(cache);
    check(!set_enabled(profile, true).empty(), "missing catalog cannot be enabled");
    check(!prepare(profile, profile / "missing.z64").empty(), "missing ROM is reported");
    const auto wrong = profile / "wrong.z64";
    { std::ofstream out(wrong, std::ios::binary); out << "invalid"; }
    check(!prepare(profile, wrong).empty(), "wrong ROM is rejected");
    check(read_profile(profile).state == State::Missing, "failed imports leave stock selected");
    std::vector<uint8_t> stock(8 * 1024 * 1024);
    check(!apply_course(stock.data(), Course{}), "unknown stock context fails closed");

    if (argc < 3) return 0;
    const auto donor = fs::path(argv[2]);
    auto error = prepare(profile, donor, [](unsigned count) { return count < 3; });
    check(!error.empty() && read_profile(profile).state == State::Missing,
          "cancelled preparation publishes nothing");
    unsigned completed = 0;
    error = prepare(profile, donor, [&completed](unsigned count) { completed = count; return true; });
    if (!error.empty()) std::cerr << error << '\n';
    check(error.empty() && completed == course_count, "retry prepares the entire catalog");
    auto result = read_profile(profile);
    check(result.state == State::Enabled && result.catalog, "setup enables a ready catalog");
    check(std::string_view(result.catalog->front().title.data()) == "HAWAII A", "first course");
    check(std::string_view(result.catalog->back().title.data()) == "BLACK FOREST BR", "last course");
    check(set_enabled(profile, false).empty(), "disable saves successfully");
    check(read_profile(profile).state == State::Disabled, "disable persists");
    check(set_enabled(profile, true).empty(), "cached catalog can enable without the ROM");
    check(!prepare(profile, wrong).empty() && read_profile(profile).state == State::Enabled,
          "a failed replacement preserves the existing catalog");
    { std::ofstream out(cache, std::ios::binary | std::ios::app); out << 'x'; }
    check(read_profile(profile).state == State::Invalid, "a damaged cache returns to stock");
    check(prepare(profile, donor).empty(), "a damaged cache can be repaired");
    if (argc < 5) return 0;

    std::ifstream input(argv[3], std::ios::binary);
    check(bool(input.read(reinterpret_cast<char*>(stock.data()), stock.size())), "read stock RDRAM");
    auto live = stock;
    // Corrupt a byte at the far end of the vertex allocation, outside the
    // vertices WDC overwrites. The full stock guard must still reject it.
    live[((baseline[1].address - 0x80000000u) + baseline[1].size - 1) ^ 3u] ^= 1;
    const auto changed = live;
    check(!apply_course(live.data(), result.catalog->front()) && live == changed,
          "a full-span fingerprint mismatch makes no writes");
    live = stock;
    check(preview_course(live.data(), &result.catalog->front()), "recognized Circuit 1 map previews");
    check(preview_course(live.data(), nullptr) && live == stock, "stock map restored byte-for-byte");
    std::ofstream output(argv[4]);
    for (const auto& course : *result.catalog) {
        live = stock;
        check(apply_course(live.data(), course), "a verified stock layout accepts the course");
        uint64_t hash = 0xcbf29ce484222325ULL;
        for (const auto& span : baseline) {
            for (unsigned i = 0; i < span.size; ++i) {
                const auto value = live[((span.address - 0x80000000u) + i) ^ 3u];
                hash = (hash ^ value) * 0x100000001b3ULL;
            }
        }
        output << course.title.data() << '\t' << std::hex << hash << '\n';
    }
    check(bool(output), "write applied track hashes");
    return 0;
}
