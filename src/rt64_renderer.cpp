// RT64 renderer context. The presenter boundary, local patches, and headless
// fallback are documented in patches/README.md.
//
// Adapted from Zelda64Recomp's src/main/rt64_render_context.cpp (MIT), minus the
// upstream UI plumbing; mod texture snapshots are owned by lambo_mods. The seam is identical to the headless swrender
// path: ultramodern's gfx thread calls RendererContext::send_dl(OSTask*) with the
// game's real F3DEX (v1) display list; RT64's HLE interpreter auto-detects the ucode
// from the task's ucode/ucode_data pointers and renders via plume (Vulkan on Linux).

#define HLSL_CPU
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include <type_traits>

#include "lambo_log.h"

#include "hle/rt64_application.h"
#include "hle/rt64_state.h"
#include "render/rt64_texture_cache.h"
#ifdef _WIN32
#include "contrib/plume/plume_d3d12.h"
#endif

#include "ultramodern/ultramodern.hpp"
#include "ultramodern/config.hpp"
#include "ultramodern/renderer_context.hpp"

#include "lambo_rt64.h"
#include "lambo_wdc_track.h"
#include "lambo_config.h"
#include "lambo_performance.h"
#include "lambo_mods.h"
#include "lambo_gpu_advisory.h"
#include "lambo_hud_widescreen.h"
#include "lambo_sky_panorama.h"
#include "lambo_render_aspect.h"
#include "lambo_rt_shadows.h"
#include "lambo_rt_shadow_feedback.h"
#include "lambo_night.h"
#include "lambo_scene_effects.h"
#include "lambo_photo_mode.h"
#include "lambo_showroom.h"
#include "lambo_rt_evidence.h"
#include "lambo_rt_production.h"
#include "lambo_stall_report.h"


