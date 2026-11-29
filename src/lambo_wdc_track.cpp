#include "lambo_wdc_track.h"
#include "lambo_log.h"

#include "recomp.h"

#include <algorithm>
#include <atomic>
#include <span>

extern "C" void func_8004CCB4(uint8_t*, recomp_context*);

namespace lambo::wdc {
namespace {

constexpr uint32_t context_pointer = 0x80098238;
constexpr uint32_t circuit_context = 0x80251800;
constexpr uint32_t resident_map_pointer = 0x801265b0;
constexpr uint32_t current_circuit = 0x800ce794;
constexpr uint32_t players_address = 0x800ce6a4;
constexpr uint32_t mode_address = 0x800ce6b4;
constexpr uint32_t cursor_address = 0x800ce6c0;
constexpr int rows = 25;

struct Span {
    int kind;
    int row;
    uint32_t address;
    unsigned size;
    uint64_t hash;
};
constexpr Span baseline[]{
#include "lambo_wdc_baseline.inc"
};
constexpr Span map = baseline[std::size(baseline) - 1];
static_assert(map.kind == 9 && map.size == map_size);

// The resident map outlives races. These are game-thread-owned. The catalog
// is installed by the startup callback before the game thread starts.
std::unique_ptr<const Catalog> catalog;
int selection = 0;
int selected_mode = -1;
const Course* active_map = nullptr;
std::array<uint8_t, map_size> stock_map;
std::atomic<bool> baseline_warning{false};
bool reported_mismatch = false;

uint8_t& byte(uint8_t* rdram, uint32_t address) {
    return rdram[(address - 0x80000000u) ^ 3u];
}
uint32_t word(uint8_t* rdram, uint32_t address) { return MEM_W(0, static_cast<int32_t>(address)); }
int16_t& half(uint8_t* rdram, uint32_t address) { return MEM_H(0, static_cast<int32_t>(address)); }
void put_word(uint8_t* rdram, uint32_t address, uint32_t value) { MEM_W(0, static_cast<int32_t>(address)) = value; }

void write(uint8_t* rdram, uint32_t address, std::span<const uint8_t> bytes) {
    for (uint8_t value : bytes) byte(rdram, address++) = value;
}
bool matches(uint8_t* rdram, const Span& span) {
    uint64_t hash = 0xcbf29ce484222325ULL;
    for (unsigned i = 0; i < span.size; ++i) hash = (hash ^ byte(rdram, span.address + i)) * 0x100000001b3ULL;
    return hash == span.hash;
}

int boundary(int row) { return (row * stations + rows / 2) / rows; }
int nearest_anchor(int start, int end, int index) {
    return start + ((end - start) * index + 7) / 15;
}

bool is_eligible(uint8_t* rdram) {
    const int mode = half(rdram, mode_address);
    const int players = half(rdram, players_address);
    return (mode == 0 && players == 1) || (mode == 2 && players >= 1 && players <= 4);
}
void update_mode(uint8_t* rdram) {
    const int mode = half(rdram, mode_address);
    if (mode != selected_mode) {
        selected_mode = mode;
        selection = 0;
    }
}
const Course* selected(uint8_t* rdram) {
    update_mode(rdram);
    if (is_eligible(rdram) && half(rdram, cursor_address) == 0 && selection) return &(*catalog)[selection - 1];
    return nullptr;
}

void warn_baseline() {
    if (!reported_mismatch) {
        reported_mismatch = true;
        baseline_warning.store(true, std::memory_order_release);
        LAMBO_LOG_WARN("wdc", "Circuit 1 fingerprint mismatch; using the stock circuit\n");
    }
}

// The last stock commands restore render state expected by later sky/HUD
// lists. The full original list was fingerprinted before any write.
void replace_road_list(uint8_t* rdram, const Span& span, uint32_t vertices) {
    constexpr std::array<uint8_t, 4> opcodes{0xbb, 0xfc, 0xb6, 0xb7};
    std::array<uint32_t, opcodes.size()> last{};
    for (uint32_t pc = span.address; pc < span.address + span.size; pc += 8) {
        const auto op = byte(rdram, pc);
        const auto match = std::find(opcodes.begin(), opcodes.end(), op);
        if (match != opcodes.end()) last[match - opcodes.begin()] = pc;
    }
    std::sort(last.begin(), last.end());
    std::array<std::array<uint32_t, 2>, opcodes.size()> restore{};
    for (unsigned i = 0; i < last.size(); ++i)
        if (last[i]) restore[i] = {word(rdram, last[i]), word(rdram, last[i] + 4)};
    uint32_t pc = span.address;
    auto emit = [&](uint32_t op, uint32_t argument) {
        put_word(rdram, pc, op);
        put_word(rdram, pc + 4, argument);
        pc += 8;
    };
    const int start = boundary(span.row), end = boundary(span.row + 1);
    const uint32_t count = 2 * (end - start + 1);
    emit(0xe7000000, 0);
    emit(0xb6000000, 0x000e3000);
    emit(0xb7000000, 0x00012205);
    emit(0xbb000000, 0);
    emit(0xfcffffff, 0xfffe793c);
    emit(0x04000000 | (count << 10) | (count * 16 - 1), vertices + start * 32);
    for (int i = 0; i < end - start; ++i) {
        const uint32_t a = i * 4, b = a + 2, c = a + 4, d = a + 6;
        emit(0xb1000000 | (a << 16) | (b << 8) | c, (b << 16) | (d << 8) | c);
    }
    for (const auto& command : restore)
        if (command[0]) emit(command[0], command[1]);
    emit(0xb8000000, 0);
    while (pc < span.address + span.size) emit(0, 0);
}

} // namespace

void set_runtime_catalog(std::unique_ptr<Catalog> next) {
    catalog = std::move(next);
    selection = 0;
    selected_mode = -1;
    active_map = nullptr;
    reported_mismatch = false;
    baseline_warning.store(false, std::memory_order_release);
}

bool take_baseline_warning() {
    return baseline_warning.exchange(false, std::memory_order_acq_rel);
}

bool preview_course(uint8_t* rdram, const Course* course) {
    if (word(rdram, resident_map_pointer) != map.address) {
        active_map = nullptr;
        return false;
    }
    if (active_map) {
        bool still_ours = true;
        for (size_t i = 0; i < map.size; ++i) still_ours &= byte(rdram, map.address + i) == active_map->minimap[i];
        if (still_ours && active_map == course) return true;
        if (still_ours) write(rdram, map.address, stock_map);
        active_map = nullptr;
    }
    if (!course) return true;
    if (!matches(rdram, map)) return false;
    for (size_t i = 0; i < stock_map.size(); ++i) stock_map[i] = byte(rdram, map.address + i);
    write(rdram, map.address, course->minimap);
    active_map = course;
    return true;
}

bool apply_course(uint8_t* rdram, const Course& course) {
    // The USA loader publishes these pointers immediately before this hook.
    // Check the map pointer, context and every full logical big-endian span
    // before modifying any replacement bytes. See docs/wdc-tracks.md.
    if (word(rdram, context_pointer) != circuit_context || half(rdram, current_circuit) != 0 ||
        word(rdram, resident_map_pointer) != map.address) return false;
    for (int field = 0; field < 5; ++field) {
        constexpr std::array<int, 5> order{4, 0, 3, 2, 1};
        if (word(rdram, circuit_context + field * 4) != baseline[order[field]].address) return false;
    }
    for (const auto& span : baseline) {
        if (!matches(rdram, span)) return false;
        if (span.kind == 5 && span.size < 8u * (11 + boundary(span.row + 1) - boundary(span.row))) return false;
    }

    // Keep empty stock slots, immutable event fields and the spare vertex
    // tail. Build every triangle with the same edge orientation as Track Lab.
    const Span collision = baseline[2];
    std::array<int16_t, 2 * stations> slots;
    size_t slot_count = 0;
    for (unsigned i = 0; i < collision.size / 16; ++i) {
        const uint32_t address = collision.address + i * 16;
        if (!(word(rdram, address) | word(rdram, address + 4) | word(rdram, address + 8) | word(rdram, address + 12))) continue;
        if (slot_count == slots.size()) return false;
        slots[slot_count++] = static_cast<int16_t>(i);
    }
    if (slot_count != slots.size()) return false;
    // Check cache-controlled indices before beginning the write transaction.
    for (unsigned i = 0; i < spawn_count; ++i) {
        const unsigned offset = i * 28 + 16;
        if (course.grid[offset] || course.grid[offset + 1] ||
            (unsigned(course.grid[offset + 2]) << 8 | course.grid[offset + 3]) >= slots.size()) return false;
    }

    for (const auto& span : baseline) {
        const uint32_t address = span.address;
        switch (span.kind) {
        case 0:
            for (int row = 0; row < rows; ++row) {
                constexpr std::array<int, 8> offsets{1, 2, 3, 4, -1, -2, -3, -4};
                for (int i = 0; i < 10; ++i)
                    half(rdram, address + row * 20 + i * 2) = i < 8 ? (rows + row + offsets[i]) % rows : -1;
            }
            break;
        case 1:
            write(rdram, address, course.vertices);
            break;
        case 2:
            for (int row = 0; row < rows; ++row) {
                for (int i = boundary(row); i < boundary(row + 1); ++i) {
                    const int a = 2 * i, b = a + 1, c = (a + 2) % slots.size(), d = c + 1;
                    const int previous = (a + slots.size() - 1) % slots.size();
                    const std::array<int, 8> first{a, b, c, slots[previous], slots[b], -1, row, 0};
                    const std::array<int, 8> second{b, d, c, -1, slots[c], slots[a], row, 0};
                    for (unsigned field = 0; field < first.size(); ++field) {
                        half(rdram, address + slots[a] * 16 + field * 2) = first[field];
                        half(rdram, address + slots[b] * 16 + field * 2) = second[field];
                    }
                }
            }
            break;
        case 3:
            for (unsigned i = 0; i < waypoint_count; ++i)
                write(rdram, address + i * 16, std::span(course.waypoints).subspan(i * 8, 8));
            break;
        case 4:
            for (int row = 0; row < rows; ++row) {
                put_word(rdram, address + row * 64 + 16, 0);
                for (int i = 0; i < 16; ++i)
                    half(rdram, address + row * 64 + 32 + i * 2) = 2 * nearest_anchor(boundary(row), boundary(row + 1), i);
            }
            break;
        case 5:
            replace_road_list(rdram, span, baseline[1].address);
            break;
        case 6:
        case 7:
            put_word(rdram, address, 0xb8000000);
            for (unsigned i = 4; i < span.size; i += 4) put_word(rdram, address + i, 0);
            break;
        case 8:
            write(rdram, address, course.grid);
            for (unsigned i = 0; i < spawn_count; ++i) {
                const uint32_t seed_address = address + i * 28 + 16;
                put_word(rdram, seed_address, slots[word(rdram, seed_address)]);
            }
            break;
        case 9:
            for (size_t i = 0; i < stock_map.size(); ++i) stock_map[i] = byte(rdram, address + i);
            write(rdram, address, course.minimap);
            active_map = &course;
            break;
        }
    }
    return true;
}

} // namespace lambo::wdc

