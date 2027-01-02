#include "lambo_ghost.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <system_error>
#include <tuple>

#include "json/json.hpp"
#include "lambo_records.h"
#include "miniz.h"

namespace lambo::ghost {
namespace {

// The file, little endian: these letters, the version, the length of the header and the
// header; then the number of samples, their length before and after compression, a checksum
// of the header and the samples, and the samples. A later version may add to the end of the header only with a new number.
constexpr std::string_view kMagic = "LGHO";
constexpr std::size_t kHeaderAt = 8;
constexpr std::string_view kGame = "NALE";              // the code of the USA cartridge
constexpr std::size_t kLongestText = 64, kLongestHeader = 1024;
constexpr int kInputs = 2;                              // columns: the buttons, and both stick axes
constexpr std::size_t kColumns = pose::kReals + pose::kWholes + kInputs;
constexpr std::size_t kMostSamples = std::size_t(kLongestLap) * 120 + 1;
constexpr const char* kImportedFolder = "imported";
constexpr std::uintmax_t kLargestFile = 32u << 20;

struct Writer {
    std::string bytes;
    void number(std::uint64_t value, int size) { for (int i = 0; i < size; ++i) bytes += char(value >> (8 * i) & 0xFF); }
    void text(const std::string& value) {
        const std::string cut = value.substr(0, kLongestText);
        number(cut.size(), 1);
        bytes += cut;
    }
    // Small numbers of either sign take one byte.
    void change(std::uint32_t value) {
        std::uint32_t folded = (value << 1) ^ (value & 0x80000000u ? 0xFFFFFFFFu : 0u);
        for (; folded >= 0x80; folded >>= 7) bytes += char(folded | 0x80);
        bytes += char(folded);
    }
};
struct Reader {
    std::string_view bytes;
    bool good = true;
    std::uint64_t number(int size) {
        if (bytes.size() < std::size_t(size)) { good = false; bytes = {}; return 0; }
        std::uint64_t value = 0;
        for (int i = 0; i < size; ++i) value |= std::uint64_t(std::uint8_t(bytes[std::size_t(i)])) << (8 * i);
        bytes.remove_prefix(std::size_t(size));
        return value;
    }
    std::string text() {
        const std::size_t size = number(1);
        if (size > kLongestText || bytes.size() < size) { good = false; return {}; }
        std::string value(bytes.substr(0, size));
        bytes.remove_prefix(size);
        // It goes on the screen and into a file name.
        for (const char c : value) good &= c >= ' ' && c != 127;
        return value;
    }
    std::uint32_t change() {
        std::uint32_t folded = 0;
        for (int shift = 0; shift < 35; shift += 7) {
            const auto part = std::uint32_t(number(1));
            folded |= (part & 0x7F) << shift;
            if (!(part & 0x80)) return folded >> 1 ^ (folded & 1 ? 0xFFFFFFFFu : 0u);
        }
        good = false;
        return 0;
    }
};

std::uint32_t column(const Sample& sample, std::size_t i) {
    if (i < pose::kReals) return std::bit_cast<std::uint32_t>(sample.pose.real[i]);
    i -= pose::kReals;
    if (i < pose::kWholes) return std::uint32_t(std::int32_t(sample.pose.whole[i]));
    return i == pose::kWholes ? sample.buttons : std::uint32_t(std::uint8_t(sample.stick_x)) << 8 | std::uint8_t(sample.stick_y);
}
void set_column(Sample& sample, std::size_t i, std::uint32_t value) {
    if (i < pose::kReals) { sample.pose.real[i] = std::bit_cast<float>(value); return; }
    i -= pose::kReals;
    if (i < pose::kWholes) sample.pose.whole[i] = std::int16_t(value);
    else if (i == pose::kWholes) sample.buttons = std::uint16_t(value);
    else { sample.stick_x = std::int8_t(value >> 8); sample.stick_y = std::int8_t(value); }
}

std::uint32_t checksum(std::string_view header, std::string_view samples) {
    mz_ulong sum = MZ_CRC32_INIT;
    for (const std::string_view part : {header, samples}) sum = mz_crc32(sum, reinterpret_cast<const unsigned char*>(part.data()), part.size());
    return std::uint32_t(sum);
}

std::string header_bytes(const Header& header) {
    Writer out;
    out.text(std::string(kGame));
    out.text(header.course.track);
    out.number((header.course.reversed ? 1 : 0) | (header.course.mirrored ? 2 : 0), 1);
    out.number(std::uint64_t(header.course.physics_rate), 2);
    out.number(std::uint64_t(header.course.tick_rate), 2);
    out.number(std::uint64_t(header.model), 1);
    out.text(header.car);
    out.text(header.driver);
    out.number(std::uint64_t(header.ticks), 4);
    out.number(std::uint64_t(header.updates_per_second), 2);
    out.text(header.handling);
    return out.bytes;
}

std::optional<Header> open(Reader& in, std::string& problem) {
    const auto refuse = [&](const char* why) { problem = why; return std::nullopt; };
    if (!in.bytes.starts_with(kMagic)) return refuse("This is not a ghost of this game.");
    in.bytes.remove_prefix(kMagic.size());
    const int version = int(in.number(2));
    if (in.good && version != kVersion) return refuse("This ghost is from another version of the port.");
    const std::size_t size = in.number(2);
    if (!in.good || size > kLongestHeader || in.bytes.size() < size) return refuse("The file is damaged or cut short.");
    Reader part{in.bytes.substr(0, size)};
    in.bytes.remove_prefix(size);
    Header header;
    const std::string game = part.text();
    header.course.track = part.text();
    const auto flags = part.number(1);
    header.course.reversed = flags & 1;
    header.course.mirrored = flags & 2;
    header.course.physics_rate = int(part.number(2));
    header.course.tick_rate = int(part.number(2));
    header.model = int(part.number(1));
    header.car = part.text();
    header.driver = part.text();
    header.ticks = int(std::uint32_t(part.number(4)) & 0x7FFFFFFFu);
    header.updates_per_second = int(part.number(2));
    header.handling = part.text();
    if (part.good && game != kGame) return refuse("This ghost is for another edition of the game.");
    const bool known = course::track_exists(header.course.track);
    if (!part.good || !part.bytes.empty() || !known || flags > 3 || header.model >= kModels || header.ticks <= 0 ||
        header.ticks > kLongestLap * 60 || header.updates_per_second < 30 || header.updates_per_second > 120 || header.course.physics_rate < 30 ||
        header.course.physics_rate > 480 || header.course.tick_rate < 30 || header.course.tick_rate > header.course.physics_rate) return refuse("The file is damaged or cut short.");
    return header;
}

std::string load(const std::filesystem::path& path, std::string& problem) {
    std::error_code error;
    if (const auto size = std::filesystem::file_size(path, error); error || size > kLargestFile) {
        problem = error ? "The file cannot be read." : "This is not a ghost of this game.";
        return {};
    }
    std::ifstream file(path, std::ios::binary);
    std::string bytes{std::istreambuf_iterator<char>(file), {}};
    if (!file.good() && !file.eof()) problem = "The file cannot be read.";
    return bytes;
}

std::filesystem::path free_path(const std::filesystem::path& folder, const std::string& name) {
    std::error_code error;
    std::filesystem::path path = folder / (name + kExtension);
    for (int i = 2; std::filesystem::exists(path, error); ++i) path = folder / (name + " (" + std::to_string(i) + ")" + kExtension);
    return path;
}

std::string save(const std::filesystem::path& folder, const Ghost& ghost, const std::string& bytes, std::filesystem::path& path) {
    std::error_code error;
    std::filesystem::create_directories(folder, error);
    path = free_path(folder, file_name(ghost.header));
    return records::save_text(path, bytes);
}

} // namespace

std::string write(const Ghost& ghost) {
    Writer out, body;
    out.bytes = kMagic;
    out.number(kVersion, 2);
    const std::string header = header_bytes(ghost.header);
    out.number(header.size(), 2);
    out.bytes += header;
    // One value after the other through the whole lap, as the change since the last update.
    for (std::size_t i = 0; i < kColumns; ++i) {
        std::uint32_t last = 0;
        for (const Sample& sample : ghost.samples) {
            const std::uint32_t now = column(sample, i);
            body.change(now - last);
            last = now;
        }
    }
    mz_ulong size = mz_compressBound(mz_ulong(body.bytes.size()));
    std::string packed(size, '\0');
    const auto* from = reinterpret_cast<const unsigned char*>(body.bytes.data());
    if (mz_compress2(reinterpret_cast<unsigned char*>(packed.data()), &size, from, mz_ulong(body.bytes.size()), 6) != MZ_OK) return {};
    packed.resize(size);
    out.number(ghost.samples.size(), 4);
    out.number(body.bytes.size(), 4);
    out.number(packed.size(), 4);
    out.number(checksum(header, packed), 4);
    return out.bytes + packed;
}

std::optional<Header> read_header(std::string_view bytes, std::string& problem) {
    Reader in{bytes};
    return open(in, problem);
}

std::optional<Ghost> read(std::string_view bytes, std::string& problem) {
    Reader in{bytes};
    auto header = open(in, problem);
    if (!header) return {};
    const auto damaged = [&]() -> std::optional<Ghost> { problem = "The file is damaged or cut short."; return {}; };
    const std::size_t count = in.number(4), size = in.number(4), packed = in.number(4);
    const auto sum = std::uint32_t(in.number(4));
    if (!in.good || in.bytes.size() != packed || count < 2 || count > kMostSamples || size < count * kColumns || size > count * kColumns * 5) return damaged();
    const auto header_size = std::size_t(std::uint8_t(bytes[kHeaderAt - 2]) | std::uint8_t(bytes[kHeaderAt - 1]) << 8);
    if (checksum(bytes.substr(kHeaderAt, header_size), in.bytes) != sum) return damaged();
    const auto* from = reinterpret_cast<const unsigned char*>(in.bytes.data());
    std::string body(size, '\0');
    mz_ulong got = mz_ulong(size);
    if (mz_uncompress(reinterpret_cast<unsigned char*>(body.data()), &got, from, mz_ulong(packed)) != MZ_OK || got != size) return damaged();
    Ghost ghost{std::move(*header), std::vector<Sample>(count)};
    Reader values{body};
    for (std::size_t i = 0; i < kColumns; ++i) {
        std::uint32_t last = 0;
        for (Sample& sample : ghost.samples) set_column(sample, i, last += values.change());
    }
    if (!values.good || !values.bytes.empty()) return damaged();
    for (const Sample& sample : ghost.samples) if (!pose::finite(sample.pose)) return damaged();
    return ghost;
}

double length(const Ghost& ghost) { return ghost.samples.empty() ? 0 : double(ghost.samples.size() - 1) / ghost.header.updates_per_second; }

pose::Pose at(const Ghost& ghost, double seconds) {
    if (ghost.samples.empty()) return {};
    const double place = std::clamp(seconds * ghost.header.updates_per_second, 0.0, double(ghost.samples.size() - 1));
    // Times are sums of whole updates, so a place a hair away from one is that one.
    const double whole = std::round(place);
    if (std::abs(place - whole) < 1e-6) return ghost.samples[std::size_t(whole)].pose;
    const auto before = std::size_t(place);
    return pose::between(ghost.samples[before].pose, ghost.samples[before + 1].pose, float(place - double(before)));
}

std::optional<double> gap(const Ghost& ghost, double seconds, float progress, bool before_line) {
    // The search starts where the ghost is now and goes the way that leads to the car.
    const int count = int(ghost.samples.size());
    if (count < 2 || !(progress >= 0)) return {};
    const auto there = [&](int i) { return ghost.samples[std::size_t(i)].pose.real[pose::Progress]; };
    // The first sample after the line. The game measures the progress only after the first update of a race.
    int line = 0;
    if (there(1) > 50) for (line = 1; line < count - 1 && there(line) > 50;) ++line;
    const int first = before_line ? 0 : line, last = (before_line ? line : count) - 2;
    if (last < first) return {};
    if (before_line && progress <= there(1)) return seconds;    // further back on the grid than the ghost
    int i = std::clamp(int(seconds * ghost.header.updates_per_second), first, last);
    const bool forwards = there(i) < progress;
    for (; i >= first && i <= last; i += forwards ? 1 : -1) {
        const float from = there(i), to = there(i + 1);
        if (from <= progress && progress <= to && to - from < 10)
            return seconds - (i + (to > from ? (progress - from) / (to - from) : 0.0f)) / double(ghost.header.updates_per_second);
    }
    return {};
}

std::string time_text(int ticks) {
    char text[32];
    std::snprintf(text, sizeof(text), "%d:%02d.%02d", ticks / 3600, ticks / 60 % 60, ticks % 60 * 100 / 60);
    return text;
}

std::string file_name(const Header& header) {
    std::string name = course::text(header.course) + " " + time_text(header.ticks) + " " + header.car;
    if (!header.driver.empty()) name += " " + header.driver;
    for (char& c : name) {
        const bool plain = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '-' || c == '.' || c == ' ';
        if (c == ':') c = '.';
        else if (!plain) c = '-';
    }
    return name;
}

std::vector<Item> list(const std::filesystem::path& folder) {
    std::vector<Item> items;
    for (const bool imported : {false, true}) {
        std::error_code error;
        std::filesystem::directory_iterator at(imported ? folder / kImportedFolder : folder, error), end;
        for (; !error && at != end; at.increment(error)) {
            if (at->path().extension() != kExtension) continue;
            std::ifstream file(at->path(), std::ios::binary);
            std::string bytes(kMagic.size() + 4 + kLongestHeader, '\0'), ignored;
            file.read(bytes.data(), std::streamsize(bytes.size()));
            bytes.resize(std::size_t(file.gcount()));
            if (auto header = read_header(bytes, ignored)) items.push_back({at->path(), std::move(*header), imported});
        }
    }
    std::ranges::stable_sort(items, [](const Item& a, const Item& b) {
        return std::tie(a.header.course, a.header.ticks, a.path) < std::tie(b.header.course, b.header.ticks, b.path);
    });
    return items;
}

const Item* best(const std::vector<Item>& items, const course::Key& course) {
    const auto found = std::ranges::find_if(items, [&](const Item& item) { return !item.imported && item.header.course == course; });
    return found == items.end() ? nullptr : &*found;
}

std::string store(const std::filesystem::path& folder, const Ghost& ghost, std::filesystem::path& path) {
    path.clear();
    int faster = 0;
    std::vector<Item> same;
    for (Item& item : list(folder)) {
        if (item.imported || item.header.course != ghost.header.course) continue;
        faster += item.header.ticks <= ghost.header.ticks;
        same.push_back(std::move(item));
    }
    if (faster >= kKept) return {};
    const std::string bytes = write(ghost);
    if (bytes.empty()) return "The ghost could not be packed.";
    if (std::string problem = save(folder, ghost, bytes, path); !problem.empty()) return problem;
    std::error_code ignored;
    for (std::size_t i = kKept - 1; i < same.size(); ++i) std::filesystem::remove(same[i].path, ignored);
    return {};
}

std::optional<Ghost> open_file(const std::filesystem::path& path, std::string& problem) {
    const std::string bytes = load(path, problem);
    return problem.empty() ? read(bytes, problem) : std::nullopt;
}

std::string import(const std::filesystem::path& folder, const std::filesystem::path& file, std::filesystem::path& path) {
    std::string problem;
    const std::string bytes = load(file, problem);
    if (!problem.empty()) return problem;
    const auto ghost = read(bytes, problem);
    if (!ghost) return problem;
    return save(folder / kImportedFolder, *ghost, bytes, path);
}

static nlohmann::json choices(const std::filesystem::path& folder) {
    std::ifstream file(folder / "chosen.json", std::ios::binary);
    auto read = nlohmann::json::parse(file, nullptr, false);
    return read.is_object() ? read : nlohmann::json::object();
}

std::string chosen(const std::filesystem::path& folder, const course::Key& course) {
    const auto all = choices(folder);
    const auto found = all.find(course::text(course));
    return found != all.end() && found->is_string() ? found->get<std::string>() : std::string{};
}

std::string choose(const std::filesystem::path& folder, const course::Key& course, const std::string& name) {
    auto all = choices(folder);
    if (name.empty()) all.erase(course::text(course));
    else all[course::text(course)] = name;
    return records::save_text(folder / "chosen.json", all.dump(2, ' ', false, nlohmann::json::error_handler_t::replace));
}

} // namespace lambo::ghost
