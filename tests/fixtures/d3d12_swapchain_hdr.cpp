// Compiled with Plume's real D3D12SwapChain resize code by tests/test_d3d12_swapchain_hdr.py.
// The fake DXGI chain keeps the buffer format and the color space separately, as DXGI does, and
// rejects a resize while buffers are referenced. Only the display query is replaced.
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <vector>

using UINT = unsigned;
using HRESULT = long;
using HWND = int;
using HMONITOR = int;
constexpr HRESULT S_OK = 0, E_FAIL = -1, DXGI_ERROR_UNSUPPORTED = -2;
#define FAILED(res) ((res) < 0)
#define SUCCEEDED(res) ((res) >= 0)
#define IID_PPV_ARGS(value) (value)
constexpr UINT MONITOR_DEFAULTTONEAREST = 2, DXGI_SWAP_CHAIN_COLOR_SPACE_SUPPORT_FLAG_PRESENT = 1;
enum DXGI_FORMAT { DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_FORMAT_R16G16B16A16_FLOAT };
enum DXGI_COLOR_SPACE_TYPE { DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709, DXGI_COLOR_SPACE_RGB_FULL_G10_NONE_P709 };
enum D3D12_RESOURCE_STATES { D3D12_RESOURCE_STATE_PRESENT };

static HMONITOR monitor = 1;
static uint32_t windowWidth = 1280, windowHeight = 720;
static HMONITOR MonitorFromWindow(HWND, UINT) { return monitor; }

struct ID3D12Resource {
    int references = 0;
    void Release() { assert(references > 0); --references; }
};

struct IDXGISwapChain3 {
    DXGI_FORMAT format = DXGI_FORMAT_B8G8R8A8_UNORM;
    DXGI_COLOR_SPACE_TYPE colorSpace = DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709;
    ID3D12Resource buffers[2];
    bool failResize[2] = {}, failColorSpace[2] = {}, unsupported[2] = {};
    int resizes = 0;

    HRESULT ResizeBuffers(UINT, UINT, UINT, DXGI_FORMAT newFormat, UINT) {
        for (const ID3D12Resource &buffer : buffers) assert(buffer.references == 0);
        ++resizes;
        if (failResize[newFormat]) return E_FAIL;
        format = newFormat;
        return S_OK;
    }
    HRESULT CheckColorSpaceSupport(DXGI_COLOR_SPACE_TYPE type, UINT *support) {
        *support = unsupported[type] ? 0 : DXGI_SWAP_CHAIN_COLOR_SPACE_SUPPORT_FLAG_PRESENT;
        return S_OK;
    }
    HRESULT SetColorSpace1(DXGI_COLOR_SPACE_TYPE type) {
        if (failColorSpace[type]) return E_FAIL;
        colorSpace = type;
        return S_OK;
    }
    HRESULT GetBuffer(UINT index, ID3D12Resource **resource) {
        *resource = &buffers[index];
        ++buffers[index].references;
        return S_OK;
    }
};
struct IDXGIFactory1 {
    bool current = true;
    bool IsCurrent() { return current; }
};

namespace plume {
    enum class RenderFormat { B8G8R8A8_UNORM, R16G16B16A16_FLOAT };
    enum class RenderSwapChainColorSpace { SRGB, SCRGB_LINEAR, HDR10_ST2084 };
    enum class RenderTextureLayout { UNKNOWN, PRESENT };
    static DXGI_FORMAT toDXGI(RenderFormat format) { return DXGI_FORMAT(format); }

    struct D3D12Texture {
        ID3D12Resource *d3d = nullptr;
        struct { uint32_t width = 0, height = 0; RenderFormat format = RenderFormat::B8G8R8A8_UNORM; } desc;
        D3D12_RESOURCE_STATES resourceStates = D3D12_RESOURCE_STATE_PRESENT;
        RenderTextureLayout layout = RenderTextureLayout::UNKNOWN;
    };

    struct D3D12SwapChain {
        IDXGISwapChain3 *d3d = nullptr;
        struct { HWND renderWindow = 1; RenderFormat format = RenderFormat::B8G8R8A8_UNORM; uint32_t textureCount = 2; } desc;
        DXGI_FORMAT nativeFormat = DXGI_FORMAT_B8G8R8A8_UNORM;
        std::vector<D3D12Texture> textures = std::vector<D3D12Texture>(2);
        uint32_t width = 0, height = 0;
        UINT swapChainFlags = 0;
        bool hdrRequested = false, hdrApplied = false;
        HMONITOR hdrMonitor = 0;
        IDXGIFactory1 factory, *hdrFactory = nullptr;
        RenderFormat sdrFormat = RenderFormat::B8G8R8A8_UNORM;
        RenderSwapChainColorSpace colorSpace = RenderSwapChainColorSpace::SRGB;
        bool displayHdr = true;

