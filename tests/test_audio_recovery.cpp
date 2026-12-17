#include "lambo_audio.h"

#include <SDL.h>
#include <ultramodern/ultramodern.hpp>

#include <cstdint>
#include <cstdio>
#include <cstdlib>

namespace {

int open_attempts = 0;
int queued_buffers = 0;
int queue_attempts = 0;
int closed_devices = 0;
SDL_AudioStatus device_status = SDL_AUDIO_PLAYING;
SDL_AudioDeviceID open_device = 0;
Uint32 queued_bytes = 0;

[[noreturn]] void fail(const char* message) {
    std::fprintf(stderr, "FAIL: %s\n", message);
    std::exit(1);
}

void expect(bool condition, const char* message) {
    if (!condition) {
        fail(message);
    }
}

} // namespace

// SDL boundary fakes. The first default-device open fails and the next attempt
// succeeds. Keeping the rest of SDL fake makes the regression deterministic on
// headless CI runners.
extern "C" int SDLCALL SDL_InitSubSystem(Uint32) {
    return 0;
}

extern "C" int SDLCALL SDL_setenv(const char*, const char*, int) {
    return 0;
}

extern "C" const char* SDLCALL SDL_GetError(void) {
    return "injected transient audio-device failure";
}

extern "C" SDL_AudioDeviceID SDLCALL SDL_OpenAudioDevice(
    const char*, int, const SDL_AudioSpec* desired, SDL_AudioSpec* obtained, int) {
    ++open_attempts;
    if (open_attempts == 1) {
        return 0;
    }

    *obtained = *desired;
    device_status = SDL_AUDIO_PLAYING;
    queued_bytes = 0;
    open_device = 2;
    return 2;
}

extern "C" void SDLCALL SDL_PauseAudioDevice(SDL_AudioDeviceID device, int) {
    expect(device == open_device, "pause targets the open device");
}

extern "C" void SDLCALL SDL_ClearQueuedAudio(SDL_AudioDeviceID device) {
    expect(device == open_device, "clear targets the open device");
    queued_bytes = 0;
}

extern "C" int SDLCALL SDL_QueueAudio(SDL_AudioDeviceID device, const void*, Uint32 len) {
    expect(device == open_device, "queue targets the open device");
    ++queue_attempts;
    ++queued_buffers;
    queued_bytes += len;
    return 0;
}

extern "C" SDL_AudioStatus SDLCALL SDL_GetAudioDeviceStatus(SDL_AudioDeviceID device) {
    expect(device == open_device, "status targets the open device");
    return device_status;
}

extern "C" Uint32 SDLCALL SDL_GetQueuedAudioSize(SDL_AudioDeviceID device) {
    expect(device == open_device, "queue depth targets the open device");
    return queued_bytes;
}

extern "C" void SDLCALL SDL_CloseAudioDevice(SDL_AudioDeviceID device) {
    expect(device == open_device, "close targets the open device");
    ++closed_devices;
    open_device = 0;
    queued_bytes = 0;
}

extern "C" SDL_AudioStream* SDLCALL SDL_NewAudioStream(
    SDL_AudioFormat, Uint8, int, SDL_AudioFormat, Uint8, int) {
    return nullptr;
}

extern "C" int SDLCALL SDL_AudioStreamPut(SDL_AudioStream*, const void*, int) {
    return -1;
}

extern "C" int SDLCALL SDL_AudioStreamAvailable(SDL_AudioStream*) {
    return 0;
}

extern "C" int SDLCALL SDL_AudioStreamGet(SDL_AudioStream*, void*, int) {
    return -1;
}

extern "C" void SDLCALL SDL_FreeAudioStream(SDL_AudioStream*) {}

int main() {
    ultramodern::audio_callbacks_t callbacks{};
    lambo::audio::get_callbacks(&callbacks);

    int16_t samples[] = {100, -100, 200, -200};
    callbacks.queue_samples(samples, 4);
    expect(open_attempts == 0, "callbacks must not open SDL before explicit initialization");

    lambo::audio::init(48000);
    expect(open_attempts == 1, "startup should make one device-open attempt");

    callbacks.queue_samples(samples, 4);

    expect(open_attempts == 1, "submission must not retry or open SDL on the audio callback");
    lambo::audio::pump();
    expect(open_attempts == 2, "the main-thread pump should retry after a transient startup failure");
    callbacks.queue_samples(samples, 4);
    expect(queued_buffers == 1,
           "the first buffer after recovery should be queued");

    // SDL2 reports a removed output device as STOPPED even though its software
    // queue can continue accepting and counting buffers successfully. Queue-depth
    // backpressure must not prevent the guest from making the next submission.
    queued_bytes = 65536;
    device_status = SDL_AUDIO_STOPPED;
    lambo::audio::pump();
    expect(closed_devices == 1, "the main-thread pump should close a stopped SDL device");
    expect(open_attempts == 3, "a stopped SDL device should reopen the current default device");
    expect(callbacks.get_frames_remaining() == 0,
           "the replacement device should start with an empty queue");

    callbacks.queue_samples(samples, 4);
    expect(queued_buffers == 2, "the replacement device should receive the current buffer");

    queued_bytes = 65536;
    lambo::audio::set_suspended(true);
    expect(queued_bytes == 0, "backgrounding discards stale PCM");
    callbacks.queue_samples(samples, 4);
    expect(queued_buffers == 2, "in-flight guest audio must not refill a suspended sink");
    expect(callbacks.get_frames_remaining() == 0, "suspended audio has no guest backpressure");
    lambo::audio::set_suspended(false);
    callbacks.queue_samples(samples, 4);
    expect(queued_buffers == 3, "fresh audio is accepted after resume");

    lambo::audio::shutdown();
    std::puts("audio device recovery tests passed");
    return 0;
}
