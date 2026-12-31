#ifdef NDEBUG
#undef NDEBUG
#endif
#include <algorithm>
#include <array>
#include <cassert>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "lambo_log.h"
#include "lambo_savestate_io.h"
#include "lambo_wdc_scene_lists.h"
#include "lambo_wdc_track.h"
#include "librecomp/addresses.hpp"
#include "recomp.h"

extern "C" void lambo_savestate_request_save(void);
extern "C" void lambo_savestate_request_load(void);
extern "C" void lambo_savestate_flush(void);
extern "C" void lambo_savestate_shutdown(void);
extern "C" void lambo_savestate_tick(uint8_t*, recomp_context*);
extern "C" void func_8004CCB4(uint8_t*, recomp_context*) {}

namespace {
constexpr size_t scene_capacity = 512 * 1024;
constexpr uint32_t scene_base = 0x81000000;
constexpr size_t scene_offset = scene_base - 0x80000000;
constexpr uint32_t state_address = 0x800ce6ac;
constexpr uint32_t current_circuit = 0x800ce794;
constexpr uint32_t context_pointer = 0x80098238;
constexpr uint32_t circuit_context = 0x80251800;
size_t scene_length;

struct Span { int kind, row; uint32_t address, size; uint64_t hash; };
constexpr Span baseline[]{
#include "lambo_wdc_baseline.inc"
};
constexpr uint32_t geometry_metadata = baseline[1].address +
    (lambo::wdc::stations + lambo::wdc::track_rows) * 32;
constexpr uint32_t geometry_magic = 0x57444332;
constexpr uint32_t catalog_marker = geometry_metadata + 8 + lambo::wdc::track_rows * 8;
constexpr uint32_t catalog_magic = 0x57444333;
constexpr uint32_t catalog_index = 1;
constexpr uint32_t stock_map_backup = catalog_marker + 8;
constexpr uint32_t resident_map_pointer = 0x801265b0;

void environment(const char* key, const char* value) {
#ifdef _WIN32
    _putenv_s(key, value);
#else
    setenv(key, value, 1);
#endif
}

int32_t& guest_word(uint8_t* rdram, uint32_t address) {
    return MEM_W(0, static_cast<int32_t>(address));
}
uint8_t read_logical(uint8_t* rdram, uint32_t address) {
    return rdram[(address - 0x80000000u) ^ 3u];
}
uint8_t stock_backup_byte(size_t index) {
    return uint8_t((index * 7 + 5) & 0xff);
}
int16_t& guest_half(uint8_t* rdram, uint32_t address) {
    return MEM_H(0, static_cast<int32_t>(address));
}
void write_logical(uint8_t* rdram, uint32_t address, std::span<const uint8_t> bytes) {
    for (uint8_t value : bytes) rdram[(address++ - 0x80000000u) ^ 3u] = value;
}
void put_wrapper(uint8_t* rdram, uint32_t address, uint32_t list) {
    const std::array<uint32_t, 10> wrapper{
        0x00525464, 0x10000064,
        0x6400002c, 1,
        0x06000000, list,
        0x6400002c, 0,
        0xb8000000, 0,
    };
    for (unsigned i = 0; i < wrapper.size(); ++i) guest_word(rdram, address + i * 4) = wrapper[i];
}

std::unique_ptr<lambo::wdc::Catalog> make_catalog() {
    using namespace lambo::wdc;
    auto catalog = std::make_unique<Catalog>();
    Course& course = catalog->front();
    const char title[] = "SAVESTATE TEST";
    std::copy(std::begin(title), std::end(title), course.title.begin());
    for (size_t i = 0; i < course.vertices.size(); ++i)
        course.vertices[i] = uint8_t((i * 37 + 11) & 0xff);
    for (size_t i = 0; i < course.row_origins.size(); ++i)
        course.row_origins[i] = uint8_t((i * 19 + 3) & 0xff);
    for (size_t i = 0; i < course.row_residuals.size(); ++i)
        course.row_residuals[i] = uint8_t((i * 29 + 7) & 0xff);
    for (size_t i = 0; i < course.waypoints.size(); ++i)
        course.waypoints[i] = uint8_t((i * 13 + 5) & 0xff);
    for (size_t i = 0; i < course.grid.size(); ++i)
        course.grid[i] = uint8_t((i * 17 + 9) & 0xff);
    for (size_t i = 0; i < course.minimap.size(); ++i)
        course.minimap[i] = uint8_t((i * 11 + 1) & 0xff);
    course.map_percent = 117;

    SceneTexture texture;
    texture.texels = {1, 2, 3, 4};
    texture.texel_frames.flags = 3;
    texture.texel_frames.times = {0.f, 1.f};
    texture.texel_frames.pixels = {1, 2, 3, 4, 5, 6, 7, 8};
    texture.load_block = 0x07000000;
    texture.tile_w0 = 0xf5000000;
    texture.size_w0 = 0xf2000000;
    course.scene.textures.push_back(std::move(texture));

    SceneTriangle triangle{};
    triangle.texture = 0;
    triangle.row = 0;
    triangle.vertices[0] = {0, 0, 0, 0, 0, 255, 255, 255, 255};
    triangle.vertices[1] = {100, 0, 0, 0, 0, 255, 255, 255, 255};
    triangle.vertices[2] = {0, 0, 100, 0, 0, 255, 255, 255, 255};
    course.scene.triangles.push_back(triangle);
    (*catalog)[catalog_index] = course;
    (*catalog)[catalog_index].scene.textures[0].texel_frames.pixels[0] = 9;
    return catalog;
}

const Span& unique_span(int kind) {
    for (const auto& span : baseline) if (span.kind == kind) return span;
    std::abort();
}

void install_imported_state(uint8_t* rdram, const lambo::wdc::Course& course) {
    using namespace lambo::wdc;
    SceneLists lists;
    assert(lists.install(rdram, course));
    assert(scene_length < scene_capacity);
    for (const auto& span : baseline) {
        if (span.kind == 5) put_wrapper(rdram, span.address, lists.rows[span.row]);
    }
    write_logical(rdram, baseline[1].address, course.vertices);
    guest_word(rdram, geometry_metadata) = geometry_magic;
    guest_word(rdram, geometry_metadata + 4) = course.map_percent;
    write_logical(rdram, geometry_metadata + 8, course.row_residuals);
    guest_word(rdram, catalog_marker) = catalog_magic;
    guest_word(rdram, catalog_marker + 4) = catalog_index;
    for (unsigned row = 0; row < track_rows; ++row)
        write_logical(rdram, baseline[4].address + row * 64 + 16,
                      std::span(course.row_origins).subspan(row * 4, 4));
    for (unsigned i = 0; i < waypoint_count; ++i)
        write_logical(rdram, baseline[3].address + i * 16,
                      std::span(course.waypoints).subspan(i * 8, 8));
    write_logical(rdram, unique_span(8).address, course.grid);
    write_logical(rdram, unique_span(9).address, course.minimap);
    std::vector<uint8_t> stock_backup(map_size);
    for (size_t i = 0; i < stock_backup.size(); ++i) stock_backup[i] = stock_backup_byte(i);
    write_logical(rdram, stock_map_backup, stock_backup);
    guest_word(rdram, resident_map_pointer) = unique_span(9).address;
    guest_word(rdram, context_pointer) = circuit_context;
    guest_half(rdram, current_circuit) = 0;
    guest_half(rdram, state_address) = 8;
}
}

