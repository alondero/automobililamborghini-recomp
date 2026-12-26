"""SDL's PS5 drivers for the screen, sound and controllers (patches 0086, 0087).

No console, ROM or GPU needed, only the pinned SDL checkout that
`scripts/build_android.py` fetches. The real SDL sources, in their PS5
configuration, are compiled for this machine and run against stand-ins for the
console's functions and for the Vulkan driver that a PS5 program links in.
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

VIDEO = r"""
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


DEVICES = r"""
#include <SDL.h>
#include <stdio.h>
#include <string.h>

#define CHECK(condition) do { if (!(condition)) { \
    printf("line %d: %s (%s)\n", __LINE__, #condition, SDL_GetError()); return 1; } } while (0)

typedef struct {
    Uint32 buttons;
    Uint8 axes[6];
    Uint8 reserved[66];
    Sint32 connected;
    Uint8 remaining[40];
} Sample;

/* Users 100 and 200 have handles 1100 and 1200. */
static Sint32 users[4] = {100, -1, -1, -1};
static Sample queued[2][8];
static int queued_count[2], closed_handle, vibration_handle;
static Uint8 vibration[2], color[4];

static Sample *push(int pad) {
    Sample *sample = &queued[pad][queued_count[pad]++];
    memset(sample, 0, sizeof(*sample));
    memset(sample->axes, 128, 4);
    sample->connected = 1;
    return sample;
}
int sceUserServiceInitialize(const void *params) { return 0; }
int sceUserServiceGetInitialUser(Sint32 *user) { *user = 100; return 0; }
int sceUserServiceGetLoginUserIdList(Sint32 *out) { memcpy(out, users, sizeof(users)); return 0; }
int scePadInit(void) { return 0; }
int scePadOpen(Sint32 user, Sint32 type, Sint32 index, const void *params) { return user + 1000; }
int scePadGetHandle(Sint32 user, Sint32 type, Sint32 index) { return -1; }
int scePadRead(Sint32 handle, void *out, Sint32 capacity) {
    const int pad = handle / 100 - 11, count = queued_count[pad];
    memcpy(out, queued[pad], count * sizeof(Sample));
    queued_count[pad] = 0;
    return count;
}
int scePadClose(Sint32 handle) { closed_handle = handle; return 0; }
int scePadSetVibrationMode(Sint32 handle, Sint32 mode) { return mode == 2 ? 0 : -1; }
int scePadSetVibration(Sint32 handle, const void *motors) {
    vibration_handle = handle;
    memcpy(vibration, motors, 2);
    return 0;
}
int scePadSetLightBar(Sint32 handle, const void *value) { memcpy(color, value, 4); return 0; }

static SDL_atomic_t blocks, loud_blocks, misaligned, audio_closed;
int sceAudioOutInit(void) { return (int)0x8026000e; }
int sceAudioOutOpen(Sint32 user, Sint32 type, Sint32 index, Uint32 frames, Uint32 rate, Uint32 format) {
    return (user == 0xff && frames == 256 && rate == 48000 && format == 1) ? 7 : -1;
}
int sceAudioOutOutput(Sint32 port, const void *samples) {
    const Sint16 *values = samples;
    int i, loud = 0;
    if (!samples) return 0;
    if ((uintptr_t)samples % 64) SDL_AtomicAdd(&misaligned, 1);
    for (i = 0; i < 512; i++) loud |= values[i] == 1000;
    SDL_AtomicAdd(&blocks, 1);
    SDL_AtomicAdd(&loud_blocks, loud);
    SDL_Delay(1);
    return 0;
}
int sceAudioOutClose(Sint32 port) { SDL_AtomicSet(&audio_closed, port); return 0; }

static int check_sound(void) {
    SDL_AudioSpec want, got;
    static Sint16 tone[4800];
    int i;
    CHECK(SDL_InitSubSystem(SDL_INIT_AUDIO) == 0);
    CHECK(!strcmp(SDL_GetCurrentAudioDriver(), "ps5"));
    SDL_zero(want);
    want.freq = 48000;
    want.format = AUDIO_S16LSB;
    want.channels = 1;
    want.samples = 512;
    SDL_AudioDeviceID device = SDL_OpenAudioDevice(NULL, 0, &want, NULL, 0);
    CHECK(device);
    for (i = 0; i < 4800; i++) tone[i] = 1000;
    CHECK(SDL_QueueAudio(device, tone, sizeof(tone)) == 0);
    SDL_PauseAudioDevice(device, 0);
    for (i = 0; i < 500 && SDL_AtomicGet(&loud_blocks) < 18; i++) SDL_Delay(10);
    CHECK(SDL_AtomicGet(&loud_blocks) >= 18);
    CHECK(SDL_AtomicGet(&misaligned) == 0);
    SDL_CloseAudioDevice(device);
    CHECK(SDL_AtomicGet(&audio_closed) == 7);
    /* The game accepts any format, so it gets the console's own. */
    device = SDL_OpenAudioDevice(NULL, 0, &want, &got, SDL_AUDIO_ALLOW_ANY_CHANGE);
    CHECK(device && got.freq == 48000 && got.channels == 2 && got.samples == 256 && got.format == AUDIO_S16LSB);
    SDL_CloseAudioDevice(device);
    return 0;
}

static int presses(SDL_GameControllerButton button) {
    SDL_Event event;
    int count = 0;
    while (SDL_PollEvent(&event)) {
        count += event.type == SDL_CONTROLLERBUTTONDOWN && event.cbutton.button == button;
    }
    return count;
}

static int check_controllers(void) {
    static const struct { Uint32 bit; SDL_GameControllerButton button; } buttons[] = {
        {0x4000, SDL_CONTROLLER_BUTTON_A}, {0x2000, SDL_CONTROLLER_BUTTON_B}, {0x8000, SDL_CONTROLLER_BUTTON_X},
        {0x1000, SDL_CONTROLLER_BUTTON_Y}, {0x100000, SDL_CONTROLLER_BUTTON_BACK}, {0x8, SDL_CONTROLLER_BUTTON_START},
        {0x2, SDL_CONTROLLER_BUTTON_LEFTSTICK}, {0x4, SDL_CONTROLLER_BUTTON_RIGHTSTICK},
        {0x400, SDL_CONTROLLER_BUTTON_LEFTSHOULDER}, {0x800, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER},
        {0x10, SDL_CONTROLLER_BUTTON_DPAD_UP}, {0x40, SDL_CONTROLLER_BUTTON_DPAD_DOWN},
        {0x80, SDL_CONTROLLER_BUTTON_DPAD_LEFT}, {0x20, SDL_CONTROLLER_BUTTON_DPAD_RIGHT},
    };
    size_t i;
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    CHECK(SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER) == 0);
    CHECK(SDL_NumJoysticks() == 0); /* a user without a controller */
    push(0);
    SDL_GameControllerUpdate();
    CHECK(SDL_NumJoysticks() == 1 && SDL_IsGameController(0));
    SDL_GameController *first = SDL_GameControllerOpen(0);
    CHECK(first && SDL_GameControllerGetType(first) == SDL_CONTROLLER_TYPE_PS5);
    CHECK(SDL_GameControllerGetPlayerIndex(first) == 0);

    for (i = 0; i < SDL_arraysize(buttons); i++) {
        /* Down and up again between two reads must still count. */
        push(0)->buttons = buttons[i].bit;
        push(0);
        if (presses(buttons[i].button) != 1) {
            printf("button 0x%x\n", buttons[i].bit);
            return 1;
        }
        CHECK(!SDL_GameControllerGetButton(first, buttons[i].button));
    }

    Sample *sample = push(0);
    sample->axes[0] = 0;
    sample->axes[1] = 255;
    sample->axes[4] = 0;
    sample->axes[5] = 255;
    sample->buttons = 0x4000;
    const Sample held = *sample;
    SDL_GameControllerUpdate();
    CHECK(SDL_GameControllerGetAxis(first, SDL_CONTROLLER_AXIS_LEFTX) == -32768);
    CHECK(SDL_GameControllerGetAxis(first, SDL_CONTROLLER_AXIS_LEFTY) == 32767);
    CHECK(SDL_GameControllerGetAxis(first, SDL_CONTROLLER_AXIS_RIGHTX) == 0);
    CHECK(SDL_GameControllerGetAxis(first, SDL_CONTROLLER_AXIS_TRIGGERLEFT) == 0);
    CHECK(SDL_GameControllerGetAxis(first, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) == 32767);
    /* The console's menu opens: everything is let go. */
    *push(0) = held;
    queued[0][0].buttons |= 0x80000000u;
    SDL_GameControllerUpdate();
    CHECK(SDL_GameControllerGetAxis(first, SDL_CONTROLLER_AXIS_LEFTX) == 0);
    CHECK(SDL_GameControllerGetAxis(first, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) == 0);
    CHECK(!SDL_GameControllerGetButton(first, SDL_CONTROLLER_BUTTON_A));

    CHECK(SDL_GameControllerRumble(first, 0xffff, 0x8000, 1000) == 0);
    CHECK(vibration_handle == 1100 && vibration[0] == 0xff && vibration[1] == 0x80);
    CHECK(SDL_GameControllerSetLED(first, 1, 2, 3) == 0 && color[0] == 1 && color[1] == 2 && color[2] == 3);

    users[1] = 200; /* a second person signs in */
    SDL_Delay(1100);
    push(1);
    SDL_GameControllerUpdate();
    SDL_GameControllerUpdate();
    CHECK(SDL_NumJoysticks() == 2);
    SDL_GameController *second = SDL_GameControllerOpen(1);
    CHECK(second && SDL_GameControllerGetPlayerIndex(second) == 1);

    push(0)->connected = 0; /* the first controller is switched off, then on */
    SDL_GameControllerUpdate();
    CHECK(SDL_NumJoysticks() == 1 && !SDL_GameControllerGetAttached(first));
    CHECK(SDL_GameControllerGetAttached(second));
    CHECK(SDL_GameControllerRumble(first, 1, 1, 1) != 0 || vibration_handle != 1200);
    push(0);
    SDL_GameControllerUpdate();
    CHECK(SDL_NumJoysticks() == 2);
    SDL_GameController *again = SDL_GameControllerOpen(0);
    CHECK(again && again != first && SDL_GameControllerGetPlayerIndex(again) == 0);
    SDL_GameControllerClose(first); /* must not cut off the new one */
    presses(SDL_CONTROLLER_BUTTON_A); /* empty the queue */
    push(0)->buttons = 0x4000;
    CHECK(presses(SDL_CONTROLLER_BUTTON_A) == 1);

    users[1] = -1; /* the second person signs out */
    SDL_Delay(1100);
    SDL_GameControllerUpdate();
    CHECK(SDL_NumJoysticks() == 1 && !SDL_GameControllerGetAttached(second) && closed_handle == 1200);
    SDL_GameControllerClose(second);
    return 0;
}

int main(void) {
    CHECK(SDL_Init(SDL_INIT_TIMER | SDL_INIT_EVENTS) == 0);
    if (check_sound() || check_controllers()) return 1;
    SDL_Quit();
    puts("ok");
    return 0;
}
"""

