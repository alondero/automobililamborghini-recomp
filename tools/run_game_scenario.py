#!/usr/bin/env python3
"""Run one game scenario without a human or a focused window."""

from __future__ import annotations

import argparse
import copy
import json
import math
import os
import re
import shutil
import signal
import struct
import subprocess
import sys
import tempfile
import wave
from pathlib import Path
from typing import Any

from inspect_rt_task import CaptureError, TaskInspector
from check_rt_render_capture import inspect as inspect_render_capture


SCHEMA_VERSION = 1
DEFAULT_TIMEOUT_SECONDS = 90.0
DEFAULT_MAX_VIS = 3600
# Settings of graphics.json that any scenario may choose. The game limits the numbers.
GRAPHICS_VALUES: dict[str, tuple[type, ...]] = {
    "camera_dynamic_fov": (int, float), "camera_chase_dynamics": (bool,),
    "camera_shake_strength": (int, float), "camera_extra_views": (bool,), "rear_view_mirror": (str,),
    "res_option": (str,), "ar_option": (str,), "hr_option": (str,), "rr_option": (str,), "ds_option": (int,),
    "no_lod": (bool,), "no_lod_circuit": (list,), "draw_distance": (int, float), "fog_scale": (int, float),
    "widescreen_fog_match": (bool,), "widescreen_sky_match": (bool,), "hdr": (bool,),
    "camera_distance_scale": (int, float), "camera_height_scale": (int, float), "camera_fov_add": (int, float),
    "car_select_info": (bool,), "tire_display": (bool,), "remove_blue_hud_bar": (bool,),
    "skip_copyright_screen": (bool,),
    "car_reflections": (str,), "modern_vfx": (str,), "dynamic_resolution": (str,), "performance_overlay": (str,), "engine_sound": (str,),
    "hud_style": (str,), "custom_music": (str,), "environment_sounds": (str,), "tunnel_echo": (str,), "exhaust_pops": (str,),
    "quick_restart": (str,), "showroom": (str,),
    "ai_pace_mode": (str,), "ai_skill": (int,), "slipstream": (str,), "grid_order": (str,),
    "reverse_circuits": (str,), "mirrored": (str,), "time_trial_ghost": (str,), "race_replay": (str,),
    "main_volume": (int, float), "music_volume": (int, float), "engine_volume": (int, float), "environment_volume": (int, float),
    "weather": (str,), "rain_style": (str,), "rain_amount": (int, float), "rain_droplets": (bool,),
    **{f"weather_round_{number}": (str,) for number in range(1, 13)},
    "post_tonemap": (str,), "post_bloom": (str,), "post_motion_blur": (int, float), "post_vignette": (bool,),
}
# How a later picture may differ from an earlier one; tools/show_feature.py measures it.
FRAME_CHECKS = ("identical", "changed_at_least", "changed_at_most", "detail_at_least", "detail_at_most", "warmer_at_least",
                "brighter_at_least", "redder_at_least")
# Where the player's own music can play (docs/music.md).
MUSIC_PLACES = ("menu", "results", *(f"circuit-{number}" for number in range(1, 7)))
LOG_VALUE_CHECKS = ("max_at_least", "max_at_most", "min_at_least", "min_at_most", "last_at_least", "last_at_most")


class ScenarioError(ValueError):
    pass


def _dict(value: Any, name: str) -> dict[str, Any]:
    if not isinstance(value, dict):
        raise ScenarioError(f"{name} must be an object")
    return value


def _path(value: Any, name: str, base: Path) -> Path:
    if not isinstance(value, str) or not value.strip():
        raise ScenarioError(f"{name} must be a path string")
    path = Path(value).expanduser()
    if not path.is_absolute():
        path = base / path
    return path.resolve()


def _warp(value: Any) -> str:
    if isinstance(value, bool) or not isinstance(value, (str, int)):
        raise ScenarioError("scenario.warp must be circuit[:laps[:car[:players]]]")
    text = str(value).strip()
    parts = text.split(":")
    if not 1 <= len(parts) <= 4 or any(not part.isdigit() for part in parts):
        raise ScenarioError("scenario.warp must be circuit[:laps[:car[:players]]]")
    values = [int(part) for part in parts]
    values += [3, 0, 1][: 4 - len(values)]
    circuit, laps, car, players = values
    if not 1 <= circuit <= 6 or not 1 <= laps <= 30:
        raise ScenarioError("scenario.warp circuit must be 1-6 and laps must be 1-30")
    if not 0 <= car <= 23:
        raise ScenarioError("scenario.warp car index must be in the valid range 0-23")
    if not 1 <= players <= 4 or (players >= 3 and circuit > 3):
        raise ScenarioError("scenario.warp has an unsupported player/track combination")
    return text


def check_graphics_values(graphics: dict[str, Any], where: str) -> None:
    for key, kinds in GRAPHICS_VALUES.items():
        if key in graphics and type(graphics[key]) not in kinds:
            raise ScenarioError(f"{where}.{key} must be {' or '.join(kind.__name__ for kind in kinds)}")


