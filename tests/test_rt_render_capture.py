from __future__ import annotations

import copy
import math
from pathlib import Path
import struct
import shutil
import subprocess
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from check_rt_overlay_capture import filter_taps, inside
from check_rt_render_capture import (area, belongs_to_physical_car, blender_reads_fog, non_caster_reason, opaque_coverage, procedural_world_object, receiver_material, validate_overlay_count,
                                     world_cutout_reason, artistic_car_glass, trail_decal_reason,
                                     screen_face, topology, uncovered_area, validate_draw_metadata, validate_pair,
                                     validate_shadow_admission, validate_generated_material_inputs)
from inspect_rt_task import CaptureError


def material() -> dict:
    return {"alpha_compare": 0, "coverage_times_alpha": False, "alpha_blend": False,
            "force_blend": False, "z_compare": True, "z_update": True, "z_mode": 0, "z_source": 0,
            "other_lo": 0xC8112230, "other_hi": 0x18ACFF, "combine_w0": 0xFC26A004,
            "combine_w1": 0x1FFC93F8, "standard_fog": True, "fog_rgba": [.2, .3, .4, 1]}


class GeneratedMaterialInputsTests(unittest.TestCase):
    def setUp(self):
        m = dict(material(), tile_start=1, tile_count=1)
        self.render = {"native": {"sequence": 60}, "world_indices": [0],
                       "generated_uv_bytes": 8,
                       "generated_uv_layout": "float2,RSPProcessCS,presented",
                       "calls": [{"call": 7, "first": 12, "material": m,
                                  "shader_other_lo": m["other_lo"], "shader_other_hi": m["other_hi"],
                                  "shader_flags": 0}],
                       "raster": [{"call": 7, "draw_index": 2, "indexed": True,
                                   "native_indices": {"instance_index": 7, "face_start": 12,
                                                      "tile_start": 1, "tile_count": 1,
                                                      "highlight_color": 0}}]}
        self.uv = struct.pack("<2f", .25, .5)
        self.buffers = {"render-params": bytes(7 * 20) + struct.pack("<5I", m["combine_w0"] & 0xFFFFFF,
                        m["combine_w1"], m["other_lo"], m["other_hi"], 0),
                        "rdp-tiles": bytes(2 * 64), "gpu-tiles": bytes(2 * 52)}
        self.render["native_material_buffers"] = [
            {"name": name, "count": len(data) // stride, "stride": stride,
             "bytes": len(data), "file": f"task-60-{name}.bin"}
            for (name, data), stride in zip(self.buffers.items(), (20, 64, 52))]

    def test_selected_render_index_and_instance_index_stay_distinct(self):
        proof = validate_generated_material_inputs(self.render, self.uv, self.buffers)
        self.assertEqual(proof["raster_bindings"], 1)
        self.assertFalse(proof["alpha_admitted"])
        self.render["raster"][0]["native_indices"]["instance_index"] = 2
        with self.assertRaises(CaptureError):
            validate_generated_material_inputs(self.render, self.uv, self.buffers)

    def test_wrong_uploaded_shader_and_tile_ranges_are_rejected(self):
        for change in ("params", "tile_range", "face_start", "instance", "missing_identity"):
            with self.subTest(change=change):
                render, buffers = copy.deepcopy(self.render), dict(self.buffers)
                identity = render["raster"][0]["native_indices"]
                if change == "params":
                    buffers["render-params"] = bytes(8 * 20)
                elif change == "tile_range":
                    identity["tile_count"] = 2
                    render["calls"][0]["material"]["tile_count"] = 2
                elif change == "face_start":
                    identity["face_start"] = 13
                elif change == "instance":
                    identity["instance_index"] = -1
                else:
                    render["raster"][0].pop("native_indices")
                with self.assertRaises(CaptureError):
                    validate_generated_material_inputs(render, self.uv, buffers)

    def test_raw_vertex_draw_has_no_native_face_extent(self):
        draw = self.render["raster"][0]
        draw["indexed"] = False
        draw["native_indices"]["face_start"] = 0
        validate_generated_material_inputs(self.render, self.uv, self.buffers)
        draw["native_indices"]["face_start"] = 12
        with self.assertRaises(CaptureError):
            validate_generated_material_inputs(self.render, self.uv, self.buffers)

    def test_incomplete_extents_and_nonfinite_generated_uv_are_rejected(self):
        for change in ("short", "missing", "duplicate", "filename", "count", "layout", "nan"):
            with self.subTest(change=change):
                render, buffers, uv = copy.deepcopy(self.render), dict(self.buffers), self.uv
                records = render["native_material_buffers"]
                if change == "short":
                    buffers["gpu-tiles"] = buffers["gpu-tiles"][:-1]
                elif change == "missing":
                    records.pop()
                elif change == "duplicate":
                    records[2] = records[1]
                elif change == "filename":
                    records[0]["file"] = "../task-60-render-params.bin"
                elif change == "count":
                    records[0]["count"] = -1
                elif change == "layout":
                    render["generated_uv_layout"] = "guest"
                else:
                    uv = struct.pack("<2f", math.nan, 0)
                with self.assertRaises(CaptureError):
                    validate_generated_material_inputs(render, uv, buffers)