extern "C" void lambo_wdc_scroll(uint8_t* rdram, int step) {
    using namespace lambo::wdc;
    if (!catalog) return;
    update_mode(rdram);
    if (!is_eligible(rdram)) {
        selection = 0;
        return;
    }
    auto& cursor = half(rdram, cursor_address);
    if (cursor != 0) selection = 0;
    const int stock_count = half(rdram, players_address) >= 3 ? 3 : 6;
    const int count = stock_count + course_count;
    const int current = selection ? stock_count - 1 + selection : cursor;
    const int next = (current + step + count) % count;
    selection = next >= stock_count ? next - stock_count + 1 : 0;
    // The retail arrow takes its usual step after this entry hook.
    cursor = ((selection ? 0 : next) - step + stock_count) % stock_count;
    LAMBO_LOG_DEBUG("wdc", "circuit arrow %d selected %s\n", step,
        selection ? (*catalog)[selection - 1].title.data() : "stock circuit");
}

extern "C" void lambo_wdc_draw_name(uint8_t* rdram, recomp_context* ctx) {
    using namespace lambo::wdc;
    if (!catalog) return;
    const Course* course = selected(rdram);
    if (!course) {
        preview_course(rdram, nullptr);
        return;
    }
    if (ctx->r4 != 0 || !preview_course(rdram, course)) return;
    // Borrow space below the caller's stack. The text call is synchronous,
    // and its own ABI frame grows below the temporary 32-byte string.
    auto args = *ctx;
    args.r29 -= 0x80;
    const uint32_t title = static_cast<uint32_t>(args.r29) + 0x40;
    if (title < 0x80000000 || title > 0x80800000 - course->title.size()) return;
    for (size_t i = 0; i < course->title.size(); ++i) byte(rdram, title + i) = course->title[i];
    args.r4 = static_cast<int32_t>(title);
    args.r5 = 160;
    args.r6 = 200;
    args.r7 = 1;
    func_8004CCB4(rdram, &args);
}

extern "C" void lambo_wdc_on_track_loaded(uint8_t* rdram) {
    using namespace lambo::wdc;
    if (!catalog) return;
    preview_course(rdram, nullptr);
    const Course* course = selected(rdram);
    if (!course || half(rdram, current_circuit) != 0) return;
    if (apply_course(rdram, *course)) {
        LAMBO_LOG_INFO("wdc", "loaded %s\n", course->title.data());
    } else {
        warn_baseline();
    }
}