def check_steps(steps: Any, comparisons: Any) -> None:
    """settings_steps change settings during a race; compare_frames checks the pictures (show_feature.py)."""
    if not isinstance(steps, list) or not isinstance(comparisons, list):
        raise ScenarioError("scenario.settings_steps and scenario.compare_frames must be lists")
    last = (8, 0)
    for step in steps:
        step = _dict(step, "scenario.settings_steps entry")
        values = _dict(step.get("set"), "scenario.settings_steps set")
        if not {"frame", "set"} <= set(step) <= {"frame", "set", "orbit", "hold_ms", "state"} or type(step["frame"]) is not int or type(step.get("state", 8)) is not int:
            raise ScenarioError("a settings step needs a frame number and set")
        here = (step.get("state", 8), step["frame"])
        if step["frame"] <= (last[1] if here[0] == last[0] else 0):
            raise ScenarioError("a settings step needs a rising frame number and set")
        if set(values) - set(GRAPHICS_VALUES):
            raise ScenarioError("unsupported setting in scenario.settings_steps")
        check_graphics_values(values, "scenario.settings_steps set")
        if not re.fullmatch(r"-?\d+:-?\d+", step.get("orbit", "0:0")):
            raise ScenarioError("a settings step's orbit needs yaw:pitch in whole degrees")
        hold = step.get("hold_ms", 0)
        if type(hold) is not int or not 0 <= hold <= 10000:
            raise ScenarioError("a settings step's hold_ms must be 0 through 10000")
        last = here
    for comparison in comparisons:
        comparison = _dict(comparison, "scenario.compare_frames entry")
        if set(comparison) - {"steps", "box", "second_box", *FRAME_CHECKS} or not set(comparison) & set(FRAME_CHECKS):
            raise ScenarioError(f"a frame comparison needs steps and one of: {', '.join(FRAME_CHECKS)}")
        pair = comparison.get("steps")
        if not isinstance(pair, list) or len(pair) != 2 or any(
                type(step) is not int or not 1 <= step <= len(steps) for step in pair):
            raise ScenarioError("a frame comparison needs two step numbers")


def check_log_values(values: Any) -> None:
    """Each entry reads one number per matching log line and limits those numbers."""
    if not isinstance(values, list):
        raise ScenarioError("scenario.expect.log_values must be a list")
    for value in values:
        value = _dict(value, "scenario.expect.log_values entry")
        try:
            groups = re.compile(value["pattern"]).groups
        except (KeyError, TypeError, re.error) as error:
            raise ScenarioError(f"log_values needs a regular expression in pattern: {error}") from error
        limits = {key: limit for key, limit in value.items() if key != "pattern"}
        if groups != 1:
            raise ScenarioError("a log_values pattern needs exactly one group, around the number")
        if not limits or set(limits) - set(LOG_VALUE_CHECKS) or any(type(n) not in (int, float) for n in limits.values()):
            raise ScenarioError(f"a log_values entry needs numbers for: {', '.join(LOG_VALUE_CHECKS)}")


def failed_log_values(values: list[dict[str, Any]], log: str) -> list[str]:
    failures = []
    for value in values:
        # float() also reads nan and inf, which no limit accepts.
        numbers = [float(match) for match in re.findall(value["pattern"], log)]
        if not numbers:
            failures.append(f"no log line matches {value['pattern']}")
            continue
        observed = {"max": max(numbers), "min": min(numbers), "last": numbers[-1]}
        for key in LOG_VALUE_CHECKS:
            if key not in value:
                continue
            name, sense = key.split("_at_")
            good = observed[name] >= value[key] if sense == "least" else observed[name] <= value[key]
            if not good or any(number != number for number in numbers):
                failures.append(f"{name} of {value['pattern']} was {observed[name]}, expected at {sense} {value[key]}")
    return failures