class MaterialTests(unittest.TestCase):
    def test_screen_draw_exclusion_needs_projection_and_native_depth_identity(self):
        m = dict(material(), z_compare=False, z_update=False, geometry=0)
        call = {"material": m, "shader_other_lo": m["other_lo"], "shader_other_hi": m["other_hi"],
                "shader_flags": 1, "projection_type": 3, "extended_type": 0}
        self.assertEqual(non_caster_reason(call), 1)
        sky = dict(call, projection_type=1, shader_flags=0, projection_aspect=3)
        self.assertEqual(non_caster_reason(sky), 2)
        self.assertEqual(non_caster_reason(dict(sky, projection_aspect=0)), 0)
        hud = dict(call, projection_type=2, shader_flags=0, projection_address=0xA2C40)
        self.assertEqual(non_caster_reason(hud), 3)
        self.assertEqual(non_caster_reason(dict(hud, projection_address=0xA2C80)), 0)
        for unsafe in (dict(call, extended_type=1), dict(call, shader_other_lo=0),
                       dict(call, material=dict(m, z_compare=True)),
                       dict(call, material=dict(m, z_update=True))):
            self.assertEqual(non_caster_reason(unsafe), 0)

    def test_world_cutout_exclusion_requires_measured_material_and_world_role(self):
        m = dict(material(), other_lo=0xCB023038, other_hi=0x19ACFF, coverage_times_alpha=True,
                 geometry=0x812205)
        call = {"call": 9, "first": 0, "count": 3, "indexed": True, "projection_type": 1,
                "extended_type": 0, "material": m, "shader_other_lo": m["other_lo"],
                "shader_other_hi": m["other_hi"], "shader_flags": 0}
        render = {"indices": [0, 1, 2], "world_indices": [0, 0, 0], "world_groups": [0x10010000],
                  "native": {"objects": [{"flags": 0x601, "list": 0x80288160, "parent": -1, "kind": 0},
                                         {"flags": 0x9, "list": 0x80200000, "parent": -1, "kind": 0}]}}
        self.assertEqual(world_cutout_reason(call, render), 4)
        procedural = copy.deepcopy(render)
        procedural["native"]["objects"][0] = {"flags": 0xC01, "list": 0, "parent": -1, "kind": 13}
        self.assertEqual(world_cutout_reason(call, procedural), 4)
        car = dict(render, world_groups=[0x10010001])
        self.assertEqual(world_cutout_reason(call, car), 0)
        for field, value in (("other_lo", 0xCB023039), ("alpha_blend", True), ("force_blend", True),
                             ("alpha_compare", 1), ("z_update", False), ("coverage_times_alpha", False)):
            with self.subTest(field=field):
                changed = copy.deepcopy(call)
                changed["material"][field] = value
                if field == "other_lo":
                    changed["shader_other_lo"] = value
                self.assertEqual(world_cutout_reason(changed, render), 0)
        self.assertEqual(world_cutout_reason(dict(call, indexed=False), render), 0)

    def test_trail_decal_exclusion_requires_measured_material(self):
        m = dict(material(), other_lo=0xC8104A50, other_hi=0x18ACFF, combine_w0=0xFCFFFFFF,
                 combine_w1=0xFFFE7638, alpha_blend=True, force_blend=True, z_update=False, z_mode=0x800,
                 geometry=0x810205)
        call = {"call": 9, "first": 0, "count": 6, "indexed": True, "projection_type": 1,
                "extended_type": 0, "material": m, "shader_other_lo": m["other_lo"],
                "shader_other_hi": m["other_hi"], "shader_flags": 0}
        self.assertEqual(trail_decal_reason(call), 5)
        for field, value in (("combine_w1", 0xFFFFF238), ("z_update", True), ("alpha_blend", False),
                             ("coverage_times_alpha", True), ("z_mode", 0), ("geometry", 0x12005)):
            with self.subTest(field=field):
                changed = copy.deepcopy(call)
                changed["material"][field] = value
                self.assertEqual(trail_decal_reason(changed), 0)
        self.assertEqual(trail_decal_reason(dict(call, shader_other_lo=0)), 0)
        burst = copy.deepcopy(call)
        burst["material"].update(other_lo=0xC8104B50, combine_w1=0xFFFCF238, geometry=0x810005)
        burst["shader_other_lo"] = 0xC8104B50
        self.assertEqual(trail_decal_reason(burst), 5)
        burst["material"]["geometry"] = 0x810205
        self.assertEqual(trail_decal_reason(burst), 0)
        self.assertEqual(trail_decal_reason(dict(call, indexed=False)), 0)

    def test_measured_glass_casts_but_never_receives(self):
        m = dict(material(), other_lo=0x504A50, other_hi=0x8ACFF, combine_w0=0xFC121824,
                 combine_w1=0xFF33FFFF, alpha_blend=True, force_blend=True, z_update=False,
                 z_mode=0x800, standard_fog=False, geometry=0x822205)
        call = {"material": m, "shader_other_lo": m["other_lo"], "shader_other_hi": m["other_hi"],
                "shader_flags": 0, "extended_type": 0}
        self.assertTrue(artistic_car_glass(call))
        self.assertFalse(receiver_material(call))
        self.assertFalse(artistic_car_glass(dict(call, material=dict(m, combine_w1=0xFF33FFFE))))
        self.assertFalse(artistic_car_glass(dict(call, material=dict(m, z_update=True))))

    def test_vertex_lit_surfaces_never_receive(self):
        call = {"material": dict(material(), geometry=0x12205), "shader_other_lo": 0xC8112230,
                "shader_other_hi": 0x18ACFF, "shader_flags": 0}
        self.assertTrue(receiver_material(call))
        self.assertFalse(receiver_material(dict(call, material=dict(material(), geometry=0x832205))))

    def test_procedural_world_role_requires_the_complete_native_identity(self):
        obj = {"flags": 0xC01, "list": 0, "parent": -1, "kind": 13}
        self.assertTrue(procedural_world_object(obj))
        for field, value in (("flags", 0x801), ("list", 0x80100000), ("parent", 0), ("kind", 12)):
            with self.subTest(field=field):
                self.assertFalse(procedural_world_object(dict(obj, **{field: value})))
                incomplete = dict(obj)
                incomplete.pop(field)
                self.assertFalse(procedural_world_object(incomplete))

    def test_physical_car_components_follow_authenticated_parent_chain(self):
        objects = [{"flags": 0x9, "parent": -1}, {"flags": 0x26, "parent": 0}]
        self.assertTrue(belongs_to_physical_car({"index": 0}, objects))
        self.assertTrue(belongs_to_physical_car({"index": 1}, objects))
        self.assertFalse(belongs_to_physical_car({"index": 2}, objects))
        objects.extend([{"flags": 0, "parent": 3}, {"flags": 0, "parent": 2}])
        self.assertFalse(belongs_to_physical_car({"index": 2}, objects))

    def test_generic_material_capture_does_not_claim_a_c1_overlay(self):
        validate_overlay_count(0, require_overlay=False)
        with self.assertRaises(CaptureError):
            validate_overlay_count(0)
        validate_overlay_count(16)
        validate_overlay_count(32)
        validate_overlay_count(96)
        with self.assertRaises(CaptureError):
            validate_overlay_count(17)

    def test_cutout_blend_and_depth_paths_are_excluded(self):
        self.assertTrue(opaque_coverage(material()))
        for field, value in (("alpha_compare", 1), ("coverage_times_alpha", True),
                             ("alpha_blend", True), ("force_blend", True), ("z_compare", False),
                             ("z_update", False), ("z_mode", 2), ("z_source", 1)):
            with self.subTest(field=field):
                self.assertFalse(opaque_coverage(dict(material(), **{field: value})))

    def test_receiver_needs_opaque_coverage_and_a_known_fog_share(self):
        # Mirrors receiver_material_rejection in src/lambo_rt_material.h: the
        # composite works for any combiner once the fog share is known.
        call = {"material": material(), "shader_other_lo": 0xC8112230,
                "shader_other_hi": 0x18ACFF, "shader_flags": 0}
        self.assertTrue(receiver_material(call))
        unlisted = copy.deepcopy(call)
        unlisted["material"].update(combine_w0=0, combine_w1=0)
        self.assertTrue(receiver_material(unlisted), "an unlisted combiner was refused")
        unfogged = {"material": dict(material(), other_lo=0x00552078, other_hi=0x0008ACFF, standard_fog=False),
                    "shader_other_lo": 0x00552078, "shader_other_hi": 0x0008ACFF, "shader_flags": 0}
        self.assertTrue(receiver_material(unfogged), "an unfogged opaque surface was refused")
        for other_lo in (0x30552078, 0x04552078):
            changed = copy.deepcopy(unfogged)
            changed["material"]["other_lo"] = changed["shader_other_lo"] = other_lo
            self.assertFalse(receiver_material(changed), "a non-standard fog reader received")
        for other_hi in (0x0028ACFF, 0x0038ACFF):
            changed = copy.deepcopy(unfogged)
            changed["material"]["other_hi"] = changed["shader_other_hi"] = other_hi
            self.assertFalse(receiver_material(changed), "a copy or fill cycle received")
        for field, value in (("fog_rgba", [0, 0, math.nan, 1]), ("fog_rgba", [0, 0, 2, 1]),
                             ("alpha_blend", True), ("z_update", False)):
            with self.subTest(field=field):
                changed = copy.deepcopy(call)
                changed["material"][field] = value
                self.assertFalse(receiver_material(changed))
        for field, value in (("shader_other_lo", 0), ("shader_flags", 1)):
            self.assertFalse(receiver_material(dict(call, **{field: value})))
        self.assertTrue(receiver_material(dict(call, shader_flags=1 << 30)), "MSAA receiver rejected")
        self.assertTrue(receiver_material(dict(call, shader_flags=1 << 29)), "high-precision receiver rejected")
        self.assertTrue(receiver_material(dict(call, shader_other_hi=0x18ACC0)), "RSP low OtherMode.H bits mattered")

    def test_blender_fog_reads_follow_the_rdp_mux_layout(self):
        self.assertTrue(blender_reads_fog(0xC8112078))   # Standard fog cycle: cycle 1 P = fog colour.
        self.assertTrue(blender_reads_fog(0x30552078))   # Cycle 2 P = fog colour.
        self.assertTrue(blender_reads_fog(0x04552078))   # Cycle 1 A = fog alpha.
        self.assertFalse(blender_reads_fog(0x00552078))

    @unittest.skipUnless(shutil.which("g++"), "g++ needed for material policy fixture")
    def test_material_policy_matches_the_production_header(self):
        def f(value):
            if math.isnan(value):
                return "std::numeric_limits<float>::quiet_NaN()"
            return repr(float(value))

        def cpp_material(call):
            m = call["material"]
            fog = m["fog_rgba"]
            return (
                "ShadowMaterial{0x%Xu, 0x%Xu, 0x%Xu, 0x%Xu, 0x%Xu, 0x%Xu, 0x%Xu, %d, 0x%Xu, 0x%Xu, "
                "%s, %s, %s, %s, %s, %s, %s, {%s, %s, %s, %s}}" % (
                    m["other_lo"], m["other_hi"],
                    call.get("shader_other_lo", m["other_lo"]),
                    call.get("shader_other_hi", m["other_hi"]),
                    m["combine_w0"], m["combine_w1"], call.get("shader_flags", 0),
                    m["alpha_compare"], m["z_mode"], m["z_source"],
                    "true" if call.get("extended_type", 0) else "false",
                    "true" if m["coverage_times_alpha"] else "false",
                    "true" if m["alpha_blend"] else "false",
                    "true" if m["force_blend"] else "false",
                    "true" if m["z_compare"] else "false",
                    "true" if m["z_update"] else "false",
                    "true" if m["standard_fog"] else "false",
                    f(fog[0]), f(fog[1]), f(fog[2]), f(fog[3])))

        base = {"material": material(), "shader_other_lo": 0xC8112230,
                "shader_other_hi": 0x18ACFF, "shader_flags": 0}
        receiver_cases = [base]
        for field, value in (("alpha_blend", True), ("z_update", False),
                             ("fog_rgba", [0, 0, 2, 1]),
                             ("fog_rgba", [0, 0, math.nan, 1])):
            changed = copy.deepcopy(base)
            changed["material"][field] = value
            receiver_cases.append(changed)
        unfogged = {"material": dict(material(), other_lo=0x00552078, other_hi=0x0008ACFF,
                                     standard_fog=False),
                    "shader_other_lo": 0x00552078, "shader_other_hi": 0x0008ACFF,
                    "shader_flags": 0}
        receiver_cases.append(unfogged)
        for other_lo in (0x30552078, 0x04552078):
            changed = copy.deepcopy(unfogged)
            changed["material"]["other_lo"] = changed["shader_other_lo"] = other_lo
            receiver_cases.append(changed)
        for other_hi in (0x0028ACFF, 0x0038ACFF):
            changed = copy.deepcopy(unfogged)
            changed["material"]["other_hi"] = changed["shader_other_hi"] = other_hi
            receiver_cases.append(changed)
        for field, value in (("shader_other_lo", 0), ("shader_flags", 1),
                             ("extended_type", 1), ("shader_flags", 1 << 30),
                             ("shader_other_hi", 0x18ACC0)):
            receiver_cases.append(dict(base, **{field: value}))
        receiver_cases.append({"material": dict(material(), geometry=0x832205),
                               "shader_other_lo": 0xC8112230,
                               "shader_other_hi": 0x18ACFF, "shader_flags": 0})
        receiver_cases.append({"material": dict(material(), geometry=0x12205),
                               "shader_other_lo": 0xC8112230,
                               "shader_other_hi": 0x18ACFF, "shader_flags": 0})

        trail_material = dict(material(), other_lo=0xC8104A50, other_hi=0x18ACFF,
                              combine_w0=0xFCFFFFFF, combine_w1=0xFFFE7638,
                              alpha_blend=True, force_blend=True, z_update=False,
                              z_mode=0x800, geometry=0x810205)
        trail_base = {"material": trail_material, "indexed": True, "projection_type": 1,
                      "extended_type": 0, "shader_other_lo": 0xC8104A50,
                      "shader_other_hi": 0x18ACFF, "shader_flags": 0}
        trail_cases = [trail_base]
        for field, value in (("combine_w1", 0xFFFFF238), ("z_update", True),
                             ("alpha_blend", False), ("coverage_times_alpha", True),
                             ("z_mode", 0), ("geometry", 0x12005)):
            changed = copy.deepcopy(trail_base)
            changed["material"][field] = value
            trail_cases.append(changed)
        trail_cases.append(dict(trail_base, shader_other_lo=0))
        burst = copy.deepcopy(trail_base)
        burst["material"].update(other_lo=0xC8104B50, combine_w1=0xFFFCF238, geometry=0x810005)
        burst["shader_other_lo"] = 0xC8104B50
        trail_cases.append(burst)
        burst_bad = copy.deepcopy(burst)
        burst_bad["material"]["geometry"] = 0x810205
        trail_cases.append(burst_bad)

        glass_material = dict(material(), other_lo=0x504A50, other_hi=0x8ACFF,
                              combine_w0=0xFC121824, combine_w1=0xFF33FFFF,
                              alpha_blend=True, force_blend=True, z_update=False,
                              z_mode=0x800, standard_fog=False, geometry=0x822205)
        glass_base = {"material": glass_material, "shader_other_lo": 0x504A50,
                      "shader_other_hi": 0x8ACFF, "shader_flags": 0, "extended_type": 0}
        glass_cases = [glass_base]
        for field, value in (("combine_w1", 0xFF33FFFE), ("z_update", True),
                             ("shader_other_lo", 0), ("extended_type", 1)):
            changed = copy.deepcopy(glass_base)
            if field == "shader_other_lo":
                changed[field] = value
            else:
                changed["material"][field] = value
            glass_cases.append(changed)

        screen_material = dict(material(), z_compare=False, z_update=False, geometry=0)
        screen_base = {"material": screen_material, "projection_type": 3,
                       "shader_flags": 1, "extended_type": 0,
                       "shader_other_lo": 0xC8112230, "shader_other_hi": 0x18ACFF}
        non_caster_cases = [screen_base,
                            dict(screen_base, shader_flags=0),
                            dict(screen_base, projection_type=1, projection_aspect=3),
                            dict(screen_base, projection_type=1, projection_aspect=0),
                            dict(screen_base, projection_type=2, projection_address=0xA2C40),
                            dict(screen_base, projection_type=2, projection_address=0xA2C80),
                            dict(screen_base, projection_type=2, projection_address=0xA2C40,
                                 material=dict(screen_material, geometry=0x800000)),
                            dict(screen_base, projection_type=2, projection_address=0xA2C40,
                                 material=dict(screen_material, geometry=0x100)),
                            dict(screen_base, extended_type=1),
                            dict(screen_base, shader_other_lo=0),
                            dict(screen_base, material=dict(screen_material, z_compare=True))]

        lines = [r"""
#include <cstdio>
#include <limits>
#include "lambo_rt_material.h"
using namespace lambo::rt;
int main() {
"""]
        for index, call in enumerate(receiver_cases):
            geometry = call["material"].get("geometry", 0)
            lines.append(
                "  std::printf(\"%%d \", receiver_material_rejection(%s) == 0 && "
                "!(%d & f3dex_geometry_lighting));\n" % (cpp_material(call), geometry))
        lines.append('\n  std::printf("\\n");\n')
        for call in trail_cases:
            lines.append(
                "  std::printf(\"%%d \", trail_decal_exclusion(%s, %d) == "
                "NonCasterTrailDecal);\n" %
                (cpp_material(call), call["material"].get("geometry", 0)))
        lines.append('\n  std::printf("\\n");\n')
        for call in glass_cases:
            lines.append("  std::printf(\"%%d \", artistic_opaque_car_glass(%s));\n" %
                         cpp_material(call))
        lines.append('\n  std::printf("\\n");\n')
        for call in non_caster_cases:
            cpp_mat = cpp_material(call)
            m = call["material"]
            projection = "ShadowProjection{%d, 0x%Xu, %d, 0x%Xu, %s}" % (
                call["projection_type"], call.get("projection_address", 0),
                call.get("projection_aspect", 0), m.get("geometry", 0),
                "true" if call["shader_flags"] & 1 else "false")
            lines.append("  std::printf(\"%%d \", non_caster_reason(%s, %s));\n" %
                         (projection, cpp_mat))
        lines.append('\n  std::printf("\\n");\n  return 0;\n}\n')
        expected = [
            [int(receiver_material(call)) for call in receiver_cases],
            [int(trail_decal_reason(call) == 5) for call in trail_cases],
            [int(artistic_car_glass(call)) for call in glass_cases],
            [non_caster_reason(call) for call in non_caster_cases],
        ]
        with tempfile.TemporaryDirectory(prefix="lambo-material-policy-") as directory:
            tree = Path(directory)
            cpp = tree / "fixture.cpp"
            exe = tree / "fixture.exe"
            cpp.write_text("".join(lines), encoding="utf-8")
            build = subprocess.run(
                ["g++", "-std=c++20", "-I", str(Path(__file__).resolve().parents[1] / "src"),
                 str(cpp), "-o", str(exe)], capture_output=True, text=True)
            self.assertEqual(build.returncode, 0, build.stderr)
            result = subprocess.run([str(exe)], capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stderr)
        actual = [[int(value) for value in row.split()]
                  for row in result.stdout.strip().splitlines()]
        self.assertEqual(actual, expected)

    def test_edge_incidence_is_diagnostic_not_caster_policy(self):
        report = topology([[[0, 0, 0], [1, 0, 0], [0, 1, 0]]])
        self.assertEqual(report["boundary_edges"], 3)
        self.assertNotIn("closed_solid", report)