// Fixed-size arena modeling RDRAM's scene allocation behind the real
// lambo_wdc_heap growth/free/reset logic.
void* recomp::alloc(uint8_t* rdram, size_t size) {
    if (!rdram || size > scene_capacity) return nullptr;
    scene_length = size;
    return rdram + scene_offset;
}
void recomp::free(uint8_t*, void*) {}

volatile int g_log_threshold = LAMBO_LEVEL_DEBUG;
bool lambo_log_enabled = true;
extern "C" void lambo_log_write(LamboLogLevel, const char*, const char* format, ...) {
    char line[1024];
    va_list args;
    va_start(args, format);
    std::vsnprintf(line, sizeof(line), format, args);
    va_end(args);
    std::fputs(line, stderr);
}
extern "C" void lambo_graphics_fog_snapshot(const uint8_t*, uint8_t*) {}
extern "C" void lambo_graphics_fog_loaded(uint8_t*) {}
extern "C" int lambo_graphics_fog_legacy_safe(const uint8_t*) { return 1; }
extern "C" void ultramodern_relink_thread_contexts(uint8_t*) {}
extern "C" void lambo_send_task_done(uint32_t, uint32_t, int) {}
extern "C" void lambo_replay_state_loaded(void) {}
extern "C" void lambo_achievements_state_loaded(void) {}
extern "C" void lambo_mod_state_restored(void) {}
extern "C" void lambo_track_patch_on_savestate_loaded(uint8_t*) {}
extern "C" void lambo_rt_probe_invalidate(void) {}
extern "C" void lambo_rain_invalidate(void) {}
extern "C" void lambo_vfx_restart(void) {}
extern "C" void lambo_slip_rumble_reset(void) {}