def load_scenario(path: Path) -> dict[str, Any]:
    try:
        scenario = _dict(json.loads(path.read_text(encoding="utf-8")), "scenario")
    except OSError as error:
        raise ScenarioError(f"cannot read scenario: {error}") from error
    except json.JSONDecodeError as error:
        raise ScenarioError(f"invalid scenario JSON: {error}") from error

    if scenario.get("schema") != SCHEMA_VERSION:
        raise ScenarioError(f"scenario.schema must be {SCHEMA_VERSION}")
    name = scenario.get("name", path.stem)
    if not isinstance(name, str) or not name.strip():
        raise ScenarioError("scenario.name must be a non-empty string")
    scenario["name"] = name.strip()
    if "warp" in scenario:
        scenario["warp"] = _warp(scenario["warp"])
    # Player race modes at 0x800CE6B4: 0 time trial, 1 menu Arcade, 2 single
    # race (the warp default), 3 unidentified. Mode 4 is attract.
    if "warp_mode" in scenario and (type(scenario["warp_mode"]) is not int or scenario["warp_mode"] not in range(4)):
        raise ScenarioError("scenario.warp_mode must be a player race mode 0-3 (0 time trial, 2 single race)")
    if "warp" in scenario and "state_load" in scenario:
        raise ScenarioError("scenario.warp and scenario.state_load are alternative bootstraps")

    if "state_load" in scenario:
        scenario["state_load"] = _path(scenario["state_load"], "scenario.state_load", path.parent)
        if not scenario["state_load"].is_file():
            raise ScenarioError(f"state-load file does not exist: {scenario['state_load']}")

    if "music_tone" in scenario and scenario["music_tone"] not in MUSIC_PLACES:
        raise ScenarioError(f"scenario.music_tone must be one of: {', '.join(MUSIC_PLACES)}")

    for key in ("championship", "garage"):
        if key in scenario:
            _dict(scenario[key], f"scenario.{key}")
    ghosts = scenario.setdefault("ghosts", [])
    if not isinstance(ghosts, list):
        raise ScenarioError("scenario.ghosts must be a list of files")
    scenario["ghosts"] = [_path(ghost, "scenario.ghosts", path.parent) for ghost in ghosts]
    for ghost in scenario["ghosts"]:
        if not ghost.is_file():
            raise ScenarioError(f"ghost file does not exist: {ghost}")
    if "warp" in scenario and "championship" in scenario:
        raise ScenarioError("scenario.warp and scenario.championship both choose the race")

    inputs = _dict(scenario.setdefault("input", {}), "scenario.input")
    if "replay" in inputs:
        inputs["replay"] = _path(inputs["replay"], "scenario.input.replay", path.parent)
        if not inputs["replay"].is_file():
            raise ScenarioError(f"replay file does not exist: {inputs['replay']}")
    if any(key in inputs for key in ("start_state", "start_delay", "exit_on_end")) and "replay" not in inputs:
        raise ScenarioError("scenario.input start/exit fields require scenario.input.replay")

    capture = scenario.get("capture")
    if capture is not None:
        capture = _dict(capture, "scenario.capture")
        value = capture.get("path")
        if not isinstance(value, str) or not value.strip():
            raise ScenarioError("scenario.capture.path must be a relative path")
        capture_path = Path(value)
        if capture_path.is_absolute() or ".." in capture_path.parts:
            raise ScenarioError("scenario.capture.path must stay inside the run artifact")
        screens = capture.get("menu_screens", [])
        if not isinstance(screens, list) or any(type(screen) is not int for screen in screens):
            raise ScenarioError("scenario.capture.menu_screens must list menu screen ids")
        scenario["capture"] = capture

    scenario["expect"] = _dict(scenario.get("expect", {}), "scenario.expect")
    graphics = _dict(scenario.get("graphics", {}), "scenario.graphics")
    if set(graphics) - {"rt_shadows", "rt_shadow_rays", "rt_shadow_softness", "msaa_option",
                         "hpfb_option", *GRAPHICS_VALUES}:
        raise ScenarioError("unsupported scenario graphics setting")
    check_graphics_values(graphics, "scenario.graphics")
    check_steps(scenario.get("settings_steps", []), scenario.get("compare_frames", []))
    if "rt_shadows" in graphics and type(graphics["rt_shadows"]) is not bool:
        raise ScenarioError("scenario.graphics.rt_shadows must be boolean")
    if "rt_shadow_rays" in graphics and graphics["rt_shadow_rays"] not in (4, 8, 16):
        raise ScenarioError("scenario.graphics.rt_shadow_rays must be 4, 8 or 16")
    softness = graphics.get("rt_shadow_softness", 0)
    if type(softness) not in (int, float) or not 0 <= softness <= 5:
        raise ScenarioError("scenario.graphics.rt_shadow_softness must be 0 through 5 degrees")
    if graphics.get("msaa_option", "None") not in ("None", "MSAA2X", "MSAA4X", "MSAA8X"):
        raise ScenarioError("scenario.graphics.msaa_option must be None, MSAA2X, MSAA4X or MSAA8X")
    if graphics.get("hpfb_option", "Auto") not in ("Auto", "On", "Off"):
        raise ScenarioError("scenario.graphics.hpfb_option must be Auto, On or Off")
    scenario["graphics"] = graphics
    developer = _dict(scenario.get("developer_env", {}), "scenario.developer_env")
    if set(developer) - {"LAMBO_RACE_CARS", "LAMBO_RT_SHADOW_FAULT", "LAMBO_TEST_RESIZE", "LAMBO_RT_SHADOW_DEBUG",
                         "LAMBO_RT_SHADOW_CONTACT", "LAMBO_RT_SHADOW_CONTACT_DISTANCE",
                         "LAMBO_RT_SHADOW_SKY_DISTANCE", "LAMBO_RT_SHADOW_SKY_OPEN", "LAMBO_RT_SHADOW_CACHE",
                         "LAMBO_UI_ACCEPTANCE", "LAMBO_LAUNCHER",
                         "LAMBO_ENGINE_AUDIO", "LAMBO_ENGINE_AUDIO_TRACE", "LAMBO_AUDIO_DUMP", "LAMBO_QUICK_RESTART_AT", "LAMBO_WDC_COURSE",
                         "LAMBO_WEATHER_TIME", "LAMBO_CAMERA_ORBIT", "LAMBO_CAMERA_VIEW", "LAMBO_PHYSICS_RATE",
                         "LAMBO_NATIVE_TICK_RATE",
                         "LAMBO_CAM_TRACE", "LAMBO_CAR_TRACE", "LAMBO_AUTOPILOT"}:
        raise ScenarioError("unsupported scenario developer variable")
    if any(type(value) is not str for value in developer.values()):
        raise ScenarioError("scenario.developer_env values must be a string")
    scenario["developer_env"] = developer
    if developer.get("LAMBO_UI_ACCEPTANCE") not in (None, "quit", "reset", "quick-race", "pages"):
        raise ScenarioError("LAMBO_UI_ACCEPTANCE must be quit, reset, quick-race or pages")
    if developer.get("LAMBO_UI_ACCEPTANCE") and scenario.get("headless", True):
        raise ScenarioError("UI acceptance needs a windowed RT64 consumer")
    logs = scenario["expect"].get("log_contains", [])
    if not isinstance(logs, list) or any(not isinstance(value, str) or not value for value in logs):
        raise ScenarioError("scenario.expect.log_contains must be a list of nonempty strings")
    check_log_values(scenario["expect"].get("log_values", []))
    diagnostics = _dict(scenario.get("diagnostics", {}), "scenario.diagnostics")
    if set(diagnostics) - {"rt_sun_probe", "rt_task_capture", "rt_render_capture", "rt_drop_overlay", "rt_owner_buffer",
                           "rt_native_alpha_check", "rt_native_alpha_exact_pixels", "rt_native_alpha_double_uv"}:
        raise ScenarioError("unsupported scenario diagnostic")
    for key in ("rt_render_capture", "rt_drop_overlay", "rt_owner_buffer", "rt_native_alpha_check", "rt_native_alpha_exact_pixels", "rt_native_alpha_double_uv"):
        if key in diagnostics and type(diagnostics[key]) is not bool:
            raise ScenarioError(f"scenario.diagnostics.{key} must be boolean")
    if diagnostics.get("rt_render_capture") and not diagnostics.get("rt_task_capture"):
        raise ScenarioError("rt_render_capture requires rt_task_capture")
    if diagnostics.get("rt_drop_overlay") and not diagnostics.get("rt_render_capture"):
        raise ScenarioError("rt_drop_overlay requires rt_render_capture")
    if diagnostics.get("rt_owner_buffer") and not diagnostics.get("rt_render_capture"):
        raise ScenarioError("rt_owner_buffer requires rt_render_capture")
    if diagnostics.get("rt_native_alpha_check") and not diagnostics.get("rt_render_capture"):
        raise ScenarioError("rt_native_alpha_check requires rt_render_capture")
    if diagnostics.get("rt_native_alpha_exact_pixels") and not diagnostics.get("rt_native_alpha_check"):
        raise ScenarioError("rt_native_alpha_exact_pixels requires rt_native_alpha_check")
    if diagnostics.get("rt_native_alpha_double_uv") and not diagnostics.get("rt_native_alpha_exact_pixels"):
        raise ScenarioError("rt_native_alpha_double_uv requires rt_native_alpha_exact_pixels")
    if "rt_sun_probe" in diagnostics and not isinstance(diagnostics["rt_sun_probe"], bool):
        raise ScenarioError("scenario.diagnostics.rt_sun_probe must be boolean")
    if diagnostics.get("rt_sun_probe") and scenario.get("headless", True):
        raise ScenarioError("rt_sun_probe needs a windowed RT64 consumer")
    if "rt_task_capture" in diagnostics and not isinstance(diagnostics["rt_task_capture"], bool):
        raise ScenarioError("scenario.diagnostics.rt_task_capture must be boolean")
    if diagnostics.get("rt_task_capture") and not diagnostics.get("rt_sun_probe"):
        raise ScenarioError("rt_task_capture requires rt_sun_probe")
    if "sun_probe" in scenario["expect"] and not isinstance(scenario["expect"]["sun_probe"], bool):
        raise ScenarioError("scenario.expect.sun_probe must be boolean")
    for key, diagnostic in (("rt_task_captures", "rt_task_capture"), ("rt_render_captures", "rt_render_capture")):
        if key in scenario["expect"]:
            captures = scenario["expect"][key]
            if not isinstance(captures, list) or not captures or any(type(n) is not int or n <= 0 for n in captures):
                raise ScenarioError(f"scenario.expect.{key} must be a nonempty list of positive task sequences")
            if not diagnostics.get(diagnostic):
                raise ScenarioError(f"{key} requires {diagnostic}")
    scenario["diagnostics"] = diagnostics
    return scenario