class CoverageTests(unittest.TestCase):
    def test_union_overlaps_holes_and_empty_clips(self):
        square = [[0, 0], [2, 0], [2, 2], [0, 2]]
        left = [[0, 0], [1.5, 0], [1.5, 2], [0, 2]]
        right = [[.5, 0], [2, 0], [2, 2], [.5, 2]]
        self.assertAlmostEqual(uncovered_area(square, [left, right]), 0)
        self.assertAlmostEqual(uncovered_area(square, [left, left]), 1)
        self.assertAlmostEqual(uncovered_area(square, [[], [[0, 0], [1, 0]]]), 4)
        self.assertAlmostEqual(uncovered_area(square, [list(reversed(left))]), 1)
        self.assertFalse(inside(.5, .5, []))
        self.assertFalse(inside(.5, .5, [[0, 0], [1, 1]]))

    def test_crossing_triangle_keeps_its_visible_receiver_footprint(self):
        draw = {"resolution": [100, 100], "viewport": [0, 0, 100, 100],
                "screen_scale": [1, 1], "screen_offset": [0, 0]}
        face = [[20, 20, -.5, 1], [80, 20, .5, 1], [50, 80, .5, 1]]
        clipped = screen_face(draw, [0, 1, 2], face)
        self.assertAlmostEqual(area(clipped), 1350)
        self.assertAlmostEqual(area(screen_face(draw, [0, 1, 2], face, flags=2)), 1800)
        self.assertEqual(screen_face(draw, [0, 1, 2], [[20, 20, 1, 1]] * 3), [])
        self.assertEqual(screen_face(draw, [0, 1, 2], [[20, 20, .5, -1]] * 3), [])
        far = screen_face(draw, [0, 1, 2], [[20, 20, 1.5, 1], [80, 20, .5, 1], [50, 80, .5, 1]])
        self.assertGreater(area(far), 0)
        self.assertLess(area(far), 1800)

    def test_vi_filter_warp_clamp_and_nonzero_taps(self):
        info = {"vi_viewport": [0, 0, 8, 8], "video_resolution": [4, 4], "filtering": 0}
        self.assertEqual(filter_taps(3, 3, info), [(1.5, 1.5)])
        info["filtering"] = 1
        self.assertEqual(set(filter_taps(3, 3, info)), {(1.5, 1.5), (1.5, 2.5), (2.5, 1.5), (2.5, 2.5)})
        info["filtering"] = 2
        self.assertEqual(filter_taps(3, 3, info), [(1.5, 1.5)])
        self.assertEqual(filter_taps(0, 0, info), [(.5, .5)])
        info["filtering"] = 3
        with self.assertRaises(CaptureError):
            filter_taps(3, 3, info)


