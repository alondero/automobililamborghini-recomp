#include "librecomp/overlays.hpp"
#include "librecomp/addresses.hpp"
#include "lambo_guest_calls.h"
#include <iterator>
#include <vector>

#define ARRLEN(x) (sizeof(x) / sizeof((x)[0]))
#include "recomp_overlays.inl"
#include "guest_patch_data.inc"

static_assert(recomp::patch_rdram_start == (int32_t)0x80801000u);
static_assert(sizeof(guest_patch_data) < 0x80900000u - 0x80801000u);

void lambo_register_guest_patches(const std::vector<SectionTableEntry>& protected_sections) {
    // Real patch sections come first: the runtime can regenerate mod hooks
    // from their MIPS bytes and relocations. Legacy injected patches remain
    // protected by the zero-sized entries supplied by register_overlays.
    static std::vector<SectionTableEntry> sections;
    sections.assign(std::begin(section_table), std::end(section_table));
    sections.insert(sections.end(), protected_sections.begin(), protected_sections.end());
    recomp::overlays::register_patches(reinterpret_cast<const char*>(guest_patch_data),
        sizeof(guest_patch_data), sections.data(), sections.size());
    static const ManualPatchSymbol manual_calls[] = {
        {0x8f000000, lambo_get_automatic_pit_stops},
        {0x8f000004, lambo_get_extra_vehicles},
        {0x8f000008, lambo_get_menu_stick_sensitivity},
        {0x8f00000c, lambo_vehicle_input},
        {0x8f000010, lambo_vehicle_observe},
        {0x8f000014, lambo_ai_maneuver_cap_query},
        {0x8f000018, lambo_scene_begin},
        {0x8f00001c, lambo_scene_end},
        {0x8f000020, lambo_scene_object_begin},
        {0x8f000024, lambo_scene_object_end},
        {0x8f000028, lambo_scene_object_distance},
        {0x8f00002c, lambo_scene_visibility_begin},
        {0x8f000030, lambo_scene_road},
        {0x8f000034, lambo_scene_scenery},
        {0x8f000038, lambo_scene_row_entry},
        {0x8f00003c, lambo_scene_row_more},
        {0x8f000040, lambo_scene_row_residual},
        {0x8f000044, lambo_scene_near_row},
        {0x8f000048, lambo_scene_drawn_slot},
        {0x8f00004c, lambo_scene_spray},
        {0x8f000050, lambo_hud_anchor},
        {0x8f000054, lambo_hud_blue_bar_removed},
        {0x8f000058, lambo_flow_seam},
        {0x8f00005c, lambo_flow_fov},
        {0x8f000060, lambo_flow_sky_visible},
        {0x8f000064, lambo_option_value},
        {0x8f000068, lambo_option_available},
        {0x8f00006c, lambo_option_step},
        {0x8f000070, lambo_race_seam},
        {0x8f000074, lambo_race_camera_distance},
        {0x8f000078, lambo_race_camera_height},
        {0x8f00007c, lambo_race_grid_slot}, {0, nullptr}};
    recomp::overlays::register_manual_patch_symbols(manual_calls);
}
