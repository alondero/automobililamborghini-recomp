// Compiled with Plume's real Vulkan failure report by tests/test_graphics_device_failure.py.
#include <atomic>
#include <cassert>
#include <cstdio>
#include <string>

enum VkResult { VK_SUCCESS = 0, VK_ERROR_OUT_OF_DEVICE_MEMORY = -2, VK_ERROR_DEVICE_LOST = -4 };
using RenderFailureHandler = void (*)(const char *message, bool fatal);
std::atomic<RenderFailureHandler> renderFailureHandler = nullptr;

// PRODUCTION_FAILURES

static bool lastFatal = false;
static std::string last;

int main() {
    reportQueueFailure("vkQueueSubmit", VK_ERROR_DEVICE_LOST); // No host is listening yet.
    renderFailureHandler = [](const char *message, bool fatal) { last = message; lastFatal = fatal; };
    reportQueueFailure("vkQueueSubmit", VK_ERROR_DEVICE_LOST);
    assert(lastFatal && last == "Vulkan device lost: vkQueueSubmit failed with error code 0xFFFFFFFC.");
    reportQueueFailure("vkWaitForFences", VK_ERROR_OUT_OF_DEVICE_MEMORY);
    assert(!lastFatal && last == "vkWaitForFences failed with error code 0xFFFFFFFE.");
}
