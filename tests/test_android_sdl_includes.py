"""Android SDL consumers share one generated include tree and explicit ordering."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
GENERATED = 'set(SDL2_INCLUDE_DIRS "$<TARGET_PROPERTY:SDL2::SDL2,INTERFACE_INCLUDE_DIRECTORIES>")'


class AndroidSdlIncludeTests(unittest.TestCase):
    def test_android_values_use_sdl_target_generated_tree(self):
        for name in ("cmake/Android.cmake", "cmake/android/FindSDL2.cmake"):
            with self.subTest(name=name):
                text = (ROOT / name).read_text(encoding="utf-8")
                self.assertIn(GENERATED, text)
                self.assertNotIn('set(SDL2_INCLUDE_DIRS "${LAMBO_ANDROID_DEPS}/SDL/include")', text)

    def test_rt64_header_ordering_is_explicit_without_linking_sdl(self):
        text = (ROOT / "CMakeLists.txt").read_text(encoding="utf-8")
        rt64 = text.index("add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/lib/rt64")
        ordering = text.index("add_dependencies(rt64 sdl_headers_copy)")
        self.assertLess(rt64, ordering)
        block = text[rt64:ordering]
        self.assertNotIn("target_link_libraries(rt64 SDL2", block)
        android = text.index("if(ANDROID)", rt64)
        self.assertLess(android, ordering)
        self.assertLess(ordering, text.index("endif()", ordering))

    def test_recompui_keeps_its_explicit_sdl_compile_edge(self):
        text = (ROOT / "CMakeLists.txt").read_text(encoding="utf-8")
        self.assertIn("target_link_libraries(recompui PRIVATE SDL2::SDL2)", text)

    @unittest.skipUnless(shutil.which("cmake"), "cmake needed for include-tree fixture")
    def test_target_property_expands_in_directory_include_directories(self):
        with tempfile.TemporaryDirectory(prefix="lambo-sdl-include-cmake-") as temporary:
            root = Path(temporary)
            (root / "sdl.c").write_text("void sdl_fixture(void) {}\n", encoding="utf-8")
            (root / "rt64.c").write_text(
                "#include <SDL2/SDL_test.h>\n#include <SDL2/SDL_config.h>\nvoid rt64_fixture(void) {}\n",
                encoding="utf-8")
            (root / "CMakeLists.txt").write_text("""
cmake_minimum_required(VERSION 3.20)
project(sdl_include_fixture C)
add_custom_target(sdl_headers_copy)
add_library(SDL2 STATIC sdl.c)
add_library(SDL2::SDL2 ALIAS SDL2)
target_include_directories(SDL2 PUBLIC
    "$<BUILD_INTERFACE:${CMAKE_BINARY_DIR}/include>"
    "$<BUILD_INTERFACE:${CMAKE_BINARY_DIR}/include/SDL2>"
    "$<BUILD_INTERFACE:${CMAKE_BINARY_DIR}/include-config-$<LOWER_CASE:$<CONFIG>>/SDL2>"
    "$<INSTALL_INTERFACE:include>"
    "$<INSTALL_INTERFACE:include/SDL2>"
)
set(SDL2_INCLUDE_DIRS "$<TARGET_PROPERTY:SDL2::SDL2,INTERFACE_INCLUDE_DIRECTORIES>")
include_directories("${SDL2_INCLUDE_DIRS}")
add_library(rt64 STATIC rt64.c)
add_dependencies(rt64 sdl_headers_copy)
""", encoding="utf-8")
            build = root / "build"
            configure = subprocess.run(
                ["cmake", "-S", str(root), "-B", str(build), "-DCMAKE_BUILD_TYPE=Release"],
                capture_output=True, text=True)
            self.assertEqual(configure.returncode, 0, configure.stdout + configure.stderr)
            (build / "include/SDL2").mkdir(parents=True)
            (build / "include-config-release/SDL2").mkdir(parents=True)
            (build / "include/SDL2/SDL_test.h").write_text("#pragma once\n", encoding="utf-8")
            (build / "include-config-release/SDL2/SDL_config.h").write_text("#pragma once\n", encoding="utf-8")
            compile_result = subprocess.run(["cmake", "--build", str(build), "--target", "rt64"],
                                            capture_output=True, text=True)
            self.assertEqual(compile_result.returncode, 0, compile_result.stdout + compile_result.stderr)


if __name__ == "__main__":
    unittest.main()
