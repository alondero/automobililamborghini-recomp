import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


class RtShadowFeedbackTests(unittest.TestCase):
    def test_support_feedback_precedes_debug_log_gate(self):
        source = (ROOT / "src" / "lambo_rt_production.cpp").read_text(encoding="utf-8")
        body = source[source.index("void SunShadowProduction::sunShadowResult"):]
        self.assertLess(
            body.index("shadow_feedback_report_result"),
            body.index("lambo_log_would_emit"),
        )

    def test_unsupported_scene_reports_once_and_keeps_gate_unchanged(self):
        source = (ROOT / "src" / "lambo_rt_production.cpp").read_text(encoding="utf-8")
        unsupported = source.index("stats.gate == ShadowGate::UnsupportedScene")
        report = source.index("shadow_feedback_report(ShadowFeedbackKind::Scene)")
        self.assertLess(unsupported, report)
        self.assertIn("!shadow_feedback_capability_missing()", source)
        admission = (ROOT / "src" / "lambo_rt_admission.cpp").read_text(encoding="utf-8")
        self.assertIn("stats.gate = ShadowGate::UnsupportedScene;", admission)
        self.assertNotIn("shadow_feedback", admission)

    def test_frontend_owns_prompt_display_and_retains_busy_notice(self):
        source = (ROOT / "src" / "ui" / "lambo_frontend.cpp").read_text(encoding="utf-8")
        body = source[source.index("void render(plume::RenderCommandList"):]
        self.assertIn("shadow_feedback_take()", body)
        self.assertIn("static std::optional<lambo::rt::ShadowFeedback>", body)
        self.assertIn("show_ray_traced_shadow_feedback", body)
        prompts = (ROOT / "src" / "ui" / "lambo_settings_prompts.cpp").read_text(encoding="utf-8")
        self.assertIn("if (recompui::is_prompt_open()) return false;", prompts)
        self.assertIn("open_info_prompt", prompts)

    def test_actual_backend_is_published_and_enable_reports_it(self):
        renderer = (ROOT / "src" / "rt64_renderer.cpp").read_text(encoding="utf-8")
        note = renderer.index("shadow_feedback_note_backend")
        report = renderer.index("shadow_feedback_report(lambo::rt::ShadowFeedbackKind::Backend)")
        self.assertLess(note, report)
        self.assertIn("chosen_api != ultramodern::renderer::GraphicsApi::D3D12", renderer)
        self.assertIn("D3D12_RAYTRACING_TIER_1_1", renderer)
        self.assertIn("D3D_SHADER_MODEL_6_5", renderer)
        self.assertIn("shadow_feedback_note_capability_missing", renderer)
        settings = (ROOT / "src" / "ui" / "lambo_frontend_settings.cpp").read_text(encoding="utf-8")
        self.assertIn("set_rt_shadows_with_feedback", settings)
        self.assertIn("lambo::rt::shadow_feedback_using_unvalidated_backend()", settings)
        self.assertIn("lambo::rt::shadow_feedback_capability_missing()", settings)

    def test_environment_override_precedence_is_documented(self):
        docs = (ROOT / "docs" / "configuration.md").read_text(encoding="utf-8")
        self.assertIn("LAMBO_RT_SHADOWS=1` or `0` is captured at launch", docs)
        self.assertIn("override decides whether ray-traced", docs)
        self.assertIn("wins over the Low hardware preset", docs)


if __name__ == "__main__":
    unittest.main()
