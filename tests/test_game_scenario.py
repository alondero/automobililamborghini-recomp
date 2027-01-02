from __future__ import annotations

import json
import os
import subprocess
import sys
import tempfile
import textwrap
import unittest
import wave
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
RUNNER = ROOT / "tools" / "run_game_scenario.py"
sys.path.insert(0, str(ROOT / "tools"))
import run_game_scenario  # noqa: E402

FAKE_GAME = textwrap.dedent(
    r'''
    import json, os, sys, time
    from pathlib import Path
    mode = os.environ.get("FAKE_GAME_MODE", "success")
    if os.environ.get("LAMBO_RT_SUN_PROBE") == "1" and mode != "missing_probe":
        print("[rt-sun] physical_sun=unproved", file=sys.stderr)
    if mode == "timeout":
        time.sleep(30)
        raise SystemExit(0)
    result_path = os.environ["LAMBO_HARNESS_RESULT"]
    print(json.dumps({k: v for k, v in os.environ.items() if k.startswith("LAMBO_")}))
    if mode == "missing":
        raise SystemExit(0)
    if mode == "invalid":
        open(result_path, "w", encoding="utf-8").write("{")
        raise SystemExit(0)
    warp = os.environ.get("LAMBO_WARP")
    warp_values = [int(part) for part in warp.split(":")] if warp else [0, 0, 0, 0]
    warp_values += [3, 0, 1][:4-len(warp_values)]
    replay = bool(os.environ.get("LAMBO_INPUT_REPLAY"))
    complete = replay and mode != "partial" and mode != "incomplete"
    result = {
        "schema": 1, "outcome": "passed", "reason": "fake", "exit_code": 0,
        "vis": 40, "swaps": 50, "max_state": 8, "final_state": 8,
        "menu_screen": 0, "loaded_circuit": warp_values[0],
        "player_vehicle": 0, "player_speed": 70, "max_abs_player_speed": 70,
        "warp": {"requested": bool(warp), "applied": bool(warp), "failed": False,
                  "circuit": warp_values[0], "laps": warp_values[1],
                  "car": warp_values[2], "players": warp_values[3],
                  "mode": int(os.environ.get("LAMBO_WARP_MODE", "2"))},
        "state_load": {"requested": bool(os.environ.get("LAMBO_STATE_LOAD")),
                       "applied": bool(os.environ.get("LAMBO_STATE_LOAD")), "failed": False},
        "replay": {"configured": replay, "recording": False, "active": replay,
                    "complete": complete, "failed": False, "total_frames": 3 if replay else 0,
                    "frames_consumed": 3 if complete else (1 if replay else 0),
                    "guest_frames_verified": 3 if complete else (1 if replay else 0),
                    "dispatcher_ticks": 4},
    }
    capture = os.environ.get("LAMBO_DL_RENDER_OUT")
    if capture and mode != "no_capture":
        Path(capture).parent.mkdir(parents=True, exist_ok=True)
        Path(capture).write_bytes(b"fake capture")
        if os.environ.get("LAMBO_DL_RENDER_SCREENS"):
            Path(capture + ".screen32.bmp").write_bytes(b"fake capture")
            Path(capture + ".screen34.bmp").write_bytes(b"")
    Path(result_path).write_text(json.dumps(result), encoding="utf-8")
    raise SystemExit(0)
    '''
)


GENEROUS = 90  # seconds; a busy machine can need many to start Python