namespace {

// RT64 wants RSP DMEM/IMEM and MI/DPC register storage; the pivot HLEs all of that,
// so hand RT64 dummy backing store exactly like Zelda64Recomp does.
uint8_t DMEM[0x1000];
uint8_t IMEM[0x1000];

// Both the startup auto-load and the Mods update path must decode a configured
// pack path the same way, or a non-ASCII path loads at startup and then fails
// to resolve on the first Mods toggle. graphics.json and LAMBO_TEXTURE_PACK
// hand us UTF-8 bytes, so decode as UTF-8 rather than as the native narrow
// encoding. The project is C++20, where u8path is deprecated; the u8string
// reinterpretation is the replacement form, and it is what the bundled JSON
// reader uses for the same bytes.
std::filesystem::path decode_pack_path(const std::string& utf8) {
    return std::filesystem::path(
        std::u8string(reinterpret_cast<const char8_t*>(utf8.data()), utf8.size()));
}

uint32_t MI_INTR_REG = 0;
uint32_t DPC_START_REG = 0;
uint32_t DPC_END_REG = 0;
uint32_t DPC_CURRENT_REG = 0;
uint32_t DPC_STATUS_REG = 0;
uint32_t DPC_CLOCK_REG = 0;
uint32_t DPC_BUFBUSY_REG = 0;
uint32_t DPC_PIPEBUSY_REG = 0;
uint32_t DPC_TMEM_REG = 0;

void dummy_check_interrupts() {}

// Published by the gfx thread for guest-thread aspect snapshots. The runtime
// stops guest producers before destroying the renderer context.
std::atomic<RT64::Application*> g_lambo_active_app{nullptr};

RT64::UserConfiguration::AspectRatio to_rt64(ultramodern::renderer::AspectRatio option) {
    switch (option) {
        case ultramodern::renderer::AspectRatio::Original:    return RT64::UserConfiguration::AspectRatio::Original;
        case ultramodern::renderer::AspectRatio::Expand:      return RT64::UserConfiguration::AspectRatio::Expand;
        case ultramodern::renderer::AspectRatio::Manual:      return RT64::UserConfiguration::AspectRatio::Manual;
        case ultramodern::renderer::AspectRatio::OptionCount: return RT64::UserConfiguration::AspectRatio::OptionCount;
    }
    return RT64::UserConfiguration::AspectRatio::Original;
}

RT64::UserConfiguration::Antialiasing to_rt64(ultramodern::renderer::Antialiasing option) {
    switch (option) {
        case ultramodern::renderer::Antialiasing::None:        return RT64::UserConfiguration::Antialiasing::None;
        case ultramodern::renderer::Antialiasing::MSAA2X:      return RT64::UserConfiguration::Antialiasing::MSAA2X;
        case ultramodern::renderer::Antialiasing::MSAA4X:      return RT64::UserConfiguration::Antialiasing::MSAA4X;
        case ultramodern::renderer::Antialiasing::MSAA8X:      return RT64::UserConfiguration::Antialiasing::MSAA8X;
        case ultramodern::renderer::Antialiasing::OptionCount: return RT64::UserConfiguration::Antialiasing::OptionCount;
    }
    return RT64::UserConfiguration::Antialiasing::None;
}

RT64::UserConfiguration::RefreshRate to_rt64(ultramodern::renderer::RefreshRate option) {
    switch (option) {
        case ultramodern::renderer::RefreshRate::Original:    return RT64::UserConfiguration::RefreshRate::Original;
        case ultramodern::renderer::RefreshRate::Display:     return RT64::UserConfiguration::RefreshRate::Display;
        case ultramodern::renderer::RefreshRate::Manual:      return RT64::UserConfiguration::RefreshRate::Manual;
        case ultramodern::renderer::RefreshRate::OptionCount: return RT64::UserConfiguration::RefreshRate::OptionCount;
    }
    return RT64::UserConfiguration::RefreshRate::Original;
}

RT64::UserConfiguration::InternalColorFormat to_rt64(ultramodern::renderer::HighPrecisionFramebuffer option) {
    switch (option) {
        case ultramodern::renderer::HighPrecisionFramebuffer::Off:         return RT64::UserConfiguration::InternalColorFormat::Standard;
        case ultramodern::renderer::HighPrecisionFramebuffer::On:          return RT64::UserConfiguration::InternalColorFormat::High;
        case ultramodern::renderer::HighPrecisionFramebuffer::Auto:        return RT64::UserConfiguration::InternalColorFormat::Automatic;
        case ultramodern::renderer::HighPrecisionFramebuffer::OptionCount: return RT64::UserConfiguration::InternalColorFormat::OptionCount;
    }
    return RT64::UserConfiguration::InternalColorFormat::Automatic;
}

void set_application_user_config(RT64::Application* application, const ultramodern::renderer::GraphicsConfig& config) {
    switch (config.res_option) {
        default:
        case ultramodern::renderer::Resolution::Auto:
            application->userConfig.resolution = RT64::UserConfiguration::Resolution::WindowIntegerScale;
            application->userConfig.downsampleMultiplier = 1;
            break;
        case ultramodern::renderer::Resolution::Original:
            application->userConfig.resolution = RT64::UserConfiguration::Resolution::Manual;
            application->userConfig.resolutionMultiplier = std::max(config.ds_option, 1);
            application->userConfig.downsampleMultiplier = std::max(config.ds_option, 1);
            break;
        case ultramodern::renderer::Resolution::Original2x:
            application->userConfig.resolution = RT64::UserConfiguration::Resolution::Manual;
            application->userConfig.resolutionMultiplier = 2.0 * std::max(config.ds_option, 1);
            application->userConfig.downsampleMultiplier = std::max(config.ds_option, 1);
            break;
    }

    switch (config.hr_option) {
        default:
        case ultramodern::renderer::HUDRatioMode::Original:
            application->userConfig.extAspectRatio = RT64::UserConfiguration::AspectRatio::Original;
            break;
        case ultramodern::renderer::HUDRatioMode::Clamp16x9:
            application->userConfig.extAspectRatio = RT64::UserConfiguration::AspectRatio::Manual;
            application->userConfig.extAspectTarget = 16.0 / 9.0;
            break;
        case ultramodern::renderer::HUDRatioMode::Full:
            application->userConfig.extAspectRatio = RT64::UserConfiguration::AspectRatio::Expand;
            break;
    }

    application->userConfig.aspectRatio = to_rt64(config.ar_option);
    application->userConfig.antialiasing = to_rt64(config.msaa_option);
    application->userConfig.refreshRate = to_rt64(config.rr_option);
    application->userConfig.refreshRateTarget = config.rr_manual_value;
    application->userConfig.internalColorFormat = to_rt64(config.hpfb_option);
    if (RT64::GetRenderEvidenceObserver()) {
        // Bounded diagnostic: one presentation per 30 Hz task, with matching
        // enabled so RSPWorld computes the same task's world positions.
        application->userConfig.refreshRate = RT64::UserConfiguration::RefreshRate::Manual;
        application->userConfig.refreshRateTarget = 30;
        // Captures are single-sample unless a scenario explicitly pins MSAA to
        // validate receivers; owner maps and the alpha diagnostic always need it.
        const auto set = [](const char* name) {
            const char* value = std::getenv(name);
            return value && value[0] == '1';
        };
        if (!set("LAMBO_RT_CAPTURE_KEEP_MSAA") || set("LAMBO_RT_OWNER_BUFFER") || set("LAMBO_RT_NATIVE_ALPHA_CHECK")) {
            application->userConfig.antialiasing = RT64::UserConfiguration::Antialiasing::None;
        }
        // A scenario may pin the high-precision framebuffer to validate receivers.
        if (!set("LAMBO_RT_CAPTURE_KEEP_COLOR") || set("LAMBO_RT_OWNER_BUFFER") || set("LAMBO_RT_NATIVE_ALPHA_CHECK")) {
            application->userConfig.internalColorFormat = RT64::UserConfiguration::InternalColorFormat::Standard;
        }
    }
    application->userConfig.displayBuffering = RT64::UserConfiguration::DisplayBuffering::Triple;
}

ultramodern::renderer::SetupResult map_setup_result(RT64::Application::SetupResult rt64_result) {
    switch (rt64_result) {
        case RT64::Application::SetupResult::Success:                  return ultramodern::renderer::SetupResult::Success;
        case RT64::Application::SetupResult::DynamicLibrariesNotFound: return ultramodern::renderer::SetupResult::DynamicLibrariesNotFound;
        case RT64::Application::SetupResult::InvalidGraphicsAPI:       return ultramodern::renderer::SetupResult::InvalidGraphicsAPI;
        case RT64::Application::SetupResult::GraphicsAPINotFound:      return ultramodern::renderer::SetupResult::GraphicsAPINotFound;
        case RT64::Application::SetupResult::GraphicsDeviceNotFound:   return ultramodern::renderer::SetupResult::GraphicsDeviceNotFound;
        // ultramodern has no closer result: the device exists but cannot run RT64.
        case RT64::Application::SetupResult::GraphicsPipelinesRejected: return ultramodern::renderer::SetupResult::GraphicsDeviceNotFound;
    }
    return ultramodern::renderer::SetupResult::GraphicsDeviceNotFound;
}

ultramodern::renderer::GraphicsApi map_graphics_api(RT64::UserConfiguration::GraphicsAPI api) {
    switch (api) {
        case RT64::UserConfiguration::GraphicsAPI::D3D12:     return ultramodern::renderer::GraphicsApi::D3D12;
        case RT64::UserConfiguration::GraphicsAPI::Vulkan:    return ultramodern::renderer::GraphicsApi::Vulkan;
        case RT64::UserConfiguration::GraphicsAPI::Metal:     return ultramodern::renderer::GraphicsApi::Metal;
        case RT64::UserConfiguration::GraphicsAPI::Automatic: return ultramodern::renderer::GraphicsApi::Auto;
    }
    return ultramodern::renderer::GraphicsApi::Auto;
}

// Same support facts as RT64's sun-shadow device gate, queried once at setup so
// the player does not have to reach a race before learning the device cannot run it.
// Kept here rather than in the gate: this changes no admission or rendering behavior.
bool missing_shadow_device_support(plume::RenderDevice* device) {
#ifndef _WIN32
    (void)device;
    return false;
#else
    auto* native = dynamic_cast<plume::D3D12Device*>(device);
    if (native == nullptr || native->d3d == nullptr) return true;
    D3D12_FEATURE_DATA_D3D12_OPTIONS5 options5{};
    D3D12_FEATURE_DATA_SHADER_MODEL model{D3D_SHADER_MODEL_6_5};
    return FAILED(native->d3d->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS5, &options5, sizeof(options5))) ||
        options5.RaytracingTier < D3D12_RAYTRACING_TIER_1_1 ||
        FAILED(native->d3d->CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL, &model, sizeof(model))) ||
        model.HighestShaderModel < D3D_SHADER_MODEL_6_5 || !device->getCapabilities().raytracing;
