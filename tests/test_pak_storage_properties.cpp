// Random operation sequences against the real Controller Pak writer. The writer
// combines a debounce, flush, shutdown and write failures on one thread per port,
// so hand-picked sequences miss interleavings that lose a player's save.
//
// Properties checked after every published image or completed flush:
//  - an image reaches only the file of the port that wrote it;
//  - an image never contains a partly written block;
//  - a published image is never older than the one before it;
//  - a flush reports failure while any port's newest image is unpublished;
//  - once the disk works again, a flush publishes the newest image of every port.
//
// Usage: lambo_pak_storage_property_tests [first seed] [seed count]

#include "lambo_pak_storage.h"

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <mutex>
#include <random>
#include <string>
#include <thread>

namespace {

constexpr unsigned kPorts = 4;
constexpr unsigned kBlock = 32;
constexpr unsigned kBlocks = LAMBO_PAK_SIZE / kBlock;
using Image = std::array<uint8_t, LAMBO_PAK_SIZE>;

std::atomic<int> failures{0};
unsigned current_seed;
std::mutex disk_mutex;
std::map<std::string, Image> disk;       // guarded by disk_mutex
std::map<std::string, uint32_t> newest;  // guarded by disk_mutex
std::atomic<int> failing_writes{0};

void expect(bool condition, const char* message) {
    if (condition) return;
    std::fprintf(stderr, "FAIL seed %u: %s\n", current_seed, message);
    failures++;
}

// Every word of a block holds the port and a version that only increases.
uint32_t stamp(unsigned port, uint32_t version) { return (port + 1) << 28 | version; }

uint32_t block_stamp(const uint8_t* block) {
    uint32_t value;
    std::memcpy(&value, block, sizeof value);
    return value;
}

LamboPakIoResult fake_write(const char* path, const uint8_t image[LAMBO_PAK_SIZE]) {
    LamboPakIoResult result{};
    int remaining = failing_writes.load();
    while (remaining > 0 && !failing_writes.compare_exchange_weak(remaining, remaining - 1)) {}
    if (remaining > 0) {
        std::snprintf(result.error, sizeof result.error, "injected failure");
        return result;
    }
    std::lock_guard lock(disk_mutex);
    uint32_t version = 0;
    for (unsigned block = 0; block < kBlocks; ++block) {
        const uint8_t* bytes = image + block * kBlock;
        const uint32_t value = block_stamp(bytes);
        for (unsigned word = 1; word < kBlock / 4; ++word)
            expect(block_stamp(bytes + word * 4) == value, "published a partly written block");
        if (value == 0) continue;
        const std::string port = ".p" + std::to_string(value >> 28) + ".";
        expect(std::string(path).find(port) != std::string::npos, "published to another port's file");
        version = std::max(version, value & 0x0fffffffu);
    }
    expect(version >= newest[path], "published an older image over a newer one");
    newest[path] = version;
    std::memcpy(disk[path].data(), image, LAMBO_PAK_SIZE);
    result.ok = 1;
    return result;
}

struct Model {
    std::array<Image, kPorts> live{};
    std::array<bool, kPorts> written{};
    uint32_t version = 0;

    void save(unsigned port, unsigned block) {
        std::array<uint8_t, kBlock> bytes{};
        const uint32_t value = stamp(port, ++version);
        for (unsigned word = 0; word < kBlock / 4; ++word)
            std::memcpy(bytes.data() + word * 4, &value, sizeof value);
        lambo_pak_storage_write_block_channel(port, live[port].data(), block * kBlock, bytes.data(), kBlock);
        lambo_pak_storage_schedule_save_channel(port, live[port].data());
        written[port] = true;
    }

    bool on_disk() const {
        std::lock_guard lock(disk_mutex);
        for (unsigned port = 0; port < kPorts; ++port) {
            if (!written[port]) continue;
            const auto found = disk.find(lambo_pak_storage_path_for_channel(port));
            if (found == disk.end() || found->second != live[port]) return false;
        }
        return true;
    }
};

void configure(unsigned generation) {
    const std::string path = "property_" + std::to_string(generation) + ".p1.mpk";
    lambo_pak_storage_configure_ports(path.c_str(), nullptr);
}

void random_sequence(unsigned seed) {
    current_seed = seed;
    std::mt19937 random(seed);
    const auto below = [&random](unsigned limit) { return random() % limit; };
    Model model;
    unsigned generation = 0;
    {
        std::lock_guard lock(disk_mutex);
        disk.clear();
        newest.clear();
    }
    configure(generation);
    for (unsigned step = 0; step < 60; ++step) {
        const unsigned action = below(100);
        if (action < 70) {
            const unsigned port = below(kPorts);
            for (unsigned burst = 1 + below(8); burst > 0; --burst) model.save(port, below(kBlocks));
        } else if (action < 80) {
            failing_writes = static_cast<int>(1 + below(3));
        } else if (action < 95) {
            const bool ok = lambo_pak_storage_flush().ok;
            expect(!ok || model.on_disk(), "a flush reported success with a save unpublished");
        } else {
            // Reconfiguration flushes to the old files, then starts new ones.
            failing_writes = 0;
            lambo_pak_storage_shutdown();
            expect(model.on_disk(), "shutdown lost a save");
            configure(++generation);
            model.written = {};
        }
    }
    failing_writes = 0;
    expect(lambo_pak_storage_flush().ok, "a flush still fails after the disk recovered");
    expect(model.on_disk(), "a save was lost after a failed write");
    lambo_pak_storage_shutdown();
}

// The debounce path, without a flush to hurry it.
void debounced_save() {
    current_seed = 0;
    Model model;
    configure(1000);
    for (unsigned block = 0; block < 64; ++block) model.save(block % kPorts, block);
    for (unsigned attempt = 0; attempt < 400 && !model.on_disk(); ++attempt)
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    expect(model.on_disk(), "the debounced worker did not publish the final image");
    lambo_pak_storage_shutdown();
}

// The game thread keeps saving while another thread flushes.
void concurrent_flush() {
    current_seed = 0;
    Model model;
    configure(1001);
    std::atomic_bool done{false};
    std::thread game([&] {
        for (unsigned save = 0; save < 4000; ++save) model.save(save % kPorts, save % kBlocks);
        done = true;
    });
    while (!done) (void)lambo_pak_storage_flush();
    game.join();
    expect(lambo_pak_storage_flush().ok && model.on_disk(), "a save was lost to a concurrent flush");
    lambo_pak_storage_shutdown();
}

} // namespace

int main(int argc, char** argv) {
    const unsigned first = argc > 1 ? static_cast<unsigned>(std::strtoul(argv[1], nullptr, 10)) : 1;
    const unsigned count = argc > 2 ? static_cast<unsigned>(std::strtoul(argv[2], nullptr, 10)) : 300;
    lambo_pak_storage_set_write_hook(fake_write);
    for (unsigned seed = first; seed < first + count && failures == 0; ++seed) random_sequence(seed);
    if (failures == 0) debounced_save();
    if (failures == 0) concurrent_flush();
    if (failures == 0) std::printf("PASS %u random Controller Pak sequences\n", count);
    return failures == 0 ? 0 : 1;
}