class PresentationTests(unittest.TestCase):
    def setUp(self):
        self.render = {"schema": 2, "workload": 10, "native": {"sequence": 60}, "weight": 1,
                       "gpu_indices_equal": True, "world_bytes": 48, "world_indices": [0, 0, 0],
                       "local_positions": [0, 0, 0, 1, 0, 0, 0, 1, 0], "indices": [0, 1, 2],
                       "world_groups": [0x10010001], "calls": [{"call": 1, "first": 0, "count": 3,
                           "indexed": True, "triangle_count": 1, "projection_type": 1,
                           "raw_vertex_start": None, "raw_vertex_count": 0}], "raster": []}
        self.present = {"schema": 1, "workload": 10, "sequence": 60, "successful_present": True,
                        "native_color_image": True, "frames": 1, "frame": 0, "format": "BGRA8",
                        "width": 4, "height": 2, "row_bytes": 256, "video_resolution": [4, 2],
                        "vi_viewport": [0, 0, 4, 2]}
        self.world = struct.pack("<12f", 0, 0, 0, 1, 1, 0, 0, 1, 0, 1, 0, 1)
        self.swap = bytes(512)

    def test_valid_native_tuple_and_exact_extents(self):
        self.assertEqual(len(validate_pair(self.render, self.present, self.world, self.swap)), 3)

    def test_wrong_task_interpolation_or_failed_present_rejected(self):
        with self.assertRaises(CaptureError):
            validate_pair(dict(self.render, schema=1), self.present, self.world, self.swap)
        for field, value in (("workload", 11), ("frames", 2), ("frame", 1),
                             ("successful_present", False), ("native_color_image", False), ("row_bytes", 16)):
            with self.subTest(field=field), self.assertRaises(CaptureError):
                validate_pair(self.render, dict(self.present, **{field: value}), self.world, self.swap)
        with self.assertRaises(CaptureError):
            validate_pair(dict(self.render, weight=.5), self.present, self.world, self.swap)

    def test_corrupt_gpu_or_range_data_rejected(self):
        for field, value in (("indices", [0, 1, 3]), ("indices", [0, 1]),
                             ("world_indices", [1, 0, 0]), ("local_positions", [math.inf]*9),
                             ("calls", [self.render["calls"][0], dict(self.render["calls"][0])])):
            with self.subTest(field=field), self.assertRaises(CaptureError):
                validate_pair(dict(self.render, **{field: value}), self.present, self.world, self.swap)
        for world in (self.world[:-4], struct.pack("<12f", *([math.nan]*12))):
            with self.assertRaises(CaptureError):
                validate_pair(self.render, self.present, world, self.swap)
        with self.assertRaises(CaptureError):
            validate_pair(self.render, self.present, self.world, self.swap[:-1])

    def test_duplicate_raster_submission_rejects_cross_thread_capture(self):
        r = {"call": 1, "first": 0, "count": 3, "indexed": True, "test_z": False}
        with self.assertRaises(CaptureError):
            validate_pair(dict(self.render, raster=[r, r]), self.present, self.world, self.swap)

    def test_nonindexed_projection_metadata_does_not_claim_face_indices(self):
        rectangle = {"call": 1, "first": 0, "count": 0, "indexed": False,
                     "triangle_count": 2, "projection_type": 3, "raw_vertex_start": None,
                     "raw_vertex_count": 0}
        validate_draw_metadata([rectangle])
        for field, value in (("first", 7), ("count", 6), ("projection_type", 1)):
            with self.subTest(field=field), self.assertRaises(CaptureError):
                validate_draw_metadata([dict(rectangle, **{field: value})])
        raw_triangles = dict(rectangle, projection_type=4, raw_vertex_start=12,
                             raw_vertex_count=6)
        validate_draw_metadata([raw_triangles])

    def test_untraced_ranges_do_not_block_a_complete_claim(self):
        # An unmeasured draw only misses the shadow; it must not veto the frame.
        workload = {"authenticated": True, "complete": True, "params_abi_valid": True,
                    "geometry": 2, "overlays": 0, "rejected": 0, "unclassified": 1}
        render = dict(self.render, sun_shadow=workload, sun_shadow_rejected_ranges=[],
                      sun_shadow_unclassified_ranges=[{"reason": 2, "first": 0, "count": 12,
                                                       "projection_type": 1}])
        validate_shadow_admission(render)
        render["sun_shadow_unclassified_ranges"][0]["reason"] = 3
        with self.assertRaises(CaptureError, msg="retired unclassified reason accepted"):
            validate_shadow_admission(render)

    def test_indexed_orthographic_draw_keeps_its_range_but_never_traces(self):
        workload = {"authenticated": True, "complete": True, "params_abi_valid": True,
                    "geometry": 2, "overlays": 1, "rejected": 0, "unclassified": 1}
        render = dict(self.render, sun_shadow=workload, sun_shadow_rejected_ranges=[],
                      sun_shadow_unclassified_ranges=[{"reason": 1, "first": 30, "count": 6,
                                                       "projection_type": 2}])
        validate_shadow_admission(render)
        render["sun_shadow_unclassified_ranges"][0]["projection_type"] = 1
        with self.assertRaises(CaptureError, msg="a perspective draw was called untraceable"):
            validate_shadow_admission(render)

    def test_nonindexed_shadow_rejection_keeps_projection_identity_without_face_range(self):
        workload = {"authenticated": True, "complete": False, "params_abi_valid": True,
                    "geometry": 1, "overlays": 1, "rejected": 0, "unclassified": 1}
        render = dict(self.render, sun_shadow=workload, sun_shadow_rejected_ranges=[],
                      sun_shadow_unclassified_ranges=[{"reason": 1, "first": 0, "count": 0,
                                                       "projection_type": 3}])
        validate_shadow_admission(render)
        render["sun_shadow_unclassified_ranges"][0]["count"] = 6
        with self.assertRaises(CaptureError):
            validate_shadow_admission(render)

    def test_complete_shadow_workload_requires_casters_and_valid_params(self):
        workload = {"authenticated": True, "complete": True, "params_abi_valid": True,
                    "geometry": 2, "overlays": 1, "rejected": 1, "unclassified": 0}
        render = dict(self.render, sun_shadow=workload, sun_shadow_unclassified_ranges=[],
                      sun_shadow_rejected_ranges=[{"first": 0, "count": 3, "projection_type": 1}])
        validate_shadow_admission(render)
        for field, value in (("geometry", 0), ("params_abi_valid", False), ("authenticated", False)):
            with self.subTest(field=field), self.assertRaises(CaptureError):
                validate_shadow_admission(dict(render, sun_shadow=dict(workload, **{field: value})))

    def test_non_caster_list_cannot_hide_unknown_draws_or_fabricate_faces(self):
        m = dict(material(), z_compare=False, z_update=False, geometry=0)
        call = {"call": 5, "first": 0, "count": 0, "projection_type": 3,
                "material": m, "shader_other_lo": m["other_lo"], "shader_other_hi": m["other_hi"],
                "shader_flags": 1, "extended_type": 0}
        shadow = {"authenticated": True, "complete": False, "params_abi_valid": True,
                  "geometry": 0, "overlays": 1, "rejected": 0, "unclassified": 0,
                  "policy_schema": 2, "non_casters": 1, "receivers": 0, "receiver_rejected": 0}
        render = {"calls": [call], "sun_shadow": shadow, "sun_shadow_rejected_ranges": [],
                  "sun_shadow_unclassified_ranges": [], "sun_shadow_receiver_ranges": [],
                  "sun_shadow_receiver_rejected_ranges": [],
                  "sun_shadow_non_caster_ranges": [{"draw": 5, "first": 0, "count": 0,
                                                     "projection_type": 3, "reason": 1}]}
        validate_shadow_admission(render)
        for field, value in (("draw", 6), ("first", 1), ("count", 6), ("reason", 2), ("projection_type", 1)):
            changed = copy.deepcopy(render)
            changed["sun_shadow_non_caster_ranges"][0][field] = value
            with self.subTest(field=field), self.assertRaises(CaptureError):
                validate_shadow_admission(changed)
        for field in ("sun_shadow_receiver_ranges", "sun_shadow_non_caster_ranges"):
            changed = copy.deepcopy(render)
            changed.pop(field)
            with self.subTest(missing=field), self.assertRaises(CaptureError):
                validate_shadow_admission(changed)


if __name__ == "__main__":
    unittest.main()