#endif
}

// GPU driver advisory: an out-of-date Intel driver trips RT64's
// force-Vulkan workaround, and on Iris Xe that Vulkan driver immediately loses
// the device (vkQueueSubmit VK_ERROR_DEVICE_LOST) -> a black screen with nothing
// user-readable anywhere. Detect the condition after setup and say what to do.
void warn_about_gpu_driver(RT64::Application* app, ultramodern::renderer::GraphicsApi chosen_api) {
    const auto desc = app->device->getDescription();
    uint32_t vendor = (uint32_t)desc.vendor;
    uint64_t driver_version = desc.driverVersion;
    // Replay a reported machine's device on any box: LAMBO_FAKE_GPU="8086,1e00000065057c"
    if (const char* fake = std::getenv("LAMBO_FAKE_GPU")) {
        unsigned v = 0; unsigned long long d = 0;
        if (std::sscanf(fake, "%x,%llx", &v, &d) == 2) {
            vendor = v; driver_version = d;
            LAMBO_LOG("gpu", "LAMBO_FAKE_GPU active: vendor=0x%X driver=0x%llX\n", v, d);
        }
    }
    const int severity = lambo_gpu_advisory_severity(
        vendor, driver_version,
        chosen_api == ultramodern::renderer::GraphicsApi::Vulkan ? 1 : 0,
        desc.name.c_str());
    if (severity == LAMBO_GPU_ADVISORY_NONE) {
        return;
    }

    static char text[1024];
    lambo_gpu_advisory_message(severity, desc.name.c_str(), driver_version,
                               lambo::config::graphics_config_path().string().c_str(),
                               text, sizeof text);
    LAMBO_LOG_WARN("gpu", "driver advisory:\n%s\n", text);
    if (severity == LAMBO_GPU_ADVISORY_SEVERE) {
        // The affected user sees only a black window; a console line is not enough.
        // Post to the main thread's event pump, which owns showing the message box.
        lambo_gpu_advisory_set_pending(text);
    }
}

struct Photographer final : RT64::PictureTaker {
    bool pictureWanted() noexcept override { return lambo::photo::wanted(); }
    void pictureTaken(const uint8_t* rgba, uint32_t width, uint32_t height) noexcept override {
        try {
            lambo::photo::deliver(rgba ? std::vector<uint8_t>(rgba, rgba + size_t(width) * height * 4) : std::vector<uint8_t>{}, int(width), int(height));
        } catch (const std::exception& error) {
            LAMBO_LOG_WARN("photo", "no picture: %s\n", error.what());
        }
    }
} photographer;

// Set before the failure handler, and not changed after that.
std::string graphics_device;

// The renderer's own messages go to stderr, which a game started from Explorer does not have.
void note_graphics_failure(const char* message, bool fatal) {
    static std::atomic<int> reported{0};
    if (fatal || reported.fetch_add(1) < 16) LAMBO_LOG_ERROR("gpu", "%s [%s]\n", message, graphics_device.c_str());
    if (fatal) lambo_rt64::exit_after_graphics_failure();
}

void watch_for_graphics_failure(const plume::RenderDevice& device, ultramodern::renderer::GraphicsApi api) {
    const auto& description = device.getDescription();
    char driver[32];
    lambo_gpu_format_driver_version(description.driverVersion, driver, sizeof driver);
    const char* const name = api == ultramodern::renderer::GraphicsApi::D3D12 ? "D3D12"
                           : api == ultramodern::renderer::GraphicsApi::Metal ? "Metal" : "Vulkan";
    graphics_device = description.name + ", driver " + driver + ", " + name;
    plume::renderFailureHandler = note_graphics_failure;
}

