// Ghosts: src/lambo_pose.cpp and src/lambo_ghost.cpp, and the real guest code that decides
// which cars can touch each other. docs/ghosts-and-replay.md
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "lambo_ghost.h"
#include "lambo_log.h"
#include "recomp.h"

using namespace lambo;

namespace {
int failures = 0;
void check(bool condition, const std::string& message) {
    if (!condition) { std::fprintf(stderr, "FAIL %s\n", message.c_str()); ++failures; }
}

// A lap around a circle, at the line at both ends.
ghost::Ghost lap(int updates, int ticks = 0) {
    ghost::Ghost out;
    out.header = {{"circuit-3", true, false, 60}, 7, "COUNTACH", "ADAM", ticks ? ticks : (updates - 1) * 2, 30, "Original"};
    for (int i = 0; i < updates; ++i) {
        ghost::Sample sample;
        const double turn = 2 * 3.14159265358979 * i / (updates - 1);
        auto& pose = sample.pose;
        pose.real = {float(50000 * std::sin(turn)), float(120 + 3 * std::sin(9 * turn)), float(50000 * std::cos(turn)), 0, 1, 0, 0, 1, 0, 0, 1, 0, 1,
            float(std::sin(turn)), float(std::cos(turn)), 0.01f, std::sqrt(1 - 0.0001f), 0.75f, std::fmod(float(i) * 100 / float(updates - 1), 100.0f)};
        pose.whole[pose::Speed] = std::int16_t(200 + i % 40);
        pose.whole[pose::Sector] = std::int16_t(i / 3);
        pose.whole[pose::Wheels + 2] = std::int16_t(i * 73);
        sample.buttons = std::uint16_t(i % 50 < 10 ? 0x8000 : 0x2000);
        sample.stick_x = std::int8_t(i % 160 - 80);
        sample.stick_y = -3;
        out.samples.push_back(sample);
    }
    return out;
}

// A car in the game's memory with every byte different from its neighbour's: four wheels, and
// a brake lamp when it is on.
constexpr std::uint32_t kVehicles = 0x80910000u, kVehicleSize = 0x10C, kPartRecords = 0x80918000u, kPartBytes = 0x40;
void halfword(std::vector<std::uint8_t>& ram, std::uint32_t address, int value) {
    std::uint8_t* const rdram = ram.data();
    MEM_H(0, static_cast<gpr>(static_cast<std::int32_t>(address))) = static_cast<std::int16_t>(value);
}
void put_car(std::vector<std::uint8_t>& ram, int object, int first_part, int reflection, bool lamp, unsigned seed) {
    const std::uint32_t record = kVehicles + std::uint32_t(object) * kVehicleSize;
    std::uint8_t* const rdram = ram.data();
    const auto fill = [&](std::uint32_t address, std::uint32_t bytes) {
        for (std::uint32_t i = 0; i < bytes; i += 4) {
            const float value = float(int((seed = seed * 1103515245u + 12345u) >> 16) % 2000 - 1000) / 7;
            std::int32_t bits;
            std::memcpy(&bits, &value, 4);
            MEM_W(0, static_cast<gpr>(static_cast<std::int32_t>(address + i))) = bits;
        }
    };
    fill(record, kVehicleSize);
    halfword(ram, record, 8);              // a car
    halfword(ram, record + 2, first_part);
    halfword(ram, record + 0x5A, reflection);
    halfword(ram, record + 0x90, 0);       // the speed, as a word
    halfword(ram, record + 0x92, 120 + object);
    halfword(ram, record + 0xB6, 2);
    for (int part = first_part; part < first_part + 5; ++part) {
        fill(kPartRecords + std::uint32_t(part) * kPartBytes, kPartBytes);
        halfword(ram, kPartRecords + std::uint32_t(part) * kPartBytes + 2, part == first_part + (lamp ? 4 : 3) ? -1 : part + 1);
    }
    halfword(ram, kPartRecords + std::uint32_t(first_part + 4) * kPartBytes + 0x22, 200 + object); // the lamp's opacity
}
void in_game_memory() {
    std::vector<std::uint8_t> ram(0x930000);
    put_car(ram, 2, 10, 40, true, 1);
    put_car(ram, 3, 20, 41, true, 2);
    put_car(ram, 5, 30, 42, false, 3);
    pose::Pose first, second, dark;
    check(pose::read(ram.data(), 2, 1, first) && pose::read(ram.data(), 3, 2, second) && pose::read(ram.data(), 5, 0, dark), "cars can be read");
    check(first.whole[pose::Lamp] != 0 && dark.whole[pose::Lamp] == 0 && dark.whole[pose::Sector] == 0, "a lamp that is on, and one that is off");

    const auto before = ram;
    pose::begin_frame(ram.data());
    pose::write(ram.data(), 2, 1, first);
    pose::write(ram.data(), 5, 0, dark);
    check(ram == before, "a car put where it is changes no byte");

    pose::Pose back;
    pose::write(ram.data(), 3, 2, first);
    check(pose::read(ram.data(), 3, 2, back) && back == first, "another car takes the pose bit for bit");
    pose::write(ram.data(), 3, 2, second);
    check(ram == before, "and its own again, with nothing left behind");

    // The brake lamp of a car without one comes from the free parts.
    halfword(ram, 0x800A672Eu, 60);
    pose::begin_frame(ram.data());
    pose::write(ram.data(), 5, 0, first);
    check(pose::read(ram.data(), 5, 0, back) && back.whole[pose::Lamp] == first.whole[pose::Lamp], "a lamp is lit on a car that had none");

    ram = before;
    halfword(ram, kPartRecords + 21 * kPartBytes + 2, 500);
    check(!pose::read(ram.data(), 3, 2, back), "a broken list of wheels is no car");
    check(!pose::read(ram.data(), 64, 1, back) && !pose::read(ram.data(), -1, 1, back) && !pose::read(ram.data(), 7, 1, back), "nor is anything else");
    const auto broken = ram;
    for (const int object : {-1, 7, 64}) pose::write(ram.data(), object, 99, first);
    check(ram == broken, "and nothing is written there");
}

void round_trip() {
    const ghost::Ghost original = lap(1801);
    const std::string bytes = ghost::write(original);
    std::string problem;
    const auto back = ghost::read(bytes, problem);
    check(back.has_value() && *back == original, "every value of a lap comes back bit for bit " + problem);
    check(bytes.size() < 200 * 1024, "a minute takes less than 200 KB: " + std::to_string(bytes.size()));
    const auto header = ghost::read_header(bytes, problem);
    check(header && *header == original.header, "the header can be read alone");
}

void bad_files() {
    const std::string bytes = ghost::write(lap(120));
    std::string problem;
    int accepted = 0;
    for (std::size_t size = 0; size < bytes.size(); ++size) accepted += ghost::read(bytes.substr(0, size), problem).has_value();
    check(accepted == 0, "a file cut short is refused at every length");
    for (std::size_t i = 0; i < bytes.size(); ++i) {
        std::string wrong = bytes;
        wrong[i] = char(wrong[i] ^ 0x41);
        accepted += ghost::read(wrong, problem).has_value();
    }
    check(accepted == 0, "a file with one wrong byte is refused, wherever it is");
    check(!ghost::read(bytes + "x", problem), "a file with something after the end is refused");
    std::string later = bytes;
    later[4] = 2;
    check(!ghost::read(later, problem) && problem.find("version") != std::string::npos, "another version is refused by name: " + problem);
    check(!ghost::read("PK\x03\x04 something else", problem) && problem.find("not a ghost") != std::string::npos, "another kind of file is named: " + problem);
    auto outside = lap(30);
    outside.header.model = 24;
    check(!ghost::read(ghost::write(outside), problem), "a car that the game does not have is refused");
    outside = lap(30);
    outside.header.course.track = "circuit-9";
    check(!ghost::read(ghost::write(outside), problem), "a circuit that the game does not have is refused");
    outside = lap(30);
    outside.samples[9].pose.real[pose::X] = std::nanf("");
    check(!ghost::read(ghost::write(outside), problem), "a place that is no number is refused");
}

void playback() {
    const ghost::Ghost ghost = lap(1801);
    check(std::abs(ghost::length(ghost) - 60) < 1e-9, "1800 updates take a minute");
    double clock = 0;
    int wrong = 0;
    for (std::size_t i = 0; i < ghost.samples.size(); ++i, clock += 1.0 / 30) wrong += !(ghost::at(ghost, clock) == ghost.samples[i].pose);
    check(wrong == 0, "at 30 updates a second the ghost stands exactly where the car was");
    check(ghost::at(ghost, 1000) == ghost.samples.back().pose, "it stays at the end");
    const auto half = ghost::at(ghost, 1.5 / 30);
    const auto &a = ghost.samples[1].pose, &b = ghost.samples[2].pose;
    check(std::abs(half.real[pose::X] - (a.real[pose::X] + b.real[pose::X]) / 2) < 0.1f, "between two updates it is between two places");
    check(std::abs(std::hypot(half.real[pose::FacingX], half.real[pose::FacingZ]) - 1) < 1e-5f, "its direction keeps its length");
    auto moved = b;
    moved.real[pose::X] += 9000;
    check(pose::between(a, moved, 0.5f) == a, "a car that is put elsewhere does not glide there");
    const auto behind = ghost::gap(ghost, 20, ghost.samples[540].pose.real[pose::Progress], false);
    const auto ahead = ghost::gap(ghost, 20, ghost.samples[630].pose.real[pose::Progress], false);
    check(behind && std::abs(*behind - 2) < 0.02, "a car where the ghost was 2 s ago is 2 s behind");
    check(ahead && std::abs(*ahead + 1) < 0.02, "a car where the ghost will be in 1 s is 1 s ahead");

    // The first lap of a race: the grid is 3 percent before the line, and the lap ends there too.
    ghost::Ghost first = lap(1031);
    for (std::size_t i = 0; i < first.samples.size(); ++i) first.samples[i].pose.real[pose::Progress] = std::fmod(97 + float(i) / 10, 100.0f);
    first.samples[0].pose.real[pose::Progress] = 0; // the game has not measured it yet
    const auto stands = ghost::gap(first, 25, 97, true), rolls = ghost::gap(first, 25, 99, true), ends = ghost::gap(first, 34, 99, false);
    check(stands && std::abs(*stands - 25) < 0.05, "a car that still stands on the grid is all the time behind");
    check(rolls && std::abs(*rolls - (25 - 20 / 30.0)) < 0.05, "and one that has just left it almost all");
    check(ends && std::abs(*ends - (34 - 1020 / 30.0)) < 0.05, "at the end of the lap the same place is the end");
    check(!ghost::gap(ghost, 25, 97, true), "a ghost that started at the line was never before it");
}

void folder() {
    namespace fs = std::filesystem;
    const fs::path root = fs::temp_directory_path() / "lambo-ghost-test";
    std::error_code ignored;
    fs::remove_all(root, ignored);
    fs::path path;
    for (int i = 0; i < ghost::kKept + 3; ++i) check(ghost::store(root, lap(40, 4000 - i), path).empty() && !path.empty(), "a faster lap is saved");
    auto items = ghost::list(root);
    check(int(items.size()) == ghost::kKept && items.front().header.ticks == 4000 - ghost::kKept - 2 && items.back().header.ticks == 3997, "the fastest laps of a course stay");
    check(ghost::store(root, lap(40, 5000), path).empty() && path.empty(), "a slower lap than all of them is not saved");
    auto other = lap(40, 3000);
    other.header.course.mirrored = true;
    other.header.course.physics_rate = 120;
    other.header.course.tick_rate = 60;
    check(ghost::store(root, other, path).empty() && !path.empty(), "another course has laps of its own");
    std::string problem;
    const auto loaded = ghost::open_file(path, problem);
    check(loaded && *loaded == other, "the file holds the lap");
    check(path.filename().string() == "circuit-3-reverse-mirror-120hz-60ticks 0.50.00 COUNTACH ADAM.ghost", "the name tells the lap: " + path.filename().string());

    const fs::path outside = root / "from a friend.ghost.txt";
    auto friendly = lap(40, 100);
    std::ofstream(outside, std::ios::binary) << ghost::write(friendly);
    check(ghost::import(root, outside, path).empty(), "a friend's ghost can be imported");
    items = ghost::list(root);
    const ghost::Item* best = ghost::best(items, friendly.header.course);
    check(best && best->header.ticks == 4000 - ghost::kKept - 2, "a friend's lap is not the personal best");
    check(std::ranges::count_if(items, &ghost::Item::imported) == 1, "and it is listed as imported");
    std::ofstream(outside, std::ios::binary) << "LGHO\1";
    check(!ghost::import(root, outside, path).empty() && ghost::list(root).size() == items.size(), "a damaged file is not imported");
    check(!ghost::import(root, root / "nothing", path).empty(), "nor is one that is not there");
    auto odd = lap(40);
    odd.header.course.track = "wdc-Nürburg/../x";
    odd.header.driver = "";
    for (const char c : ghost::file_name(odd.header)) check(c != '/' && c != '\\' && c != ':' && std::uint8_t(c) < 128, "a name without a path in it");
    check(!ghost::best(items, {"circuit-1", false, false, 30}), "a course without laps has no best");
    fs::remove_all(root, ignored);
}
} // namespace

int main() {
    in_game_memory();
    round_trip();
    bad_files();
    playback();
    folder();
    if (!failures) std::puts("ghost and replay: all checks passed");
    return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