def find_executable(override: str | None, repository: Path) -> Path:
    if override:
        candidate = Path(override).expanduser()
        if not candidate.is_absolute():
            candidate = Path.cwd() / candidate
        candidate = candidate.resolve()
        if candidate.is_file():
            return candidate
        raise ScenarioError(f"executable does not exist: {candidate}")
    names = ("lamborghini_modern.exe", "lamborghini_modern") if os.name == "nt" else (
        "lamborghini_modern", "lamborghini_modern.exe"
    )
    for root in (repository / "build", *sorted(repository.glob("build-*"))):
        for name in names:
            candidate = root / name
            if candidate.is_file():
                return candidate.resolve()
    for name in names:
        found = shutil.which(name)
        if found:
            return Path(found).resolve()
    raise ScenarioError("could not find lamborghini_modern; pass --exe PATH")


def create_artifacts(root: Path, name: str) -> Path:
    root.mkdir(parents=True, exist_ok=True)
    slug = "".join(ch if ch.isalnum() or ch in "._-" else "-" for ch in name).strip("-.")
    return Path(tempfile.mkdtemp(prefix=(slug or "scenario") + "-", dir=root)).resolve()


def stage_fixtures(scenario: dict[str, Any], artifact: Path) -> dict[str, Any]:
    runtime = copy.deepcopy(scenario)
    fixture_root = artifact / "fixtures"
    fixture_root.mkdir()
    fixtures: list[dict[str, Any]] = []

    def stage(source: Path, role: str) -> str:
        destination = fixture_root / (role + "".join(source.suffixes))
        shutil.copy2(source, destination)
        fixtures.append({"role": role, "file": destination.name, "bytes": destination.stat().st_size})
        return str(destination.resolve())

    if "state_load" in scenario:
        runtime["state_load"] = stage(scenario["state_load"], "state-load")
    if "replay" in scenario["input"]:
        runtime["input"]["replay"] = stage(scenario["input"]["replay"], "input-replay")
    # Seeds only allowlisted keys; the game merges its defaults over them.
    if "championship" in scenario:
        # A season whose rounds start by themselves; it has the form of the player's championship.json.
        (fixture_root / "season.json").write_text(json.dumps(scenario["championship"], indent=2) + "\n", encoding="utf-8")
    if "garage" in scenario:
        settings = artifact / "user-config" / "LamborghiniRecomp"
        settings.mkdir(parents=True, exist_ok=True)
        (settings / "garage.json").write_text(json.dumps(scenario["garage"], indent=2) + "\n", encoding="utf-8")
    for ghost in scenario["ghosts"]:
        # The player's own laps of Time Trial, as the game would have saved them.
        folder = artifact / "user-config" / "LamborghiniRecomp" / "ghosts"
        folder.mkdir(parents=True, exist_ok=True)
        shutil.copy2(ghost, folder / ghost.name)
    if scenario["graphics"]:
        (artifact / "graphics.json").write_text(json.dumps(scenario["graphics"], indent=4) + "\n",
                                                encoding="utf-8")
    if "music_tone" in scenario:
        (artifact / "music").mkdir()
        write_tone(artifact / "music" / f"{scenario['music_tone']}.wav")
    (artifact / "fixtures.json").write_text(
        json.dumps({"schema": SCHEMA_VERSION, "fixtures": fixtures}, indent=2) + "\n",
        encoding="utf-8",
    )
    return runtime


