#include "lambo_rt_shadow_feedback.h"

#include <atomic>
#include <cstdint>
#include <mutex>

namespace lambo::rt {
namespace {

constexpr uint32_t bit(ShadowFeedbackKind kind) {
    return 1u << static_cast<uint32_t>(kind);
}

std::atomic<uint32_t> g_reported_bits{0};
// 0 unknown, 1 validated D3D12, 2 another backend.
std::atomic<uint32_t> g_backend_state{0};
std::atomic_bool g_capability_missing{false};
std::mutex g_pending_mutex;
std::optional<ShadowFeedback> g_pending;

} // namespace

std::string_view shadow_feedback_message(ShadowFeedbackKind kind) {
    switch (kind) {
        case ShadowFeedbackKind::Backend:
            return "Ray-traced shadows need DirectX 12. "
                   "The game is using another graphics backend, so the original shadow is shown.";
        case ShadowFeedbackKind::Capability:
            return "This graphics device does not provide the DXR 1.1 inline ray queries or "
                   "Shader Model 6.5 support needed by ray-traced shadows. The original shadow is shown.";
        case ShadowFeedbackKind::Scene:
            return "Ray-traced shadows are available only in one-player races. "
                   "This scene keeps the original shadow.";
    }
    return "Ray-traced shadows are unavailable in this scene. The original shadow is shown.";
}

std::optional<ShadowFeedbackKind> shadow_feedback_result_kind(std::string_view reason) {
    if (reason.find("validated D3D12 backend") != std::string_view::npos) {
        return ShadowFeedbackKind::Backend;
    }
    if (reason.find("DXR 1.1 inline ray queries") != std::string_view::npos ||
            reason.find("Shader Model 6.5") != std::string_view::npos) {
        return ShadowFeedbackKind::Capability;
    }
    return std::nullopt;
}

void shadow_feedback_note_backend(bool d3d12) noexcept {
    g_backend_state.store(d3d12 ? 1 : 2, std::memory_order_release);
}

bool shadow_feedback_using_unvalidated_backend() noexcept {
    return g_backend_state.load(std::memory_order_acquire) == 2;
}

void shadow_feedback_note_capability_missing(bool missing) noexcept {
    g_capability_missing.store(missing, std::memory_order_release);
}

bool shadow_feedback_capability_missing() noexcept {
    return g_capability_missing.load(std::memory_order_acquire);
}

bool shadow_feedback_report(ShadowFeedbackKind kind) noexcept {
    try {
        const uint32_t mask = bit(kind);
        if ((g_reported_bits.load(std::memory_order_relaxed) & mask) != 0) return false;
        std::lock_guard lock(g_pending_mutex);
        if ((g_reported_bits.load(std::memory_order_relaxed) & mask) != 0) return false;
        // A notice already waiting for the frontend wins its slot. This kind
        // remains unreported and can be posted after that notice is taken.
        if (g_pending) return false;
        g_pending = ShadowFeedback{kind, std::string(shadow_feedback_message(kind))};
        g_reported_bits.fetch_or(mask, std::memory_order_relaxed);
        return true;
    } catch (...) {
        return false;
    }
}

bool shadow_feedback_report_result(std::string_view reason) noexcept {
    const auto kind = shadow_feedback_result_kind(reason);
    return kind && shadow_feedback_report(*kind);
}

std::optional<ShadowFeedback> shadow_feedback_take() noexcept {
    try {
        std::lock_guard lock(g_pending_mutex);
        std::optional<ShadowFeedback> result;
        result.swap(g_pending);
        return result;
    } catch (...) {
        return std::nullopt;
    }
}

void shadow_feedback_reset() noexcept {
    try {
        std::lock_guard lock(g_pending_mutex);
        g_pending.reset();
        g_reported_bits.store(0, std::memory_order_relaxed);
        g_backend_state.store(0, std::memory_order_relaxed);
        g_capability_missing.store(false, std::memory_order_relaxed);
    } catch (...) {
    }
}

} // namespace lambo::rt
