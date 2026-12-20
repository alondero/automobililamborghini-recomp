# All consumers share the SDL built for this ABI.
if(NOT TARGET SDL2::SDL2)
    message(FATAL_ERROR "Android SDL must be built before configuring the renderer")
endif()
set(SDL2_FOUND TRUE)
set(SDL2_INCLUDE_DIRS
    "${LAMBO_ANDROID_SDL_BINARY_DIR}/include"
    "${LAMBO_ANDROID_SDL_BINARY_DIR}/include/SDL2"
    "${LAMBO_ANDROID_SDL_BINARY_DIR}/include-config-$<LOWER_CASE:$<CONFIG>>/SDL2")
set(SDL2_LIBRARIES SDL2::SDL2)
