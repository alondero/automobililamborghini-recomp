// ROM-free check of RT64's scene effects (rt64_scene_post_pass.cpp) on a real or software
// Vulkan driver. It draws a dark frame with an emissive square, a plain white square and a
// bright band for the 2D layer, runs the production pass, and reads the pixels back.
#include "vulkan_probe.h"

#include "render/rt64_scene_post_pass.h"

// The scene, in pixels of a 256x144 view. A square is behind the other when its depth is larger.
static const RenderRect kLamp(60, 60, 68, 68), kWhite(180, 60, 188, 68), kWall(100, 20, 130, 40), kNear(100, 20, 115, 40);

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
            const std::vector<RenderRect> &views, bool usePass = true, bool lamps = true) {
        const RenderMultisampling multisampling{RenderSampleCounts(samples)};
        const RenderFormat format = RenderFormat::R8G8B8A8_UNORM;
        auto color = device.createTexture(RenderTextureDesc::ColorTarget(width, height, format, multisampling));
        auto depth = device.createTexture(RenderTextureDesc::DepthTarget(width, height, RenderFormat::D32_FLOAT, multisampling));
        auto depthView = depth->createTextureView(RenderTextureViewDesc::Texture2D(RenderFormat::D32_FLOAT));
        const RenderTexture *attachment = color.get();
        auto writable = device.createFramebuffer(RenderFramebufferDesc(&attachment, 1, depth.get()));
        RenderFramebufferDesc readDesc(&attachment, 1, depth.get());
        readDesc.depthAttachmentReadOnly = true;
        auto readable = device.createFramebuffer(readDesc);

        pass.beginFrame();
        list->begin();
        list->barriers(RenderBarrierStage::GRAPHICS, RenderTextureBarrier(color.get(), RenderTextureLayout::COLOR_WRITE));
        list->barriers(RenderBarrierStage::GRAPHICS, RenderTextureBarrier(depth.get(), RenderTextureLayout::DEPTH_WRITE));
        list->setFramebuffer(writable.get());
        list->setViewports(RenderViewport(0, 0, float(width), float(height)));
        list->setScissors(RenderRect(0, 0, int32_t(width), int32_t(height)));
        // Everything is 50 away, and the left part of the wall is 5 away.
        list->clearDepth(true, 1.0f - 1.0f / 50.0f);
        list->clearDepth(true, 1.0f - 1.0f / 5.0f, &kNear, 1);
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
            target.depthView = depthView.get();
            target.framebuffer = readable.get();
            target.colorFormat = format;
            target.depthFormat = RenderFormat::D32_FLOAT;
            target.multisampling = multisampling;
            target.width = width;
            target.height = height;
            const bool ran = pass.record(&device, list.get(), RenderShaderFormat::SPIRV, target, settings, views, lamps ? std::function<void()>([&] {
                list->clearColor(0, RenderColor(0.7f, 0.05f, 0.05f, 1.0f), &kLamp, 1);
            }) : nullptr);
            CHECK(ran == settings.enabled());
            // Without a depth there is no 3D scene: nothing is recorded.
            target.depth = nullptr;
            CHECK(!pass.record(&device, list.get(), RenderShaderFormat::SPIRV, target, settings, views, nullptr));
        }

        // The game draws its 2D layer after the pass.
        const RenderRect band(0, int32_t(height) - 24, int32_t(width), int32_t(height));
        list->setFramebuffer(readable.get());
        if (hud) list->clearColor(0, RenderColor(1.0f, 1.0f, 1.0f, 1.0f), &band, 1);
        return read_back(device, *queue, *list, *fence, *color, samples, width, height, format);
    }
};

static void run(VulkanDevice &device) {
    Probe probe(device);
    for (uint32_t samples : {1u, 2u, 4u}) {
        if (!samples_supported(device, samples)) continue;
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
            CHECK(red <= last + 1); // the dither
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

        // Off and on again is the same picture. Without a lamp there is no red light.
        settings.bloom = 0.0f;
        CHECK(probe.frame(settings, samples, w, h, true, whole) == original);
        settings.bloom = 1.4f;
        CHECK(probe.frame(settings, samples, w, h, true, whole) == glow);
        const Image plain = probe.frame(settings, samples, w, h, true, whole, true, false);
        CHECK(std::abs(plain.at(kLamp.right + 1, middleY, 0) - original.at(kLamp.right + 1, middleY, 0)) <= 1);
        CHECK(probe.frame(settings, samples, w, h, true, whole) == glow);

        // The lamp touches the border of its view. Its light stays in that view, on every side, whichever is drawn first.
        const int32_t right = kLamp.right, left = kLamp.left, bottom = kLamp.bottom, top = kLamp.top;
        const std::vector<RenderRect> splits[] = {
            {RenderRect(0, 0, right, h), RenderRect(right, 0, w, h)}, {RenderRect(left, 0, w, h), RenderRect(0, 0, left, h)},
            {RenderRect(0, 0, w, bottom), RenderRect(0, bottom, w, h)}, {RenderRect(0, top, w, h), RenderRect(0, 0, w, top)}};
        for (const auto &split : splits) {
            for (bool reversed : {false, true}) {
                const std::vector<RenderRect> order = reversed ? std::vector<RenderRect>{split[1], split[0]} : split;
                const Image parted = probe.frame(settings, samples, w, h, false, order), bare = probe.frame({}, samples, w, h, false, whole, false);
                int bleed = 0, light = 0;
                for (int y = 0; y < int(h); y++)
                    for (int x = 0; x < int(w); x++) {
                        const bool own = x >= split[0].left && x < split[0].right && y >= split[0].top && y < split[0].bottom;
                        const int more = parted.at(x, y, 0) - bare.at(x, y, 0);
                        (own ? light : bleed) = std::max(own ? light : bleed, more);
                    }
                printf("samples=%u split light %d, in the neighbor %d\n", samples, light, bleed);
                CHECK(light > 20);
                CHECK(bleed <= 1);
            }
        }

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

        // Depth blur softens what is far from the focus. What is near it keeps its edge, and lets nothing in from behind.
        ScenePostSettings lens;
        lens.active = true;
        lens.depthBlur = 0.05f;
        lens.nearPlane = 1.0f;
        lens.farPlane = 1e6f;
        for (float focus : {5.0f, 50.0f}) {
            lens.focus = focus;
            const Image shot = probe.frame(lens, samples, w, h, true, whole);
            const int nearEdge = std::abs(shot.at(99, 30, 2) - shot.at(100, 30, 2)), farEdge = std::abs(shot.at(129, 30, 2) - shot.at(130, 30, 2));
            const int edge = std::abs(original.at(129, 30, 2) - original.at(130, 30, 2));
            printf("samples=%u focus %.0f edges %d and %d of %d\n", samples, focus, nearEdge, farEdge, edge);
            CHECK(focus == 5.0f ? (nearEdge > edge * 3 / 4 && farEdge < edge / 3) : (nearEdge < edge * 3 / 4 && farEdge > edge * 3 / 4));
            CHECK(shot.at(20, int(h) - 10, 0) == original.at(20, int(h) - 10, 0));
        }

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
    return run_probe(run);
}