class ScenarioRunnerTests(unittest.TestCase):
    def test_missing_log_evidence_cannot_pass(self):
        completed, artifact = self.run_scenario({
            "schema": 1, "name": "missing-evidence",
            "expect": {"log_contains": ["two resets completed"]}})
        self.assertEqual(completed.returncode, 1, completed.stdout + completed.stderr)
        self.assertIn("missing log evidence: two resets completed", completed.stdout)

    def test_logged_numbers_have_limits(self):
        log = "\n".join(f"[camera] cone fov={value}" for value in (40, 46.5, 44))
        check = {"pattern": r"fov=([\d.]+)"}
        good = {**check, "max_at_least": 46, "max_at_most": 47, "min_at_most": 40, "min_at_least": 40, "last_at_most": 44}
        self.assertEqual(run_game_scenario.failed_log_values([good], log), [])
        for bad in ({"max_at_least": 47}, {"max_at_most": 46}, {"min_at_least": 41}, {"min_at_most": 39},
                    {"last_at_least": 45}, {"last_at_most": 43}):
            self.assertEqual(len(run_game_scenario.failed_log_values([{**check, **bad}], log)), 1, bad)
        self.assertIn("no log line", run_game_scenario.failed_log_values([{**check, "max_at_least": 1}], "")[0])
        self.assertEqual(len(run_game_scenario.failed_log_values([{"pattern": "v=(.*)", "max_at_most": 9}], "v=1\nv=nan")), 1)
        for malformed in ({}, {"pattern": "("}, {"pattern": "no group", "max_at_least": 1}, dict(check),
                          {**check, "above": 3}, {**check, "max_at_least": "3"}):
            with self.assertRaises(run_game_scenario.ScenarioError):
                run_game_scenario.check_log_values([malformed])

    def test_settings_steps_and_frame_comparisons_are_checked(self):
        steps = [{"frame": 10, "set": {"post_bloom": "High"}}, {"frame": 20, "set": {"post_vignette": True}, "orbit": "-30:8", "hold_ms": 2500}]
        pair = {"steps": [1, 2], "box": [0, 0, 1, 0.5], "changed_at_least": 0.1}
        run_game_scenario.check_steps(steps, [pair])
        run_game_scenario.check_steps([{"frame": 90, "set": {}, "state": 6}, *steps], [pair])     # each game state counts its own updates
        for bad in ([{"frame": 20, "set": {}}, {"frame": 20, "set": {}}], [{"frame": 5}], [{"frame": 5, "set": {}, "state": "menu"}], [{"frame": 9, "set": {}, "state": 6}, {"frame": 9, "set": {}, "state": 6}],
                    [{"frame": 5, "set": {}, "orbit": "left"}], [{"frame": 5, "set": {}, "hold_ms": 10001}], [{"frame": 5, "set": {}, "hold_ms": "9"}],
                    [{"frame": 5, "set": {"unknown": 1}}], [{"frame": 5, "set": {"post_vignette": "yes"}}]):
            with self.assertRaises(run_game_scenario.ScenarioError, msg=str(bad)):
                run_game_scenario.check_steps(bad, [])
        for bad in ({"steps": [1, 3], "identical": True}, {"steps": [1, 2]}, {"steps": [1], "identical": True},
                    {**pair, "darker": 1}):
            with self.assertRaises(run_game_scenario.ScenarioError, msg=str(bad)):
                run_game_scenario.check_steps(steps, [bad])

    def setUp(self) -> None:
        self.temp = tempfile.TemporaryDirectory()
        self.root = Path(self.temp.name)
        self.scenario_dir = self.root / "scenarios"
        self.scenario_dir.mkdir()
        self.fake = self.root / "fake_game.py"
        self.fake.write_text(FAKE_GAME, encoding="utf-8")
        self.artifacts = self.root / "artifacts"

    def tearDown(self) -> None:
        self.temp.cleanup()

    def run_scenario_again(self, document: dict):
        """Run another scenario in a fresh artifacts root."""
        self.artifacts = self.root / f"artifacts-{document['name']}"
        return self.run_scenario(document)

    def run_scenario(self, document: dict, mode: str = "success", timeout: float | None = None):
        scenario = self.scenario_dir / "scenario.json"
        scenario.write_text(json.dumps(document), encoding="utf-8")
        environment = os.environ.copy()
        environment["FAKE_GAME_MODE"] = mode
        environment["LAMBO_MODERN_INPUT"] = "stale-input"
        command = [sys.executable, str(RUNNER), str(scenario), "--exe", str(self.fake),
                   "--artifacts-dir", str(self.artifacts)]
        if timeout is not None:
            command += ["--timeout", str(timeout)]
        completed = subprocess.run(command, cwd=self.root, env=environment,
                                   capture_output=True, text=True, timeout=GENEROUS)
        directories = list(self.artifacts.iterdir()) if self.artifacts.exists() else []
        self.assertEqual(len(directories), 1, completed.stdout + completed.stderr)
        return completed, directories[0]

    def test_success_stages_fixture_and_isolates_environment(self) -> None:
        replay = self.scenario_dir / "lap.jsonl"
        replay.write_text("trace", encoding="utf-8")
        scenario = {"schema": 1, "name": "success", "warp": "2:3:0:1", "warp_mode": 0,
                    "input": {"replay": "lap.jsonl"}, "capture": {"path": "frame.bmp"},
                    "expect": {"max_state_at_least": 8, "replay_complete": True,
                               "min_swaps": 10, "capture": True}}
        completed, artifact = self.run_scenario(scenario)
        self.assertEqual(completed.returncode, 0, completed.stdout + completed.stderr)
        self.assertIn("PASS success", completed.stdout)
        self.assertEqual((artifact / "fixtures" / "input-replay.jsonl").read_text(), "trace")
        environment = json.loads((artifact / "harness-environment.json").read_text())
        self.assertNotIn("LAMBO_MODERN_INPUT", environment)
        self.assertTrue((artifact / "capture" / "frame.bmp").is_file())
        self.assertEqual(json.loads((artifact / "runner-result.json").read_text())["failures"], [])

    def test_menu_screen_that_was_never_drawn_fails(self) -> None:
        document = {"schema": 1, "name": "screens", "expect": {"capture": True},
                    "capture": {"path": "menu.bmp", "menu_screens": [32]}}
        completed, _ = self.run_scenario(document)
        self.assertEqual(completed.returncode, 0, completed.stdout + completed.stderr)
        # 33 was never written and 34 is empty.
        for screen, expect in ((33, {"capture": True}), (34, {"capture": True}), (33, {})):
            with self.subTest(screen=screen, expect=expect):
                document.update(name=f"screens-{screen}-{len(expect)}", expect=expect)
                document["capture"]["menu_screens"] = [32, screen]
                completed, _ = self.run_scenario_again(document)
                self.assertEqual(completed.returncode, 1)
                self.assertIn(f"menu screen {screen} was not captured", completed.stdout)

    def test_incomplete_replay_fails_unless_explicitly_expected(self) -> None:
        (self.scenario_dir / "lap.jsonl").write_text("trace", encoding="utf-8")
        scenario = {"schema": 1, "name": "partial", "input": {"replay": "lap.jsonl"}}
        completed, _ = self.run_scenario(scenario, mode="incomplete")
        self.assertNotEqual(completed.returncode, 0)
        self.assertIn("replay_complete was False, expected True", completed.stdout)
        self.artifacts = self.root / "artifacts-explicit"
        scenario["expect"] = {"replay_complete": False}
        completed, _ = self.run_scenario(scenario, mode="partial")
        self.assertEqual(completed.returncode, 0, completed.stdout + completed.stderr)

    def test_missing_result_and_timeout_preserve_artifacts(self) -> None:
        scenario = {"schema": 1, "name": "missing", "max_vis": 20}
        completed, artifact = self.run_scenario(scenario, mode="missing")
        self.assertNotEqual(completed.returncode, 0)
        self.assertIn("native result is missing or invalid", completed.stdout)
        self.assertTrue((artifact / "stdout.log").is_file())
        self.artifacts = self.root / "artifacts-timeout"
        completed, artifact = self.run_scenario(
            {"schema": 1, "name": "timeout", "max_vis": 20}, mode="timeout", timeout=0.1
        )
        self.assertNotEqual(completed.returncode, 0)
        self.assertIn("timed out after 0.1s", completed.stdout)
        self.assertTrue(json.loads((artifact / "runner-result.json").read_text())["timed_out"])

    def test_schema_errors_are_reported_before_starting_game(self) -> None:
        state = self.scenario_dir / "state.lstate"
        state.write_bytes(b"state")
        scenario = {"schema": 1, "name": "ambiguous", "warp": 1, "state_load": "state"}
        path = self.scenario_dir / "bad.json"
        path.write_text(json.dumps(scenario), encoding="utf-8")
        completed = subprocess.run(
            [sys.executable, str(RUNNER), str(path), "--exe", str(self.fake)],
            cwd=self.root, capture_output=True, text=True, timeout=GENEROUS,
        )
        self.assertEqual(completed.returncode, 2)
        self.assertIn("alternative bootstraps", completed.stderr)

    def test_graphics_settings_seed_isolated_config(self) -> None:
        settings = {"rt_shadows": True, "rt_shadow_rays": 16, "rt_shadow_softness": 0.0,
                    "msaa_option": "None"}
        completed, artifact = self.run_scenario({"schema": 1, "name": "rt-on", "graphics": settings})
        self.assertEqual(completed.returncode, 0, completed.stdout + completed.stderr)
        seeded = json.loads((artifact / "graphics.json").read_text(encoding="utf-8"))
        self.assertEqual(seeded, settings)
        environment = json.loads((artifact / "harness-environment.json").read_text())
        self.assertNotIn("LAMBO_RT_CAPTURE_KEEP_MSAA", environment)

        captured = {"schema": 1, "name": "rt-msaa", "headless": False,
                    "graphics": {"rt_shadows": True, "msaa_option": "MSAA2X", "hpfb_option": "Auto"},
                    "diagnostics": {"rt_sun_probe": True, "rt_task_capture": True, "rt_render_capture": True}}
        _, msaa_artifact = self.run_scenario_again(captured)
        environment = json.loads((msaa_artifact / "harness-environment.json").read_text())
        self.assertEqual(environment["LAMBO_RT_CAPTURE_KEEP_MSAA"], "1")
        self.assertEqual(environment["LAMBO_RT_CAPTURE_KEEP_COLOR"], "1")

        for bad, message in (({"rt_shadows": 1}, "rt_shadows must be boolean"),
                             ({"rt_shadow_rays": 5}, "rt_shadow_rays must be 4, 8 or 16"),
                             ({"rt_shadow_softness": 6}, "rt_shadow_softness must be 0 through 5"),
                             ({"msaa_option": "MSAA3X"}, "msaa_option must be"),
                             ({"hpfb_option": "Maybe"}, "hpfb_option must be"),
                             ({"camera_dynamic_fov": True}, "camera_dynamic_fov must be int or float"),
                             ({"camera_extra_views": 1}, "camera_extra_views must be bool"),
                             ({"rear_view_mirror": True}, "rear_view_mirror must be str"),
                             ({"texture_pack": "x"}, "unsupported scenario graphics setting")):
            path = self.scenario_dir / "bad-graphics.json"
            path.write_text(json.dumps({"schema": 1, "name": "bad", "graphics": bad}), encoding="utf-8")
            rejected = subprocess.run([sys.executable, str(RUNNER), str(path), "--exe", str(self.fake)],
                                      cwd=self.root, capture_output=True, text=True, timeout=GENEROUS)
            self.assertEqual(rejected.returncode, 2, bad)
            self.assertIn(message, rejected.stderr)

    def test_a_tone_can_replace_a_song(self) -> None:
        completed, artifact = self.run_scenario({"schema": 1, "name": "tone", "music_tone": "circuit-2",
                                                 "developer_env": {"LAMBO_AUDIO_DUMP": "sound.wav"}})
        self.assertEqual(completed.returncode, 0, completed.stderr)
        with wave.open(str(artifact / "music" / "circuit-2.wav")) as file:
            self.assertEqual((file.getnchannels(), file.getframerate(), file.getnframes()), (2, 48000, 48000))
        for bad in ("circuit-7", "../menu", 1):
            path = self.scenario_dir / "bad.json"
            path.write_text(json.dumps({"schema": 1, "name": "bad", "music_tone": bad}), encoding="utf-8")
            with self.assertRaises(run_game_scenario.ScenarioError):
                run_game_scenario.load_scenario(path)

    def test_ghosts_are_given_to_the_game(self) -> None:
        (self.scenario_dir / "lap.ghost").write_bytes(b"LGHO")
        completed, artifact = self.run_scenario({"schema": 1, "name": "ghosts", "ghosts": ["lap.ghost"], "garage": {"version": 1}})
        self.assertEqual(completed.returncode, 0, completed.stderr)
        self.assertEqual((artifact / "user-config" / "LamborghiniRecomp" / "ghosts" / "lap.ghost").read_bytes(), b"LGHO")
        for bad in ("lap.ghost", ["gone.ghost"]):
            path = self.scenario_dir / "bad.json"
            path.write_text(json.dumps({"schema": 1, "name": "bad", "ghosts": bad}), encoding="utf-8")
            with self.assertRaises(run_game_scenario.ScenarioError, msg=str(bad)):
                run_game_scenario.load_scenario(path)

    def test_a_season_and_a_garage_are_given_to_the_game(self) -> None:
        season, garage = {"version": 1, "rounds": []}, {"version": 1, "cars": {}}
        completed, artifact = self.run_scenario({"schema": 1, "name": "season", "championship": season, "garage": garage})
        self.assertEqual(completed.returncode, 0, completed.stderr)
        environment = json.loads((artifact / "harness-environment.json").read_text())
        self.assertEqual(json.loads(Path(environment["LAMBO_CHAMPIONSHIP"]).read_text()), season)
        self.assertEqual(json.loads((artifact / "user-config" / "LamborghiniRecomp" / "garage.json").read_text()), garage)
        for bad in ({"championship": "x"}, {"garage": []}, {"championship": {}, "warp": "1:1:0:1"}):
            path = self.scenario_dir / "bad.json"
            path.write_text(json.dumps({"schema": 1, "name": "bad", **bad}), encoding="utf-8")
            with self.assertRaises(run_game_scenario.ScenarioError, msg=str(bad)):
                run_game_scenario.load_scenario(path)

    def test_developer_env_is_allowlisted(self) -> None:
        developer = {"LAMBO_RT_SHADOW_FAULT": "as", "LAMBO_TEST_RESIZE": "300:1280x720",
                     "LAMBO_RT_SHADOW_DEBUG": "2", "LAMBO_RT_SHADOW_CONTACT": "0.4",
                     "LAMBO_RT_SHADOW_CONTACT_DISTANCE": "1.2", "LAMBO_RT_SHADOW_SKY_DISTANCE": "40",
                     "LAMBO_RT_SHADOW_SKY_OPEN": "0.6", "LAMBO_RT_SHADOW_CACHE": "2",
                     "LAMBO_ENGINE_AUDIO": "1", "LAMBO_ENGINE_AUDIO_TRACE": "1",
                     "LAMBO_WDC_COURSE": "43", "LAMBO_CAMERA_ORBIT": "60:-10",
                     "LAMBO_CAMERA_VIEW": "2", "LAMBO_PHYSICS_RATE": "120",
                     "LAMBO_NATIVE_TICK_RATE": "60"}
        completed, artifact = self.run_scenario({"schema": 1, "name": "dev", "developer_env": developer})
        self.assertEqual(completed.returncode, 0, completed.stdout + completed.stderr)
        environment = json.loads((artifact / "harness-environment.json").read_text())
        for key, value in developer.items():
            self.assertEqual(environment[key], value)
        for bad, message in (({"LAMBO_HEADLESS": "0"}, "unsupported scenario developer variable"),
                             ({"LAMBO_RT_SHADOW_FAULT": 1}, "must be a string")):
            path = self.scenario_dir / "bad-dev.json"
            path.write_text(json.dumps({"schema": 1, "name": "bad", "developer_env": bad}), encoding="utf-8")
            rejected = subprocess.run([sys.executable, str(RUNNER), str(path), "--exe", str(self.fake)],
                                      cwd=self.root, capture_output=True, text=True, timeout=GENEROUS)
            self.assertEqual(rejected.returncode, 2, bad)
            self.assertIn(message, rejected.stderr)

    def test_warp_mode_accepts_player_race_modes_only(self) -> None:
        for mode in (0, 1, 2, 3):
            with self.subTest(mode=mode):
                completed, artifact = self.run_scenario_again({"schema": 1, "name": f"mode-{mode}", "warp": "1:1:0:1",
                                                               "warp_mode": mode})
                self.assertEqual(completed.returncode, 0, completed.stdout + completed.stderr)
                environment = json.loads((artifact / "harness-environment.json").read_text())
                self.assertEqual(environment["LAMBO_WARP_MODE"], str(mode))
        for bad in (4, -1, "1"):
            path = self.scenario_dir / "bad-mode.json"
            path.write_text(json.dumps({"schema": 1, "name": "bad", "warp": "1:1:0:1", "warp_mode": bad}),
                            encoding="utf-8")
            rejected = subprocess.run([sys.executable, str(RUNNER), str(path), "--exe", str(self.fake)],
                                      cwd=self.root, capture_output=True, text=True, timeout=GENEROUS)
            self.assertEqual(rejected.returncode, 2, bad)
            self.assertIn("scenario.warp_mode must be", rejected.stderr)

    def test_warp_accepts_car_index_range(self) -> None:
        completed, _ = self.run_scenario({"schema": 1, "name": "vehicle-23", "warp": "1:1:23:1"})
        self.assertEqual(completed.returncode, 0, completed.stdout + completed.stderr)
        self.assertIn("PASS vehicle-23", completed.stdout)

        path = self.scenario_dir / "unsupported-vehicle.json"
        path.write_text(json.dumps({"schema": 1, "name": "vehicle-24", "warp": "1:1:24:1"}), encoding="utf-8")
        rejected = subprocess.run([sys.executable, str(RUNNER), str(path), "--exe", str(self.fake)],
                                  cwd=self.root, capture_output=True, text=True, timeout=GENEROUS)
        self.assertEqual(rejected.returncode, 2)
        self.assertIn("car index must be in the valid range 0-23", rejected.stderr)

    def test_sun_probe_is_explicit_and_missing_output_fails(self) -> None:
        scenario = {"schema": 1, "name": "sun-probe", "headless": False,
                    "diagnostics": {"rt_sun_probe": True}, "expect": {"sun_probe": True}}
        completed, artifact = self.run_scenario(scenario)
        self.assertEqual(completed.returncode, 0, completed.stdout + completed.stderr)
        environment = json.loads((artifact / "harness-environment.json").read_text())
        self.assertEqual(environment["LAMBO_RT_SUN_PROBE"], "1")
        self.artifacts = self.root / "artifacts-missing-probe"
        completed, _ = self.run_scenario(scenario, mode="missing_probe")
        self.assertNotEqual(completed.returncode, 0)
        self.assertIn("sunlight provenance probe was False", completed.stdout)

    def test_sun_probe_schema_rejects_unsupported_diagnostics(self) -> None:
        for diagnostics, headless in (({"rt_sun_probe": "1"}, False),
                                      ({"rt_sun_probe": True}, True),
                                      ({"rt_sun_probe": True, "rt_task_capture": "1"}, False),
                                      ({"rt_task_capture": True}, False),
                                      ({"arbitrary_environment": True}, False)):
            with self.subTest(diagnostics=diagnostics, headless=headless):
                path = self.scenario_dir / "bad.json"
                path.write_text(json.dumps({"schema": 1, "headless": headless,
                                           "diagnostics": diagnostics}), encoding="utf-8")
                completed = subprocess.run([sys.executable, str(RUNNER), str(path),
                                            "--exe", str(self.fake)], cwd=self.root,
                                           capture_output=True, text=True, timeout=GENEROUS)
                self.assertEqual(completed.returncode, 2)

    def test_missing_task_capture_fails_even_with_probe_and_complete_replay(self) -> None:
        scenario = {"schema": 1, "name": "task-capture", "headless": False,
                    "diagnostics": {"rt_sun_probe": True, "rt_task_capture": True},
                    "expect": {"sun_probe": True, "rt_task_captures": [60]}}
        completed, artifact = self.run_scenario(scenario)
        self.assertNotEqual(completed.returncode, 0)
        self.assertIn("RT task 60 capture rejected", completed.stdout)
        environment = json.loads((artifact / "harness-environment.json").read_text())
        # The harness resolves its artifact paths, so compare resolved paths:
        # a Windows temp directory can be reached through a short 8.3 name.
        self.assertEqual(Path(environment["LAMBO_RT_CAPTURE_DIR"]).resolve(),
                         (artifact / "rt-tasks").resolve())

    def test_missing_render_capture_fails_even_with_native_success(self) -> None:
        scenario = {"schema": 1, "name": "render-capture", "headless": False,
                    "diagnostics": {"rt_sun_probe": True, "rt_task_capture": True, "rt_render_capture": True},
                    "expect": {"sun_probe": True, "rt_render_captures": [60]}}
        completed, artifact = self.run_scenario(scenario)
        self.assertNotEqual(completed.returncode, 0)
        self.assertIn("RT rendered task 60 capture rejected", completed.stdout)
        environment = json.loads((artifact / "harness-environment.json").read_text())
        # The harness resolves its artifact paths, so compare resolved paths:
        # a Windows temp directory can be reached through a short 8.3 name.
        self.assertEqual(Path(environment["LAMBO_RT_RENDER_CAPTURE_DIR"]).resolve(),
                         (artifact / "rt-render").resolve())

    def test_render_diagnostic_dependencies_fail_before_launch(self) -> None:
        for diagnostics, expect in (({"rt_render_capture": True}, {}),
                                    ({"rt_native_alpha_check": True}, {}),
                                    ({"rt_native_alpha_check": "1"}, {}),
                                    ({"rt_native_alpha_exact_pixels": True}, {}),
                                    ({"rt_native_alpha_exact_pixels": "1"}, {}),
                                    ({"rt_native_alpha_double_uv": True}, {}),
                                    ({"rt_native_alpha_double_uv": "1"}, {}),
                                    ({"rt_drop_overlay": True}, {}),
                                    ({"rt_owner_buffer": True}, {}),
                                    ({"rt_sun_probe": True}, {"rt_render_captures": [60]}),
                                    ({}, {"rt_render_captures": [True]})):
            with self.subTest(diagnostics=diagnostics, expect=expect):
                path = self.scenario_dir / "bad.json"
                path.write_text(json.dumps({"schema": 1, "headless": False,
                                           "diagnostics": diagnostics, "expect": expect}), encoding="utf-8")
                completed = subprocess.run([sys.executable, str(RUNNER), str(path), "--exe", str(self.fake)],
                                           cwd=self.root, capture_output=True, text=True, timeout=GENEROUS)
                self.assertEqual(completed.returncode, 2)

    def test_overlay_capture_requires_and_enables_owner_buffer(self) -> None:
        scenario = {"schema": 1, "name": "overlay-owner", "headless": False,
                    "diagnostics": {"rt_sun_probe": True, "rt_task_capture": True,
                                    "rt_render_capture": True, "rt_owner_buffer": True,
                                    "rt_drop_overlay": True},
                    "expect": {"sun_probe": True, "rt_render_captures": [60]}}
        completed, artifact = self.run_scenario(scenario)
        self.assertNotEqual(completed.returncode, 0)
        self.assertIn("RT rendered task 60 capture rejected", completed.stdout)
        environment = json.loads((artifact / "harness-environment.json").read_text())
        self.assertEqual(environment["LAMBO_RT_OWNER_BUFFER"], "1")

    def test_overlay_drop_without_owner_buffer_is_a_shadow_control(self) -> None:
        # The owner buffer forces standard colour and no MSAA, so a pinned
        # high-precision or MSAA unshadowed control omits it; the overlay
        # checker still requires owner maps for any ownership proof.
        scenario = {"schema": 1, "name": "overlay-control", "headless": False,
                    "graphics": {"hpfb_option": "On"},
                    "diagnostics": {"rt_sun_probe": True, "rt_task_capture": True,
                                    "rt_render_capture": True, "rt_drop_overlay": True}}
        _, artifact = self.run_scenario(scenario)
        environment = json.loads((artifact / "harness-environment.json").read_text())
        self.assertNotIn("LAMBO_RT_OWNER_BUFFER", environment)
        self.assertEqual(environment["LAMBO_RT_EVIDENCE_DROP_OVERLAY"], "1")
        self.assertEqual(environment["LAMBO_RT_CAPTURE_KEEP_COLOR"], "1")


if __name__ == "__main__":
    unittest.main()