def write_tone(path: Path, rate: int = 48000) -> None:
    """One second of 440 Hz, which loops without a step."""
    samples = b"".join(struct.pack("<hh", *[round(8000 * math.sin(math.tau * 440 * index / rate))] * 2) for index in range(rate))
    with wave.open(str(path), "wb") as file:
        file.setparams((2, 2, rate, rate, "NONE", ""))
        file.writeframes(samples)


def build_environment(scenario: dict[str, Any], runtime: dict[str, Any], artifact: Path) -> dict[str, str]:
    environment = {
        key: value
        for key, value in os.environ.items()
        if not key.startswith("LAMBO_") or key == "LAMBO_ASSET_DIR"
    }
    environment.update({
        "LAMBO_HEADLESS": "1" if scenario.get("headless", True) else "0",
        "LAMBO_GRAPHICS_CONFIG": str(artifact / "graphics.json"),
        "LAMBO_CONTROLLER_PAK_FILE": str(artifact / "controller.mpk"),
        "LAMBO_HARNESS_RESULT": str(artifact / "harness-result.json"),
        "LAMBO_MODERN_MAX_VIS": str(scenario.get("max_vis", DEFAULT_MAX_VIS)),
        # Shared frontend profiles/general settings must be isolated too, not
        # just graphics and Pak files. Never overwrite a developer's controls.
        "LOCALAPPDATA": str(artifact / "user-config"),
        "XDG_CONFIG_HOME": str(artifact / "user-config"),
    })
    environment.update(scenario.get("developer_env", {}))
    if "LAMBO_AUDIO_DUMP" in environment:
        environment["LAMBO_AUDIO_DUMP"] = str(artifact / Path(environment["LAMBO_AUDIO_DUMP"]).name)
    if "championship" in scenario:
        environment["LAMBO_CHAMPIONSHIP"] = str(artifact / "fixtures" / "season.json")
    if scenario.get("settings_steps"):
        environment["LAMBO_SETTINGS_STEPS"] = json.dumps(scenario["settings_steps"])
    if "warp" in runtime:
        environment["LAMBO_WARP"] = runtime["warp"]
    if "warp_mode" in runtime:
        environment["LAMBO_WARP_MODE"] = str(runtime["warp_mode"])
    if "state_load" in runtime:
        environment["LAMBO_STATE_LOAD"] = runtime["state_load"]
    if runtime.get("diagnostics", {}).get("rt_sun_probe"):
        environment["LAMBO_RT_SUN_PROBE"] = "1"
    if runtime.get("diagnostics", {}).get("rt_task_capture"):
        runtime["diagnostics"]["task_capture_path"] = str(artifact / "rt-tasks")
        environment["LAMBO_RT_CAPTURE_DIR"] = runtime["diagnostics"]["task_capture_path"]
    if runtime.get("diagnostics", {}).get("rt_render_capture"):
        runtime["diagnostics"]["render_capture_path"] = str(artifact / "rt-render")
        environment["LAMBO_RT_RENDER_CAPTURE_DIR"] = str(artifact / "rt-render")
        if "msaa_option" in scenario.get("graphics", {}):
            environment["LAMBO_RT_CAPTURE_KEEP_MSAA"] = "1"
        if "hpfb_option" in scenario.get("graphics", {}):
            environment["LAMBO_RT_CAPTURE_KEEP_COLOR"] = "1"
        if runtime["diagnostics"].get("rt_owner_buffer"):
            environment["LAMBO_RT_OWNER_BUFFER"] = "1"
        if runtime["diagnostics"].get("rt_drop_overlay"):
            environment["LAMBO_RT_EVIDENCE_DROP_OVERLAY"] = "1"
        if runtime["diagnostics"].get("rt_native_alpha_check"):
            environment["LAMBO_RT_NATIVE_ALPHA_CHECK"] = "1"
        if runtime["diagnostics"].get("rt_native_alpha_exact_pixels"):
            environment["LAMBO_RT_NATIVE_ALPHA_EXACT_PIXELS"] = "1"
        if runtime["diagnostics"].get("rt_native_alpha_double_uv"):
            environment["LAMBO_RT_NATIVE_ALPHA_DOUBLE_UV"] = "1"

    inputs = runtime["input"]
    if "replay" in inputs:
        environment["LAMBO_INPUT_REPLAY"] = inputs["replay"]
        environment["LAMBO_INPUT_EXIT_ON_END"] = "1" if inputs.get("exit_on_end", True) else "0"
        if "start_state" in inputs:
            environment["LAMBO_INPUT_START_STATE"] = str(inputs["start_state"])
        if "start_delay" in inputs:
            environment["LAMBO_INPUT_START_DELAY"] = str(inputs["start_delay"])

    capture = runtime.get("capture")
    if capture:
        capture_path = Path(capture["path"])
        run_path = (artifact / "capture" / capture_path).resolve()
        run_path.parent.mkdir(parents=True, exist_ok=True)
        capture["run_path"] = str(run_path)
        environment["LAMBO_DL_RENDER_OUT"] = str(run_path)
        if "state" in capture:
            environment["LAMBO_DL_RENDER_STATE"] = str(capture["state"])
        if "every" in capture:
            environment["LAMBO_DL_RENDER_EVERY"] = str(capture["every"])
        if capture.get("menu_screens"):
            environment["LAMBO_DL_RENDER_SCREENS"] = "1"
    return environment


