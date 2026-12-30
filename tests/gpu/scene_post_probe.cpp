// ROM-free check of RT64's scene effects (rt64_scene_post_pass.cpp) on a real or software
// Vulkan driver. It draws a dark frame with an emissive square, a plain white square and a
// bright band for the 2D layer, runs the production pass, and reads the pixels back.
#include "plume_vulkan.h"

#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "render/rt64_scene_post_pass.h"

using namespace RT64;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { printf("FAILED: %s (line %d)\n", #c, __LINE__); ++failures; } } while (0)

static void require(bool condition, const char *message) {
    if (!condition) { fprintf(stderr, "%s\n", message); std::exit(1); }
}

static std::atomic<unsigned> validationMessages{0};
static VKAPI_ATTR VkBool32 VKAPI_CALL validation(VkDebugUtilsMessageSeverityFlagBitsEXT, VkDebugUtilsMessageTypeFlagsEXT,
        const VkDebugUtilsMessengerCallbackDataEXT *data, void *) {
    fprintf(stderr, "%s\n", data->pMessage);
    ++validationMessages;
    return VK_FALSE;
}

struct Image {
    uint32_t width = 0, height = 0;
    std::vector<uint8_t> bytes;
    int at(int x, int y, int channel) const { return bytes[(size_t(y) * width + size_t(x)) * 4 + size_t(channel)]; }
    int light(int x, int y) const { return at(x, y, 0) + at(x, y, 1) + at(x, y, 2); }
    bool operator==(const Image &other) const { return width == other.width && bytes == other.bytes; }
};

// The scene, in pixels of a 256x144 view. A square is behind the other when its depth is larger.
static const RenderRect kLamp(60, 60, 68, 68), kWhite(180, 60, 188, 68), kWall(100, 20, 130, 40);

struct Probe {
    VulkanDevice &device;
    std::unique_ptr<RenderCommandQueue> queue;
    std::unique_ptr<RenderCommandList> list;
    std::unique_ptr<RenderCommandFence> fence;
    ScenePostPass pass;

    explicit Probe(VulkanDevice &device) : device(device) {
        queue = device.createCommandQueue(RenderCommandListType::DIRECT);
        list = queue->createCommandList();
        fence = device.createCommandFence();
    }

    // Clears stand in for the game's draws: rectangles of one color, seen by the pass like any other pixels.
    Image frame(const ScenePostSettings &settings, uint32_t samples, uint32_t width, uint32_t height, bool hud,
            const std::vector<RenderRect> &views, bool usePass = true) {
        const RenderMultisampling multisampling{RenderSampleCounts(samples)};
        const RenderFormat format = RenderFormat::R8G8B8A8_UNORM;
        auto color = device.createTexture(RenderTextureDesc::ColorTarget(width, height, format, multisampling));
        auto depth = device.createTexture(RenderTextureDesc::DepthTarget(width, height, RenderFormat::D32_FLOAT, multisampling));
        auto single = device.createTexture(RenderTextureDesc::ColorTarget(width, height, format));
        const RenderTexture *attachment = color.get();
        auto writable = device.createFramebuffer(RenderFramebufferDesc(&attachment, 1, depth.get()));
        RenderFramebufferDesc readDesc(&attachment, 1, depth.get());
        readDesc.depthAttachmentReadOnly = true;
        auto readable = device.createFramebuffer(readDesc);
        const uint32_t row = (width + 63) / 64 * 64;
        auto readback = device.createBuffer(RenderBufferDesc::ReadbackBuffer(uint64_t(row) * height * 4));

        pass.beginFrame();
        list->begin();
        list->barriers(RenderBarrierStage::GRAPHICS, RenderTextureBarrier(color.get(), RenderTextureLayout::COLOR_WRITE));
        list->barriers(RenderBarrierStage::GRAPHICS, RenderTextureBarrier(depth.get(), RenderTextureLayout::DEPTH_WRITE));
        list->setFramebuffer(writable.get());
        list->setViewports(RenderViewport(0, 0, float(width), float(height)));
        list->setScissors(RenderRect(0, 0, int32_t(width), int32_t(height)));
        list->clearDepth();
        list->clearColor(0, RenderColor(0.05f, 0.05f, 0.05f, 0.5f));
        list->clearColor(0, RenderColor(0.7f, 0.05f, 0.05f, 1.0f), &kLamp, 1);
        list->clearColor(0, RenderColor(0.6f, 0.6f, 0.6f, 1.0f), &kWhite, 1);
        list->clearColor(0, RenderColor(0.3f, 0.3f, 0.6f, 1.0f), &kWall, 1);
        list->barriers(RenderBarrierStage::GRAPHICS, RenderTextureBarrier(depth.get(), RenderTextureLayout::DEPTH_READ));
        list->setFramebuffer(readable.get());
        if (usePass) {
            ScenePostPass::Target target;
            target.color = color.get();
            target.depth = depth.get();
            target.framebuffer = readable.get();
            target.colorFormat = format;
            target.depthFormat = RenderFormat::D32_FLOAT;
            target.multisampling = multisampling;
            target.width = width;
            target.height = height;
            const bool ran = pass.record(&device, list.get(), RenderShaderFormat::SPIRV, target, settings, views, [&] {
                list->clearColor(0, RenderColor(0.7f, 0.05f, 0.05f, 1.0f), &kLamp, 1);
            });
            CHECK(ran == settings.enabled());
        }

        // The game draws its 2D layer after the pass.
        const RenderRect band(0, int32_t(height) - 24, int32_t(width), int32_t(height));
        list->setFramebuffer(readable.get());
        if (hud) list->clearColor(0, RenderColor(1.0f, 1.0f, 1.0f, 1.0f), &band, 1);
        const RenderTexture *source = color.get();
        if (samples > 1) {
            list->barriers(RenderBarrierStage::COPY, RenderTextureBarrier(color.get(), RenderTextureLayout::RESOLVE_SOURCE));
            list->barriers(RenderBarrierStage::COPY, RenderTextureBarrier(single.get(), RenderTextureLayout::RESOLVE_DEST));
            list->resolveTexture(single.get(), color.get());
            source = single.get();
        }

        list->barriers(RenderBarrierStage::COPY, RenderTextureBarrier(const_cast<RenderTexture *>(source), RenderTextureLayout::COPY_SOURCE));
        list->copyTextureRegion(RenderTextureCopyLocation::PlacedFootprint(readback.get(), format, width, height, 1, row, 0),
            RenderTextureCopyLocation::Subresource(source));
        list->end();
        queue->executeCommandLists(list.get(), fence.get());
        queue->waitForCommandFence(fence.get());

        Image image{width, height, std::vector<uint8_t>(size_t(width) * height * 4)};
        const auto *bytes = static_cast<const uint8_t *>(readback->map());
        for (uint32_t y = 0; y < height; y++) memcpy(&image.bytes[size_t(y) * width * 4], bytes + size_t(y) * row * 4, size_t(width) * 4);
        readback->unmap();
        return image;
    }
};

static void run(VulkanDevice &device) {
    Probe probe(device);
    for (uint32_t samples : {1u, 2u, 4u}) {
        const auto supported = device.getSampleCountsSupported(RenderFormat::R8G8B8A8_UNORM) & device.getSampleCountsSupported(RenderFormat::D32_FLOAT);
        if (!(supported & RenderSampleCounts(samples))) {
            printf("UNVERIFIED: samples=%u, not supported by this device\n", samples);
            continue;
        }

        const uint32_t w = 256, h = 144;
        const std::vector<RenderRect> whole{RenderRect(0, 0, int32_t(w), int32_t(h))};
        const Image original = probe.frame({}, samples, w, h, true, whole, false);

        // Off: the pass does nothing at all, whatever else is set.
        ScenePostSettings settings;
        settings.active = true;
        CHECK(probe.frame(settings, samples, w, h, true, whole) == original);
        settings.bloom = 1.4f;
        settings.active = false;
        CHECK(probe.frame(settings, samples, w, h, true, whole) == original);

        // Glow: a halo around the lamp that falls with distance, none around the plain square.
        settings.active = true;
        const Image glow = probe.frame(settings, samples, w, h, true, whole);
        const int middleY = 64;
        int last = 1 << 20, halo = 0;
        for (int x = kLamp.right; x < kLamp.right + 50; x++) {
            const int red = glow.at(x, middleY, 0);
            CHECK(red <= last);
            halo += red - original.at(x, middleY, 0);
            last = red;
        }
        printf("samples=%u halo=%d next to the lamp %d, original %d\n", samples, halo, glow.at(kLamp.right + 1, middleY, 0),
            original.at(kLamp.right + 1, middleY, 0));
        CHECK(glow.at(kLamp.right + 1, middleY, 0) > original.at(kLamp.right + 1, middleY, 0) + 20);
        CHECK(halo > 200);
        CHECK(std::abs(glow.light(kWhite.right + 2, middleY) - original.light(kWhite.right + 2, middleY)) <= 3);

        // The 2D layer is drawn later and is not touched. Coverage in the alpha channel is kept.
        for (int y = int(h) - 24; y < int(h); y++)
            for (int x = 0; x < int(w); x++)
                for (int c = 0; c < 4; c++) CHECK(glow.at(x, y, c) == original.at(x, y, c));
        for (size_t i = 3; i < glow.bytes.size(); i += 4) CHECK(glow.bytes[i] == original.bytes[i]);
        // It gives no light either.
        CHECK(probe.frame(settings, samples, w, h, false, whole).light(20, int(h) - 30) == glow.light(20, int(h) - 30));

        // Speed blur softens the edges of the wall, near the border, and leaves the middle alone.
        ScenePostSettings blur;
        blur.active = true;
        blur.motionBlur[0] = 0.11f;
        const std::vector<RenderRect> offset{RenderRect(90, 0, int32_t(w), int32_t(h))};
        const Image moved = probe.frame(blur, samples, w, h, true, offset);
        int steepest[2] = {};
        for (int x = 95; x < 135; x++) {
            steepest[0] = std::max(steepest[0], std::abs(original.at(x, 30, 2) - original.at(x + 1, 30, 2)));
            steepest[1] = std::max(steepest[1], std::abs(moved.at(x, 30, 2) - moved.at(x + 1, 30, 2)));
        }
        printf("samples=%u steepest edge %d -> %d\n", samples, steepest[0], steepest[1]);
        CHECK(steepest[1] * 4 < steepest[0] * 3);
        for (int y = 56; y < 88; y++)
            for (int x = 157; x < 189; x++)
                for (int c = 0; c < 3; c++) CHECK(std::abs(moved.at(x, y, c) - original.at(x, y, c)) <= 1);
        // A view does not touch the picture of its neighbor.
        for (int y = 0; y < int(h); y++) for (int x = 0; x < 90; x++) CHECK(moved.light(x, y) == original.light(x, y));

        // Darker corners, same middle.
        ScenePostSettings corners;
        corners.active = true;
        corners.vignette = 0.38f;
        const Image dark = probe.frame(corners, samples, w, h, false, whole);
        CHECK(dark.light(2, 2) < original.light(2, 2));
        CHECK(std::abs(dark.light(128, 72) - original.light(128, 72)) <= 3);

        // Every curve gives a finished picture, also after a change of size.
        for (uint32_t tone : {SCENE_POST_TONE_ORIGINAL, SCENE_POST_TONE_FILMIC, SCENE_POST_TONE_VIBRANT}) {
            ScenePostSettings all = settings;
            all.toneMap = tone;
            all.vignette = 0.38f;
            all.motionBlur[0] = 0.11f;
            for (uint32_t scale : {1u, 2u, 1u}) {
                const uint32_t sw = w * scale + (scale - 1), sh = h * scale + (scale - 1);
                const Image picture = probe.frame(all, samples, sw, sh, true, {RenderRect(0, 0, int32_t(sw), int32_t(sh))});
                CHECK(picture.at(64, 64, 0) > picture.at(64, 64, 1));
                CHECK(picture.light(20, 20) < picture.light(64, 64));
            }
        }
    }
    printf("GPU time of the last frame: %.0f us\n", probe.pass.queryMicroseconds());
}

int main() {
    setvbuf(stdout, nullptr, _IONBF, 0);
    VulkanInterface renderInterface;
    require(renderInterface.isValid(), "UNAVAILABLE: no Vulkan");
    uint32_t count = 0;
    vkEnumerateInstanceLayerProperties(&count, nullptr);
    std::vector<VkLayerProperties> layers(count);
    vkEnumerateInstanceLayerProperties(&count, layers.data());
    bool validated = false;
    for (const auto &layer : layers) validated = validated || !strcmp(layer.layerName, "VK_LAYER_KHRONOS_validation");
    printf("Khronos validation: %s\n", validated ? "on" : "UNAVAILABLE");
    VkDebugUtilsMessengerEXT messenger = VK_NULL_HANDLE;
    if (validated && vkCreateDebugUtilsMessengerEXT) {
        VkDebugUtilsMessengerCreateInfoEXT info{VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT};
        info.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
        info.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT;
        info.pfnUserCallback = validation;
        vkCreateDebugUtilsMessengerEXT(renderInterface.instance, &info, nullptr, &messenger);
    }
    require(!renderInterface.getDeviceNames().empty(), "UNAVAILABLE: no Vulkan device");
    for (const auto &name : renderInterface.getDeviceNames()) {
        auto base = renderInterface.createDevice(name);
        require(bool(base), "Vulkan device unavailable");
        printf("device=%s\n", name.c_str());
        run(*static_cast<VulkanDevice *>(base.get()));
    }
    if (messenger) vkDestroyDebugUtilsMessengerEXT(renderInterface.instance, messenger, nullptr);
    CHECK(validationMessages == 0);
    puts(failures ? "FAIL" : "PASS");
    return failures ? 1 : 0;
}
