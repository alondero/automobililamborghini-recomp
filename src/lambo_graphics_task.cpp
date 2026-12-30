// USA producer hook at 0x80005728, immediately before osSendMesg. Both renderers
// consume the corrected commands; neither renderer writes HUD/fog words anymore.
// The scheduler's task-reuse fence has released this slot to the guest builder.
// Asset loading and list construction precede publication on that guest thread.
// Layout, microcode identity, DMA limits and replacement plan: docs/HUD.md.
#include <chrono>
#include "lambo_f3dex.h"
#include "lambo_fog_widescreen.h"
#include "lambo_graphics_task.h"
#include "lambo_hud_texture_bounds.h"
#include "lambo_log.h"
#include "lambo_rain.h"
#include "lambo_scene_effects.h"
#include "lambo_wdc_track.h"

namespace {
// Preparation and save/load run on the same guest producer thread.
lambo::FogRewriter fog_rewriter;
}

extern "C" void lambo_graphics_fog_snapshot(const uint8_t* ram, uint8_t* snapshot) {
    fog_rewriter.snapshot(ram, snapshot);
}

extern "C" void lambo_graphics_fog_loaded(uint8_t* ram) {
    fog_rewriter.reset(ram);
}

extern "C" int lambo_graphics_fog_legacy_safe(const uint8_t* snapshot) {
    const auto fog = lambo::fog_policy(snapshot);
    return fog.scale == 1.0 || fog.match_1p;
}

extern "C" void lambo_graphics_task_prepare(uint8_t* ram, uint32_t task_address) {
    if (!ram) return;
    const auto task = task_address & 0x1fffffff;
    // OSTask is at scheduler-message + 0x10, i.e. builder task pointer - 0x58.
    // All fields below are native u32 words in word-swapped RAM, sizes in bytes.
    if (task != 0xbf1e8 && task != 0xc6c38) return;
    const auto field = [&](uint32_t offset) { return lambo::f3dex::read(ram, task + offset); };
    const uint32_t root = field(0x30) & 0x1fffffff;
    // Only the USA F3DEX v1 code/data pair emitted by 0x800055D0..0x80005620.
    // ucode_size (+0x14) is not authored by this builder and is not an identity.
    // Launcher, audio and unknown microcodes fail closed before list decoding.
    if (field(0) != 1 || (field(0x10) & 0x1fffffff) != 0x86b60 ||
        (field(0x18) & 0x1fffffff) != 0x8f210 ||
        field(0x1c) != 0x800 || root != task + 0x218) return;

    lambo::wdc::publish_course_task(ram, root);
    static uint64_t sequence = 0; // Guest producer only, diagnostic sampling.
    const bool timed = lambo_log_would_emit(LAMBO_LEVEL_DEBUG) && (++sequence <= 12 || sequence % 60 == 0);
    using Clock = std::chrono::steady_clock;
    const auto start = timed ? Clock::now() : Clock::time_point{};
    lambo::HudTextureBounds hud(ram);
    auto fog = lambo::fog_policy(ram);
    // The multiplayer matching preset carries the stock dry fog constants.
    // A Wet race already supplied its own fog; do not replace it with dry art.
    if (lambo_weather_fog_active(ram)) fog.match_1p = false;
    fog_rewriter.begin(ram);
    const auto result = lambo::f3dex::walk(ram, root | 0x80000000u,
        [&](uint32_t offset, uint32_t w0, uint32_t w1) {
            hud.command(offset, w0, w1);
            fog_rewriter.command(ram, offset, w0, w1, fog);
        });
    if (result.budget_limit || result.depth_limit) {
        LAMBO_LOG_WARN("gfx-policy", "walk stopped: budget=%d depth=%d root=0x%08x commands=%u\n",
            result.budget_limit, result.depth_limit, root, result.commands);
    }
    // Finish all native policies before copying the completed root. Rain never
    // grows the original arena while the game is still writing into it.
    lambo_rain_publish(ram,root,field(0x34));
    lambo_scene_publish(ram,root);
    if (timed) {
        const double us = std::chrono::duration<double, std::micro>(Clock::now() - start).count();
        LAMBO_LOG("gfx-policy", "prepare commands=%u dial=%u maps=%u suffix=%u logo=%u elapsed_us=%.3f\n",
            result.commands, hud.dial, hud.maps, hud.suffix, hud.logo, us);
    }
}
