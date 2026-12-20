#ifndef LAMBO_RT_SHADOW_FEEDBACK_H
#define LAMBO_RT_SHADOW_FEEDBACK_H

#include <optional>
#include <string>
#include <string_view>

namespace lambo::rt {

// Player-facing reasons for the ray-traced shadow pass declining a frame.
enum class ShadowFeedbackKind {
    Backend,
    Capability,
    Scene,
};

struct ShadowFeedback {
    ShadowFeedbackKind kind;
    std::string message;
};

std::string_view shadow_feedback_message(ShadowFeedbackKind kind);
std::optional<ShadowFeedbackKind> shadow_feedback_result_kind(std::string_view reason);

// Renderer setup publishes the validated-backend fact once the real API is known
// (including RT64's automatic fallback). Settings code uses it to explain an
// immediate device decline; pass results remain a fallback for declines first
// seen in workload callbacks.
void shadow_feedback_note_backend(bool d3d12) noexcept;
bool shadow_feedback_using_unvalidated_backend() noexcept;
// On D3D12, renderer setup checks the same DXR 1.1 and Shader Model 6.5 facts
// as the pass. The cached answer explains the decline; it is not a gate.
void shadow_feedback_note_capability_missing(bool missing) noexcept;
bool shadow_feedback_capability_missing() noexcept;

// Renderer threads report declines here. Each kind is posted at most once per
// process; report functions never throw into RT64's noexcept callbacks.
bool shadow_feedback_report(ShadowFeedbackKind kind) noexcept;
bool shadow_feedback_report_result(std::string_view reason) noexcept;

// The frontend render thread owns display. Taking a notice consumes its one pending slot.
std::optional<ShadowFeedback> shadow_feedback_take() noexcept;

// Test hook; production has no path that needs to re-arm a notice.
void shadow_feedback_reset() noexcept;

} // namespace lambo::rt

#endif
