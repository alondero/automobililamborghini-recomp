#include "lambo_rt_shadow_feedback.h"

#include <atomic>
#include <cstdio>
#include <cstring>
#include <thread>
#include <vector>

namespace {
int failures = 0;

void check(bool condition, const char* message) {
    if (!condition) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        ++failures;
    }
}

bool contains(const std::string& text, const char* expected) {
    return text.find(expected) != std::string::npos;
}
}

int main() {
    using lambo::rt::ShadowFeedbackKind;

    check(lambo::rt::shadow_feedback_result_kind(
        "ray-query shadows require the validated D3D12 backend") == ShadowFeedbackKind::Backend,
        "D3D12 backend rejection not classified");
    check(lambo::rt::shadow_feedback_result_kind(
        "device lacks DXR 1.1 inline ray queries or Shader Model 6.5") == ShadowFeedbackKind::Capability,
        "device capability rejection not classified");
    check(!lambo::rt::shadow_feedback_result_kind("pending acceleration structure build"),
        "transient build pending must not become player feedback");
    check(!lambo::rt::shadow_feedback_result_kind(""),
        "empty result must not become player feedback");

    lambo::rt::shadow_feedback_reset();
    check(!lambo::rt::shadow_feedback_using_unvalidated_backend(),
        "backend state must start unknown rather than unsupported");
    lambo::rt::shadow_feedback_note_backend(false);
    check(lambo::rt::shadow_feedback_using_unvalidated_backend(),
        "non-D3D12 renderer backend not published");
    lambo::rt::shadow_feedback_note_backend(true);
    check(!lambo::rt::shadow_feedback_using_unvalidated_backend(),
        "D3D12 renderer backend incorrectly marked unsupported");
    check(!lambo::rt::shadow_feedback_capability_missing(),
        "device capability must not start missing");
    lambo::rt::shadow_feedback_note_capability_missing(true);
    check(lambo::rt::shadow_feedback_capability_missing(), "device capability absence not published");
    lambo::rt::shadow_feedback_note_capability_missing(false);
    check(!lambo::rt::shadow_feedback_capability_missing(), "device capability support incorrectly marked missing");

    lambo::rt::shadow_feedback_reset();
    check(lambo::rt::shadow_feedback_report(ShadowFeedbackKind::Scene), "first scene report missing");
    check(!lambo::rt::shadow_feedback_report(ShadowFeedbackKind::Scene), "scene report repeated");
    auto notice = lambo::rt::shadow_feedback_take();
    check(notice && notice->kind == ShadowFeedbackKind::Scene, "scene notice not queued");
    check(notice && contains(notice->message, "one-player race"), "scene notice omits the player reason");
    check(notice && contains(notice->message, "original shadow"), "scene notice omits the fallback");
    check(!lambo::rt::shadow_feedback_take(), "scene notice consumed more than once");

    lambo::rt::shadow_feedback_reset();
    check(lambo::rt::shadow_feedback_report_result(
        "ray-query shadows require the validated D3D12 backend"), "backend result not reported");
    // The pending slot is deliberately singular: a second reason waits rather
    // than replacing the first, and is not marked as already shown.
    check(!lambo::rt::shadow_feedback_report_result(
        "device lacks DXR 1.1 inline ray queries or Shader Model 6.5"),
        "second pending reason should wait for the first");
    notice = lambo::rt::shadow_feedback_take();
    check(notice && notice->kind == ShadowFeedbackKind::Backend, "backend notice not first");
    check(notice && contains(notice->message, "DirectX 12"), "backend notice omits DirectX 12");
    check(lambo::rt::shadow_feedback_report_result(
        "device lacks DXR 1.1 inline ray queries or Shader Model 6.5"),
        "capability reason was lost behind the first pending notice");
    notice = lambo::rt::shadow_feedback_take();
    check(notice && notice->kind == ShadowFeedbackKind::Capability, "capability notice missing");
    check(notice && contains(notice->message, "DXR 1.1"), "capability notice omits DXR 1.1");

    lambo::rt::shadow_feedback_reset();
    std::atomic<int> winners{0};
    std::vector<std::thread> threads;
    for (int i = 0; i < 8; ++i) {
        threads.emplace_back([&] {
            if (lambo::rt::shadow_feedback_report(ShadowFeedbackKind::Scene)) ++winners;
        });
    }
    for (auto& thread : threads) thread.join();
    check(winners == 1, "concurrent scene reports produced more than one notice");
    check(lambo::rt::shadow_feedback_take().has_value(), "concurrent scene notice missing");
    check(!lambo::rt::shadow_feedback_take(), "concurrent scene notice duplicated");

    if (failures == 0) {
        std::puts("PASS: ray-traced shadow feedback classification, dedupe and handoff");
        return 0;
    }
    return 1;
}
