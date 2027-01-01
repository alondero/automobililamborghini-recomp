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
option(LAMBO_GUEST_VANILLA "Compile guest source without port services; see docs/guest-host-seams.md" OFF)
if(LAMBO_GUEST_VANILLA)
    list(APPEND LAMBO_GUEST_TOOL_ARGS --vanilla)
endif()
# The oracles of a vanilla build leave out the hooks that call the port.
set(LAMBO_REFERENCE_PYTHON ${CMAKE_COMMAND} -E env "LAMBO_GUEST_VANILLA=$<BOOL:${LAMBO_GUEST_VANILLA}>"
    "${LAMBO_PYTHON_EXECUTABLE}")
if(ANDROID OR LAMBO_PS5)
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
    if(LAMBO_GUEST_VANILLA)
        target_compile_definitions(${target} PRIVATE LAMBO_GUEST_VANILLA)
    endif()
endfunction()

# Needs generated output for the guest build, but no ROM.
if(BUILD_TESTING AND NOT LAMBO_GUEST_VANILLA)
    add_executable(lambo_tire_display_tests tests/test_tire_display.cpp)
    target_include_directories(lambo_tire_display_tests PRIVATE src "${N64MR}/N64Recomp/include")
    if(NOT MSVC)
        target_link_libraries(lambo_tire_display_tests PRIVATE m)
    endif()
    lambo_test_guest_functions(lambo_tire_display_tests func_80050860)
    add_test(NAME lambo_tire_display COMMAND lambo_tire_display_tests)
endif()