def command_for(executable: Path) -> list[str]:
    return ([sys.executable, str(executable), "--console", "--verbose"]
            if executable.suffix.lower() in {".py", ".pyw"}
            else [str(executable), "--console", "--verbose"])


game_process: int | None = None  # the game that run_process is waiting for


def run_process(command: list[str], environment: dict[str, str], cwd: Path,
                timeout: float) -> tuple[int | None, str, str, bool]:
    global game_process
    process = subprocess.Popen(
        command, cwd=cwd, env=environment, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
        text=True, encoding="utf-8", errors="replace", start_new_session=os.name != "nt"
    )
    game_process = process.pid
    try:
        stdout, stderr = process.communicate(timeout=timeout)
        return process.returncode, stdout, stderr, False
    except subprocess.TimeoutExpired:
        if os.name == "nt":
            subprocess.run(["taskkill", "/PID", str(process.pid), "/T", "/F"],
                           stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, check=False)
        else:
            try:
                os.killpg(process.pid, signal.SIGKILL)
            except ProcessLookupError:
                pass
        stdout, stderr = process.communicate()
        return process.returncode, stdout, stderr, True
    finally:
        game_process = None


def load_native_result(path: Path) -> dict[str, Any]:
    try:
        result = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as error:
        raise ScenarioError(f"native result is missing or invalid: {error}") from error
    result = _dict(result, "native result")
    if result.get("schema") != SCHEMA_VERSION:
        raise ScenarioError(f"native result.schema must be {SCHEMA_VERSION}")
    return result


