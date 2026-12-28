// Tests the parts of a console that the game needs: the screen through Plume and
// the linked Vulkan driver, sound, and controllers, all through SDL.
//
// The picture is four upright bands (red, green, blue, white from the left), a
// thin yellow frame on the edge of the screen and a black bar that moves right.
// It uses clears only, so a fault here is not a shader fault. Every controller
// has a square that follows its left stick and grows with the right trigger.
//
// Sound is one second of a low note from the left, then one second of a high
// note from the right, repeated. OPTIONS ends the test.
#include "platform.h"

#include <SDL.h>
#include <plume_render_interface.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <vector>

namespace plume {
std::unique_ptr<RenderInterface> CreateVulkanInterface(RenderWindow sdlWindow);
}

using namespace plume;

namespace {

constexpr double SECONDS_TO_RUN = 60.0;
constexpr double SECONDS_PER_SWEEP = 4.0;

double now() {
    return double(SDL_GetPerformanceCounter()) / double(SDL_GetPerformanceFrequency());
}

// Sound and controller faults are logged and leave the picture running, so one
// run reports on everything.
class Sound {
public:
    void open() {
        SDL_AudioSpec want{};
        want.freq = RATE;
        want.format = AUDIO_S16LSB;
        want.channels = 2;
        want.samples = 256;
        if (SDL_InitSubSystem(SDL_INIT_AUDIO) == 0) {
            device = SDL_OpenAudioDevice(nullptr, 0, &want, nullptr, 0);
        }
        if (device == 0) {
            ps5_log("FAILED: sound: %s", SDL_GetError());
            return;
        }
        ps5_log("audio driver: %s", SDL_GetCurrentAudioDriver());
        SDL_PauseAudioDevice(device, 0);
    }

    // Keeps a tenth of a second queued, as the game's own sound code queues.
    void update() {
        while (device != 0 && SDL_GetQueuedAudioSize(device) < RATE / 10 * 4) {
            int16_t samples[256][2] = {};
            for (auto &sample : samples) {
                const uint32_t in_second = position % RATE;
                const bool right = position / RATE % 2 != 0;
                // Fades each note in and out so that it does not click.
                const double fade = std::min({in_second, RATE - in_second, RATE / 50}) / double(RATE / 50);
                const double angle = 2 * M_PI * (right ? 660.0 : 330.0) * in_second / RATE;
                sample[right] = int16_t(std::sin(angle) * fade * 4000);
                position++;
            }
            if (SDL_QueueAudio(device, samples, sizeof(samples)) != 0) {
                ps5_log("FAILED: sound: %s", SDL_GetError());
                SDL_CloseAudioDevice(device);
                device = 0;
                return;
            }
            blocks++;
        }
    }

    void close() {
        if (device != 0) {
            ps5_log("sound: %.1f seconds played", blocks * 256.0 / RATE);
            SDL_CloseAudioDevice(device);
        }
    }

private:
    static constexpr uint32_t RATE = 48000;
    SDL_AudioDeviceID device = 0;
    uint32_t position = 0, blocks = 0;
};

class Controllers {
public:
    void open() {
        if (SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER) != 0) {
            ps5_log("FAILED: controllers: %s", SDL_GetError());
        }
    }

    // Returns false when the player asks to end the test.
    bool handle(const SDL_Event &event) {
        if (event.type == SDL_CONTROLLERDEVICEADDED) {
            if (SDL_GameController *controller = SDL_GameControllerOpen(event.cdevice.which)) {
                opened.push_back(controller);
                ps5_log("controller %d connected: %s", id(controller), SDL_GameControllerName(controller));
            } else {
                ps5_log("FAILED: controller: %s", SDL_GetError());
            }
        } else if (event.type == SDL_CONTROLLERDEVICEREMOVED) {
            ps5_log("controller %d disconnected", event.cdevice.which);
            for (auto it = opened.begin(); it != opened.end(); ++it) {
                if (id(*it) == event.cdevice.which) {
                    SDL_GameControllerClose(*it);
                    opened.erase(it);
                    break;
                }
            }
        } else if (event.type == SDL_CONTROLLERBUTTONDOWN) {
            const auto button = SDL_GameControllerButton(event.cbutton.button);
            ps5_log("controller %d pressed %s", event.cbutton.which, SDL_GameControllerGetStringForButton(button));
            if (button == SDL_CONTROLLER_BUTTON_START) {
                return false;
            }
            SDL_GameController *controller = SDL_GameControllerFromInstanceID(event.cbutton.which);
            // The large motor for cross, the small one for circle.
            if (button == SDL_CONTROLLER_BUTTON_A || button == SDL_CONTROLLER_BUTTON_B) {
                const bool large = button == SDL_CONTROLLER_BUTTON_A;
                if (SDL_GameControllerRumble(controller, large ? 0xffff : 0, large ? 0 : 0xffff, 500) != 0) {
                    ps5_log("FAILED: rumble: %s", SDL_GetError());
                }
            }
        }
        return true;
    }

    void draw(RenderCommandList &list, int32_t width, int32_t height) const {
        const RenderColor colors[] = {{1, 0, 1, 1}, {0, 1, 1, 1}, {1, 0.5f, 0, 1}, {0.5f, 0.5f, 0.5f, 1}};
        for (size_t i = 0; i < opened.size(); i++) {
            const auto axis = [&](SDL_GameControllerAxis which) {
                return SDL_GameControllerGetAxis(opened[i], which) / 32768.0;
            };
            const int32_t half = int32_t(height * (0.03 + 0.05 * axis(SDL_CONTROLLER_AXIS_TRIGGERRIGHT)));
            const int32_t x = int32_t(width * (0.5 + 0.4 * axis(SDL_CONTROLLER_AXIS_LEFTX)));
            const int32_t y = int32_t(height * (0.5 + 0.4 * axis(SDL_CONTROLLER_AXIS_LEFTY)));
            const RenderRect square(x - half, y - half, x + half, y + half);
            list.clearColor(0, colors[i % 4], &square, 1);
        }
    }

private:
    static int id(SDL_GameController *controller) {
        return SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(controller));
    }

    std::vector<SDL_GameController *> opened;
};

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

bool run(SDL_Window *window, Sound &sound, Controllers &controllers) {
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
    bool ok = true, playing = true;
    for (double time = start; ok && playing && time - start < SECONDS_TO_RUN; time = now()) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            playing &= controllers.handle(event);
        }
        sound.update();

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
        controllers.draw(*list, int32_t(width), int32_t(height));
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
        ps5_log("graphics PASSED: %u frames in %.0f seconds", frames, now() - start);
    }
    return ok;
}

} // namespace

int main(int, char **) {
    ps5_platform_start("/app0/console-test.txt");
    ps5_log("console test starts");
    if (SDL_Init(SDL_INIT_VIDEO) != 0) {
        ps5_log("FAILED: SDL_Init: %s", SDL_GetError());
        return 1;
    }
    SDL_Window *window = SDL_CreateWindow("Lamborghini console test", SDL_WINDOWPOS_CENTERED,
                                          SDL_WINDOWPOS_CENTERED, 1280, 720, SDL_WINDOW_VULKAN);
    if (!window) {
        ps5_log("FAILED: SDL_CreateWindow: %s", SDL_GetError());
        return 1;
    }
    ps5_log("video driver: %s", SDL_GetCurrentVideoDriver());
    Sound sound;
    Controllers controllers;
    sound.open();
    controllers.open();
    const bool ok = run(window, sound, controllers);
    sound.close();
    SDL_DestroyWindow(window);
    SDL_Quit();
    return ok ? 0 : 1;
}