        void getWindowSize(uint32_t &w, uint32_t &h) const { w = windowWidth; h = windowHeight; }
        bool queryDisplayHdr() { hdrMonitor = monitor; factory.current = true; hdrFactory = &factory; return displayHdr; }
        bool resize();
        bool resizeBuffers(RenderSwapChainColorSpace newColorSpace);
        bool needsResize() const;
        bool isEmpty() const;
        void setTextures();
    };

    // PRODUCTION_SWAP_CHAIN
}
using namespace plume;

struct Harness {
    IDXGISwapChain3 dxgi;
    D3D12SwapChain chain;
    bool valid = true;
    Harness() { chain.d3d = &dxgi; chain.getWindowSize(chain.width, chain.height); chain.setTextures(); }

    // Mirrors RT64's present thread, then checks that the chain describes what DXGI really holds.
    bool frame() {
        if (chain.needsResize() || !valid) valid = chain.resize();
        const bool hdr = chain.colorSpace == RenderSwapChainColorSpace::SCRGB_LINEAR;
        assert(chain.nativeFormat == dxgi.format && toDXGI(chain.desc.format) == dxgi.format);
        assert(dxgi.colorSpace == (hdr ? DXGI_COLOR_SPACE_RGB_FULL_G10_NONE_P709 : DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709));
        for (const D3D12Texture &texture : chain.textures) {
            assert(toDXGI(texture.desc.format) == dxgi.format);
            assert((texture.d3d != nullptr) == valid);
        }
        // A presented frame needs a format that matches its color space.
        if (valid) assert(hdr == (dxgi.format == DXGI_FORMAT_R16G16B16A16_FLOAT));
        assert(chain.isEmpty() == !valid);
        return valid;
    }
    bool hdr() const { return chain.colorSpace == RenderSwapChainColorSpace::SCRGB_LINEAR; }
};

int main() {
    const int SDR = 0, HDR = 1;
    { // On, resize, off.
        Harness h;
        assert(h.frame() && !h.hdr() && h.dxgi.resizes == 0);
        h.chain.hdrRequested = true;
        assert(h.frame() && h.hdr());
        windowWidth = 800;
        assert(h.frame() && h.hdr());
        for (int i = 0; i < 5; i++) assert(h.frame());
        assert(h.dxgi.resizes == 2);
        h.chain.hdrRequested = false;
        assert(h.frame() && !h.hdr() && h.dxgi.resizes == 3);
    }
    { // The display decides, and is asked again when it changes.
        Harness h;
        h.chain.displayHdr = false;
        h.chain.hdrRequested = true;
        assert(h.frame() && !h.hdr() && h.frame() && h.dxgi.resizes == 1);
        h.chain.displayHdr = true;
        h.chain.factory.current = false;
        assert(h.frame() && h.hdr());
        h.chain.displayHdr = false;
        monitor = 2;
        assert(h.frame() && !h.hdr());
    }
    for (int kind = 0; kind < 3; kind++) { // Entering HDR fails: SDR in the same frame, without a retry loop.
        Harness h;
        (kind == 0 ? h.dxgi.failResize : kind == 1 ? h.dxgi.failColorSpace : h.dxgi.unsupported)[HDR] = true;
        h.chain.hdrRequested = true;
        assert(h.frame() && !h.hdr());
        const int resizes = h.dxgi.resizes;
        assert(h.frame() && h.dxgi.resizes == resizes);
    }
    { // Entering HDR fails after its buffers were made, and so does the way back. Nothing may be presented.
        Harness h;
        h.dxgi.failColorSpace[HDR] = h.dxgi.failResize[SDR] = true;
        h.chain.hdrRequested = true;
        assert(!h.frame() && h.dxgi.format == DXGI_FORMAT_R16G16B16A16_FLOAT);
        assert(h.chain.needsResize() && !h.frame() && !h.frame()); // Retries without buffers to release.
        h.dxgi.failResize[SDR] = false;
        assert(h.frame() && !h.hdr());
    }
    for (bool unsupported : {false, true}) { // Leaving HDR fails: stay invalid until DXGI really is back in SDR.
        Harness h;
        h.chain.hdrRequested = true;
        assert(h.frame() && h.hdr());
        bool *fault = unsupported ? h.dxgi.unsupported : h.dxgi.failColorSpace;
        fault[SDR] = true;
        h.chain.hdrRequested = false;
        assert(!h.frame() && !h.frame());
        fault[SDR] = false;
        assert(h.frame() && !h.hdr());
    }
    return 0;
}
