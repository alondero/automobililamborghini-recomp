# Calls from guest source to the port

Status: **Implemented**. The vanilla build is **Experimental**; see its limits below.

Guest C in `guest/` can call the port. Each call is declared once, in one of three
headers, together with what the original game does at that point. No other guest file
declares one.

- `HOST_ANSWER(declaration, retail)` is a question. `retail` is the original value.
- `HOST_EVENT(declaration)` tells the port that something happened.

A call crosses with the console's calling convention. `guest/symbols.ld` gives it an
address, and `src/lambo_guest_patches.cpp` binds that address to a host function. The
addresses are call identities, not memory. They are never reused.
`0x8F00002C` is retired: it was `lambo_scene_visibility_begin`. So is `0x8F00005C`,
`lambo_flow_fov`, which did not say which view asked.

## Add a call

1. Ask for one value, or report one event. Pass numbers, not pointers.
2. Declare it in the header that fits, with the original behavior.
3. Give it the next free address in `guest/symbols.ld`, and register it in
   `src/lambo_guest_calls.h` and `src/lambo_guest_patches.cpp`. A call that changes its
   meaning or its arguments is a new call: retire the old address in `RETIRED` in
   `tests/test_guest_host_seams.py`.
4. Add it to the table below. `tests/test_guest_host_seams.py` checks these steps.

These addresses are for the USA game. Do not use them, or USA memory addresses, in
[region-shared code](japanese-rom.md) or `lamborghini.jp.syms.toml`.

## Settings

[host_settings.h](../guest/host_settings.h). The host answers from its own state. It writes no
guest memory.

| Call | Address | Original behavior |
| --- | --- | --- |
| `lambo_vehicle_input` | `0x8F00000C` | 0; the steering settings hold the original dead zone, 4 |
| `lambo_ai_maneuver_cap_query` | `0x8F000014` | 100 |
| `lambo_ai_turn_speed` | `0x8F000180` | `authored` |
| `lambo_ai_mistake_ticks` | `0x8F000184` | `authored` |
| `lambo_rival_option` | `0x8F00019C` | `0` |
| `lambo_is_mirrored` | `0x8F0001A4` | `0` |
| `lambo_lap_record` | `0x8F0001A8` | `-1` |
| `lambo_lap_done` | `0x8F0001AC` | nothing |
| `lambo_car_paint` | `0x8F0001B0` | `0` |
| `lambo_get_automatic_pit_stops` | `0x8F000000` | `0` |
| `lambo_physics_option` | `0x8F000140` | `0` |
| `lambo_arcade_checkpoint_bonus` | `0x8F000170` | `0` |
| `lambo_get_extra_vehicles` | `0x8F000004` | `0` |
| `lambo_get_reverse_tracks` | `0x8F000094` | `0` |
| `lambo_is_countdown_frozen` | `0x8F0000C8` | `0` |
| `lambo_is_race_clock_frozen` | `0x8F0000CC` | `0` |
| `lambo_get_menu_stick_sensitivity` | `0x8F000008` | `1.0` |
| `lambo_skip_copyright_screen` | `0x8F000174` | `0` |
| `lambo_quick_restart` | `0x8F000190` | `0` |
| `lambo_showroom` | `0x8F000194` | `0.0f` |
| `lambo_mirror_shown` | `0x8F000198` | `0` |
| `lambo_option_value` | `0x8F000064` | `0` |
| `lambo_option_available` | `0x8F000068` | `0` |
| `lambo_option_step` | `0x8F00006C` | nothing |
| `lambo_race_grid_place` | `0x8F0001A0` | `entrant` |
| `lambo_race_grid_slot` | `0x8F00007C` | `authored` |
| `lambo_flow_view_fov` | `0x8F000164` | `authored` |
| `lambo_race_camera_distance` | `0x8F000074` | `authored` |
| `lambo_race_camera_height` | `0x8F000078` | `authored` |
| `lambo_race_camera_view` | `0x8F000154` | `authored` |
| `lambo_race_camera_orbit` | `0x8F000158` | `0` |
| `lambo_scene_radius` | `0x8F00013C` | `authored` |
| `lambo_scene_cone` | `0x8F000130` | `authored` |
| `lambo_scene_object_distance` | `0x8F000028` | `distance` |
| `lambo_scene_scenery` | `0x8F000034` | `authored` |
| `lambo_scene_row_entry` | `0x8F000038` | `authored` |
| `lambo_scene_row_more` | `0x8F00003C` | `authored` |
| `lambo_scene_drawn_slot` | `0x8F000048` | `count` |
| `lambo_flow_sky_visible` | `0x8F000060` | `authored` |
| `lambo_original_effects` | `0x8F000168` | `1` |
| `lambo_is_sun_hidden` | `0x8F0000AC` | `0` |
| `lambo_get_sun_line` | `0x8F00015C` | `authored` |
| `lambo_scene_row_residual` | `0x8F000040` | `0` |
| `lambo_scene_near_row` | `0x8F000044` | `0` |
| `lambo_get_map_percent` | `0x8F0000A4` | `100` |
| `lambo_hud_style` | `0x8F00017C` | `HUD_STYLE_ORIGINAL` |
| `lambo_hud_blue_bar_removed` | `0x8F000054` | `0` |
| `lambo_is_pak_automatic` | `0x8F000178` | `0` |
| `lambo_get_tire_display` | `0x8F000150` | `0` |
| `lambo_get_digit_texture` | `0x8F0000A8` | `address` |

