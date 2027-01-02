// Compiled with Plume's real D3D12 failure reports by tests/test_graphics_device_failure.py.
// The fake device fails as D3D12 documents it: a lost device fails Map and completes every
// fence with the highest value.
#include <atomic>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <string>

using HRESULT = int32_t;
using HANDLE = int;
#define FAILED(res) ((res) < 0)
constexpr HRESULT S_OK = 0, E_POINTER = HRESULT(0x80004003), E_OUTOFMEMORY = HRESULT(0x8007000E),
    DXGI_ERROR_INVALID_CALL = HRESULT(0x887A0001), DXGI_ERROR_DEVICE_REMOVED = HRESULT(0x887A0005),
    DXGI_ERROR_DEVICE_HUNG = HRESULT(0x887A0006), DXGI_ERROR_DEVICE_RESET = HRESULT(0x887A0007),
    DXGI_ERROR_DRIVER_INTERNAL_ERROR = HRESULT(0x887A0020);
constexpr unsigned INFINITE = ~0u;
constexpr bool FALSE = false;
static void WaitForSingleObjectEx(HANDLE, unsigned, bool) {}

struct ID3D12Device {
    HRESULT removed = S_OK;
    HRESULT GetDeviceRemovedReason() { return removed; }
};
struct D3D12_RANGE { size_t Begin, End; };
struct RenderRange { uint64_t begin, end; };
struct ID3D12Resource {
    ID3D12Device *device;
    HRESULT failure = S_OK;
    int bytes = 0;
    HRESULT Map(uint32_t, const D3D12_RANGE *, void **data) {
        const HRESULT res = FAILED(device->removed) ? DXGI_ERROR_DEVICE_REMOVED : failure;
        if (!FAILED(res)) *data = &bytes;
        return res;
    }
};
struct ID3D12Fence {
    uint64_t completed = 1;
    uint64_t GetCompletedValue() { return completed; }
};
struct D3D12Device { ID3D12Device *d3d; };
struct RenderCommandFence {};
struct D3D12CommandFence : RenderCommandFence { ID3D12Fence *d3d; HANDLE fenceEvent = 0; };
struct D3D12CommandQueue { D3D12Device *device; void waitForCommandFence(RenderCommandFence *fence); };
struct D3D12Buffer {
    ID3D12Resource *d3d;
    D3D12Device *device;
    void *map(uint32_t subresource, const RenderRange *readRange);
};
using RenderFailureHandler = void (*)(const char *message, bool fatal);
std::atomic<RenderFailureHandler> renderFailureHandler = nullptr;

// PRODUCTION_FAILURES

static int reports = 0;
static bool lastFatal = false;
static std::string last;

static void expect(bool fatal, const char *text) {
    assert(reports == 1);
    assert(lastFatal == fatal);
    if (last.find(text) == std::string::npos) { fprintf(stderr, "no '%s' in: %s\n", text, last.c_str()); assert(false); }
    reports = 0;
}

int main() {
    renderFailureHandler = [](const char *message, bool fatal) { ++reports; last = message; lastFatal = fatal; };
    ID3D12Device native;
    D3D12Device device{&native};
    ID3D12Resource resource{&native};
    D3D12Buffer buffer{&resource, &device};
    ID3D12Fence nativeFence;
    D3D12CommandFence fence;
    fence.d3d = &nativeFence;
    D3D12CommandQueue queue{&device};

    // A healthy device reports nothing.
    assert(buffer.map(0, nullptr) == &resource.bytes);
    queue.waitForCommandFence(&fence);
    assert(reports == 0);

    // Most callers do not check a mapped pointer, so each failure to map is fatal, also on a healthy device.
    resource.failure = E_OUTOFMEMORY;
    assert(buffer.map(0, nullptr) == nullptr);
    expect(true, "Map of a buffer failed with error code 0x8007000E");
    D3D12Buffer neverCreated{nullptr, &device};
    assert(neverCreated.map(0, nullptr) == nullptr);
    expect(true, "0x80004003");

    // Another failure on a healthy device is only reported.
    reportFailure(&native, "Close of a command list", E_OUTOFMEMORY);
    expect(false, "Close of a command list failed");

    // A lost device is fatal and names the reason, not only the call that noticed it.
    native.removed = DXGI_ERROR_DEVICE_HUNG;
    nativeFence.completed = UINT64_MAX;
    queue.waitForCommandFence(&fence);
    expect(true, "removed reason 0x887A0006 (DEVICE_HUNG");
    assert(buffer.map(0, nullptr) == nullptr);
    expect(true, "Map of a buffer returned 0x887A0005, removed reason 0x887A0006 (DEVICE_HUNG");
    reportFailure(&native, "Present", DXGI_ERROR_DEVICE_REMOVED);
    expect(true, "DEVICE_HUNG");
}