def evaluate(scenario: dict[str, Any], result: dict[str, Any], returncode: int | None,
             stderr: str = "") -> list[str]:
    failures: list[str] = []
    for expected in scenario["expect"].get("log_contains", []):
        if expected not in stderr:
            failures.append(f"missing log evidence: {expected}")
    failures += failed_log_values(scenario["expect"].get("log_values", []), stderr)
    if returncode != 0:
        failures.append(f"process exited {returncode}")
    if result.get("exit_code") != returncode:
        failures.append(f"native exit_code {result.get('exit_code')} != process exit {returncode}")
    if result.get("outcome") not in {"ok", "pass", "passed", "success", "completed"}:
        failures.append(f"native outcome {result.get('outcome')!r}: {result.get('reason')}")

    replay = _dict(result.get("replay", {}), "native result.replay")
    input_config = scenario["input"]
    replay_requested = "replay" in input_config
    if bool(replay.get("configured")) != replay_requested:
        failures.append("native replay configuration does not match scenario")
    if replay_requested:
        if replay.get("failed"):
            failures.append("native replay reported failure")
        if not replay.get("active"):
            failures.append("native replay never became active")
        if replay.get("frames_consumed", 0) == 0:
            failures.append("native replay did not consume any frames")
        if replay.get("guest_frames_verified") != replay.get("frames_consumed"):
            failures.append("guest input verification did not cover every consumed frame")
        expected_complete = scenario["expect"].get("replay_complete", True)
        if bool(replay.get("complete")) != expected_complete:
            failures.append(f"replay_complete was {replay.get('complete')}, expected {expected_complete}")
        if expected_complete and replay.get("frames_consumed") != replay.get("total_frames"):
            failures.append("replay completed before consuming the full trace")

    warp = _dict(result.get("warp", {}), "native result.warp")
    if bool(warp.get("requested")) != ("warp" in scenario):
        failures.append("native warp configuration does not match scenario")
    if "warp" in scenario:
        expected = [int(part) for part in scenario["warp"].split(":")]
        expected += [3, 0, 1][: 4 - len(expected)]
        for key, value in zip(("circuit", "laps", "car", "players"), expected):
            if warp.get(key) != value:
                failures.append(f"warp {key} {warp.get(key)} != requested {value}")
        if not warp.get("applied") or warp.get("failed"):
            failures.append("native warp was not applied cleanly")
        if result.get("loaded_circuit") != expected[0]:
            failures.append(f"loaded_circuit {result.get('loaded_circuit')} != requested {expected[0]}")

    if "state_load" in scenario:
        state_load = _dict(result.get("state_load", {}), "native result.state_load")
        if not state_load.get("applied") or state_load.get("failed"):
            failures.append("native state load was not applied cleanly")

    expected = scenario["expect"]
    if "sun_probe" in expected:
        observed = any("[rt-sun]" in line and "physical_sun=unproved" in line
                       for line in stderr.splitlines())
        if observed != expected["sun_probe"]:
            failures.append(f"sunlight provenance probe was {observed}, expected {expected['sun_probe']}")
    if "presentation_mode" in expected:
        marker = "presentation=" + expected["presentation_mode"]
        if not any("first send_dl:" in line and marker in line for line in stderr.splitlines()):
            failures.append(f"first game display list did not use {expected['presentation_mode']} presentation")
    if "max_state_at_least" in expected and result.get("max_state", 0) < expected["max_state_at_least"]:
        failures.append(f"max_state {result.get('max_state')} < {expected['max_state_at_least']}")
    if "min_swaps" in expected and result.get("swaps", 0) < expected["min_swaps"]:
        failures.append(f"swaps {result.get('swaps')} < {expected['min_swaps']}")
    if "min_abs_player_speed" in expected and result.get("max_abs_player_speed", 0) < expected["min_abs_player_speed"]:
        failures.append(
            f"max_abs_player_speed {result.get('max_abs_player_speed')} < {expected['min_abs_player_speed']}"
        )
    if expected.get("capture"):
        capture = scenario.get("capture", {})
        path = Path(capture.get("run_path", ""))
        if not path.is_file() or path.stat().st_size == 0:
            failures.append(f"capture was not written: {path}")
    # Asking for a screen is enough to require it, with or without expect.capture.
    capture = scenario.get("capture", {})
    for screen in capture.get("menu_screens", []):
        path = Path(f"{capture['run_path']}.screen{screen}.bmp")
        if not path.is_file() or path.stat().st_size == 0:
            failures.append(f"menu screen {screen} was not captured")
    for sequence in expected.get("rt_task_captures", []):
        capture = Path(scenario["diagnostics"]["task_capture_path"]) / f"task-{sequence}.json"
        try:
            metadata = json.loads(capture.read_text(encoding="utf-8"))
            if metadata["sequence"] != sequence:
                raise CaptureError("task sequence differs from filename")
            TaskInspector(capture.with_suffix(".bin").read_bytes(), metadata).inspect()
        except (CaptureError, OSError, ValueError, KeyError, TypeError) as error:
            failures.append(f"RT task {sequence} capture rejected: {error}")
    for sequence in expected.get("rt_render_captures", []):
        try:
            directory = Path(scenario["diagnostics"]["render_capture_path"]).parent
            inspect_render_capture(directory, sequence,
                                   require_overlay=bool(scenario["diagnostics"].get("rt_drop_overlay")))
        except (CaptureError, OSError, ValueError, KeyError, TypeError, IndexError) as error:
            failures.append(f"RT rendered task {sequence} capture rejected: {error}")
    return failures


