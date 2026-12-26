"""SDL's PS5 video driver opens one full-screen Vulkan window (patch 0086).

No console, ROM or GPU needed, only the pinned SDL checkout that
`scripts/build_android.py` fetches. The real SDL sources, in their PS5
configuration, are compiled for this machine and run against a stand-in for
the Vulkan driver that a PS5 program links in.
"""
from concurrent.futures import ThreadPoolExecutor
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

from scripts import build_ps5
from tests.test_android_sdl_surface import PINNED, SDL
from tools.apply_patches import apply_series, series_for

HARNESS = r"""
#include <SDL.h>
#include <SDL_vulkan.h>
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>
#include <stdio.h>
#include <string.h>

#define CHECK(condition) do { if (!(condition)) { \
    printf("line %d: %s (%s)\n", __LINE__, #condition, SDL_GetError()); return 1; } } while (0)
#define DISPLAY ((VkDisplayKHR)0x11)
#define SURFACE ((VkSurfaceKHR)0x22)
#define MODE(i) ((VkDisplayModeKHR)(uintptr_t)(0x30 + (i)))

static VkDisplaySurfaceCreateInfoKHR created;

static VkResult extensions(const char *layer, uint32_t *count, VkExtensionProperties *out) {
    *count = 0;
    return VK_SUCCESS;
}
static VkResult devices(VkInstance instance, uint32_t *count, VkPhysicalDevice *out) {
    *count = 1;
    if (out) out[0] = (VkPhysicalDevice)0x1;
    return VK_SUCCESS;
}
static VkResult displays(VkPhysicalDevice device, uint32_t *count, VkDisplayPropertiesKHR *out) {
    *count = 1;
    if (out) {
        memset(out, 0, sizeof(*out));
        out->display = DISPLAY;
        out->displayName = "TV";
        out->physicalResolution.width = 3840;
        out->physicalResolution.height = 2160;
    }
    return VK_SUCCESS;
}
static VkResult modes(VkPhysicalDevice device, VkDisplayKHR display, uint32_t *count, VkDisplayModePropertiesKHR *out) {
    static const uint32_t sizes[][2] = {{1920, 1080}, {3840, 2160}, {2560, 1440}};
    *count = 3;
    for (int i = 0; out && i < 3; i++) {
        out[i].displayMode = MODE(i);
        out[i].parameters.visibleRegion.width = sizes[i][0];
        out[i].parameters.visibleRegion.height = sizes[i][1];
        out[i].parameters.refreshRate = 59940;
    }
    return VK_SUCCESS;
}
static VkResult planes(VkPhysicalDevice device, uint32_t *count, VkDisplayPlanePropertiesKHR *out) {
    *count = 1;
    if (out) {
        out->currentDisplay = DISPLAY;
        out->currentStackIndex = 0;
    }
    return VK_SUCCESS;
}
static VkResult plane_displays(VkPhysicalDevice device, uint32_t plane, uint32_t *count, VkDisplayKHR *out) {
    *count = 1;
    if (out) out[0] = DISPLAY;
    return VK_SUCCESS;
}
static VkResult plane_capabilities(VkPhysicalDevice device, VkDisplayModeKHR mode, uint32_t plane,
                                   VkDisplayPlaneCapabilitiesKHR *out) {
    memset(out, 0, sizeof(*out));
    out->supportedAlpha = VK_DISPLAY_PLANE_ALPHA_OPAQUE_BIT_KHR;
    out->minDstExtent.width = out->maxDstExtent.width = 3840;
    out->minDstExtent.height = out->maxDstExtent.height = 2160;
    return VK_SUCCESS;
}
static VkResult create_surface(VkInstance instance, const VkDisplaySurfaceCreateInfoKHR *info,
                               const VkAllocationCallbacks *allocator, VkSurfaceKHR *surface) {
    created = *info;
    *surface = SURFACE;
    return VK_SUCCESS;
}

PFN_vkVoidFunction vk_icdGetInstanceProcAddr(VkInstance instance, const char *name) {
#define ENTRY(vk, function) if (!strcmp(name, #vk)) return (PFN_vkVoidFunction)function
    ENTRY(vkEnumerateInstanceExtensionProperties, extensions);
    ENTRY(vkEnumeratePhysicalDevices, devices);
    ENTRY(vkGetPhysicalDeviceDisplayPropertiesKHR, displays);
    ENTRY(vkGetDisplayModePropertiesKHR, modes);
    ENTRY(vkGetPhysicalDeviceDisplayPlanePropertiesKHR, planes);
    ENTRY(vkGetDisplayPlaneSupportedDisplaysKHR, plane_displays);
    ENTRY(vkGetDisplayPlaneCapabilitiesKHR, plane_capabilities);
    ENTRY(vkCreateDisplayPlaneSurfaceKHR, create_surface);
    return NULL;
}

static int fills_screen(SDL_Window *window) {
    int w, h, pixel_w, pixel_h;
    SDL_GetWindowSize(window, &w, &h);
    SDL_GetWindowSizeInPixels(window, &pixel_w, &pixel_h);
    return w == 3840 && h == 2160 && pixel_w == 3840 && pixel_h == 2160;
}

int main(void) {
    CHECK(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) == 0);
    CHECK(!strcmp(SDL_GetCurrentVideoDriver(), "ps5"));
    SDL_DisplayMode mode;
    CHECK(SDL_GetDesktopDisplayMode(0, &mode) == 0 && mode.w == 3840 && mode.h == 2160);

    SDL_Window *window = SDL_CreateWindow("game", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 1280, 720,
                                          SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE);
    CHECK(window);
    CHECK(fills_screen(window));
    CHECK(SDL_GetWindowFlags(window) & SDL_WINDOW_INPUT_FOCUS);
    SDL_SetWindowSize(window, 640, 480);
    CHECK(fills_screen(window));
    CHECK(SDL_SetWindowFullscreen(window, SDL_WINDOW_FULLSCREEN_DESKTOP) == 0);
    CHECK(fills_screen(window));
    CHECK(SDL_SetWindowFullscreen(window, 0) == 0);
    CHECK(fills_screen(window));
    CHECK(!SDL_CreateWindow("second", 0, 0, 640, 480, 0));

    unsigned count = 0;
    const char *names[2];
    CHECK(SDL_Vulkan_GetInstanceExtensions(window, &count, NULL) && count == 2);
    CHECK(SDL_Vulkan_GetInstanceExtensions(window, &count, names));
    CHECK(!strcmp(names[0], "VK_KHR_surface") && !strcmp(names[1], "VK_KHR_display"));
    CHECK(SDL_Vulkan_GetVkGetInstanceProcAddr() == (void *)vk_icdGetInstanceProcAddr);
    VkSurfaceKHR surface = VK_NULL_HANDLE;
    CHECK(SDL_Vulkan_CreateSurface(window, (VkInstance)0x1, &surface) && surface == SURFACE);
    CHECK(created.displayMode == MODE(1));
    CHECK(created.imageExtent.width == 3840 && created.imageExtent.height == 2160);

    SDL_DestroyWindow(window);
    window = SDL_CreateWindow("again", 0, 0, 640, 480, SDL_WINDOW_VULKAN);
    CHECK(window && fills_screen(window));
    SDL_Quit();
    puts("ok");
    return 0;
}
"""