class RT64Context final : public ultramodern::renderer::RendererContext {
public:
    RT64Context(uint8_t* rdram, ultramodern::renderer::WindowHandle window_handle, bool debug) {
        if (evidence.enabled()) RT64::SetRenderEvidenceObserver(&evidence);
        RT64::SetSunShadowProvider(&shadows);
        RT64::SetPictureTaker(&photographer);
        static unsigned char dummy_rom_header[0x40];

        // Wire the RT64 application core to the pivot runtime's state.
        RT64::Application::Core appCore{};
#if defined(_WIN32)
        appCore.window = window_handle.window;
#elif defined(__linux__) || defined(__ANDROID__) || defined(__PROSPERO__)
        appCore.window = window_handle;
#elif defined(__APPLE__)
        appCore.window.window = window_handle.window;
        appCore.window.view = window_handle.view;
#endif

        appCore.checkInterrupts = dummy_check_interrupts;

        appCore.HEADER = dummy_rom_header;
        appCore.RDRAM = rdram; // N64Recomp/mupen byte-order convention -- RT64's native diet
        appCore.DMEM = DMEM;
        appCore.IMEM = IMEM;

        appCore.MI_INTR_REG = &MI_INTR_REG;

        appCore.DPC_START_REG = &DPC_START_REG;
        appCore.DPC_END_REG = &DPC_END_REG;
        appCore.DPC_CURRENT_REG = &DPC_CURRENT_REG;
        appCore.DPC_STATUS_REG = &DPC_STATUS_REG;
        appCore.DPC_CLOCK_REG = &DPC_CLOCK_REG;
        appCore.DPC_BUFBUSY_REG = &DPC_BUFBUSY_REG;
        appCore.DPC_PIPEBUSY_REG = &DPC_PIPEBUSY_REG;
        appCore.DPC_TMEM_REG = &DPC_TMEM_REG;

        // VI registers come from ultramodern's live VI state (the game's osViSwapBuffer
        // path writes these), so RT64 can locate the color framebuffer origin.
        ultramodern::renderer::ViRegs* vi_regs = ultramodern::renderer::get_vi_regs();
        appCore.VI_STATUS_REG = &vi_regs->VI_STATUS_REG;
        appCore.VI_ORIGIN_REG = &vi_regs->VI_ORIGIN_REG;
        appCore.VI_WIDTH_REG = &vi_regs->VI_WIDTH_REG;
        appCore.VI_INTR_REG = &vi_regs->VI_INTR_REG;
        appCore.VI_V_CURRENT_LINE_REG = &vi_regs->VI_V_CURRENT_LINE_REG;
        appCore.VI_TIMING_REG = &vi_regs->VI_TIMING_REG;
        appCore.VI_V_SYNC_REG = &vi_regs->VI_V_SYNC_REG;
        appCore.VI_H_SYNC_REG = &vi_regs->VI_H_SYNC_REG;
        appCore.VI_LEAP_REG = &vi_regs->VI_LEAP_REG;
        appCore.VI_H_START_REG = &vi_regs->VI_H_START_REG;
        appCore.VI_V_START_REG = &vi_regs->VI_V_START_REG;
        appCore.VI_V_BURST_REG = &vi_regs->VI_V_BURST_REG;
        appCore.VI_X_SCALE_REG = &vi_regs->VI_X_SCALE_REG;
        appCore.VI_Y_SCALE_REG = &vi_regs->VI_Y_SCALE_REG;

        RT64::ApplicationConfiguration appConfig;
        appConfig.appId = "lamborghini-recomp";
        appConfig.useConfigurationFile = false;

        auto& cur_config = ultramodern::renderer::get_graphics_config();
        uint32_t thread_id = 0;
#ifdef _WIN32
        thread_id = window_handle.thread_id;
#endif

        auto to_rt64_api = [](ultramodern::renderer::GraphicsApi a) {
            switch (a) {
                case ultramodern::renderer::GraphicsApi::D3D12:  return RT64::UserConfiguration::GraphicsAPI::D3D12;
                case ultramodern::renderer::GraphicsApi::Vulkan: return RT64::UserConfiguration::GraphicsAPI::Vulkan;
                case ultramodern::renderer::GraphicsApi::Metal:  return RT64::UserConfiguration::GraphicsAPI::Metal;
                default:                                         return RT64::UserConfiguration::GraphicsAPI::Automatic;
            }
        };

        // (Re)create and set up the RT64 application under a specific backend. Split
        // out so we can retry the other backend below without duplicating the wiring.
        RT64::Application::SetupResult rt64_setup_result = RT64::Application::SetupResult::Success;
        auto try_setup = [&](RT64::UserConfiguration::GraphicsAPI api) {
            app = std::make_unique<RT64::Application>(appCore, appConfig);
            set_application_user_config(app.get(), cur_config);
            app->userConfig.developerMode = debug;
            // Force gbi depth branches to prevent LODs from kicking in (Zelda64Recomp default).
            app->enhancementConfig.f3dex.forceBranch = true;
            // Scale LODs based on the output resolution.
            app->enhancementConfig.textureLOD.scale = true;
            app->userConfig.graphicsAPI = api;
            rt64_setup_result = app->setup(thread_id);
            setup_result = map_setup_result(rt64_setup_result);
            chosen_api = map_graphics_api(app->chosenGraphicsAPI);
            return setup_result == ultramodern::renderer::SetupResult::Success;
        };

        if (!try_setup(to_rt64_api(cur_config.api_option))) {
            LAMBO_LOG_ERROR("rt64", "RT64::Application::setup FAILED (SetupResult=%d, api=%d)\n",
                         (int)setup_result, (int)cur_config.api_option);
            // RT64 auto-retries the other backend itself only when the API choice is
            // Automatic. For an EXPLICIT choice that fails to initialise we flip once
            // rather than leaving the user on a black screen -- a working game beats an
            // honoured-but-dead preference. Auto and Metal have no Windows sibling to try.
            RT64::UserConfiguration::GraphicsAPI fallback = RT64::UserConfiguration::GraphicsAPI::OptionCount;
#ifdef _WIN32
            if (cur_config.api_option == ultramodern::renderer::GraphicsApi::D3D12) {
                fallback = RT64::UserConfiguration::GraphicsAPI::Vulkan;
            } else if (cur_config.api_option == ultramodern::renderer::GraphicsApi::Vulkan) {
                fallback = RT64::UserConfiguration::GraphicsAPI::D3D12;
            }
#endif
            if (fallback == RT64::UserConfiguration::GraphicsAPI::OptionCount) {
#if defined(__ANDROID__)
                SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Cannot start graphics",
                    lambo_gpu_setup_failure_message(
                        rt64_setup_result == RT64::Application::SetupResult::GraphicsPipelinesRejected), nullptr);
#endif
                app = nullptr;
                return;
            }
            LAMBO_LOG_WARN("rt64", "retrying with the other graphics API...\n");
            if (!try_setup(fallback)) {
                LAMBO_LOG_ERROR("rt64", "retry also FAILED (SetupResult=%d)\n", (int)setup_result);
                app = nullptr;
                return;
            }
            LAMBO_LOG_INFO("rt64", "retry succeeded (api=%d)\n", (int)chosen_api);
        }

