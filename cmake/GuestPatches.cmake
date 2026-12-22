# Guest C is built by host Clang/LLD even when the port targets Android.
set(LAMBO_GUEST_CLANG "clang" CACHE STRING "Host Clang with MIPS target support")
set(LAMBO_GUEST_LINKER "ld.lld" CACHE STRING "Host LLVM linker")
set(LAMBO_GUEST_WSL_DISTRO "" CACHE STRING "Optional WSL distro for guest Clang/LLD")
set(LAMBO_GUEST_ZIG "$ENV{LAMBO_GUEST_ZIG}" CACHE STRING "Optional host Zig executable providing Clang/LLD")
set(LAMBO_GUEST_DIR "${CMAKE_CURRENT_BINARY_DIR}/guest")
set(LAMBO_GUEST_TOOL_ARGS --clang "${LAMBO_GUEST_CLANG}" --linker "${LAMBO_GUEST_LINKER}")
if(LAMBO_GUEST_WSL_DISTRO)
    list(APPEND LAMBO_GUEST_TOOL_ARGS --wsl-distro "${LAMBO_GUEST_WSL_DISTRO}")
endif()
if(LAMBO_GUEST_ZIG)
    list(APPEND LAMBO_GUEST_TOOL_ARGS --zig "${LAMBO_GUEST_ZIG}")
endif()
if(ANDROID)
    set(LAMBO_GUEST_RECOMPILER "${LAMBO_HOST_TOOLS}/N64Recomp${CMAKE_HOST_EXECUTABLE_SUFFIX}")
else()
    set(LAMBO_GUEST_RECOMPILER "$<TARGET_FILE:N64RecompCLI>")
