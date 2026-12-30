// Shared by the ROM-free Vulkan probes of tools/run_scene_effects_probe.py: checks,
// the Khronos validation layer, pictures in memory, and a run on every device.
#pragma once
#include "plume_vulkan.h"
#include "common/rt64_plume.h"

#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <string>
#include <vector>

namespace RT64 { }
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

// Reads a color target back. The list must be open; it is executed and done on return.
static Image read_back(VulkanDevice &device, RenderCommandQueue &queue, RenderCommandList &list, RenderCommandFence &fence,
        RenderTexture &color, uint32_t samples, uint32_t width, uint32_t height, RenderFormat format) {
    const uint32_t row = (width + 63) / 64 * 64;
    auto single = device.createTexture(RenderTextureDesc::ColorTarget(width, height, format));
    auto readback = device.createBuffer(RenderBufferDesc::ReadbackBuffer(uint64_t(row) * height * 4));
    RenderTexture *source = &color;
    if (samples > 1) {
        list.barriers(RenderBarrierStage::COPY, RenderTextureBarrier(&color, RenderTextureLayout::RESOLVE_SOURCE));
        list.barriers(RenderBarrierStage::COPY, RenderTextureBarrier(single.get(), RenderTextureLayout::RESOLVE_DEST));
        list.resolveTexture(single.get(), &color);
        source = single.get();
    }

    list.barriers(RenderBarrierStage::COPY, RenderTextureBarrier(source, RenderTextureLayout::COPY_SOURCE));
    list.copyTextureRegion(RenderTextureCopyLocation::PlacedFootprint(readback.get(), format, width, height, 1, row, 0),
        RenderTextureCopyLocation::Subresource(source));
    list.end();
    queue.executeCommandLists(&list, &fence);
    queue.waitForCommandFence(&fence);

    Image image{width, height, std::vector<uint8_t>(size_t(width) * height * 4)};
    const auto *bytes = static_cast<const uint8_t *>(readback->map());
    for (uint32_t y = 0; y < height; y++) memcpy(&image.bytes[size_t(y) * width * 4], bytes + size_t(y) * row * 4, size_t(width) * 4);
    readback->unmap();
    return image;
}

static bool samples_supported(VulkanDevice &device, uint32_t samples) {
    const auto supported = device.getSampleCountsSupported(RenderFormat::R8G8B8A8_UNORM) & device.getSampleCountsSupported(RenderFormat::D32_FLOAT);
    if (!(supported & RenderSampleCounts(samples))) {
        printf("UNVERIFIED: samples=%u, not supported by this device\n", samples);
        return false;
    }
    return true;
}

static int run_probe(const std::function<void(VulkanDevice &)> &run) {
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