        LAMBO_LOG_INFO("rt64", "RT64 renderer initialised (api=%d)\n", (int)chosen_api);
        watch_for_graphics_failure(*app->device, chosen_api);
        const bool unvalidated_backend = chosen_api != ultramodern::renderer::GraphicsApi::D3D12;
        const bool capability_missing = !unvalidated_backend && missing_shadow_device_support(app->device.get());
        lambo::rt::shadow_feedback_note_backend(!unvalidated_backend);
        lambo::rt::shadow_feedback_note_capability_missing(capability_missing);
        if (lambo::config::rt_shadows()) {
            if (unvalidated_backend) lambo::rt::shadow_feedback_report(lambo::rt::ShadowFeedbackKind::Backend);
            else if (capability_missing) lambo::rt::shadow_feedback_report(lambo::rt::ShadowFeedbackKind::Capability);
        }
        if (chosen_api != ultramodern::renderer::GraphicsApi::D3D12) {
            RT64::SetRenderEvidenceObserver(nullptr);
        }

        warn_about_gpu_driver(app.get(), chosen_api);

        // Publish the app pointer for the widescreen HUD rect-aspect helper
        // (lambo_ws_get_hud_rect_aspect_bits reads this on the game-logic thread),
        // then wire texture replacement. Order matters: register first so the
        // dtor's reverse-order unpublish still fires while `app` is alive.
        g_lambo_active_app = app.get();

        // Texture replacement wiring. RT64 already owns the whole
        // dump/hash/replace machinery; the port just points it at directories. Both
        // are opt-in (empty path = off) and independent of developerMode, so a
        // pack loads without the F1 developer overlay. Enabled Mods packs arrive
        // later through take_texture_pack_update() in update_screen().
        const std::string dump_dir = lambo::config::texture_dump_dir();
        if (!dump_dir.empty()) {
            // Setting this non-empty makes TextureManager::dumpTexture write every
            // uploaded texture (raw TMEM + RDRAM + tile JSON) to the directory.
            app->state->dumpingTexturesDirectory = std::filesystem::path(dump_dir);
            LAMBO_LOG_INFO("rt64", "texture dump enabled -> %s\n", dump_dir.c_str());
        }

