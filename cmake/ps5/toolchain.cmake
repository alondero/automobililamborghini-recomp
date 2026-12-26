# Compiles for PS5 with the Vulkan driver project's clang wrapper.
# scripts/build_ps5.py fetches both and sets the environment; see docs/PS5.md.
set(LAMBO_PS5 TRUE)
set(CMAKE_SYSTEM_NAME FreeBSD)
set(CMAKE_SYSTEM_VERSION 9)
set(CMAKE_SYSTEM_PROCESSOR x86_64)

if(NOT IS_DIRECTORY "$ENV{PS5_PAYLOAD_SDK}")
    message(FATAL_ERROR "PS5_PAYLOAD_SDK is not set. Run scripts/build_ps5.py.")
endif()
foreach(language C CXX ASM)
    set(CMAKE_${language}_COMPILER "${CMAKE_CURRENT_LIST_DIR}/clang")
endforeach()
# This target turns both off by default.
set(CMAKE_CXX_FLAGS_INIT "-fexceptions -frtti")
set(CMAKE_AR "$ENV{PS5_PAYLOAD_SDK}/bin/llvm-ar" CACHE FILEPATH "")
set(CMAKE_RANLIB "$ENV{PS5_PAYLOAD_SDK}/bin/llvm-ranlib" CACHE FILEPATH "")

# Only the build script can link a program, so checks may only compile.
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
set(CMAKE_HAVE_LIBC_PTHREAD TRUE CACHE BOOL "")

set(CMAKE_FIND_ROOT_PATH "$ENV{PS5_PAYLOAD_SDK}/target")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
