# scripts/build_ps5.py fetches the pinned dependencies and links the program.
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(BUILD_TESTING OFF CACHE BOOL "" FORCE)
set(ZSTD_BUILD_PROGRAMS OFF CACHE BOOL "" FORCE)
list(PREPEND CMAKE_MODULE_PATH "${CMAKE_SOURCE_DIR}/cmake/ps5")
set(LAMBO_PS5_DEPS "${CMAKE_SOURCE_DIR}/build-ps5/deps")

# Some sources include <SDL.h> and others <SDL2/SDL.h>.
set(LAMBO_PS5_SDL_INCLUDE "${CMAKE_BINARY_DIR}/sdl-include" "${CMAKE_BINARY_DIR}/sdl-include/SDL2")
file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/sdl-include")
file(CREATE_LINK "${LAMBO_PS5_DEPS}/SDL/include" "${CMAKE_BINARY_DIR}/sdl-include/SDL2" SYMBOLIC)
# The renderer and Plume choose an SDL window by themselves only on Linux.
add_compile_definitions(PLUME_SDL_VULKAN_ENABLED RT64_SDL_WINDOW_VULKAN)
include_directories(SYSTEM ${LAMBO_PS5_SDL_INCLUDE})

# ultramodern redefines NULL as a guest pointer, which breaks this C library's
# mutex initializers. These two headers have to come first.
add_compile_options(
    "$<$<COMPILE_LANGUAGE:CXX>:SHELL:-include mutex>"
    "$<$<COMPILE_LANGUAGE:CXX>:SHELL:-include condition_variable>")

foreach(dep ZLIB BZIP2 PNG HARFBUZZ BROTLI)
    set(FT_DISABLE_${dep} ON CACHE BOOL "" FORCE)
endforeach()
add_subdirectory("${LAMBO_PS5_DEPS}/freetype" "${CMAKE_BINARY_DIR}/freetype")
add_library(Freetype::Freetype ALIAS freetype)

# Generated shaders are written by a tool that runs on this machine.
if(NOT EXISTS "${LAMBO_HOST_TOOLS}/file_to_c")
    message(FATAL_ERROR "Run scripts/build_ps5.py to build the host tools first")
endif()
add_executable(file_to_c IMPORTED GLOBAL)
set_target_properties(file_to_c PROPERTIES IMPORTED_LOCATION "${LAMBO_HOST_TOOLS}/file_to_c")

# The console has no file picker, so every dialog reports that it is unavailable.
add_library(nfd STATIC "${CMAKE_SOURCE_DIR}/ps5/file_dialog.c")
target_include_directories(nfd PUBLIC
    "${CMAKE_SOURCE_DIR}/lib/rt64/src/contrib/nativefiledialog-extended/src/include")