if(BUILD_TESTING AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Automobili Lamborghini (USA).z64")
    add_executable(lambo_guest_settings_tests tests/test_guest_settings.cpp src/lambo_guest_settings.cpp)
    target_include_directories(lambo_guest_settings_tests PRIVATE src "${N64MR}/N64Recomp/include")
    add_test(NAME lambo_guest_settings_abi COMMAND lambo_guest_settings_tests)
    add_executable(lambo_scene_seams_tests tests/test_scene_seams.cpp src/lambo_scene_seams.cpp)
    target_include_directories(lambo_scene_seams_tests PRIVATE src "${N64MR}/N64Recomp/include")
    add_test(NAME lambo_scene_seams_abi COMMAND lambo_scene_seams_tests)
    if(NOT LAMBO_GUEST_VANILLA)
        add_executable(lambo_race_launch_tests tests/test_race_launch.cpp)
        target_include_directories(lambo_race_launch_tests PRIVATE src "${N64MR}/N64Recomp/include")
        lambo_test_guest_functions(lambo_race_launch_tests func_800028D0)
        add_test(NAME lambo_race_launch COMMAND lambo_race_launch_tests)
        add_executable(lambo_quick_restart_tests tests/test_quick_restart.cpp src/lambo_quick_restart.cpp src/lambo_log.cpp)
        target_include_directories(lambo_quick_restart_tests PRIVATE src "${N64MR}/N64Recomp/include"
            "${N64MR}/librecomp/include" "${N64MR}/ultramodern/include" "${N64MR}/thirdparty")
        lambo_test_guest_functions(lambo_quick_restart_tests func_800028D0)
        add_test(NAME lambo_quick_restart COMMAND lambo_quick_restart_tests)
        add_executable(lambo_brake_lamp_tests tests/test_brake_lamp.cpp src/lambo_interpolation.cpp)
        target_include_directories(lambo_brake_lamp_tests PRIVATE src lib/rt64/include "${N64MR}/N64Recomp/include")
        lambo_test_guest_functions(lambo_brake_lamp_tests func_80019D20 func_80029DCC func_8002A070
            func_80012E7C func_800131A8 func_8000A6C0)
        add_test(NAME lambo_brake_lamp COMMAND lambo_brake_lamp_tests
            "${CMAKE_CURRENT_SOURCE_DIR}/Automobili Lamborghini (USA).z64")
    endif()
    set(SCENE_REFERENCE_DIR "${CMAKE_CURRENT_BINARY_DIR}/scene-reference")
    add_custom_command(OUTPUT "${SCENE_REFERENCE_DIR}/scene_reference.c"
        COMMAND ${LAMBO_REFERENCE_PYTHON} "${CMAKE_CURRENT_SOURCE_DIR}/tests/build_scene_reference.py"
            "${LAMBO_GUEST_RECOMPILER}" "${SCENE_REFERENCE_DIR}"
        DEPENDS tests/build_scene_reference.py tests/reference_hooks.py scripts/race_field_patches.py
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
        COMMAND ${LAMBO_REFERENCE_PYTHON} "${CMAKE_CURRENT_SOURCE_DIR}/tests/build_vehicle_reference.py"
            "${LAMBO_GUEST_RECOMPILER}" "${VEHICLE_REFERENCE_DIR}"
        DEPENDS tests/build_vehicle_reference.py tests/reference_hooks.py scripts/race_field_patches.py
            "Automobili Lamborghini (USA).z64" lamborghini.syms.toml "${LAMBO_GUEST_RECOMPILER}"
        VERBATIM)
    add_executable(lambo_vehicle_parity_tests tests/test_vehicle_update_parity.cpp
        "${VEHICLE_REFERENCE_DIR}/vehicle_reference.c"
        tests/vehicle_reference/lambo_analog_throttle.cpp tests/vehicle_reference/lambo_steering.cpp)
    target_include_directories(lambo_vehicle_parity_tests PRIVATE src "${LAMBO_GUEST_DIR}"
        "${VEHICLE_REFERENCE_DIR}" "${N64MR}/N64Recomp/include")
    # The harness stands in for the race/AI body, which is guest source too.
    lambo_test_guest_functions(lambo_vehicle_parity_tests func_80019D20
        --service func_8002D37C --service func_8002622C --service func_80028250)
    add_test(NAME lambo_vehicle_update_parity COMMAND lambo_vehicle_parity_tests
        "${CMAKE_CURRENT_SOURCE_DIR}/Automobili Lamborghini (USA).z64")
    set(RACE_AI_REFERENCE_DIR "${CMAKE_CURRENT_BINARY_DIR}/race-ai-reference")
    add_custom_command(OUTPUT "${RACE_AI_REFERENCE_DIR}/race_ai_reference.c"
        COMMAND ${LAMBO_REFERENCE_PYTHON} "${CMAKE_CURRENT_SOURCE_DIR}/tests/build_race_ai_reference.py"
            "${LAMBO_GUEST_RECOMPILER}" "${RACE_AI_REFERENCE_DIR}"
        DEPENDS tests/build_race_ai_reference.py tests/reference_hooks.py scripts/race_field_patches.py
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
        COMMAND ${LAMBO_REFERENCE_PYTHON} "${CMAKE_CURRENT_SOURCE_DIR}/tests/build_physics_reference.py"
            "${LAMBO_GUEST_RECOMPILER}" "${PHYSICS_REFERENCE_DIR}"
        DEPENDS tests/build_physics_reference.py tests/reference_hooks.py scripts/race_field_patches.py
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
        cmake_parse_arguments(CORE "" "" "SOURCES;SERVICES;EXTRA_ROOTS" ${ARGN})
        list(JOIN symbols "," names)
        set(reference "${CMAKE_CURRENT_BINARY_DIR}/race-core-reference/${test}")
        add_custom_command(OUTPUT "${reference}/reference.c"
            COMMAND ${LAMBO_REFERENCE_PYTHON} "${CMAKE_CURRENT_SOURCE_DIR}/tests/build_race_core_reference.py"
                "${names}" "${LAMBO_GUEST_RECOMPILER}" "${reference}"
            DEPENDS tests/build_race_core_reference.py tests/reference_hooks.py scripts/race_field_patches.py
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
        lambo_test_guest_functions(${target} ${symbols} ${CORE_EXTRA_ROOTS} ${services})
        add_test(NAME "lambo_${test}_parity" COMMAND ${target}
            "${CMAKE_CURRENT_SOURCE_DIR}/Automobili Lamborghini (USA).z64")
    endfunction()
    if(NOT LAMBO_GUEST_VANILLA)
        add_executable(lambo_physics_rate_tests tests/test_physics_rate.cpp)
        target_include_directories(lambo_physics_rate_tests PRIVATE src "${N64MR}/N64Recomp/include")
        lambo_test_guest_functions(lambo_physics_rate_tests func_8002622C func_8001EC1C func_800170C4
            func_8005AC84 func_80037780 func_80037BC0 --service func_80014390 --service func_8005A7B0)
        add_test(NAME lambo_physics_rate COMMAND lambo_physics_rate_tests
            "${CMAKE_CURRENT_SOURCE_DIR}/Automobili Lamborghini (USA).z64")
        add_executable(lambo_native_tick_rate_tests tests/test_native_tick_rate.cpp)
        target_include_directories(lambo_native_tick_rate_tests PRIVATE src "${N64MR}/N64Recomp/include")
        lambo_test_guest_functions(lambo_native_tick_rate_tests func_80019D20 open_update close_tick continue_vehicles
            take_retrace next_tick raise_cars lower_cars func_8002622C func_8001EC1C func_800170C4 func_8005AC84 func_80037780 func_80037BC0
            func_800657CC
            func_80060DE4 func_80064EEC func_80064F64 func_80064FA8 func_800651BC func_800652D0 func_80065344
            func_80065408 func_8006550C func_800655FC func_80065678 func_8005ED04 func_8005FF48 func_8005FF9C
            func_8006002C func_80062CFC func_80062E9C func_800632C8 func_800636F4 func_80063810 func_80063950
            func_80063AE8 func_80064294 func_800644A0 func_8005EBF4 func_8005EEA0 func_8005F12C func_8005F524
            func_80062854 func_80062B04 func_80062C34 func_80063A60 func_80063D58 func_8005E660 func_8005E86C
            func_8005F81C func_8005F874 func_8005F8D0 func_8005FABC func_8005FB34 func_80060464 func_80064980
            func_80065710 func_80063DF8 func_80063F3C func_8006406C func_80064104 func_80064150 func_80064184
            func_8006424C
            --service func_80014390 --service func_8005A7B0)
        add_test(NAME lambo_native_tick_rate COMMAND lambo_native_tick_rate_tests
            "${CMAKE_CURRENT_SOURCE_DIR}/Automobili Lamborghini (USA).z64")
        add_executable(lambo_ai_pace_modes_tests tests/test_ai_pace_modes.cpp src/lambo_rivals.cpp src/lambo_log.cpp)
        target_include_directories(lambo_ai_pace_modes_tests PRIVATE src "${N64MR}/N64Recomp/include"
            "${N64MR}/ultramodern/include" "${N64MR}/thirdparty")
        lambo_test_guest_functions(lambo_ai_pace_modes_tests func_80009158 func_8002622C func_8001EC1C func_800170C4
            func_8005AC84 func_80037780 func_80037BC0 --service func_80014390 --service func_8005A7B0)
        add_test(NAME lambo_ai_pace_modes COMMAND lambo_ai_pace_modes_tests
            "${CMAKE_CURRENT_SOURCE_DIR}/Automobili Lamborghini (USA).z64")
    endif()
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
        SERVICES native_options_frame func_80042270 func_8000A6C0 load_save_records)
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
    lambo_race_core_parity(func_8003CD84 menu_setup SOURCES src/lambo_menu_seams.cpp
        SERVICES answer_automatic_prompt)
    lambo_race_core_parity("func_800152BC;func_800165FC" skid_marks)
    lambo_race_core_parity(func_8000F068 smoke)
    lambo_race_core_parity(func_800102D8 sky SOURCES src/lambo_race_seams.cpp)
    lambo_race_core_parity(func_80036854 sun_flare SOURCES src/lambo_race_seams.cpp)
    lambo_race_core_parity(func_8004384C menu_flag)
    lambo_race_core_parity(func_8004C070 large_font)
    lambo_race_core_parity(func_80054FFC minimap)
    lambo_race_core_parity(func_80059C2C finish_banner)
    lambo_race_core_parity(func_800028D0 game_states)
    lambo_race_core_parity(BootLoadInitialAssets boot_loader SERVICES continue_update)
    lambo_race_core_parity("func_80066F84;func_800670BC;func_800671F8;func_800673A0;func_80066EB4" sound_effects)
    lambo_race_core_parity("func_8003E998;func_8003EA34;func_80044E2C" circuit_menu)
    lambo_race_core_parity(func_80068390 unpack)
    lambo_race_core_parity(func_80056318 rev_counter)
    lambo_race_core_parity(func_80060DE4 contact_solver)
    lambo_race_core_parity(func_80071A10 pit_crew)
    lambo_race_core_parity(func_80045BDC cloth)
    lambo_race_core_parity("func_800400EC;func_800401F0;func_80041538" best_races
        SOURCES src/lambo_menu_seams.cpp)
    lambo_race_core_parity("func_80076870;func_800768B0;func_80078FE8;func_80079468;func_800794B8;func_80079890;\
func_800798C0;func_8007FCB0;func_8007FD5C;func_8007FDCC;func_8007FEF0;func_8007FF7C" audio_base)
    lambo_race_core_parity("func_800798E4;func_8007991C;func_80079A98;func_80079AF0;func_80079B28;func_80079B88;\
func_80079BA0;func_80079BD8;func_80080690;func_80080880" audio_mixer)
    lambo_race_core_parity("func_80067770;func_80067B98;func_80067CF0;func_80067F5C;func_80067FB4;func_80068230;\
func_8006828C" audio_thread)
    lambo_race_core_parity("func_80080040;func_80080128;func_80080270;func_80080300;func_80080390;func_80080430;\
func_800804C0;func_80080560;func_800805E0;func_80080730;func_80080780;func_80080870" audio_voices)
    lambo_race_core_parity("BootMain;BootIdleThread;func_80008E08;func_8000A520;func_8000A5FC" boot_threads)
    lambo_race_core_parity("func_80064EEC;func_80064F64;func_80064FA8;func_800651BC;func_800652D0;func_80065344;\
func_800653C0;func_80065408;func_8006550C;func_800655FC;func_80065678" contact_angles)
    lambo_race_core_parity("func_8005ED04;func_8005FF48;func_8005FF9C;func_8006002C;func_80062CFC;func_80062E9C;\
func_800632C8;func_800636F4;func_80063810;func_80063950;func_80063AE8;func_80064294;func_800644A0" contact_group)
    lambo_race_core_parity("func_8005EBF4;func_8005EEA0;func_8005F12C;func_8005F524;func_80062854;func_80062B04;\
func_80062C34;func_80063A60;func_80063D58" contact_response)
    lambo_race_core_parity("func_8005E660;func_8005E86C;func_8005F81C;func_8005F874;func_8005F8D0;func_8005FABC;\
func_8005FB34;func_80060464;func_80064980;func_80065710" contact_search)
    lambo_race_core_parity("func_80063DF8;func_80063E68;func_80063ED8;func_80063F3C;func_8006406C;func_80064104;\
func_80064128;func_80064150;func_80064184;func_8006424C;func_80064DE0" contact_vectors)
    lambo_race_core_parity("func_800740E0;func_80079950;func_8007E490;func_8007ED10;func_8007EE98;func_8007F200;\
func_8007F240;func_8007F280;func_80086110;func_80086510" device_managers)
    lambo_race_core_parity("func_80008E90;func_80008ECC;func_80009008" effect_stops)
    lambo_race_core_parity("func_80011F68;func_80013198;func_800131A0;func_80013320;func_800140F8;func_80014D48;\
func_800152B4;func_800165F4;func_80038490;func_8003E690;func_8003E6C8;func_8003EA2C;func_8003EAC8;func_8003EB14;\
func_8003EB60;func_8003EC14;func_8003EC50;func_8003ECCC;func_8003ED48;func_8003EDC8;func_8003EE48;func_8003EE88;\
func_8003EEC8;func_8003F2FC;func_8003F3D4;func_8003F564;func_8003F6C4;func_8003FD38;func_8003FD6C;func_8003FE90;\
func_8003FFB8;func_80040040;func_80040858;func_80040860;func_800414B8;func_8004EEC0;func_8004EF04;func_80064148;\
func_80064FA0;func_8006827C;func_80068284;func_8006A908;func_8006ABC0;func_8006ABC8;func_8006ABD0;func_800746E4;\
func_800746EC;func_800746F4;func_800746FC;func_8007698C;func_80076994;func_80077020;func_80077028;func_800777E8;\
func_80078FE0;func_80079A90" empty_functions)
    lambo_race_core_parity("func_80075720;func_80075730;func_800758F0;func_80075C30;func_8007FC20" float_math)
    lambo_race_core_parity("func_80073A34;func_80075190;func_800751E4;func_80075230;func_80075278;func_800752D0;\
func_80075500;func_80075560;func_800756B4;func_80075E90;func_80076024;func_80076080;func_80076338;func_800763B0;\
func_800767F0;func_8007F830;func_8007F930;func_8007F9B8;func_8007F9E8" matrix_math)
    lambo_race_core_parity("func_8003E680;func_8003E698;func_8003E6D0;func_8003E704;func_8003E738;func_8003E778;\
func_8003E7B8;func_8003E7E0;func_8003E874;func_8003E8A8;func_8003E8DC;func_8003E910;func_8003E940;func_8003EAD0;\
func_8003EB1C;func_8003EB68;func_8003EB98;func_8003EBCC;func_8003EC1C;func_8003EC58;func_8003ECD4;func_8003ED50;\
func_8003EDD0;func_8003EE50;func_8003EE90;func_8003EED0;func_8003F138;func_8003F304;func_8003F3DC;func_8003F6CC;\
func_8003F778;func_8003F7A0;func_8003F7C8;func_8003F7F0;func_8003F8A4;func_8003F944;func_8003F9DC;func_8003FA78;\
func_8003FB34;func_8003FBE4;func_8003FC50;func_8003FCB0;func_8003FD40;func_8003FD74;func_8003FE98;func_8003FFC0;\
func_80040048;func_800414C0;func_8004177C;func_800419E0;func_80041BB4;func_80041BE4" menu_buttons)
    lambo_race_core_parity("func_8004CCB4;func_8004D468;func_8004D734;func_8004DB08" menu_fonts)
    lambo_race_core_parity("func_800486D8;func_80049024;func_80049894;func_8004A25C;func_8004A9B8;func_8004AC90;\
func_8004AFD8" menu_panel)
    lambo_race_core_parity("func_80066C10;func_80066D48;func_80067328;func_80067428;func_800674C0;func_80067630;\
func_80067658;func_800676B4;func_80067720" music_player)
    lambo_race_core_parity("func_80074D30;func_80074DF4;func_80074E9C" pad_reading)
    lambo_race_core_parity("func_8007ADE4;func_8007AF60;func_80083EFC;func_80083F70;func_8008418C;func_80084D60;\
func_80084E10;func_80084EE0;func_800850E4" pak_blocks)
    lambo_race_core_parity("func_80069710;func_80069E7C;func_80069ED8;func_80069F44;func_8006A05C;func_8006A0D4;\
func_8006A22C;func_8006A4BC;func_8006A684" pak_files)
    lambo_race_core_parity("func_8004EC98;func_8004ED64;func_8004EE54;func_8004EE90;func_8004EEC8;func_8004EF0C;\
func_8004F5F0;func_8004FBDC;func_8004FE54;func_80050274;func_800506C8;func_80050778" pak_menu
        EXTRA_ROOTS answer_automatic_prompt)
    lambo_race_core_parity("func_8007B130;func_8007B1F0;func_8007B340;func_8007B490;func_8007BDE0;func_8007BFA0;\
func_8007C424;func_8007C688;func_8007C750;func_8007C84C;func_8007CC50;func_8007CF30;func_8007D168" pak_notes)
    lambo_race_core_parity("func_8004DCC0;func_8004DDE8" pak_screens)
    lambo_race_core_parity("func_8007A8A0;func_8007B780;func_8007B9E0;func_80083210;func_8008326C;func_800832D4;\
func_800836EC;func_80083884;func_80083AE0;func_80083BDC;func_80084300;func_800849C4;func_80084B78" pak_volume)
    lambo_race_core_parity(func_8006AB20 pit_entry)
    lambo_race_core_parity("func_8006EC64;func_8006FC68;func_800717E0" pit_gauges)
    lambo_race_core_parity("func_8006CA74;func_8006CEC8;func_8006DA84;func_8006E630;func_8006E968;func_80070FF8;\
func_80071148;func_800716B8;func_80072EF8" pit_scene)
    lambo_race_core_parity("func_8006ABD8;func_8006AE7C;func_8006B320" pit_sounds)
    lambo_race_core_parity("func_80014AC0;func_80037F5C" plane_geometry)
    lambo_race_core_parity("func_800139DC;func_80013F88;func_80031960;func_80031998" puff_scripts)
    lambo_race_core_parity("func_80058464;func_80058530;func_80058C48;func_80059564" race_signs)
    lambo_race_core_parity("func_80040868;func_80041C14;func_80041E04;func_8005464C;func_8005482C;func_80054BCC" record_times)
    lambo_race_core_parity("func_8007A170;func_8007A368;func_8007A438;func_8007A530;func_8007A6D0;func_8007A7CC;\
func_8007F6C0;func_8007F710;func_8007F754;func_80083100" serial_ports)
    lambo_race_core_parity("func_80015044;func_80015E90;func_800161AC" skid_mark_ring)
    lambo_race_core_parity("func_80077030;func_80077228;func_80078FA0;func_80078FBC;func_80078FD8;func_80079034;\
func_800791B8;func_800792D8;func_800793BC;func_80079410;func_800794E8" song_data)
    lambo_race_core_parity("func_80077660;func_800776B4;func_80077734;func_800777F0;func_80077814;func_8007789C;\
func_800779C8;func_80077A70;func_80077AE0;func_80077BBC;func_80077C34;func_80077C7C;func_80077CF0;func_80077D60;\
func_80077E5C;func_8007867C;func_80078CA0;func_80078DA4;func_80078E14;func_800795C0;func_80079600;func_80079640;\
func_80079680;func_800796C0;func_800796F0" song_player)
    lambo_race_core_parity("func_80076910;func_8007699C;func_80076EE4;func_80077124;func_80077270;func_80077310;\
func_80077360;func_80077390;func_800773B0;func_800773D0;func_80077430;func_80077490;func_800774F0;func_80077550;\
func_800775C0;func_80077610" sound_player)
    lambo_race_core_parity("func_80080C40;func_80080CE0;func_80086A30;func_80086AD8;func_80086B90;func_80086D18;\
func_80086EA4;func_800870C8;func_80087324;func_8008733C" synth_effects)
    lambo_race_core_parity("func_80080B9C;func_80082160;func_80082188;func_80082274;func_80082354;func_80082524;\
func_800827BC;func_8008286C" synth_envelope)
    lambo_race_core_parity("func_80079E70;func_80081120" synth_setup)
    lambo_race_core_parity("func_80080980;func_800809C4;func_80080A18;func_80080A6C;func_80080AF4;func_800811C0;\
func_800811F0;func_80081310;func_800814E4;func_80081890;func_800819BC;func_80081E60;func_80081F4C;func_80082DC0;\
func_80082DF0;func_80082ED0;func_80082F04;func_80086990;func_80086A10" synth_voices)
    lambo_race_core_parity("func_80074380;func_800743D0;func_80074470;func_80074654;func_80074704;func_80074884;\
func_80074AB0;func_80074AB8;func_80074B40;func_80074B90" task_scheduler)
    lambo_race_core_parity("func_80038110;func_800383A8;func_80038498;func_80038520;func_80038598;func_80038794;\
func_80038818;func_80038BD8;func_80038C88;func_80038CD4;func_80038D20;func_800454DC" title_screens)
    lambo_race_core_parity("func_80073DD0;func_80075C60;func_80082F90" video_clock)
    lambo_race_core_parity("func_8007DD80;func_8007DDAC;func_8007DDE8;func_8007DE24;func_8007DE50;func_8007DE8C;\
func_8007DEE8;func_8007DF18;func_8007DF78;func_8007E014" wide_integers)
    # System library source that the game does not link; tests/mips_parity.h interprets both versions.
    set(LAMBO_LIBRARY_TOOL_ARGS --clang "${LAMBO_GUEST_CLANG}" --linker "${LAMBO_GUEST_LINKER}")
    if(LAMBO_GUEST_ZIG)
        list(APPEND LAMBO_LIBRARY_TOOL_ARGS --zig "${LAMBO_GUEST_ZIG}")
    endif()
    function(lambo_library_parity symbols test)
        list(JOIN symbols "," names)
        string(REGEX REPLACE "^os_" "" file ${test})
        set(output "${CMAKE_CURRENT_BINARY_DIR}/library-reference/${test}")
        add_custom_command(OUTPUT "${output}/library_code.inc"
            COMMAND ${LAMBO_PYTHON_EXECUTABLE} "${CMAKE_CURRENT_SOURCE_DIR}/tests/build_library_code.py"
                "${CMAKE_CURRENT_SOURCE_DIR}/guest/os/${file}.c" "${output}" "${names}"
                ${LAMBO_LIBRARY_TOOL_ARGS}
            DEPENDS tests/build_library_code.py guest/os/${file}.c ${LAMBO_LIBRARY_HEADERS} lamborghini.syms.toml
            VERBATIM)
        set(target lambo_${test}_parity_tests)
        add_executable(${target} "tests/test_${test}_parity.cpp" "${output}/library_code.inc")
        target_include_directories(${target} PRIVATE "${output}")
        add_test(NAME "lambo_${test}_parity" COMMAND ${target}
            "${CMAKE_CURRENT_SOURCE_DIR}/Automobili Lamborghini (USA).z64")
    endfunction()
    file(GLOB LAMBO_LIBRARY_HEADERS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/guest/os/*.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/guest/types.h")
    lambo_library_parity("osAiSetFrequency;osAiSetNextBuffer;osAiGetLength;func_80080950" os_audio_device)
    lambo_library_parity("func_80079720;func_8007FFF0" os_audio_player)
    lambo_library_parity("osPiStartDma;func_8007DD20;func_8007E2A0;func_8007E390;func_8007E4E0;func_8007E524;\
func_8007E570;func_8007E650;func_8007E880;func_8007FAA0;func_8007FBF0;func_80085F70;func_80085FD0;func_80086020;\
func_80086070;func_800860C0" os_cartridge)
    lambo_library_parity("func_80085290;func_80085934;func_80085A1C" os_disk_interrupt)
    lambo_library_parity("osSpTaskYielded;func_8007F300;osSpTaskLoad;osSpTaskStartGo;func_8007F5F0;osSpTaskYield;\
func_80086530;func_80086850;func_80086860;func_800868A0;func_80086930;func_80086960" os_graphics_task)
    lambo_library_parity("osCreateMesgQueue;osSetEventMesg;osRecvMesg;osSendMesg" os_messages)
    lambo_library_parity("func_8006A7A0;func_8006A82C;func_8006A8B4;func_8006A910" os_rumble)
    lambo_library_parity("func_8007D290;func_8007D2E0;func_80085260" os_serial_registers)
    lambo_library_parity("func_8007AB10;func_8007AC78;func_8007F780" os_serial_transfer)
    lambo_library_parity(__osInitialize_common os_startup)
    lambo_library_parity("osCreateThread;osStartThread;osSetThreadPri;func_8007E260;osGetThreadPri;func_80085B10" os_threads)
    lambo_library_parity("osSetTimer;func_8008619C;func_80086314;func_80086388" os_timers)
    lambo_library_parity("__osViInit;osViSetEvent;func_80085C10" os_video)
    # The pair loop of car contacts and its small helpers.
    add_executable(lambo_car_height_contact_tests tests/test_car_height_contact.cpp)
    lambo_test_guest_functions(lambo_car_height_contact_tests
        func_80060464 func_80063DF8 func_8006424C func_80064F64 func_80064104
        func_8005F8D0 func_8006406C)
    target_include_directories(lambo_car_height_contact_tests PRIVATE src "${LAMBO_GUEST_DIR}"
        "${N64MR}/N64Recomp/include")
    add_test(NAME lambo_car_height_contact COMMAND lambo_car_height_contact_tests)
    set(HUD_REFERENCE_DIR "${CMAKE_CURRENT_BINARY_DIR}/hud-reference")
    add_custom_command(OUTPUT "${HUD_REFERENCE_DIR}/hud_reference.c"
        COMMAND ${LAMBO_REFERENCE_PYTHON} "${CMAKE_CURRENT_SOURCE_DIR}/tests/build_hud_reference.py"
            "${LAMBO_GUEST_RECOMPILER}" "${HUD_REFERENCE_DIR}"
        DEPENDS tests/build_hud_reference.py tests/reference_hooks.py scripts/race_field_patches.py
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
        COMMAND ${LAMBO_REFERENCE_PYTHON} "${CMAKE_CURRENT_SOURCE_DIR}/tests/build_flow_reference.py"
            "${LAMBO_GUEST_RECOMPILER}" "${FLOW_REFERENCE_DIR}"
        DEPENDS tests/build_flow_reference.py tests/reference_hooks.py scripts/race_field_patches.py
            "Automobili Lamborghini (USA).z64" lamborghini.syms.toml "${LAMBO_GUEST_RECOMPILER}"
        VERBATIM)
    add_executable(lambo_game_flow_parity_tests tests/test_game_flow_parity.cpp
        src/lambo_game_flow.cpp "${FLOW_REFERENCE_DIR}/flow_reference.c")
    target_include_directories(lambo_game_flow_parity_tests PRIVATE src "${LAMBO_GUEST_DIR}"
        "${FLOW_REFERENCE_DIR}" "${N64MR}/N64Recomp/include")
    # The harness stands in for the three callees that are guest source too.
    lambo_test_guest_functions(lambo_game_flow_parity_tests func_800030F8
        --service func_80019D20 --service func_8000A6C0 --service func_80050860
        --service func_80032450 --service boot_pad_apply_calibration --service func_80009158 --service run_race_tick
        --service func_80014390)
    add_test(NAME lambo_game_flow_parity COMMAND lambo_game_flow_parity_tests
        "${CMAKE_CURRENT_SOURCE_DIR}/Automobili Lamborghini (USA).z64")
    set(MENU_REFERENCE_DIR "${CMAKE_CURRENT_BINARY_DIR}/menu-reference")
    add_custom_command(OUTPUT "${MENU_REFERENCE_DIR}/menu_reference.c"
        COMMAND ${LAMBO_REFERENCE_PYTHON} "${CMAKE_CURRENT_SOURCE_DIR}/tests/build_menu_reference.py"
            "${LAMBO_GUEST_RECOMPILER}" "${MENU_REFERENCE_DIR}"
        DEPENDS tests/build_menu_reference.py tests/reference_hooks.py "Automobili Lamborghini (USA).z64"
            lamborghini.syms.toml "${LAMBO_GUEST_RECOMPILER}"
        VERBATIM)
    add_executable(lambo_menu_parity_tests tests/test_menu_input_parity.cpp "${MENU_REFERENCE_DIR}/menu_reference.c")
    target_include_directories(lambo_menu_parity_tests PRIVATE src "${LAMBO_GUEST_DIR}"
        "${MENU_REFERENCE_DIR}" "${N64MR}/N64Recomp/include")
    lambo_test_guest_functions(lambo_menu_parity_tests func_800427D4)
    add_test(NAME lambo_menu_input_parity COMMAND lambo_menu_parity_tests)
    set(MENU_ITEMS_REFERENCE_DIR "${CMAKE_CURRENT_BINARY_DIR}/menu-items-reference")
    add_custom_command(OUTPUT "${MENU_ITEMS_REFERENCE_DIR}/menu_items_reference.c"
        COMMAND ${LAMBO_REFERENCE_PYTHON} "${CMAKE_CURRENT_SOURCE_DIR}/tests/build_menu_items_reference.py"
            "${LAMBO_GUEST_RECOMPILER}" "${MENU_ITEMS_REFERENCE_DIR}"
        DEPENDS tests/build_menu_items_reference.py tests/reference_hooks.py "Automobili Lamborghini (USA).z64"
            lamborghini.syms.toml "${LAMBO_GUEST_RECOMPILER}"
        VERBATIM)
    add_executable(lambo_menu_items_parity_tests tests/test_menu_items_parity.cpp
        "${MENU_ITEMS_REFERENCE_DIR}/menu_items_reference.c")
    target_include_directories(lambo_menu_items_parity_tests PRIVATE src guest "${LAMBO_GUEST_DIR}"
        "${MENU_ITEMS_REFERENCE_DIR}" "${N64MR}/N64Recomp/include")
    if(NOT LAMBO_GUEST_VANILLA)
        set(port_menus native_options_frame native_options_adjust)
    endif()
    lambo_test_guest_functions(lambo_menu_items_parity_tests func_80042270 ${port_menus} --service func_800427D4)
    add_test(NAME lambo_menu_items_parity COMMAND lambo_menu_items_parity_tests
        "${CMAKE_CURRENT_SOURCE_DIR}/Automobili Lamborghini (USA).z64")
    set(SELECTOR_REFERENCE_DIR "${CMAKE_CURRENT_BINARY_DIR}/selector-reference")
    add_custom_command(OUTPUT "${SELECTOR_REFERENCE_DIR}/selector_reference.c"
        "${SELECTOR_REFERENCE_DIR}/selector_categories.inc"
        COMMAND ${LAMBO_REFERENCE_PYTHON} "${CMAKE_CURRENT_SOURCE_DIR}/tests/build_vehicle_select_reference.py"
            "${LAMBO_GUEST_RECOMPILER}" "${SELECTOR_REFERENCE_DIR}"
        DEPENDS tests/build_vehicle_select_reference.py tests/reference_hooks.py "Automobili Lamborghini (USA).z64"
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
            func_8004C070 func_80054FFC --service answer_automatic_prompt)
    endif()
    if(TARGET lambo_player_records_tests)
        lambo_test_guest_functions(lambo_player_records_tests func_8002A228 func_800401F0)
    endif()
    if(TARGET lambo_cheat_tests)
        lambo_test_guest_functions(lambo_cheat_tests func_8003CD84 func_8003F40C func_8003F56C
            --service answer_automatic_prompt)
    endif()
    set(PIT_REFERENCE_DIR "${CMAKE_CURRENT_BINARY_DIR}/pit-reference")
    add_custom_command(OUTPUT "${PIT_REFERENCE_DIR}/pit_reference.c"
        COMMAND ${LAMBO_REFERENCE_PYTHON} "${CMAKE_CURRENT_SOURCE_DIR}/tests/build_pit_reference.py"
            "${LAMBO_GUEST_RECOMPILER}" "${PIT_REFERENCE_DIR}"
        DEPENDS tests/build_pit_reference.py tests/reference_hooks.py scripts/race_field_patches.py lamborghini.syms.toml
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