@PINNED
@unittest.skipUnless(sys.platform == "linux" and shutil.which("gcc"), "Linux gcc needed for the SDL PS5 fixture")
class Ps5VideoTests(unittest.TestCase):
    def test_window_and_surface(self):
        with tempfile.TemporaryDirectory(prefix="lambo-sdl-ps5-") as temporary:
            work = Path(temporary)
            sdl = work / "SDL"
            subprocess.run(["git", "clone", "-q", "--shared", "--no-checkout", SDL, sdl], check=True)
            subprocess.run(["git", "-C", sdl, "checkout", "-q", "--detach", build_ps5.DEPS["SDL"][1]], check=True)
            apply_series(sdl, series_for("ps5")["build-ps5/deps/SDL"])
            # Linux declares pthread extensions in pthread.h instead.
            (work / "stubs").mkdir()
            (work / "stubs/pthread_np.h").write_text("")
            (work / "harness.c").write_text(HARNESS)
            sources = [source for directory in build_ps5.SDL_SOURCES for source in sorted((sdl / directory).glob("*.c"))]
            includes = [f"-I{work / 'stubs'}", *(f"-I{sdl / include}" for include in build_ps5.SDL_INCLUDES)]

            def compile_source(item):
                index, source = item
                target = work / f"{index}.o"
                result = subprocess.run(["gcc", "-std=gnu11", "-O0", "-w", "-D__PROSPERO__=1",
                                         "-U__linux__", "-U__linux", "-Ulinux", *includes,
                                         "-c", source, "-o", target], capture_output=True, text=True)
                self.assertEqual(result.returncode, 0, result.stderr)
                return target

            with ThreadPoolExecutor(os.cpu_count()) as pool:
                objects = list(pool.map(compile_source, enumerate([work / "harness.c", *sources])))
            linked = subprocess.run(["gcc", *objects, "-lm", "-ldl", "-lpthread", "-o", work / "harness"],
                                    capture_output=True, text=True)
            self.assertEqual(linked.returncode, 0, linked.stderr)
            result = subprocess.run([work / "harness"], capture_output=True, text=True, timeout=30)
            self.assertEqual((result.returncode, result.stdout), (0, "ok\n"), result.stderr)


if __name__ == "__main__":
    unittest.main()