        // Compatibility path. The legacy graphics.json `texture_pack` key (or
        // LAMBO_TEXTURE_PACK) still auto-loads one pack at startup; the Graphics
        // tab no longer exposes it because the Mods tab owns pack installation,
        // activation and ordering. The value is preserved by the config merge, so
        // an existing pack is never dropped -- name it in the log so a player can
        // see the override is still there and how to hand control back to Mods.
        const std::string pack = lambo::config::texture_pack_path();
        if (!pack.empty()) {
            const bool ok = app->textureCache->loadReplacementDirectory(
                RT64::ReplacementDirectory(decode_pack_path(pack)));
            LAMBO_LOG_INFO("rt64", "texture pack %s: %s\n",
                         ok ? "loaded" : "FAILED to load", pack.c_str());
            // Only claim the override took effect when it did. On failure the
            // path is still the one the port keeps using, so say that instead
            // of promising a pack that is not on screen.
            if (ok) {
                LAMBO_LOG_INFO("rt64", "legacy texture_pack override active: this pack is loaded ahead of any pack enabled in the Mods tab. Set \"texture_pack\" to \"\" in graphics.json (and unset LAMBO_TEXTURE_PACK) to manage textures in Mods only.\n");
            } else {
                LAMBO_LOG_INFO("rt64", "legacy texture_pack override FAILED to load: fix or remove \"texture_pack\" in graphics.json (and LAMBO_TEXTURE_PACK) before enabling a pack in the Mods tab.\n");
            }
        }
    }

    ~RT64Context() override {
        shutdown(); // Joins observer callers before the member is destroyed.
        if (g_lambo_active_app == app.get()) {
            g_lambo_active_app = nullptr;
        }
    }

    bool valid() override { return static_cast<bool>(app); }

    bool update_config(const ultramodern::renderer::GraphicsConfig& old_config,
                       const ultramodern::renderer::GraphicsConfig& new_config) override {
        if (old_config == new_config) {
            return false;
        }
        // wm_option (fullscreen) is deliberately NOT handled here: the SDL window is
        // owned by the main thread (toggle_fullscreen in main.cpp), and RT64's
        // setFullScreen would fight SDL over the same HWND.
        set_application_user_config(app.get(), new_config);
        app->updateUserConfig(true);
        if (new_config.msaa_option != old_config.msaa_option) {
            app->updateMultisampling();
        }
        return true;
    }

    void enable_instant_present() override {
        app->enhancementConfig.presentation.mode = RT64::EnhancementConfiguration::Presentation::Mode::PresentEarly;
        app->updateEnhancementConfig();
    }

    void send_dl(const OSTask* task) override {
        lambo::wdc::take_course_task(app->core.RDRAM, task->t.data_ptr, lambo::config::wdc_scenery_brightness());
        static int count = 0;
        if (++count == 1) {
            LAMBO_LOG("rt64", "first send_dl: ucode=0x%08x ucode_data=0x%08x dl=0x%08x presentation=%s\n",
                         (uint32_t)task->t.ucode, (uint32_t)task->t.ucode_data,
                         (uint32_t)task->t.data_ptr,
                         app->enhancementConfig.presentation.mode == RT64::EnhancementConfiguration::Presentation::Mode::PresentEarly
                             ? "PresentEarly" : "VI-synchronized");
        }
        app->state->rsp->reset();
        app->interpreter->loadUCodeGBI(task->t.ucode & 0x3FFFFFF, task->t.ucode_data & 0x3FFFFFF, true);
        // The setting enables producer values for tasks begun afterwards; this
        // task keeps the snapshot taken here even if the setting changes later.
        const bool rt_shadows = lambo::config::rt_shadows();
        lambo::rt::set_production_task_values(rt_shadows);
        const auto probe = lambo::rt::consume_sun_probe(task->t.data_ptr);
        // Diagnostics predict the next Workload id and record the actual range
        // afterwards. Production binds to the id RT64 reports as it publishes.
        const uint64_t next_workload = app->state->workloadId + 1;
        if (RT64::GetRenderEvidenceObserver()) evidence.remember(next_workload, probe);
        const auto night = lambo::night::take(task->t.data_ptr);
        auto shadow_settings = rt_shadows ? lambo::rt::production_shadow_settings(
            lambo::config::rt_shadow_rays(), lambo::config::rt_shadow_softness()) : lambo::rt::ShadowSettings{};
        shadow_settings.sun_height = night.sun_height;
        shadows.remember(probe, rt_shadows, shadow_settings);
        auto& lights = app->state->sceneLights;
        lights = {};
        if (night.active) {
            lights.enabled = 1;
            lights.ambient = {night.ambient[0], night.ambient[1], night.ambient[2]};
            lights.color = {0.90f, 0.84f, 0.71f};
            lights.gain = 1.1f * night.lamps;
            lights.sunShare = 1 - std::clamp(night.lamps, 0.0f, 1.0f); // dusk: the sun's shadows go as the lamps come
            static_assert(std::extent_v<decltype(lights.positionRange)> == 2 * std::tuple_size_v<decltype(night.cars)>);
            for (unsigned i=0; i<night.count; ++i) {
                const auto& car = night.cars[i];
                for (float side : {-0.70f, 0.70f}) {
                    unsigned lamp = lights.count++;
                    lights.positionRange[lamp] = {car.x + 2.15f*car.forward_x + side*car.forward_z,
                        car.y + 0.55f, car.z + 2.15f*car.forward_z - side*car.forward_x, 75.0f};
                    lights.direction[lamp] = {car.forward_x, -0.045f, car.forward_z, 0.91f};
                }
            }
        }
        const lambo::scene::Frame frame = lambo::scene::take(task->t.data_ptr);
        if (frame.showroom) {
            const lambo::showroom::Hall hall = lambo::showroom::hall(frame.showroom_light);
            lights = {};
            lights.enabled = 1;
            lights.ambient = {hall.ambient[0], hall.ambient[1], hall.ambient[2]};
            lights.color = {hall.color[0], hall.color[1], hall.color[2]};
            lights.gain = hall.gain;
            static_assert(std::extent_v<decltype(lights.positionRange)> >= std::tuple_size_v<decltype(hall.lamps)>);
            for (const auto& lamp : hall.lamps) {
                lights.positionRange[lights.count] = {lamp.position[0], lamp.position[1], lamp.position[2], lamp.range};
                lights.direction[lights.count] = {lamp.direction[0], lamp.direction[1], lamp.direction[2], lamp.cone};
                ++lights.count;
            }
        }
        app->state->scenePost = scene_post(frame);
        app->state->surfaceReflection = car_reflections(frame);
        app->processDisplayLists(app->core.RDRAM, task->t.data_ptr & 0x3FFFFFF, 0, true);
        app->state->scenePost = {};
        app->state->surfaceReflection = {};
        lights = {};
        shadows.finish_task();
        if (RT64::GetRenderEvidenceObserver()) evidence.processed(next_workload, app->state->workloadId);
        // Same sustained-pipeline heartbeat as the headless context, so RT64 runs are
        // comparable against headless logs. VI_ORIGIN/STATUS prove the present path is
        // scanning out the game's REAL framebuffer (via the promote_vi_context bridge),
        // not the pre-game dummy at 0x80700000 / a blanked STATUS of 0.
        // The lambo_log_enabled check short-circuits the WHOLE block (VI-reg read +
        // interpolatedMutex lock) on a default boot, not just the inner fprintf.
        if (lambo_log_enabled && (count % 30 == 0)) {
            const ultramodern::renderer::ViRegs* vr = ultramodern::renderer::get_vi_regs();
            // Interpolation health (#1 display-rate rendering): viOriginalRate is the game's
            // detected update rate (30 for this title), targetRate the present pace RT64 aims
            // for (display Hz when RefreshRate::Display), and interp count/presented the
            // per-workload synthesized-frame counters -- count ~= targetRate/viOriginalRate
            // when interpolation is live; 0 means RT64 is presenting game frames raw.
            //
            // DIAGNOSTICS-GRADE SAMPLING: interpolatedMutex synchronises with the present
            // queue's counter updates, but RT64's workload thread writes the index/rate
            // fields WITHOUT any lock (rt64_workload_queue.cpp:1020-1044, :237), so a
            // fully synchronised read is impossible without patching the submodule. These
            // are aligned word loads sampled once per second for a log line -- treat a
            // single odd line as sampling noise, only a sustained pattern as signal.
            RT64::SharedQueueResources* sq = app->sharedQueueResources.get();
            uint32_t vi_rate, target_rate, swap_hz, interp_count, interp_presented;
            {
                std::lock_guard<std::mutex> lock(sq->interpolatedMutex);
                const RT64::InterpolatedFrameCounters& fc =
                    sq->interpolatedFrames[sq->interpolatedFramesIndex];
                vi_rate = sq->viOriginalRate;
                target_rate = sq->targetRate;
                swap_hz = sq->swapChainRate;
                interp_count = fc.count;
                interp_presented = fc.presented;
            }
            LAMBO_LOG("rt64", "send_dl count=%d VI_ORIGIN=0x%08x VI_STATUS=0x%04x VI_WIDTH=%u"
                         " | viRate=%u targetRate=%u swapHz=%u interp count=%u presented=%u\n",
                         count, vr->VI_ORIGIN_REG, vr->VI_STATUS_REG, vr->VI_WIDTH_REG,
                         vi_rate, target_rate, swap_hz, interp_count, interp_presented);
        }
    }

    void send_dummy_workload(uint32_t fb_address) override {
        app->state->listProcessBegin();
        app->state->rdp->setColorImage(G_IM_FMT_RGBA, G_IM_SIZ_16b, 320, fb_address);
        app->state->rdp->setOtherMode(0x382C30, 0);
        app->state->rdp->fillRect(0, 0, 320 << 2, 240 << 2);
        app->state->fullSync();
        app->state->listProcessEnd();
    }

    // The setting is read once for each display list, so a change applies to whole pictures.
    static RT64::ScenePostSettings scene_post(const lambo::scene::Frame& frame) {
        namespace port = lambo::config;
        static constexpr float kBloom[] = {0.0f, 0.5f, 0.9f, 1.4f}; // Off, Low, Medium, High
        static constexpr float kFullBlur = 0.11f, kVignette = 0.38f;
        static constexpr uint32_t kToneMaps[] = {SCENE_POST_TONE_ORIGINAL, SCENE_POST_TONE_FILMIC, SCENE_POST_TONE_VIBRANT};
        RT64::ScenePostSettings settings;
        settings.active = frame.race || frame.showroom;
        settings.toneMap = kToneMaps[port::choice(port::Choice::ToneMap)];
        settings.bloom = kBloom[port::choice(port::Choice::Bloom)];
        settings.vignette = port::post_vignette() ? kVignette : 0.0f;
        const float blur = float(port::post_motion_blur()) * kFullBlur;
        for (size_t view = 0; view < settings.motionBlur.size(); ++view) settings.motionBlur[view] = frame.blur[view] * blur;
        if (const lambo::photo::Blur photo = lambo::photo::blur(); frame.race && photo.strength > 0) {
            settings.depthBlur = photo.strength * 0.03f;
            settings.focus = photo.focus;
            // The race camera's planes in metres: build_projections in guest/game_flow.c.
            settings.nearPlane = 1.0f;
            settings.farPlane = 550.0f;
        }
        settings.emissiveMask = lambo::scene::kEmissiveGroupMask;
        settings.emissiveValue = lambo::scene::kEmissiveGroup;
        return settings;
    }

    RT64::SurfaceReflectionSettings car_reflections(const lambo::scene::Frame& frame) {
        const std::shared_ptr<const lambo::paint::Scene>& scene = frame.paint;
        static constexpr float kStrength[] = {0.0f, 0.6f, 1.4f}; // Off, Subtle, Modern
        RT64::SurfaceReflectionSettings settings;
        if (scene == nullptr) return settings;
        if (sky_source != scene->panorama) {
            sky_source = scene->panorama;
            auto picture = std::make_shared<RT64::SurfaceEnvironment>();
            picture->width = lambo::paint::Panorama::kWidth;
            picture->height = lambo::paint::Panorama::kHeight;
            picture->pixels = sky_source->pixels;
            sky_picture = std::move(picture);
        }
        settings.strength = kStrength[lambo::config::choice(lambo::config::Choice::CarReflections)];
        settings.sunDirection = scene->sun;
        settings.environment = sky_picture;
        settings.classify = [scene, shine = frame.shine](const RT64::SurfaceDraw& draw) {
            RT64::SurfaceMaterial material;
            material.surface = uint32_t(lambo::paint::classify({draw.matrixId, draw.matrixOrder, draw.faceCount,
                draw.otherL, draw.combineL, draw.combineH, draw.geometryMode}));
            const uint32_t object = draw.matrixId & 0xFFFFu;
            if (object >= scene->outdoors.size()) return material;
            material.environmentLight = scene->outdoors[object];
            material.sunLight = scene->sun_light * scene->outdoors[object];
            if (material.surface == SURFACE_REFLECTION_PAINT) {
                material.environmentLight *= shine[object].gloss;
                material.sunLight *= shine[object].gloss;
                material.flakes = shine[object].flakes;
            }
            material.axis = {0.0f, 0.0f, 1.0f}; // wheels turn around Z in their own space
            return material;
        };
        return settings;
    }

    // RT64 owns the display query and falls back to the normal output by itself.
    // Render-evidence captures read the swap chain as 8-bit SDR, so they keep it.
    void update_hdr_output() {
        RT64::HdrOutputSettings settings;
        settings.enabled = lambo::config::hdr() && (RT64::GetRenderEvidenceObserver() == nullptr);
        settings.paperWhiteNits = float(lambo::config::hdr_paper_white());
        settings.peakNits = float(lambo::config::hdr_peak_brightness());
        settings.highlights = float(lambo::config::hdr_highlights());
        app->presentQueue->setHdrSettings(settings);
        app->sharedQueueResources->renderStats.dynamicResolution = lambo::config::choice(lambo::config::Choice::DynamicResolution) != 0;
    }

    void update_screen() override {
        update_hdr_output();
        if (auto paths = lambo::mods::take_texture_pack_update()) {
            std::vector<RT64::ReplacementDirectory> directories;
            for (const auto& path : *paths) directories.emplace_back(path);
            // The legacy/environment override stays at the end of the list, so it
            // keeps the highest priority it had before packs moved to Mods.
            const auto legacy = lambo::config::texture_pack_path();
            if (!legacy.empty()) directories.emplace_back(decode_pack_path(legacy));
            if (directories.empty()) app->textureCache->clearReplacementDirectories();
            else app->textureCache->loadReplacementDirectories(directories);
        }
        app->updateScreen();
        lambo::stall::beat();
    }

    void shutdown() override {
        if (ended) return;
        ended = true;
        lambo_rt_probe_invalidate();
        if (app != nullptr) {
            app->end();
        }
        RT64::SetRenderEvidenceObserver(nullptr);
        RT64::SetSunShadowProvider(nullptr);
        RT64::SetPictureTaker(nullptr);
        lambo::photo::finish();
        shadows.invalidate();
    }

    uint32_t get_display_framerate() const override {
        return app->presentQueue->ext.sharedResources->swapChainRate;
    }

    float get_resolution_scale() const override {
        constexpr int ReferenceHeight = 240;
        switch (app->userConfig.resolution) {
            case RT64::UserConfiguration::Resolution::WindowIntegerScale:
                if (app->sharedQueueResources->swapChainHeight > 0) {
                    return std::max(float((app->sharedQueueResources->swapChainHeight + ReferenceHeight - 1) / ReferenceHeight), 1.0f);
                }
                return 1.0f;
            case RT64::UserConfiguration::Resolution::Manual:
                return float(app->userConfig.resolutionMultiplier);
            case RT64::UserConfiguration::Resolution::Original:
            default:
                return 1.0f;
        }
    }