# Each harness supplies what the other one tests.
VIDEO_STUBS = "".join(f"int {name}() {{ return -1; }}\n" for name in (
    "sceUserServiceInitialize", "sceUserServiceGetInitialUser", "sceUserServiceGetLoginUserIdList", "scePadInit",
    "scePadOpen", "scePadGetHandle", "scePadRead", "scePadClose", "scePadSetVibrationMode", "scePadSetVibration",
    "scePadSetLightBar", "sceAudioOutInit", "sceAudioOutOpen", "sceAudioOutOutput", "sceAudioOutClose"))
DEVICE_STUBS = "void *vk_icdGetInstanceProcAddr() { return 0; }\n"


@PINNED
@unittest.skipUnless(sys.platform == "linux" and shutil.which("gcc"), "Linux gcc needed for the SDL PS5 fixture")
class Ps5SdlTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        temporary = tempfile.TemporaryDirectory(prefix="lambo-sdl-ps5-")
        cls.addClassCleanup(temporary.cleanup)
        cls.work = work = Path(temporary.name)
        sdl = work / "SDL"
        subprocess.run(["git", "clone", "-q", "--shared", "--no-checkout", SDL, sdl], check=True)
        subprocess.run(["git", "-C", sdl, "checkout", "-q", "--detach", build_ps5.DEPS["SDL"][1]], check=True)
        apply_series(sdl, series_for("ps5")["build-ps5/deps/SDL"])
        # Linux declares pthread extensions in pthread.h instead.
        (work / "stubs").mkdir()
        (work / "stubs/pthread_np.h").write_text("")
        cls.flags = ["-std=gnu11", "-O0", "-w", "-D__PROSPERO__=1", "-U__linux__", "-U__linux", "-Ulinux",
                     f"-I{work / 'stubs'}", *(f"-I{sdl / include}" for include in build_ps5.SDL_INCLUDES)]
        sources = [source for directory in build_ps5.SDL_SOURCES for source in sorted((sdl / directory).glob("*.c"))]
        with ThreadPoolExecutor(os.cpu_count()) as pool:
            cls.objects = list(pool.map(cls.compile, sources, (work / f"{i}.o" for i in range(len(sources)))))

    @classmethod
    def compile(cls, source, target):
        result = subprocess.run(["gcc", *cls.flags, "-c", source, "-o", target], capture_output=True, text=True)
        if result.returncode:
            raise AssertionError(result.stderr)
        return target

    def run_harness(self, name, code, stubs):
        (self.work / f"{name}.c").write_text(code)
        (self.work / f"{name}_stubs.c").write_text(stubs)
        objects = [self.compile(self.work / f"{part}.c", self.work / f"{part}.o") for part in (name, f"{name}_stubs")]
        linked = subprocess.run(["gcc", *objects, *self.objects, "-lm", "-ldl", "-lpthread", "-o", self.work / name],
                                capture_output=True, text=True)
        self.assertEqual(linked.returncode, 0, linked.stderr)
        result = subprocess.run([self.work / name], capture_output=True, text=True, timeout=30)
        self.assertEqual((result.returncode, result.stdout), (0, "ok\n"), result.stderr)

    def test_window_and_surface(self):
        self.run_harness("video", VIDEO, VIDEO_STUBS)

    def test_sound_and_controllers(self):
        self.run_harness("devices", DEVICES, DEVICE_STUBS)


if __name__ == "__main__":
    unittest.main()
