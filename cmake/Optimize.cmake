# Opt-in profile-guided and link-time optimization; see docs/performance.md.
#
# Only hand-written code takes part: the port, the runtime, RT64 and Plume. The
# generated game code stays out, because runtime mods replace its functions and
# need every entry point kept.
set(LAMBO_PGO "off" CACHE STRING "Profile-guided optimization: off, generate or use")
set_property(CACHE LAMBO_PGO PROPERTY STRINGS off generate use)
set(LAMBO_PGO_DIR "${CMAKE_BINARY_DIR}/pgo" CACHE PATH "Where the training profile is written and read")
option(LAMBO_LTO "Link-time optimization of the port, runtime and renderer" OFF)

function(lambo_optimize_targets)
    if(LAMBO_LTO)
        include(CheckIPOSupported)
        check_ipo_supported(LANGUAGES C CXX)
        set_target_properties(${ARGN} PROPERTIES INTERPROCEDURAL_OPTIMIZATION ON)
    endif()
    if(LAMBO_PGO STREQUAL "off")
        return()
    endif()
    if(NOT CMAKE_CXX_COMPILER_ID STREQUAL "GNU" OR CMAKE_CXX_COMPILER_VERSION VERSION_LESS 12)
        message(FATAL_ERROR "LAMBO_PGO needs GCC 12 or newer")
    endif()
    # The prefix lets a build in another directory read the same profile.
    set(flags "-fprofile-prefix-path=${CMAKE_BINARY_DIR}")
    if(LAMBO_PGO STREQUAL "generate")
        # Several threads run the same code, so counters must be atomic.
        list(APPEND flags "-fprofile-generate=${LAMBO_PGO_DIR}" -fprofile-update=atomic)
        add_library(lambo_pgo_exit OBJECT "${CMAKE_CURRENT_SOURCE_DIR}/cmake/pgo_exit.c")
        target_link_libraries(lamborghini_modern PRIVATE lambo_pgo_exit)
        target_link_options(lamborghini_modern PRIVATE -fprofile-generate -Wl,--wrap=_Exit)
    elseif(LAMBO_PGO STREQUAL "use")
        file(GLOB profiles "${LAMBO_PGO_DIR}/*.gcda")
        if(NOT profiles)
            message(FATAL_ERROR "No training profile in ${LAMBO_PGO_DIR}")
        endif()
        # Partial training: code the training never reached keeps its normal
        # optimization instead of being compiled for size.
        # Correction: the profile is written while other threads still count, so a
        # few counters disagree slightly and GCC would otherwise reject them.
        list(APPEND flags "-fprofile-use=${LAMBO_PGO_DIR}" -fprofile-partial-training -fprofile-correction
            -Wno-missing-profile)
    else()
        message(FATAL_ERROR "LAMBO_PGO must be off, generate or use")
    endif()
    foreach(target IN LISTS ARGN)
        target_compile_options(${target} PRIVATE ${flags})
    endforeach()
endfunction()
