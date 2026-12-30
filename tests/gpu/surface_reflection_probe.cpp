// ROM-free check of RT64's reflections (rt64_surface_reflection_pass.cpp) on a real or
// software Vulkan driver. A sphere has every normal of a curved car body, so each pixel
// has a known answer: how it faces the viewer, what it mirrors and where the sun shines.
#include "vulkan_probe.h"

#include "render/rt64_surface_reflection_pass.h"

static constexpr uint32_t kSize = 256;
static constexpr float kDistance = 6.0f, kZoom = 5.0f; // of the camera on +Z, and pixels = kZoom * x / depth
static constexpr float kModelScale = 0.01f;            // as in the game: models are 100 times larger than the world

struct Vec { float x, y, z; };
static float dot(Vec a, Vec b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static Vec unit(Vec v) { const float n = std::sqrt(dot(v, v)); return {v.x / n, v.y / n, v.z / n}; }

struct Settings {
    float strength = 1.0f, sun = 0.0f, environment = 1.0f, fog = -1.0f; // no fog below 0
    uint32_t surface = SURFACE_REFLECTION_PAINT;
    bool normals = true;
    Vec sunDirection{0, 1, 0};
    bool mirrored = false;             // the model is made the other way round, and its matrix turns it back
    bool collapsed = false;            // every point of the surface is at the world's origin
    Vec camera{0, 0, kDistance};
};

struct Probe {
    VulkanDevice &device;
    std::unique_ptr<RenderCommandQueue> queue;
    std::unique_ptr<RenderCommandList> list;
    std::unique_ptr<RenderCommandFence> fence;
    SurfaceReflectionPass pass;
    std::vector<Vec> points;
    std::vector<uint32_t> indices;

    explicit Probe(VulkanDevice &device) : device(device) {
        queue = device.createCommandQueue(RenderCommandListType::DIRECT);
        list = queue->createCommandList();
        fence = device.createCommandFence();
        const uint32_t rings = 64, sides = 96;
        for (uint32_t r = 0; r <= rings; r++)
            for (uint32_t s = 0; s <= sides; s++) {
                const float a = 3.14159265f * r / rings, b = 6.2831853f * s / sides;
                points.push_back({std::sin(a) * std::cos(b), std::cos(a), std::sin(a) * std::sin(b)});
            }
        for (uint32_t r = 0; r < rings; r++)
            for (uint32_t s = 0; s < sides; s++) {
                const uint32_t i = r * (sides + 1) + s, j = i + sides + 1;
                for (uint32_t k : {i, i + 1, j, i + 1, j + 1, j}) indices.push_back(k);
            }
    }

    template<class T> std::unique_ptr<RenderBuffer> upload(const std::vector<T> &data, RenderBufferFlags flags) {
        auto buffer = device.createBuffer(RenderBufferDesc::UploadBuffer(data.size() * sizeof(T), flags));
        memcpy(buffer->map(), data.data(), data.size() * sizeof(T));
        buffer->unmap();
        return buffer;
    }

    // Where a point of the sphere is on the screen, in pixels.
    static Vec project(Vec p) {
        const float depth = kDistance - p.z;
        return {kSize * 0.5f + p.x / depth * kZoom * kSize * 0.5f, kSize * 0.5f - p.y / depth * kZoom * kSize * 0.5f, depth};
    }

    Image frame(const Settings &settings, const std::shared_ptr<const SurfaceEnvironment> &environment, uint32_t samples, bool usePass = true,
            const std::shared_ptr<const SurfaceEnvironment> &second = nullptr) {
        const RenderMultisampling multisampling{RenderSampleCounts(samples)};
        const RenderFormat format = RenderFormat::R8G8B8A8_UNORM;
        auto color = device.createTexture(RenderTextureDesc::ColorTarget(kSize, kSize, format, multisampling));
        auto depth = device.createTexture(RenderTextureDesc::DepthTarget(kSize, kSize, RenderFormat::D32_FLOAT, multisampling));
        const RenderTexture *attachment = color.get();
        auto writable = device.createFramebuffer(RenderFramebufferDesc(&attachment, 1, depth.get()));
        RenderFramebufferDesc readDesc(&attachment, 1, depth.get());
        readDesc.depthAttachmentReadOnly = true;
        auto readable = device.createFramebuffer(readDesc);

        std::vector<float> screen, colors, models;
        std::vector<int8_t> normals;
        for (const Vec &p : points) {
            const Vec at = project(p);
            for (float v : {at.x, at.y, at.z / 20.0f, at.z}) screen.push_back(v);
            for (float v : {0.5f, 0.5f, 0.5f, settings.fog}) colors.push_back(v);
            const float x = settings.mirrored ? -p.x : p.x;
            for (float v : {x, p.y, p.z}) models.push_back(v / kModelScale);
            for (float v : {x, p.y, p.z}) normals.push_back(settings.normals ? int8_t(std::lround(v * 127)) : 0);
            normals.push_back(0);
        }
        auto screenBuffer = upload(screen, RenderBufferFlag::VERTEX), colorBuffer = upload(colors, RenderBufferFlag::VERTEX);
        auto indexBuffer = upload(indices, RenderBufferFlag::INDEX);
        auto modelBuffer = upload(models, RenderBufferFlag::FORMATTED), normalBuffer = upload(normals, RenderBufferFlag::FORMATTED);
        auto modelView = modelBuffer->createBufferFormattedView(RenderFormat::R32_FLOAT);
        auto normalView = normalBuffer->createBufferFormattedView(RenderFormat::R8_SINT);
        // Another framebuffer's surfaces: the same places, but no normals.
        const std::vector<int8_t> none(normals.size());
        auto noNormals = upload(none, RenderBufferFlag::FORMATTED);
        auto noNormalView = noNormals->createBufferFormattedView(RenderFormat::R8_SINT);
        const RenderIndexBufferView indexView(RenderBufferReference(indexBuffer.get()), uint32_t(indices.size() * 4), RenderFormat::R32_UINT);

        pass.beginFrame();
        list->begin();
        list->barriers(RenderBarrierStage::GRAPHICS, RenderTextureBarrier(color.get(), RenderTextureLayout::COLOR_WRITE));
        list->barriers(RenderBarrierStage::GRAPHICS, RenderTextureBarrier(depth.get(), RenderTextureLayout::DEPTH_WRITE));
        list->setFramebuffer(writable.get());
        list->setViewports(RenderViewport(0, 0, kSize, kSize));
        list->setScissors(RenderRect(0, 0, kSize, kSize));
        list->clearDepth();
        // Something near covers a strip of the sphere.
        const RenderRect near(0, 120, kSize, 128);
        list->clearDepth(true, 0.0f, &near, 1);
        list->clearColor(0, RenderColor(0.2f, 0.2f, 0.2f, 0.5f));
        list->barriers(RenderBarrierStage::GRAPHICS, RenderTextureBarrier(depth.get(), RenderTextureLayout::DEPTH_READ));
        if (usePass) {
            SurfaceReflectionPass::Target target;
            target.framebuffer = readable.get();
            target.colorFormat = format;
            target.depthFormat = RenderFormat::D32_FLOAT;
            target.multisampling = multisampling;
            SurfaceReflectionPass::Geometry geometry;
            geometry.position = RenderVertexBufferView(RenderBufferReference(screenBuffer.get()), uint32_t(screen.size() * 4));
            geometry.color = RenderVertexBufferView(RenderBufferReference(colorBuffer.get()), uint32_t(colors.size() * 4));
            geometry.indices = &indexView;
            geometry.modelPositions = modelBuffer.get();
            geometry.modelPositionsView = modelView.get();
            geometry.normals = normalBuffer.get();
            geometry.normalsView = normalView.get();
            SurfaceReflectionPass::Draw draw;
            draw.constants = {};
            draw.constants.worldX[0] = draw.constants.worldY[1] = draw.constants.worldZ[2] = settings.collapsed ? 0.0f : kModelScale;
            if (settings.mirrored) draw.constants.worldX[0] = -kModelScale;
            draw.constants.screenScaleX = draw.constants.screenScaleY = 1.0f;
            draw.constants.cameraX = settings.camera.x;
            draw.constants.cameraY = settings.camera.y;
            draw.constants.cameraZ = settings.camera.z;
            draw.constants.strength = settings.strength;
            draw.constants.sunX = settings.sunDirection.x;
            draw.constants.sunY = settings.sunDirection.y;
            draw.constants.sunZ = settings.sunDirection.z;
            draw.constants.sunLight = settings.sun;
            draw.constants.resolutionX = draw.constants.resolutionY = kSize;
            draw.constants.environmentLight = settings.environment;
            draw.constants.surface = settings.surface | (settings.fog >= 0.0f ? 0x100 : 0);
            draw.constants.axisZ = 1.0f;
            draw.constants.inverseRadius = kModelScale;
            draw.viewport = RenderViewport(0, 0, kSize, kSize);
            draw.scissor = RenderRect(0, 0, kSize, kSize);
            draw.indexCount = uint32_t(indices.size());
            draw.culling = true; // the far side of the sphere
            if (second) draw.scissor.right = kSize / 2;
            CHECK(pass.record(&device, list.get(), RenderShaderFormat::SPIRV, target, environment, geometry, &draw, 1));
            if (second) {
                draw.scissor = RenderRect(kSize / 2, 0, kSize, kSize);
                geometry.normals = noNormals.get();
                geometry.normalsView = noNormalView.get();
                CHECK(pass.record(&device, list.get(), RenderShaderFormat::SPIRV, target, second, geometry, &draw, 1));
            }
        }

        return read_back(device, *queue, *list, *fence, *color, samples, kSize, kSize, format);
    }
};

static std::shared_ptr<const SurfaceEnvironment> panorama(const std::function<int(int x, int y)> &light) {
    auto picture = std::make_shared<SurfaceEnvironment>();
    picture->width = 64;
    picture->height = 32;
    for (int y = 0; y < 32; y++)
        for (int x = 0; x < 64; x++) {
            const uint8_t v = uint8_t(light(x, y));
            for (uint8_t c : {v, v, v, uint8_t(255)}) picture->pixels.push_back(c);
        }
    return picture;
}

// The point of the sphere behind a pixel, or z = 0 outside it.
static Vec surface_at(int x, int y) {
    const Vec direction = unit({(x + 0.5f - kSize * 0.5f) / (kSize * 0.5f) / kZoom, -(y + 0.5f - kSize * 0.5f) / (kSize * 0.5f) / kZoom, -1.0f});
    const float along = -direction.z * kDistance, rest = kDistance * kDistance - 1.0f, root = along * along - rest;
    if (root <= 0.0f) return {0, 0, 0};
    const float t = along - std::sqrt(root);
    return {direction.x * t, direction.y * t, kDistance + direction.z * t};
}

static void run(VulkanDevice &device) {
    Probe probe(device);
    const auto white = panorama([](int, int) { return 255; }), black = panorama([](int, int) { return 0; });
    const auto sky = panorama([](int, int y) { return y < 16 ? 255 : 0; });
    const auto side = panorama([](int x, int) { return x >= 8 && x < 24 ? 255 : 0; }); // around -X
    for (uint32_t samples : {1u, 2u, 4u}) {
        if (!samples_supported(device, samples)) continue;
        const Image original = probe.frame({}, white, samples, false);

        // More light at a grazing angle than head-on, everywhere, and none outside the surface.
        const Image shine = probe.frame({}, white, samples);
        int facing = 0, grazing = 0, brighter = 0, inside = 0;
        for (int y = 0; y < int(kSize); y++) {
            for (int x = 0; x < int(kSize); x++) {
                const Vec p = surface_at(x, y);
                CHECK(shine.at(x, y, 3) == original.at(x, y, 3)); // the game's coverage values
                const bool covered = y >= 120 && y < 128;
                const float edge = std::hypot(x + 0.5f - kSize * 0.5f, y + 0.5f - kSize * 0.5f);
                if (covered || edge > 112) {
                    CHECK(shine.light(x, y) == original.light(x, y));
                    continue;
                }
                if (p.z == 0 || edge > 104) continue;
                const float cosine = dot(p, unit({-p.x, -p.y, kDistance - p.z}));
                inside++;
                brighter += shine.light(x, y) > original.light(x, y);
                if (cosine > 0.95f) facing = std::max(facing, shine.light(x, y));
                if (cosine < 0.35f) grazing = std::max(grazing, shine.light(x, y));
            }
        }
        printf("samples=%u original %d, head-on %d, grazing %d\n", samples, original.light(128, 100), facing, grazing);
        CHECK(facing > original.light(128, 100) + 10);
        CHECK(grazing > facing + 60);
        CHECK(brighter == inside); // a value that is not a number would be black

        // The top mirrors what is above and the bottom what is below. -X is on the left.
        // A dark road mirrored in the edges of the paint draws no dark line around it.
        const Image road = probe.frame({}, black, samples);
        for (int y = 0; y < int(kSize); y++) for (int x = 0; x < int(kSize); x++) CHECK(road.light(x, y) >= original.light(x, y) - 1);

        const Image outside = probe.frame({}, sky, samples), left = probe.frame({}, side, samples);
        CHECK(outside.light(128, 40) > outside.light(128, 215) + 20);
        CHECK(outside.light(128, 215) <= original.light(128, 215));
        CHECK(left.light(50, 100) > left.light(205, 100) + 10);

        // A mirrored matrix gives the same picture.
        Settings turned;
        turned.mirrored = true;
        const Image mirrored = probe.frame(turned, side, samples);
        for (int y = 0; y < int(kSize); y++) for (int x = 0; x < int(kSize); x++) CHECK(std::abs(mirrored.light(x, y) - left.light(x, y)) <= 1);

        // Two calls in one frame, each with its own picture and its own normals: neither changes the other.
        const Image pair = probe.frame({}, sky, samples, true, white);
        Settings flatNormals;
        flatNormals.normals = false;
        const Image other = probe.frame(flatNormals, white, samples);
        for (int y = 0; y < int(kSize); y++)
            for (int x = 0; x < int(kSize); x++) CHECK(pair.light(x, y) == (x < int(kSize) / 2 ? outside : other).light(x, y));

        // Places without a direction: the viewer on the surface, the sun straight behind it, a look straight up. The
        // surface shows some of a white world and none of a black one. Mesa's software driver passes without the shader's guards too: there the length of nothing gives no NaN.
        Settings nowhere;
        nowhere.collapsed = true;
        nowhere.normals = false;
        nowhere.sun = 1.0f;
        const std::pair<Vec, Vec> places[] = {{{0, 0, 0}, {0, 1, 0}}, {{0, 0, 1}, {0, 0, -1}}, {{0, -1, 0}, {1, 0, 0}}, {{0, 1, 0}, {1, 0, 0}}};
        for (const auto &[camera, sun] : places) {
            nowhere.camera = camera;
            nowhere.sunDirection = sun;
            const Image picture = probe.frame(nowhere, white, samples), night = probe.frame(nowhere, black, samples);
            for (const auto& [x, y] : { std::pair{128, 60}, std::pair{60, 148} }) {
                CHECK(night.light(x, y) >= original.light(x, y) - 1); // the sun can add to it
                CHECK(picture.light(x, y) > night.light(x, y) + 10 || night.light(x, y) >= 740);
            }
        }

        // The highlight is brightest where the normal halves the angle between viewer and sun.
        for (const Vec sun : {unit({0.6f, 0.8f, 0.7f}), unit({-0.8f, 0.5f, 0.9f})}) {
            Settings settings;
            settings.sun = 0.1f; // below the limit, so that the peak is not flat
            settings.sunDirection = sun;
            const Image lit = probe.frame(settings, black, samples), dark = probe.frame({}, black, samples);
            float weight = 0, x0 = 0, y0 = 0;
            int peak = 0;
            for (int y = 0; y < int(kSize); y++) for (int x = 0; x < int(kSize); x++) peak = std::max(peak, lit.light(x, y) - dark.light(x, y));
            for (int y = 0; y < int(kSize); y++)
                for (int x = 0; x < int(kSize); x++) {
                    const int light = lit.light(x, y) - dark.light(x, y);
                    if (light * 10 < peak * 8) continue;
                    weight += light; x0 += light * (x + 0.5f); y0 += light * (y + 0.5f);
                }
            Vec half{0, 0, 1};
            for (int i = 0; i < 20; i++) { const Vec view = unit({-half.x, -half.y, kDistance - half.z}); half = unit({sun.x + view.x, sun.y + view.y, sun.z + view.z}); }
            const Vec expected = Probe::project(half);
            printf("samples=%u highlight at %.1f,%.1f, expected %.1f,%.1f, peak %d\n", samples, x0 / weight, y0 / weight, expected.x, expected.y, peak);
            CHECK(peak > 60);
            CHECK(std::hypot(x0 / weight - expected.x, y0 / weight - expected.y) < 4.0f);
        }

        // Distant cars are in the fog: at full fog nothing is left. Without strength nothing changes.
        Settings settings;
        settings.fog = 1.0f;
        CHECK(probe.frame(settings, white, samples) == original);
        settings.fog = 0.5f;
        CHECK(probe.frame(settings, white, samples).light(128, 40) < shine.light(128, 40));
        settings = {};
        settings.strength = 0.0f;
        settings.sun = 1.0f;
        CHECK(probe.frame(settings, white, samples) == original);

        // Triangles without normals still reflect, each as a flat face.
        settings = {};
        settings.normals = false;
        const Image flat = probe.frame(settings, sky, samples);
        CHECK(std::abs(flat.light(128, 60) - outside.light(128, 60)) < 12);

        // Of a wheel only the middle is metal; the tire around it does not shine.
        settings.normals = true;
        settings.surface = SURFACE_REFLECTION_RIM;
        const Image rim = probe.frame(settings, white, samples);
        CHECK(rim.light(128, 100) > shine.light(128, 100) + 50);
        CHECK(rim.light(128, 32) == original.light(128, 32));
        settings.surface = SURFACE_REFLECTION_GLASS;
        // Windows are dark where they mirror nothing, and mirror more than paint does.
        const Image window = probe.frame(settings, white, samples), hollow = probe.frame(settings, black, samples);
        CHECK(hollow.light(128, 100) < original.light(128, 100) / 2);
        CHECK(window.light(128, 100) - hollow.light(128, 100) > shine.light(128, 100) - probe.frame({}, black, samples).light(128, 100));
    }

    SurfaceReflectionSettings off;
    CHECK(!off.enabled());
    off.strength = 1.0f;
    off.classify = [](const SurfaceDraw &) { return SurfaceMaterial(); };
    CHECK(!off.enabled());
    off.environment = white;
    CHECK(off.enabled());
    printf("GPU time of the last frame: %.0f us\n", probe.pass.queryMicroseconds());
}

int main() {
    return run_probe(run);
}
