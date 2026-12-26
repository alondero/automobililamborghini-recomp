// The first program to run on a console: it draws a test picture through the
// same SDL driver, Plume layer and linked Vulkan driver as the game, then ends.
//
// The picture is four upright bands (red, green, blue, white from the left), a
// thin yellow frame on the edge of the screen and a black bar that moves right.
// It uses clears only, so a fault here is not a shader fault.
#include "platform.h"

#include <SDL.h>
#include <plume_render_interface.h>

#include <algorithm>
#include <cstdint>
#include <memory>
#include <vector>

namespace plume {
std::unique_ptr<RenderInterface> CreateVulkanInterface(RenderWindow sdlWindow);
}

using namespace plume;

namespace {

constexpr double SECONDS_TO_RUN = 20.0;
constexpr double SECONDS_PER_SWEEP = 4.0;

double now() {
    return double(SDL_GetPerformanceCounter()) / double(SDL_GetPerformanceFrequency());
}

void draw_picture(RenderCommandList &list, int32_t width, int32_t height, double seconds) {
    const RenderColor bands[] = {{1, 0, 0, 1}, {0, 1, 0, 1}, {0, 0, 1, 1}, {1, 1, 1, 1}};
    for (int32_t i = 0; i < 4; i++) {
        const RenderRect band(width * i / 4, 0, width * (i + 1) / 4, height);
        list.clearColor(0, bands[i], &band, 1);
    }

    const int32_t bar_width = width / 24;
    const double sweep = seconds / SECONDS_PER_SWEEP;
    const int32_t left = int32_t((sweep - int64_t(sweep)) * (width - bar_width));
    const RenderRect bar(left, height / 4, left + bar_width, height * 3 / 4);
    list.clearColor(0, RenderColor(0, 0, 0, 1), &bar, 1);

    const int32_t edge = std::max(height / 135, 1);
    const RenderRect frame[] = {
        {0, 0, width, edge},
        {0, height - edge, width, height},
        {0, 0, edge, height},
        {width - edge, 0, width, height},
    };
    list.clearColor(0, RenderColor(1, 1, 0, 1), frame, 4);
}

bool run(SDL_Window *window) {
    auto interface = CreateVulkanInterface(window);
    if (!interface) {
        ps5_log("FAILED: no Vulkan interface");
        return false;
    }
    auto device = interface->createDevice();
    if (!device) {
        ps5_log("FAILED: no Vulkan device");
        return false;
    }
    ps5_log("Vulkan device: %s", device->getDescription().name.c_str());

    auto queue = device->createCommandQueue(RenderCommandListType::DIRECT);
    auto swap_chain = queue->createSwapChain(RenderSwapChainDesc(window, RenderFormat::B8G8R8A8_UNORM, 2));
    if (!swap_chain->resize() || swap_chain->isEmpty()) {
        ps5_log("FAILED: no swap chain");
        return false;
    }
    const uint32_t width = swap_chain->getWidth(), height = swap_chain->getHeight();
    ps5_log("swap chain: %ux%u, %u images", width, height, swap_chain->getTextureCount());

    std::vector<std::unique_ptr<RenderFramebuffer>> framebuffers;
    std::vector<std::unique_ptr<RenderCommandSemaphore>> released;
    for (uint32_t i = 0; i < swap_chain->getTextureCount(); i++) {
        const RenderTexture *texture = swap_chain->getTexture(i);
        framebuffers.push_back(device->createFramebuffer(RenderFramebufferDesc(&texture, 1)));
        released.push_back(device->createCommandSemaphore());
    }
    auto list = queue->createCommandList();
    auto acquired = device->createCommandSemaphore();
    auto fence = device->createCommandFence();

    const double start = now();
    double last_report = start;
    uint32_t frames = 0, reported = 0;
    bool ok = true;
    for (double time = start; ok && time - start < SECONDS_TO_RUN; time = now()) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
        }

        uint32_t index = 0;
        if (!swap_chain->acquireTexture(acquired.get(), &index)) {
            ps5_log("FAILED: no image to draw to at frame %u", frames);
            ok = false;
            break;
        }
        RenderTexture *texture = swap_chain->getTexture(index);
        list->begin();
        list->barriers(RenderBarrierStage::GRAPHICS, RenderTextureBarrier(texture, RenderTextureLayout::COLOR_WRITE));
        list->setFramebuffer(framebuffers[index].get());
        draw_picture(*list, int32_t(width), int32_t(height), time - start);
        list->barriers(RenderBarrierStage::NONE, RenderTextureBarrier(texture, RenderTextureLayout::PRESENT));
        list->end();

        const RenderCommandList *lists = list.get();
        RenderCommandSemaphore *wait = acquired.get();
        RenderCommandSemaphore *signal = released[index].get();
        queue->executeCommandLists(&lists, 1, &wait, 1, &signal, 1, fence.get());
        if (!swap_chain->present(index, &signal, 1)) {
            ps5_log("FAILED: frame %u was not presented", frames);
            ok = false;
        }
        queue->waitForCommandFence(fence.get());

        if (frames++ == 0) {
            ps5_log("first frame presented");
        }
        if (time - last_report >= 5.0) {
            ps5_log("%.1f frames per second", (frames - reported) / (time - last_report));
            last_report = time;
            reported = frames;
        }
    }
    // The semaphores and framebuffers must outlive the last presented frame.
    if (swap_chain->drain() != RenderSwapChain::DrainResult::Complete) {
        ps5_log("FAILED: the last frames did not finish");
        ok = false;
    }
    if (ok) {
        ps5_log("PASSED: %u frames in %.0f seconds", frames, SECONDS_TO_RUN);
    }
    return ok;
}

} // namespace

int main(int, char **) {
    ps5_platform_start("/app0/graphics-test.txt");
    ps5_log("graphics test starts");
    if (SDL_Init(SDL_INIT_VIDEO) != 0) {
        ps5_log("FAILED: SDL_Init: %s", SDL_GetError());
        return 1;
    }
    SDL_Window *window = SDL_CreateWindow("Lamborghini graphics test", SDL_WINDOWPOS_CENTERED,
                                          SDL_WINDOWPOS_CENTERED, 1280, 720, SDL_WINDOW_VULKAN);
    if (!window) {
        ps5_log("FAILED: SDL_CreateWindow: %s", SDL_GetError());
        return 1;
    }
    ps5_log("video driver: %s", SDL_GetCurrentVideoDriver());
    const bool ok = run(window);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return ok ? 0 : 1;
}
