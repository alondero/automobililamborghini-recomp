// Compiled with RecompFrontend's real ReleaseTexture by tests/test_graphics_device_failure.py.
#include <cassert>
#include <cstdint>
#include <memory>
#include <unordered_map>
#include <vector>

namespace Rml { using TextureHandle = uintptr_t; }
#define override
static int alive = 0;
struct TextureHandle {
    struct Texture { Texture() { ++alive; } ~Texture() { --alive; } };
    std::unique_ptr<Texture> texture = std::make_unique<Texture>();
};
struct Renderer {
    std::unordered_map<Rml::TextureHandle, TextureHandle> textures_;
    std::vector<TextureHandle> stale_textures_;
// PRODUCTION_RELEASE
};

int main() {
    Renderer renderer;
    for (Rml::TextureHandle handle = 0; handle < 4; ++handle) renderer.textures_.emplace(handle, TextureHandle{});

    // The frame that is being recorded may have drawn with the texture.
    renderer.ReleaseTexture(2);
    assert(renderer.textures_.count(2) == 0 && alive == 4);

    // Textures 0 and 1 are never released, and an unknown one is ignored.
    renderer.ReleaseTexture(0);
    renderer.ReleaseTexture(1);
    renderer.ReleaseTexture(2);
    renderer.ReleaseTexture(99);
    assert(renderer.textures_.size() == 3 && renderer.stale_textures_.size() == 1);
}