private:
    bool ended = false;
    std::shared_ptr<const lambo::paint::Panorama> sky_source;
    std::shared_ptr<const RT64::SurfaceEnvironment> sky_picture; // of sky_source
    lambo::rt::RenderEvidence evidence; // Outlives Application and its queue threads.
    lambo::rt::SunShadowProduction shadows; // Likewise; registered until shutdown.
    std::unique_ptr<RT64::Application> app;
};

} // anonymous namespace

lambo::performance::Sample lambo::performance::latest() {
    Sample sample;
    auto* active_app = g_lambo_active_app.load(std::memory_order_acquire);
    if (active_app == nullptr || !active_app->sharedQueueResources) return sample;
    const RT64::RenderStats stats = active_app->sharedQueueResources->renderStats.get();
    sample = {stats.presentedRate, stats.workloadRate, stats.cpuMs, stats.gpuMs,
              int(stats.width), int(stats.height), stats.resolutionScale, "Vulkan"};
    if (active_app->chosenGraphicsAPI == RT64::UserConfiguration::GraphicsAPI::D3D12) sample.backend = "Direct3D 12";
    if (active_app->chosenGraphicsAPI == RT64::UserConfiguration::GraphicsAPI::Metal) sample.backend = "Metal";
    return sample;
}

namespace {
lambo::render::Aspects read_frame_aspects() {
    lambo::render::Aspects aspects;
    auto* active_app = g_lambo_active_app.load(std::memory_order_acquire);
    if (active_app == nullptr || !active_app->sharedQueueResources) return aspects;

    auto& shared = *active_app->sharedQueueResources;
    std::scoped_lock<std::mutex> lock(shared.configurationMutex);
    const float source = 4.0f / 3.0f;
    const auto w = shared.swapChainWidth;
    const auto h = shared.swapChainHeight;
    switch (shared.userConfig.aspectRatio) {
        case RT64::UserConfiguration::AspectRatio::Expand:
            aspects.sky = h > 0 ? std::max(source, float(w) / float(h)) : source;
            break;
        case RT64::UserConfiguration::AspectRatio::Manual:
            aspects.sky = float(shared.userConfig.aspectTarget);
            break;
        default:
            aspects.sky = source;
            break;
    }
    // Read the applied HUD policy mapped by set_application_user_config:
    // Full=Expand, Clamp16x9=Manual, Original=Original. The dimensions and
    // both policies share this lock, without a second frontend config read.
    if (shared.userConfig.aspectRatio == RT64::UserConfiguration::AspectRatio::Expand && w > 0 && h > 0) {
        const float display = float(w) / float(h);
        if (display > source) {
            float ext_percentage;
            switch (shared.userConfig.extAspectRatio) {
                case RT64::UserConfiguration::AspectRatio::Expand:
                    ext_percentage = 1.0f;
                    break;
                case RT64::UserConfiguration::AspectRatio::Manual:
                    ext_percentage = lambo_ws_hud_clamp_ext_percentage(
                        display, source, float(shared.userConfig.extAspectTarget));
                    break;
                default:
                    ext_percentage = 0.0f;
                    break;
            }
            aspects.hud = lambo_ws_hud_effective_rect_aspect(display, source, ext_percentage);
        }
    }
    return aspects;
}
} // namespace