endif()
# Every guest C file is part of the patch; a new one needs no edit here.
file(GLOB LAMBO_GUEST_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/guest/*.c" "${CMAKE_CURRENT_SOURCE_DIR}/guest/*.h")
add_custom_command(
    OUTPUT "${LAMBO_GUEST_DIR}/guest_patches.c" "${LAMBO_GUEST_DIR}/guest_patch_data.inc"
        "${LAMBO_GUEST_DIR}/recomp_overlays.inl" "${LAMBO_GUEST_DIR}/funcs.h"
    COMMAND ${LAMBO_PYTHON_EXECUTABLE} "${CMAKE_CURRENT_SOURCE_DIR}/scripts/build_guest_patches.py"
        --output "${LAMBO_GUEST_DIR}" --recompiler "${LAMBO_GUEST_RECOMPILER}" ${LAMBO_GUEST_TOOL_ARGS}
    DEPENDS scripts/build_guest_patches.py ${LAMBO_GUEST_SOURCES}
        guest/patches.ld guest/symbols.ld lamborghini.syms.toml "${LAMBO_GUEST_RECOMPILER}"
    VERBATIM)
add_library(GuestPatches STATIC "${LAMBO_GUEST_DIR}/guest_patches.c")
target_include_directories(GuestPatches PRIVATE src "${LAMBO_GUEST_DIR}" "${N64MR}/N64Recomp/include")
target_compile_options(GuestPatches PRIVATE -fno-strict-aliasing -Wno-unused-variable
    -fpatchable-function-entry=16 -falign-functions=16 $<$<C_COMPILER_ID:GNU>:-fno-ipa-icf>)

function(lambo_test_guest_functions target)
    set(output "${LAMBO_GUEST_DIR}/${target}.c")
    add_custom_command(OUTPUT "${output}"
        COMMAND ${LAMBO_PYTHON_EXECUTABLE} "${CMAKE_CURRENT_SOURCE_DIR}/tests/extract_guest_test_funcs.py"
            "${LAMBO_GUEST_DIR}/guest_patches.c" "${output}" ${ARGN}
        DEPENDS tests/extract_guest_test_funcs.py "${LAMBO_GUEST_DIR}/guest_patches.c"
        VERBATIM)
    target_sources(${target} PRIVATE "${output}")
    # Make runs a shared custom command once for each target that needs it, so
    # build the guest first instead of reading it while another target writes it.
    add_dependencies(${target} GuestPatches)
    target_include_directories(${target} PRIVATE "${LAMBO_GUEST_DIR}")
    target_compile_options(${target} PRIVATE -fno-strict-aliasing)
endfunction()

if(BUILD_TESTING AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Automobili Lamborghini (USA).z64")
    add_executable(lambo_guest_settings_tests tests/test_guest_settings.cpp src/lambo_guest_settings.cpp)
    target_include_directories(lambo_guest_settings_tests PRIVATE src "${N64MR}/N64Recomp/include")
    add_test(NAME lambo_guest_settings_abi COMMAND lambo_guest_settings_tests)
    add_executable(lambo_scene_seams_tests tests/test_scene_seams.cpp src/lambo_scene_seams.cpp)
    target_include_directories(lambo_scene_seams_tests PRIVATE src "${N64MR}/N64Recomp/include")
    add_test(NAME lambo_scene_seams_abi COMMAND lambo_scene_seams_tests)
    set(SCENE_REFERENCE_DIR "${CMAKE_CURRENT_BINARY_DIR}/scene-reference")
    add_custom_command(OUTPUT "${SCENE_REFERENCE_DIR}/scene_reference.c"
        COMMAND ${LAMBO_PYTHON_EXECUTABLE} "${CMAKE_CURRENT_SOURCE_DIR}/tests/build_scene_reference.py"
            "${LAMBO_GUEST_RECOMPILER}" "${SCENE_REFERENCE_DIR}"
        DEPENDS tests/build_scene_reference.py scripts/race_field_patches.py
            "Automobili Lamborghini (USA).z64" lamborghini.syms.toml "${LAMBO_GUEST_RECOMPILER}"
        VERBATIM)
    add_executable(lambo_scene_builder_parity_tests tests/test_scene_builder_parity.cpp
        "${SCENE_REFERENCE_DIR}/scene_reference.c")
    target_include_directories(lambo_scene_builder_parity_tests PRIVATE src "${LAMBO_GUEST_DIR}"
        "${SCENE_REFERENCE_DIR}" "${N64MR}/N64Recomp/include")
    lambo_test_guest_functions(lambo_scene_builder_parity_tests func_8000A6C0)
    add_test(NAME lambo_scene_builder_parity COMMAND lambo_scene_builder_parity_tests
        "${CMAKE_CURRENT_SOURCE_DIR}/Automobili Lamborghini (USA).z64")
    set(VEHICLE_REFERENCE_DIR "${CMAKE_CURRENT_BINARY_DIR}/vehicle-reference")
    add_custom_command(OUTPUT "${VEHICLE_REFERENCE_DIR}/vehicle_reference.c"
        COMMAND ${LAMBO_PYTHON_EXECUTABLE} "${CMAKE_CURRENT_SOURCE_DIR}/tests/build_vehicle_reference.py"
            "${LAMBO_GUEST_RECOMPILER}" "${VEHICLE_REFERENCE_DIR}"
        DEPENDS tests/build_vehicle_reference.py scripts/race_field_patches.py
            "Automobili Lamborghini (USA).z64" lamborghini.syms.toml "${LAMBO_GUEST_RECOMPILER}"
        VERBATIM)
    add_executable(lambo_vehicle_parity_tests tests/test_vehicle_update_parity.cpp
        "${VEHICLE_REFERENCE_DIR}/vehicle_reference.c"
        tests/vehicle_reference/lambo_analog_throttle.cpp tests/vehicle_reference/lambo_analog_brake.cpp
        tests/vehicle_reference/lambo_steering.cpp)
    target_include_directories(lambo_vehicle_parity_tests PRIVATE src "${LAMBO_GUEST_DIR}"
        "${VEHICLE_REFERENCE_DIR}" "${N64MR}/N64Recomp/include")
    # The harness stands in for the race/AI body, which is guest source too.
    lambo_test_guest_functions(lambo_vehicle_parity_tests func_80019D20
        --service func_8002D37C --service func_8002622C --service func_80028250)
    add_test(NAME lambo_vehicle_update_parity COMMAND lambo_vehicle_parity_tests
        "${CMAKE_CURRENT_SOURCE_DIR}/Automobili Lamborghini (USA).z64")
    set(RACE_AI_REFERENCE_DIR "${CMAKE_CURRENT_BINARY_DIR}/race-ai-reference")
    add_custom_command(OUTPUT "${RACE_AI_REFERENCE_DIR}/race_ai_reference.c"
        COMMAND ${LAMBO_PYTHON_EXECUTABLE} "${CMAKE_CURRENT_SOURCE_DIR}/tests/build_race_ai_reference.py"
            "${LAMBO_GUEST_RECOMPILER}" "${RACE_AI_REFERENCE_DIR}"
        DEPENDS tests/build_race_ai_reference.py scripts/race_field_patches.py
            "Automobili Lamborghini (USA).z64" lamborghini.syms.toml "${LAMBO_GUEST_RECOMPILER}"
        VERBATIM)
    add_executable(lambo_race_ai_parity_tests tests/test_race_ai_parity.cpp
        "${RACE_AI_REFERENCE_DIR}/race_ai_reference.c")
    target_include_directories(lambo_race_ai_parity_tests PRIVATE src "${LAMBO_GUEST_DIR}"
        "${RACE_AI_REFERENCE_DIR}" "${N64MR}/N64Recomp/include")
    lambo_test_guest_functions(lambo_race_ai_parity_tests func_8002D37C)
    add_test(NAME lambo_race_ai_parity COMMAND lambo_race_ai_parity_tests
        "${CMAKE_CURRENT_SOURCE_DIR}/Automobili Lamborghini (USA).z64")
    set(PHYSICS_REFERENCE_DIR "${CMAKE_CURRENT_BINARY_DIR}/physics-reference")
    add_custom_command(OUTPUT "${PHYSICS_REFERENCE_DIR}/physics_reference.c"
        COMMAND ${LAMBO_PYTHON_EXECUTABLE} "${CMAKE_CURRENT_SOURCE_DIR}/tests/build_physics_reference.py"
            "${LAMBO_GUEST_RECOMPILER}" "${PHYSICS_REFERENCE_DIR}"
        DEPENDS tests/build_physics_reference.py scripts/race_field_patches.py
            "Automobili Lamborghini (USA).z64" lamborghini.syms.toml "${LAMBO_GUEST_RECOMPILER}"
        VERBATIM)
    add_executable(lambo_vehicle_physics_parity_tests tests/test_vehicle_physics_parity.cpp
        "${PHYSICS_REFERENCE_DIR}/physics_reference.c")
    target_include_directories(lambo_vehicle_physics_parity_tests PRIVATE src "${LAMBO_GUEST_DIR}"
        "${PHYSICS_REFERENCE_DIR}" "${N64MR}/N64Recomp/include")
    lambo_test_guest_functions(lambo_vehicle_physics_parity_tests func_8001EC1C)
    add_test(NAME lambo_vehicle_physics_parity COMMAND lambo_vehicle_physics_parity_tests
        "${CMAKE_CURRENT_SOURCE_DIR}/Automobili Lamborghini (USA).z64")
    # The race-core and menu-screen bodies share one oracle builder and one harness.
    # `symbols` is one function or a quoted list of the functions in one source file.
    function(lambo_race_core_parity symbols test)
        cmake_parse_arguments(CORE "" "" "SOURCES;SERVICES" ${ARGN})
        list(JOIN symbols "," names)
        set(reference "${CMAKE_CURRENT_BINARY_DIR}/race-core-reference/${test}")
        add_custom_command(OUTPUT "${reference}/reference.c"
            COMMAND ${LAMBO_PYTHON_EXECUTABLE} "${CMAKE_CURRENT_SOURCE_DIR}/tests/build_race_core_reference.py"
                "${names}" "${LAMBO_GUEST_RECOMPILER}" "${reference}"
            DEPENDS tests/build_race_core_reference.py scripts/race_field_patches.py
                "Automobili Lamborghini (USA).z64" lamborghini.syms.toml "${LAMBO_GUEST_RECOMPILER}"
            VERBATIM)
        set(target lambo_${test}_parity_tests)
        add_executable(${target} "tests/test_${test}_parity.cpp" "${reference}/reference.c" ${CORE_SOURCES})
        target_include_directories(${target} PRIVATE src "${LAMBO_GUEST_DIR}" "${reference}"
            "${N64MR}/N64Recomp/include")
        if(NOT MSVC)
            target_link_libraries(${target} PRIVATE m)
        endif()
        set(services)
        foreach(service IN LISTS CORE_SERVICES)
            list(APPEND services --service ${service})
        endforeach()
        lambo_test_guest_functions(${target} ${symbols} ${services})
        add_test(NAME "lambo_${test}_parity" COMMAND ${target}
            "${CMAKE_CURRENT_SOURCE_DIR}/Automobili Lamborghini (USA).z64")
    endfunction()
    lambo_race_core_parity(func_80032450 race_camera SOURCES src/lambo_race_seams.cpp)
    lambo_race_core_parity(boot_pad_apply_calibration race_setup SOURCES src/lambo_race_seams.cpp
        SERVICES func_80011F70)
    lambo_race_core_parity(func_8005AC84 wall_collision)
    lambo_race_core_parity(func_8002622C engine_update SERVICES func_8001EC1C func_800170C4)
    lambo_race_core_parity(func_8002AE94 track_triggers)
    lambo_race_core_parity(func_80011F70 object_spawn)
    lambo_race_core_parity(func_800170C4 vehicle_motion SERVICES func_8005AC84)
    lambo_race_core_parity(func_80009158 pace_control)
    lambo_race_core_parity(func_80028250 route_progress SERVICES func_8002AE94)
    lambo_race_core_parity(func_80038D6C menu_screens
        SERVICES native_options_frame func_80042270 func_8000A6C0)
    lambo_race_core_parity("func_80011710;func_80011ADC;func_80012E7C;func_800131A8;func_80013328" object_lists
        SOURCES src/lambo_race_seams.cpp)
    lambo_race_core_parity("func_80029DCC;func_8002A070;func_8002807C;func_80014D50" car_effects)
    lambo_race_core_parity("func_80037780;func_80037BC0" car_pose)
    lambo_race_core_parity(func_8000637C field_roster SOURCES src/lambo_race_seams.cpp)
    lambo_race_core_parity("func_80010ED4;func_80014100;func_80014390;func_8005A7B0" track_ground)
    lambo_race_core_parity("func_800583B8;func_80058614;func_80058770" race_readouts)
    lambo_race_core_parity("func_8006D6C0;func_8006D8A4;func_8006E26C;func_8006E450;func_80070E48" pit_wheels)
    lambo_race_core_parity(func_800389A4 menu_scene)
    lambo_race_core_parity(func_80006018 task_submit SOURCES src/lambo_menu_seams.cpp)
    lambo_race_core_parity("func_800256C0;func_80025834" car_sounds)
    lambo_race_core_parity(func_8002A228 lap_times SOURCES src/lambo_menu_seams.cpp)
    lambo_race_core_parity(func_800657CC car_contact)
    lambo_race_core_parity(func_8003CD84 menu_setup SOURCES src/lambo_menu_seams.cpp)
    lambo_race_core_parity("func_800152BC;func_800165FC" skid_marks)
    lambo_race_core_parity(func_8000F068 smoke)
    lambo_race_core_parity(func_800102D8 sky SOURCES src/lambo_race_seams.cpp)
    lambo_race_core_parity(func_80036854 sun_flare SOURCES src/lambo_race_seams.cpp)
    lambo_race_core_parity(func_8004384C menu_flag)
    lambo_race_core_parity(func_8004C070 large_font)
    lambo_race_core_parity(func_80054FFC minimap)
    lambo_race_core_parity(func_80059C2C finish_banner)
    lambo_race_core_parity(func_800028D0 game_states)
    lambo_race_core_parity(BootLoadInitialAssets boot_loader)
    lambo_race_core_parity("func_80066F84;func_800670BC;func_800671F8;func_800673A0;func_80066EB4" sound_effects)
    lambo_race_core_parity("func_8003E998;func_8003EA34;func_80044E2C" circuit_menu)
    lambo_race_core_parity(func_80068390 unpack)
    lambo_race_core_parity(func_80056318 rev_counter)
    lambo_race_core_parity(func_80060DE4 contact_solver)
    lambo_race_core_parity(func_80071A10 pit_crew)
    lambo_race_core_parity(func_80045BDC cloth)
    lambo_race_core_parity("func_800400EC;func_800401F0;func_80041538" best_races
        SOURCES src/lambo_menu_seams.cpp)
    set(HUD_REFERENCE_DIR "${CMAKE_CURRENT_BINARY_DIR}/hud-reference")
    add_custom_command(OUTPUT "${HUD_REFERENCE_DIR}/hud_reference.c"
        COMMAND ${LAMBO_PYTHON_EXECUTABLE} "${CMAKE_CURRENT_SOURCE_DIR}/tests/build_hud_reference.py"
            "${LAMBO_GUEST_RECOMPILER}" "${HUD_REFERENCE_DIR}"
        DEPENDS tests/build_hud_reference.py scripts/race_field_patches.py
            "Automobili Lamborghini (USA).z64" lamborghini.syms.toml "${LAMBO_GUEST_RECOMPILER}"
        VERBATIM)
    # The production widescreen natives are linked under hud_host_* names so the
    # harness can record each presentation request before it runs.
    add_library(lambo_hud_dispatch_host OBJECT src/lambo_hud_widescreen.c)
    target_include_directories(lambo_hud_dispatch_host PRIVATE src lib/rt64/include
        "${N64MR}/N64Recomp/include")
    foreach(native split_wide_end pin_left pin_right pin_reset minimap_pin minimap_pin_2p
            minimap_reset quad_text_begin quad_left quad_right quad_quarter_left
            quad_quarter_right quad_none quad_panel_pin quad_panel_reset quad_text_end)
        target_compile_definitions(lambo_hud_dispatch_host PRIVATE
            "lambo_ws_${native}=hud_host_${native}")
    endforeach()
    add_executable(lambo_hud_dispatch_parity_tests tests/test_hud_dispatch_parity.cpp
        src/lambo_hud.cpp "${HUD_REFERENCE_DIR}/hud_reference.c"
        $<TARGET_OBJECTS:lambo_hud_dispatch_host>)
    target_include_directories(lambo_hud_dispatch_parity_tests PRIVATE src "${LAMBO_GUEST_DIR}"
        "${HUD_REFERENCE_DIR}" "${N64MR}/N64Recomp/include" "${N64MR}/ultramodern/include"
        "${N64MR}/thirdparty")
    if(NOT MSVC)
        target_link_libraries(lambo_hud_dispatch_parity_tests PRIVATE m)
    endif()
    lambo_test_guest_functions(lambo_hud_dispatch_parity_tests func_80050860)
    add_test(NAME lambo_hud_dispatch_parity COMMAND lambo_hud_dispatch_parity_tests
        "${CMAKE_CURRENT_SOURCE_DIR}/Automobili Lamborghini (USA).z64")
    set(FLOW_REFERENCE_DIR "${CMAKE_CURRENT_BINARY_DIR}/flow-reference")
    add_custom_command(OUTPUT "${FLOW_REFERENCE_DIR}/flow_reference.c"
        COMMAND ${LAMBO_PYTHON_EXECUTABLE} "${CMAKE_CURRENT_SOURCE_DIR}/tests/build_flow_reference.py"
            "${LAMBO_GUEST_RECOMPILER}" "${FLOW_REFERENCE_DIR}"
        DEPENDS tests/build_flow_reference.py scripts/race_field_patches.py
            "Automobili Lamborghini (USA).z64" lamborghini.syms.toml "${LAMBO_GUEST_RECOMPILER}"
        VERBATIM)
    add_executable(lambo_game_flow_parity_tests tests/test_game_flow_parity.cpp
        src/lambo_game_flow.cpp "${FLOW_REFERENCE_DIR}/flow_reference.c")
    target_include_directories(lambo_game_flow_parity_tests PRIVATE src "${LAMBO_GUEST_DIR}"
        "${FLOW_REFERENCE_DIR}" "${N64MR}/N64Recomp/include")
    # The harness stands in for the three callees that are guest source too.
    lambo_test_guest_functions(lambo_game_flow_parity_tests func_800030F8
        --service func_80019D20 --service func_8000A6C0 --service func_80050860
        --service func_80032450 --service boot_pad_apply_calibration --service func_80009158)
    add_test(NAME lambo_game_flow_parity COMMAND lambo_game_flow_parity_tests
        "${CMAKE_CURRENT_SOURCE_DIR}/Automobili Lamborghini (USA).z64")
    set(MENU_REFERENCE_DIR "${CMAKE_CURRENT_BINARY_DIR}/menu-reference")
    add_custom_command(OUTPUT "${MENU_REFERENCE_DIR}/menu_reference.c"
        COMMAND ${LAMBO_PYTHON_EXECUTABLE} "${CMAKE_CURRENT_SOURCE_DIR}/tests/build_menu_reference.py"
            "${LAMBO_GUEST_RECOMPILER}" "${MENU_REFERENCE_DIR}"
        DEPENDS tests/build_menu_reference.py "Automobili Lamborghini (USA).z64"
            lamborghini.syms.toml "${LAMBO_GUEST_RECOMPILER}"
        VERBATIM)
    add_executable(lambo_menu_parity_tests tests/test_menu_input_parity.cpp "${MENU_REFERENCE_DIR}/menu_reference.c")
    target_include_directories(lambo_menu_parity_tests PRIVATE src "${LAMBO_GUEST_DIR}"
        "${MENU_REFERENCE_DIR}" "${N64MR}/N64Recomp/include")
    lambo_test_guest_functions(lambo_menu_parity_tests func_800427D4)
    add_test(NAME lambo_menu_input_parity COMMAND lambo_menu_parity_tests)
    set(MENU_ITEMS_REFERENCE_DIR "${CMAKE_CURRENT_BINARY_DIR}/menu-items-reference")
    add_custom_command(OUTPUT "${MENU_ITEMS_REFERENCE_DIR}/menu_items_reference.c"
        COMMAND ${LAMBO_PYTHON_EXECUTABLE} "${CMAKE_CURRENT_SOURCE_DIR}/tests/build_menu_items_reference.py"
            "${LAMBO_GUEST_RECOMPILER}" "${MENU_ITEMS_REFERENCE_DIR}"
        DEPENDS tests/build_menu_items_reference.py "Automobili Lamborghini (USA).z64"
            lamborghini.syms.toml "${LAMBO_GUEST_RECOMPILER}"
        VERBATIM)
    add_executable(lambo_menu_items_parity_tests tests/test_menu_items_parity.cpp
        "${MENU_ITEMS_REFERENCE_DIR}/menu_items_reference.c")
    target_include_directories(lambo_menu_items_parity_tests PRIVATE src guest "${LAMBO_GUEST_DIR}"
        "${MENU_ITEMS_REFERENCE_DIR}" "${N64MR}/N64Recomp/include")
    lambo_test_guest_functions(lambo_menu_items_parity_tests func_80042270 native_options_frame
        native_options_adjust --service func_800427D4)
    add_test(NAME lambo_menu_items_parity COMMAND lambo_menu_items_parity_tests
        "${CMAKE_CURRENT_SOURCE_DIR}/Automobili Lamborghini (USA).z64")
    set(SELECTOR_REFERENCE_DIR "${CMAKE_CURRENT_BINARY_DIR}/selector-reference")
    add_custom_command(OUTPUT "${SELECTOR_REFERENCE_DIR}/selector_reference.c"
        "${SELECTOR_REFERENCE_DIR}/selector_categories.inc"
        COMMAND ${LAMBO_PYTHON_EXECUTABLE} "${CMAKE_CURRENT_SOURCE_DIR}/tests/build_vehicle_select_reference.py"
            "${LAMBO_GUEST_RECOMPILER}" "${SELECTOR_REFERENCE_DIR}"
        DEPENDS tests/build_vehicle_select_reference.py "Automobili Lamborghini (USA).z64"
            "${LAMBO_GUEST_RECOMPILER}"
        VERBATIM)
    add_executable(lambo_selector_parity_tests tests/test_vehicle_select_parity.cpp
        "${SELECTOR_REFERENCE_DIR}/selector_reference.c")
    target_include_directories(lambo_selector_parity_tests PRIVATE src "${LAMBO_GUEST_DIR}"
        "${SELECTOR_REFERENCE_DIR}" "${N64MR}/N64Recomp/include")
    lambo_test_guest_functions(lambo_selector_parity_tests func_8003F40C func_8003F56C)
    add_test(NAME lambo_vehicle_select_parity COMMAND lambo_selector_parity_tests)
    if(TARGET lambo_race_field_tests)
        lambo_test_guest_functions(lambo_race_field_tests func_80009158 func_8003CD84
            func_8004C070 func_80054FFC)
    endif()
    if(TARGET lambo_player_records_tests)
        lambo_test_guest_functions(lambo_player_records_tests func_8002A228 func_800401F0)
    endif()
    if(TARGET lambo_cheat_tests)
        lambo_test_guest_functions(lambo_cheat_tests func_8003CD84 func_8003F40C func_8003F56C)
    endif()
    set(PIT_REFERENCE_DIR "${CMAKE_CURRENT_BINARY_DIR}/pit-reference")
    add_custom_command(OUTPUT "${PIT_REFERENCE_DIR}/pit_reference.c"
        COMMAND ${LAMBO_PYTHON_EXECUTABLE} "${CMAKE_CURRENT_SOURCE_DIR}/tests/build_pit_reference.py"
            "${LAMBO_GUEST_RECOMPILER}" "${PIT_REFERENCE_DIR}"
        DEPENDS tests/build_pit_reference.py scripts/race_field_patches.py lamborghini.syms.toml
            "Automobili Lamborghini (USA).z64" "${LAMBO_GUEST_RECOMPILER}"
        VERBATIM)
    add_executable(lambo_pit_parity_tests tests/test_pit_stop_parity.cpp "${PIT_REFERENCE_DIR}/pit_reference.c")
    target_include_directories(lambo_pit_parity_tests PRIVATE src "${LAMBO_GUEST_DIR}" "${N64MR}/N64Recomp/include")
    lambo_test_guest_functions(lambo_pit_parity_tests func_8006B470)
    add_test(NAME lambo_pit_stop_parity COMMAND lambo_pit_parity_tests)
    add_executable(lambo_pit_stop_tests tests/test_automatic_pit_stops.cpp src/lambo_automatic_pit_stops.cpp)
    target_include_directories(lambo_pit_stop_tests PRIVATE src "${LAMBO_GUEST_DIR}"
        "${N64MR}/N64Recomp/include" "${N64MR}/ultramodern/include" "${N64MR}/thirdparty")
    lambo_test_guest_functions(lambo_pit_stop_tests func_8006B470)
    add_test(NAME lambo_automatic_pit_stops COMMAND lambo_pit_stop_tests)
endif()
