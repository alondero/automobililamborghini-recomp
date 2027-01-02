// Compiled with Plume's real D3D12 failure reports by tests/test_graphics_device_failure.py.
// The fake device fails as D3D12 documents it: a lost device fails Map and completes every
// fence with the highest value.
#include <atomic>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

using HRESULT = int32_t;
using HANDLE = int *;
using UINT = unsigned;
#define FAILED(res) ((res) < 0)
constexpr HRESULT S_OK = 0, E_POINTER = HRESULT(0x80004003), E_OUTOFMEMORY = HRESULT(0x8007000E),
    DXGI_ERROR_INVALID_CALL = HRESULT(0x887A0001), DXGI_ERROR_DEVICE_REMOVED = HRESULT(0x887A0005),
    DXGI_ERROR_DEVICE_HUNG = HRESULT(0x887A0006), DXGI_ERROR_DEVICE_RESET = HRESULT(0x887A0007),
    DXGI_ERROR_DRIVER_INTERNAL_ERROR = HRESULT(0x887A0020);
constexpr unsigned INFINITE = ~0u;
constexpr bool FALSE = false;
static void SetEvent(HANDLE event) { *event = 1; }
// An event that nobody sets would be waited for without end.
static void WaitForSingleObjectEx(HANDLE event, unsigned, bool) { assert(*event == 1); *event = 0; }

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
    void SetEventOnCompletion(uint64_t value, HANDLE event) { if (completed >= value) SetEvent(event); }
};
struct ID3D12CommandList {};
struct ID3D12CommandQueue {
    HRESULT failure = S_OK;
    void Wait(ID3D12Fence *, uint64_t) {}
    void ExecuteCommandLists(UINT, ID3D12CommandList **) {}
    HRESULT Signal(ID3D12Fence *fence, uint64_t value) {
        if (!FAILED(failure)) fence->completed = value;
        return failure;
    }
};
struct D3D12Device { ID3D12Device *d3d; };
struct RenderCommandList {};
struct D3D12CommandList : RenderCommandList { ID3D12CommandList *d3d; };
struct RenderCommandSemaphore {};
struct D3D12CommandSemaphore : RenderCommandSemaphore { ID3D12Fence *d3d; uint64_t semaphoreValue = 0; };
struct RenderCommandFence {};
struct D3D12CommandFence : RenderCommandFence { ID3D12Fence *d3d; HANDLE fenceEvent = 0; uint64_t fenceValue = 1; };
struct D3D12CommandQueue {
    ID3D12CommandQueue *d3d;
    D3D12Device *device;
    void executeCommandLists(const RenderCommandList **commandLists, uint32_t commandListCount, RenderCommandSemaphore **waitSemaphores, uint32_t waitSemaphoreCount, RenderCommandSemaphore **signalSemaphores, uint32_t signalSemaphoreCount, RenderCommandFence *signalFence);
    void waitForCommandFence(RenderCommandFence *fence);
};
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
    ID3D12CommandQueue nativeQueue;
    int event = 0;
    D3D12CommandFence fence;
    fence.d3d = &nativeFence;
    fence.fenceEvent = &event;
    D3D12CommandQueue queue{&nativeQueue, &device};
    D3D12CommandList list;
    const RenderCommandList *lists[] = {&list};
    const auto submitAndWait = [&] {
        queue.executeCommandLists(lists, 1, nullptr, 0, nullptr, 0, &fence);
        queue.waitForCommandFence(&fence);
    };

    // A healthy device reports nothing.
    assert(buffer.map(0, nullptr) == &resource.bytes);
    submitAndWait();
    submitAndWait();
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

    // A fence that never gets its value is fatal, and a host that goes on does not hang.
    nativeQueue.failure = E_OUTOFMEMORY;
    submitAndWait();
    expect(true, "Signal failed with error code 0x8007000E");
    nativeQueue.failure = S_OK;
    submitAndWait();
    assert(reports == 0);

    // The highest fence value means a lost device, also if the driver gives no reason.
    nativeFence.completed = UINT64_MAX;
    SetEvent(&event);
    queue.waitForCommandFence(&fence);
    expect(true, "0x887A0005");

    // A lost device is fatal and names the reason, not only the call that noticed it.
    native.removed = DXGI_ERROR_DEVICE_HUNG;
    SetEvent(&event);
    queue.waitForCommandFence(&fence);
    expect(true, "removed reason 0x887A0006 (DEVICE_HUNG");
    assert(buffer.map(0, nullptr) == nullptr);
    expect(true, "Map of a buffer returned 0x887A0005, removed reason 0x887A0006 (DEVICE_HUNG");
    reportFailure(&native, "Present", DXGI_ERROR_DEVICE_REMOVED);
    expect(true, "DEVICE_HUNG");
}