extern "C" float lambo_sky_target_aspect() {
    return lambo::render::frame_aspects.get(read_frame_aspects).sky;
}

// Effective aspect reached by extended-GBI HUD rect pins, as raw float bits.
// Guest geometry and sky/rain use one lazy snapshot per graphics-task build.
extern "C" uint32_t lambo_ws_get_hud_rect_aspect_bits(void) {
    const float aspect = lambo::render::frame_aspects.get(read_frame_aspects).hud;
    uint32_t bits;
    std::memcpy(&bits, &aspect, sizeof(bits));
    return bits;
}

namespace lambo_rt64 {

bool enabled() {
    // The host loop asks on every pump; the choice is fixed for the process.
    static const bool value = [] {
        const char* v = std::getenv("LAMBO_HEADLESS");
        return !(v != nullptr && v[0] == '1');
    }();
    return value;
}

std::unique_ptr<ultramodern::renderer::RendererContext>
create_render_context(uint8_t* rdram, ultramodern::renderer::WindowHandle window_handle,
                      bool developer_mode) {
    lambo::stall::check_buffer_allocator("before renderer setup");
    auto ctx = std::make_unique<RT64Context>(rdram, window_handle, developer_mode);
    if (!ctx->valid()) {
        return nullptr;
    }
    lambo::stall::check_buffer_allocator("after renderer setup");
    lambo::stall::start();
    return ctx;
}

} // namespace lambo_rt64