## Presentation

[host_presentation.h](../guest/host_presentation.h). The host may append display-list
commands, or play a sound.

| Call | Address | Original behavior |
| --- | --- | --- |
| `lambo_flow_seam` | `0x8F000058` | nothing |
| `lambo_hud_anchor` | `0x8F000050` | nothing |
| `lambo_emitter_begin` | `0x8F00009C` | nothing |
| `lambo_emitter_end` | `0x8F0000A0` | nothing |
| `lambo_scene_begin` | `0x8F000018` | nothing |
| `lambo_scene_end` | `0x8F00001C` | nothing |
| `lambo_scene_object_begin` | `0x8F000020` | nothing |
| `lambo_scene_object_end` | `0x8F000024` | nothing |
| `lambo_scene_lamp_begin` | `0x8F000160` | nothing |
| `lambo_scene_road` | `0x8F000030` | nothing |
| `lambo_scene_spray` | `0x8F00004C` | nothing |
| `lambo_wall_touch` | `0x8F00016C` | nothing |
| `lambo_ghost` | `0x8F0001B4` | `-1` |
| `lambo_watch` | `0x8F0001B8` | `0.0` |
| `lambo_car_card` | `0x8F0000B4` | nothing |
| `lambo_wdc_draw_name` | `0x8F0000F0` | nothing |
| `lambo_music` | `0x8F000188` | `volume` |
| `lambo_music_refresh` | `0x8F00018C` | `-1` |
| `lambo_engine_sound` | `0x8F0000E4` | `0` |
| `lambo_engine_sound_reset` | `0x8F0000E8` | nothing |
| `lambo_vehicle_observe` | `0x8F000010` | nothing |
| `lambo_physics_wheel` | `0x8F000144` | nothing |
| `lambo_physics_wall` | `0x8F000148` | nothing |
| `lambo_physics_publish` | `0x8F00014C` | nothing |

## Lifecycle

[host_lifecycle.h](../guest/host_lifecycle.h). The host may change guest memory here.

| Call | Address | Original behavior |
| --- | --- | --- |
| `lambo_mod_boot` | `0x8F0000BC` | nothing |
| `lambo_pads_read` | `0x8F0000C0` | nothing |
| `lambo_main_loop_wait` | `0x8F0000C4` | nothing |
| `lambo_half_retrace` | `0x8F0001BC` | `0` |
| `lambo_frame_begin` | `0x8F0000B0` | `FRAME_RUN` |
| `lambo_launch_option` | `0x8F000134` | `LAUNCH_KEEP` |
| `lambo_frame_run` | `0x8F000138` | nothing |
| `lambo_frame_end` | `0x8F0000B8` | nothing |
| `lambo_task_publish` | `0x8F000084` | nothing |
| `lambo_race_seam` | `0x8F000070` | nothing |
| `lambo_race_roster` | `0x8F000080` | `0` |
| `lambo_name_seed` | `0x8F000098` | nothing |
| `lambo_name_save` | `0x8F000088` | nothing |
| `lambo_name_restore` | `0x8F00008C` | nothing |
| `lambo_course_step` | `0x8F0000EC` | nothing |

The runtime's console functions, such as `osSendMesg_recomp`, are bound in the same way.
They are part of the console, not of the port, and both builds use them.

## The vanilla build

`LAMBO_GUEST_VANILLA` replaces every call above with its original behavior at compile
time. The guest then refers to no host function. It also leaves out the Port settings
menus, the wide-screen bracket of the lens flare and the wait for menu frames before a
race.

~~~text
python scripts/build_guest_patches.py --vanilla --output build-vanilla --recompiler path/to/N64Recomp
cmake -DLAMBO_GUEST_VANILLA=ON ...
~~~

Use it to find out whether a fault is in the reconstruction or in a port feature.

It is not a build of the untouched cartridge. The expanded race tables, larger object
pools and other fixes that are part of the guest source stay.

What has been checked:

- Both configurations compile. No vanilla object refers to a `lambo_` function, and a
  source without host calls gives the same object in both. This runs without a ROM where
  Clang has MIPS support.
- Every object that differs was compared with the guest source before this change, in an
  emulator, on generated RAM states with each host call giving its original answer. No
  difference was found. The states do not reach every branch.
- The ROM oracles pass on both builds. An oracle of the vanilla build is the cartridge's
  code without the hooks that call the port; `tests/reference_hooks.py` removes them. It
  keeps the fixes that are part of the guest source. Checks that only prove a host call
  was made are left out of the vanilla build, and missed branches are printed there but
  do not fail the test.
- The vanilla game builds. It showed the title and ran the demo race with the RT64
  renderer on a software Vulkan driver.

What has not:

- Nobody has driven the vanilla game. The scenario runner cannot: its warp and its
  recorded input use the calls that this build removes.