def write_artifacts(artifact: Path, original: Path, runtime: dict[str, Any],
                    environment: dict[str, str], stdout: str, stderr: str) -> None:
    (artifact / "stdout.log").write_text(stdout, encoding="utf-8")
    (artifact / "stderr.log").write_text(stderr, encoding="utf-8")
    shutil.copy2(original, artifact / "scenario.json")
    (artifact / "scenario-resolved.json").write_text(
        json.dumps(runtime, indent=2, default=str) + "\n", encoding="utf-8"
    )
    selected = {key: environment[key] for key in sorted(environment) if key.startswith("LAMBO_")}
    (artifact / "harness-environment.json").write_text(
        json.dumps(selected, indent=2) + "\n", encoding="utf-8"
    )


def write_runner_result(artifact: Path, scenario: str, executable: Path,
                        returncode: int | None, timed_out: bool,
                        failures: list[str], native: dict[str, Any] | None) -> None:
    (artifact / "runner-result.json").write_text(json.dumps({
        "schema": SCHEMA_VERSION, "outcome": "failed" if failures else "passed",
        "scenario": scenario, "executable": str(executable),
        "process_exit_code": returncode, "timed_out": timed_out,
        "failures": failures, "native_result": native,
    }, indent=2) + "\n", encoding="utf-8")


def parse_arguments(argv: list[str] | None = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("scenario", type=Path)
    parser.add_argument("--exe", help="path to lamborghini_modern (or a .py test double)")
    parser.add_argument("--artifacts-dir", type=Path)
    parser.add_argument("--timeout", type=float)
    return parser.parse_args(argv)


def main(argv: list[str] | None = None) -> int:
    args = parse_arguments(argv)
    repository = Path(__file__).resolve().parents[1]
    scenario_path = args.scenario.expanduser().resolve()
    try:
        scenario = load_scenario(scenario_path)
        executable = find_executable(args.exe, repository)
        root = (args.artifacts_dir.expanduser().resolve()
                if args.artifacts_dir else repository / "artifacts" / "game-scenarios")
        artifact = create_artifacts(root, scenario["name"])
        runtime = stage_fixtures(scenario, artifact)
        environment = build_environment(scenario, runtime, artifact)
    except (OSError, ScenarioError) as error:
        print(f"ERROR: {error}", file=sys.stderr)
        return 2

    timeout = args.timeout or float(scenario.get("timeout_seconds", DEFAULT_TIMEOUT_SECONDS))
    try:
        returncode, stdout, stderr, timed_out = run_process(
            command_for(executable), environment, repository, timeout
        )
    except OSError as error:
        returncode, stdout, stderr, timed_out = None, "", str(error), False
    try:
        write_artifacts(artifact, scenario_path, runtime, environment, stdout, stderr)
    except OSError as error:
        print(f"FAIL {scenario['name']}: could not preserve artifacts: {error}")
        return 1

    failures = [f"timed out after {timeout:g}s"] if timed_out else []
    native: dict[str, Any] | None = None
    try:
        native = load_native_result(artifact / "harness-result.json")
    except ScenarioError as error:
        failures.append(str(error))
    if native is not None:
        failures.extend(evaluate(runtime, native, returncode, stderr))
    try:
        write_runner_result(artifact, scenario["name"], executable, returncode,
                            timed_out, failures, native)
    except OSError as error:
        print(f"FAIL {scenario['name']}: could not write runner result: {error}")
        return 1

    if failures:
        print(f"FAIL {scenario['name']}: {'; '.join(failures)} (artifacts={artifact})")
        return 1
    replay = native["replay"]
    print(f"PASS {scenario['name']}: vis={native['vis']} swaps={native['swaps']} "
          f"max_state={native['max_state']} "
          f"replay={replay['frames_consumed']}/{replay['total_frames']} "
          f"(artifacts={artifact})")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