int main(int argc, char** argv) {
    assert(argc == 2);
    const std::filesystem::path state_path = argv[1];
    std::filesystem::remove(state_path);
    std::filesystem::path legacy_path = state_path;
    legacy_path += ".legacy";
    std::filesystem::remove(legacy_path);
    environment("LAMBO_STATE_LOAD", "");
    environment("LAMBO_STATE_SAVE", "");
    environment("LAMBO_STATE_FILE", state_path.string().c_str());

    std::vector<uint8_t> memory(scene_offset + scene_capacity);
    uint8_t* rdram = memory.data();
    auto catalog = make_catalog();
    const lambo::wdc::Course* course = &(*catalog)[catalog_index];
    lambo::wdc::set_runtime_catalog(std::move(catalog));
    assert(lambo::wdc::course_titles().size() == lambo::wdc::course_count);
    assert(lambo::wdc::course_titles().front() == "SAVESTATE TEST");
    install_imported_state(rdram, *course);
    const size_t installed_scene_length = scene_length;
    const std::vector<uint8_t> installed_scene(
        memory.begin() + scene_offset, memory.begin() + scene_offset + installed_scene_length);

    lambo_savestate_request_save();
    lambo_savestate_tick(rdram, nullptr);
    lambo_savestate_flush();
    assert(std::filesystem::exists(state_path));

    lambo::wdc::set_runtime_catalog(nullptr);
    assert(lambo::wdc::course_titles().empty());
    std::fill(memory.begin(), memory.end(), 0);
    scene_length = 0;
    lambo::wdc::set_runtime_catalog(make_catalog());
    guest_half(rdram, state_address) = 8;
    lambo_savestate_request_load();
    lambo_savestate_tick(rdram, nullptr);

    assert(scene_length == installed_scene_length);
    assert(std::equal(installed_scene.begin(), installed_scene.end(),
                      memory.begin() + scene_offset));
    assert(lambo::wdc::active_sky(rdram) != 0);
    for (const auto& span : baseline) {
        if (span.kind != 5) continue;
        assert(uint32_t(guest_word(rdram, span.address + 16)) == 0x06000000);
        const uint32_t list = guest_word(rdram, span.address + 20);
        assert(list >= scene_base && list < scene_base + scene_length);
    }

    guest_half(rdram, 0x800ce6b0) = 3;
    lambo::wdc::publish_course_task(rdram, 0xbf400);
    // The renderer sets the scenery's exponent for each task.
    assert(lambo::wdc::take_course_task(rdram, 0xbf400, 0.6));
    const auto exponent = [&] {
        for (uint32_t pc = guest_word(rdram, unique_span(5).address + 20);; pc += 8) {
            assert(pc + 8 <= scene_base + scene_length);
            if (uint32_t(guest_word(rdram, pc)) >> 24 == 0xec) return uint32_t(guest_word(rdram, pc));
        }
    };
    assert(exponent() == (0xec000000 | 148u << 13));
    lambo::wdc::publish_course_task(rdram, 0xbf400);
    assert(lambo::wdc::take_course_task(rdram, 0xbf400, 1));
    assert(exponent() == 0xec000000); // 100% brightness needs no exponent

    environment("LAMBO_STATE_FILE", legacy_path.string().c_str());
    guest_word(rdram, catalog_marker) = 0;
    guest_word(rdram, catalog_marker + 4) = 0;
    lambo_savestate_request_save();
    lambo_savestate_tick(rdram, nullptr);
    lambo_savestate_flush();
    assert(std::filesystem::exists(legacy_path));

    assert(lambo::wdc::preview_course(rdram, nullptr));
    for (size_t i = 0; i < lambo::wdc::map_size; ++i)
        assert(read_logical(rdram, unique_span(9).address + i) == stock_backup_byte(i));

    lambo::wdc::set_runtime_catalog(nullptr);
    std::fill(memory.begin(), memory.end(), 0);
    scene_length = 0;
    auto legacy_catalog = make_catalog();
    (*legacy_catalog)[0] = (*legacy_catalog)[catalog_index];
    lambo::wdc::set_runtime_catalog(std::move(legacy_catalog));
    guest_half(rdram, state_address) = 8;
    lambo_savestate_request_load();
    lambo_savestate_tick(rdram, nullptr);
    assert(scene_length == installed_scene_length);
    assert(std::equal(installed_scene.begin(), installed_scene.end(),
                      memory.begin() + scene_offset));
    assert(lambo::wdc::active_sky(rdram) != 0);

    lambo::wdc::set_runtime_catalog(nullptr);
    std::fill(memory.begin(), memory.end(), 0);
    scene_length = 0;
    guest_half(rdram, state_address) = 8;
    lambo_savestate_request_load();
    lambo_savestate_tick(rdram, nullptr);
    assert(scene_length == 0);
    assert(lambo::wdc::active_sky(rdram) == 0);
    for (const auto& span : baseline) {
        if (span.kind == 5) assert(uint32_t(guest_word(rdram, span.address)) == 0xb8000000);
    }

    lambo_savestate_shutdown();
    return 0;
}
