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
        {0x8f000164, lambo_flow_view_fov},
        {0x8f000060, lambo_flow_sky_visible},
        {0x8f000064, lambo_option_value},
        {0x8f000068, lambo_option_available},
        {0x8f00006c, lambo_option_step},
        {0x8f000070, lambo_race_seam},
        {0x8f000074, lambo_race_camera_distance},
        {0x8f000078, lambo_race_camera_height},
        {0x8f00007c, lambo_race_grid_slot},
        {0x8f000080, lambo_race_roster},
        {0x8f000084, lambo_task_publish},
        {0x8f000088, lambo_name_save},
        {0x8f00008c, lambo_name_restore},
        {0x8f000090, osSendMesg_recomp},
        {0x8f000094, lambo_get_reverse_tracks},
        {0x8f000098, lambo_name_seed},
        {0x8f00009c, lambo_emitter_begin},
        {0x8f0000a0, lambo_emitter_end},
        {0x8f0000a4, lambo_get_map_percent},
        {0x8f0000a8, lambo_get_digit_texture},
        {0x8f0000ac, lambo_is_sun_hidden},
        {0x8f0000b0, lambo_frame_begin},
        {0x8f0000b4, lambo_car_card},
        {0x8f0000b8, lambo_frame_end},
        {0x8f0000bc, lambo_mod_boot},
        {0x8f0000c0, lambo_pads_read},
        {0x8f0000c4, lambo_main_loop_wait},
        {0x8f0000c8, lambo_is_countdown_frozen},
        {0x8f0000cc, lambo_is_race_clock_frozen},
        {0x8f0000d0, osCreateMesgQueue_recomp},
        {0x8f0000d4, osCreateThread_recomp},
        {0x8f0000d8, osStartThread_recomp},
        {0x8f0000dc, osSetEventMesg_recomp},
        {0x8f0000e0, osRecvMesg_recomp},
        {0x8f0000e4, lambo_engine_sound},
        {0x8f0000e8, lambo_engine_sound_reset},
        {0x8f0000ec, lambo_course_step},
        {0x8f0000f0, lambo_wdc_draw_name},
        {0x8f0000f4, __osInitialize_common_recomp},
        {0x8f0000f8, osSetThreadPri_recomp},
        {0x8f0000fc, osPiStartDma_recomp},
        {0x8f000100, osSetIntMask_recomp},
        {0x8f000104, osGetThreadPri_recomp},
        {0x8f000108, osViSetEvent_recomp},
        {0x8f00010c, __osViInit_recomp},
        {0x8f000110, osSpTaskLoad_recomp},
        {0x8f000114, osSpTaskStartGo_recomp},
        {0x8f000118, osSpTaskYield_recomp},
        {0x8f00011c, osSpTaskYielded_recomp},
        {0x8f000120, osAiSetFrequency_recomp},
        {0x8f000124, osAiSetNextBuffer_recomp},
        {0x8f000128, osAiGetLength_recomp},
        {0x8f00012c, osSetTimer_recomp},
        {0x8f000130, lambo_scene_cone},
        {0x8f000134, lambo_launch_option},
        {0x8f000138, lambo_frame_run},
        {0x8f00013c, lambo_scene_radius},
        {0x8f000140, lambo_physics_option},
        {0x8f000144, lambo_physics_wheel},
        {0x8f000148, lambo_physics_wall},
        {0x8f000168, lambo_original_effects},
        {0x8f00016c, lambo_wall_touch},
        {0x8f000170, lambo_arcade_checkpoint_bonus},
        {0x8f000174, lambo_skip_copyright_screen},
        {0x8f000178, lambo_is_pak_automatic},
        {0x8f00017c, lambo_hud_style},
        {0x8f000180, lambo_ai_turn_speed},
        {0x8f000184, lambo_ai_mistake_ticks},
        {0x8f000188, lambo_music},
        {0x8f00018c, lambo_music_refresh},
        {0x8f000190, lambo_quick_restart},
        {0x8f000194, lambo_showroom},
        {0x8f000198, lambo_mirror_shown},
        {0x8f00019c, lambo_rival_option},
        {0x8f0001a0, lambo_race_grid_place},
        {0x8f00014c, lambo_physics_publish},
        {0x8f000150, lambo_get_tire_display},
        {0x8f000154, lambo_race_camera_view},
        {0x8f000158, lambo_race_camera_orbit},
        {0x8f00015c, lambo_get_sun_line},
        {0x8f000160, lambo_scene_lamp_begin},
        {0, nullptr}};
    recomp::overlays::register_manual_patch_symbols(manual_calls);
}
