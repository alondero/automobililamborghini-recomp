"""Build a USA ROM oracle for the race-core replacements that share a source file.

Usage: build_race_core_reference.py NAME[,NAME...] RECOMPILER OUTPUT

A body that calls another one named with it calls the compiled guest version.

The oracle is generated independently from the production recompile config.
Shared inputs are the port's race-table relocations. The hooks and patched
immediates each body had in production before it became guest source are frozen
below, so the comparison covers its host seams too.

Every conditional branch of the generated reference reports its outcome, so a
parity harness can prove which outcomes of the original its fixtures reach.
Generated ROM code stays in the build directory.
"""
import hashlib
import json
from pathlib import Path
import re
import struct
import subprocess
import sys
import tomllib

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT / "scripts"), str(ROOT / "tests")]
from race_field_patches import ROM_SHA256, references  # noqa: E402
from reference_hooks import oracle_hooks  # noqa: E402


def scale(register, kind="scale"):
    return (f"{{ extern unsigned int lambo_camera_{kind}_bits(unsigned int, uint8_t*); "
            f"ctx->{register}.u32l = lambo_camera_{kind}_bits((uint32_t)ctx->{register}.u32l, rdram); }}")


def call(name, context=False):
    args, values = ("uint8_t*, recomp_context*", "rdram, ctx") if context else ("uint8_t*", "rdram")
    return f"{{ extern void {name}({args}); {name}({values}); }}"


def emitter(edge, entry):
    name = f"lambo_rt_probe_emitter_{edge}"
    return f"{{ extern void {name}(uint8_t*, unsigned int); {name}(rdram, {entry:#x}u); }}"


def rank_text(rank):
    return (f"{{ extern void lambo_field_rank_text(uint8_t*, int, int); "
            f"lambo_field_rank_text(rdram, {rank}, 0); }}")


def residual(target, segment, axis):
    """Add what an imported track's row origin needs beyond 16 bits."""
    return ("{ extern int32_t lambo_wdc_row_residual(uint8_t*, uint32_t, unsigned); "
            f"ctx->{target} = ADD32(ctx->{target}, lambo_wdc_row_residual(rdram, ctx->{segment}, {axis})); }}")


BODIES = {
    "func_8002622C": {
        "vram": 0x8002562C, "size": 0x1E50, "relocations": 105,
        "sha256": "281682055d5314a1bb57b2641dbd1efc0bcbf47156d67706994bf751a596f027",
        "callees": ["func_80010ED4", "func_80014100", "func_80014D50", "func_800170C4", "func_8001EC1C",
                    "func_80037BC0", "func_80066F84", "func_800671F8", "func_80067328"],
    },
    "func_8002AE94": {
        "vram": 0x8002A294, "size": 0x24E8, "relocations": 102,
        "sha256": "691e50ab66ce44b47af5c362af3670c50bfb51695497b6901a7c74a613e32abe",
        "callees": ["func_8002A228", "func_8005482C", "func_80066F84", "func_8006AB20", "func_80075720",
                    "func_80075730", "func_800758F0"],
    },
    "func_8005AC84": {
        "vram": 0x8005A084, "size": 0x39DC, "relocations": 106,
        "sha256": "dad9f591ba4dcc852f8be93291ab46c1a844b730303d8e557b95dc4bcf69db73",
        "callees": ["func_80037780", "func_8005A7B0", "func_80066F84", "func_80075720", "func_80075730",
                    "func_800758F0"],
    },
    "func_80032450": {
        "vram": 0x80031850, "size": 0x4404, "relocations": 244,
        "sha256": "1be71280e2f9a7d5ea8c3de8ec3fa55bef9913a1ec84ea2915d1c31ffbc85fd7",
        "callees": ["func_80014100", "func_80014390", "func_80037780", "func_80037F5C", "func_8005A7B0",
                    "func_80066F84", "func_80075720", "func_80075730", "func_800758F0", "func_80076338"],
        "hooks": {
            0x80031E80: scale("f6"), 0x800320E4: scale("f6"), 0x80032124: scale("f16"),
            0x800321F8: scale("f18"), 0x80032708: scale("f6"), 0x80033E5C: scale("f16"),
            0x80033ED8: scale("f16"), 0x80034A08: scale("f4", "height"),
            0x80035C40: call("lambo_rt_probe_sun_art"),
        },
    },
    "boot_pad_apply_calibration": {
        "vram": 0x80005A24, "size": 0x27E4, "relocations": 96,
        "sha256": "59036992e1ab5da1ec6b792d0e9e9aedc34e471ec2a7912129b7d441b4b5dd24",
        "callees": ["func_8000637C", "func_80008E08", "func_80011710", "func_80011F70", "func_80013328",
                    "func_80014390", "func_80015044", "func_80065710", "func_80066F84", "func_800670BC",
                    "func_800674C0", "func_80067630", "func_80067658", "func_800676B4", "func_80068390",
                    "func_80075730", "func_800758F0", "func_80075C30", "func_80075C60"],
        # Table loops cover the port's 16-car field: slt immediates 9, 9, 16.
        "instructions": {0x80005DCC: 0x29A10011, 0x800067BC: 0x29210011, 0x80006FAC: 0x29A10011},
        "hooks": {
            0x80005A24: call("lambo_field_prepare"),
            0x80005AE0: call("lambo_field_count"), 0x80005C94: call("lambo_field_count"),
            0x80005D78: call("lambo_field_count"),
            0x80006094: "{ extern void lambo_track_patch_on_track_loaded(uint8_t*); "
                        "lambo_track_patch_on_track_loaded(rdram); "
                        "extern void lambo_wdc_on_track_loaded(uint8_t*); lambo_wdc_on_track_loaded(rdram); "
                        "extern void lambo_rain_invalidate(void); lambo_rain_invalidate(); }",
            0x8000700C: call("lambo_field_grid_begin"),
            0x80007048: call("lambo_field_grid_slot", context=True),
            0x8000709C: call("lambo_field_grid_slot", context=True),
            0x80007CF4: scale("f18"), 0x80007D4C: scale("f4"),
            0x80007D8C: call("lambo_field_grid_end"),
        },
    },
}
# The later units keep their measured boundaries in a data file. They have no old
# hooks or patched immediates. Reference units are proven by build_library_code.py.
BODIES.update({name: {**{key: row[key] for key in ("vram", "size", "relocations", "sha256")},
                      "callees": sorted(row["calls"].keys() - {name})}
               for name, row in json.loads((ROOT / "tests/recovered_bodies.json").read_text(encoding="utf-8")).items()
               if not row.get("reference")})

STANDINGS = {
    0x8003B430: 0, 0x8003B4E8: 1, 0x8003B578: 2, 0x8003B5CC: 3, 0x8003B3B8: 4,
    0x8003AEDC: 4, 0x8003AF78: 0, 0x8003AFDC: 1, 0x8003B1B8: 2, 0x8003B210: 3,
}
BODIES |= {
    "func_80011F70": {
        "vram": 0x80011370, "size": 0xF0C, "relocations": 75,
        "sha256": "f311442f7c39400f864f5c286ecc30928d6a06d2b1c21088f0c39fc9eeaf2f89",
        "callees": ["func_80011ADC"],
    },
    "func_80009158": {
        "vram": 0x80008558, "size": 0x13C8, "relocations": 69,
        "sha256": "c3ec2facfa3671eac268d8b72db42e31091bc0bd08463650329272b366992240",
        "callees": [],
        # Ranks past the nine-entry pace tables reuse the last entry.
        "hooks": {pc: f"{{ if (ctx->r{r} > 8) ctx->r{r} = 8; }}"
                  for pc, r in ((0x80008E9C, 10), (0x80009118, 8), (0x80009160, 11))},
    },
    "func_80028250": {
        "vram": 0x80027650, "size": 0x1B7C, "relocations": 55,
        "sha256": "a6ab0d97c8ee07f02be7b1cc0536d2c5056dd30721e35649eff217d501a28a3b",
        "callees": ["func_8002AE94", "func_80066F84", "func_80075720"],
    },
    "func_800170C4": {
        "vram": 0x800164C4, "size": 0x2C58, "relocations": 80,
        "sha256": "3ed379cfa4305d818da7d908d9712e50bf4dd431f1bd436f84dda68f74cfef3e",
        "callees": ["func_80014390", "func_80037780", "func_8005AC84", "func_80075720"],
    },
    "func_80038D6C": {
        "vram": 0x8003816C, "size": 0x4018, "relocations": 41,
        "sha256": "483b7e69c225e65fbd740a148931bb46701a9b4f20d9bfbe0bf2bfd589ab3135",
        "callees": ["func_8000A6C0", "func_80038110", "func_8003CD84", "func_80041C14", "func_80041E04",
                    "func_80042270", "func_8004384C", "func_80044E2C", "func_800454DC", "func_800486D8",
                    "func_80049024", "func_80049894", "func_8004C070", "func_8004CCB4", "func_8004D468",
                    "func_8004DB08", "func_8004DDE8", "func_8004FBDC", "func_8005464C"],
        # The points table has six entries; its load is replaced by a bounded one.
        "instructions": {0x8003AFAC: 0},
        "hooks": {
            0x80038334: "{ extern void native_options_frame(uint8_t*, recomp_context*); "
                        "native_options_frame(rdram, ctx); if (ctx->r2) goto L_8003C16C; }",
            0x8003AFAC: "{ int place = MEM_H(0, (gpr)(int32_t)0x800986C8); "
                        "ctx->r12 = place >= 1 && place <= 6 ? MEM_H(place * 2, (gpr)(int32_t)0x801EA164) : 0; }",
            0x8003B41C: rank_text("ctx->r8"),
            0x8003AF64: rank_text("MEM_H(0, (gpr)(int32_t)0x800986C8)"),
        } | {pc: f"{{ extern void lambo_field_standings(uint8_t*, recomp_context*, int); "
                 f"lambo_field_standings(rdram, ctx, {column}); }}" for pc, column in STANDINGS.items()},
    },
}

BODIES |= {
    # The hooks at its entry stop the update or replace all of RAM. The seam
    # test covers them; here both bodies run a stock update.
    "func_800028D0": {
        "vram": 0x80001CD0, "size": 0x828, "relocations": 0,
        "sha256": "265496f37b4bc604a7061bf43c7aec25e8cebb48663e9bbf9efcc8055295686d",
        "callees": ["boot_pad_apply_calibration", "func_800030F8", "func_80006018", "func_80009008",
                    "func_80038520", "func_80038598", "func_80038794", "func_80038818", "func_80038BD8",
                    "func_80038C88", "func_80038CD4", "func_80038D20", "func_80038D6C", "func_8004DCC0",
                    "func_800674C0", "func_80067658", "func_800676B4", "func_80067720"],
        "hooks": {0x80002480: call("lambo_car_card_draw")},
    },
    # The loop never ends, so the idle call at its back-edge stops the test.
    "BootLoadInitialAssets": {
        "vram": 0x80000564, "size": 0x176C, "relocations": 1,
        "sha256": "3c78ea1a3a3d4d60187b41624785505f6eb9706ae80fc8258d400db63e28e06d",
        "callees": ["func_800028D0", "func_80006018", "func_80008E08", "func_8000A520", "func_8003F304",
                    "func_80066C10", "func_80066D48", "func_80066F84", "func_80069710", "func_8006A0D4",
                    "func_8006A8B4", "func_8006A910", "func_80073DD0", "func_80074AB0", "func_80074B40",
                    "func_80074B90", "func_80074D30", "func_80074DF4", "func_80074F90", "func_800751E4",
                    "func_80075278", "func_80075500", "func_800756B4", "osCreateMesgQueue", "osCreateThread",
                    "osRecvMesg", "osSetEventMesg", "osStartThread"],
        "hooks": {
            0x80000564: call("lambo_mod_boot", context=True),
            0x8000102C: call("lambo_test_task_begin"),
            0x80001558: call("lambo_cheat_countdown", context=True),
            0x800015DC: call("lambo_cheat_lap_timer", context=True),
            0x80001754: call("lambo_cheat_current_lap_timer", context=True),
            0x8000193C: call("lambo_test_pads_read"),
            0x80001CA4: call("lambo_main_loop_idle"),
        },
    },
    "func_80066F84": {
        "vram": 0x80066384, "size": 0x138, "relocations": 0,
        "sha256": "f9821e6eef2c08f3edd4a207add14968a445c0ceeaf346d3b0a7707735917ed2",
        "callees": ["func_80077390", "func_800773B0", "func_800773D0", "func_80077430", "func_80077490", "func_800774F0", "func_80077550"],
        "hooks": {0x80066400: call("lambo_test_engine_start", context=True)},
    },
    "func_800670BC": {
        "vram": 0x800664BC, "size": 0x13C, "relocations": 0,
        "sha256": "b518d66343491aa600e680c8673c82a7db013e5f8353a379cb3113903970f512",
        "callees": ["func_80077390", "func_800773B0", "func_800773D0", "func_80077430", "func_80077490", "func_800774F0", "func_800775C0"],
        "hooks": {0x80066538: call("lambo_test_engine_start_later", context=True)},
    },
    "func_800671F8": {
        "vram": 0x800665F8, "size": 0x130, "relocations": 0,
        "sha256": "78e13b0f313e3f473dc2b7b43a14d37a95df7b1c3f9860c5a65328d754c41ce9",
        "callees": ["func_80077390", "func_800773B0", "func_800773D0", "func_80077490", "func_800774F0"],
        "hooks": {0x80066668: call("lambo_test_engine_change", context=True)},
    },
    "func_800673A0": {
        "vram": 0x800667A0, "size": 0x88, "relocations": 0,
        "sha256": "77aee2ab52b3b3d5c54d09b5a28cf2a2b012c5cbe61c78f2ebe43b8377ee0e09",
        "callees": ["func_80077390", "func_800773B0", "func_80077610"],
        "hooks": {0x80066804: call("lambo_test_engine_stop", context=True)},
    },
    "func_80066EB4": {
        "vram": 0x800662B4, "size": 0xD0, "relocations": 0,
        "sha256": "9a95a34535d4111d9e0b0b025ea3a5064be42b688237c1d700c9e45a42806a43",
        "callees": ["func_800673A0", "func_80067428", "func_80077310", "func_80077360"],
        "hooks": {0x800662B4: call("lambo_test_engine_reset")},
    },
    "func_8003E998": {
        "vram": 0x8003DD98, "size": 0x94, "relocations": 0,
        "sha256": "67112c1c75324aeb4e75625b29d4bd815da3017d5625e6f98d70b6979d46df91",
        "callees": [],
        "hooks": {0x8003DD98: "{ extern void lambo_wdc_scroll(uint8_t*, int); lambo_wdc_scroll(rdram, -1); }"},
    },
    "func_8003EA34": {
        "vram": 0x8003DE34, "size": 0x94, "relocations": 0,
        "sha256": "2e1696a7d3a85116ff2e7febafcad2c76bdd4284f424f4abefbeb710f9e121a5",
        "callees": [],
        "hooks": {0x8003DE34: "{ extern void lambo_wdc_scroll(uint8_t*, int); lambo_wdc_scroll(rdram, 1); }"},
    },
    "func_80044E2C": {
        "vram": 0x8004422C, "size": 0x6B0, "relocations": 0,
        "sha256": "624d4c9e29c16d6d571c0c5bc300e33d81e0f91f7a60250e72cae348f9cb377f",
        "callees": ["func_800751E4", "func_80075278", "func_80076024"],
        "hooks": {0x8004422C: call("lambo_wdc_draw_name", context=True)},
    },
}

BODIES |= {
    "func_80011710": {
        "vram": 0x80010B10, "size": 0x3CC, "relocations": 10,
        "sha256": "809a3e6dd242d20f3512920702534090fbfe6c4394904181775cc01861b431f4",
        "callees": [],
        # Pools hold 64 objects, 128 parts and 32 matrix blocks instead of 30, 60 and 12.
        "instructions": {0x80010B34: 0x24180040, 0x80010BBC: 0x24010040, 0x80010BD4: 0xA51941FA,
                         0x80010BEC: 0x240A0080, 0x80010C70: 0x24010080, 0x80010C88: 0xA5EE1FC6,
                         0x80010C94: 0x24180020, 0x80010CFC: 0x24010020, 0x80010D14: 0xA51900FC},
        "hooks": {0x80010B10: call("lambo_mod_scene_reset", context=True)},
    },
    "func_80011ADC": {
        "vram": 0x80010EDC, "size": 0x48C, "relocations": 21,
        "sha256": "92ccedacd72d78f9ead1e1b1fbd3a47d13e57e56fe9bc0587d4a98cf78b02dc7",
        "callees": [],
    },
    "func_80012E7C": {
        "vram": 0x8001227C, "size": 0x31C, "relocations": 24,
        "sha256": "fb425615fc39a928750ae89ec3d4b49dad853fcdd97d95f8c789c44289802093",
        "callees": [],
    },
    "func_800131A8": {
        "vram": 0x800125A8, "size": 0x178, "relocations": 8,
        "sha256": "7d9a244ecf257f2896d94c0d7fd4664a3c6e3920cbb79c947ae69e09e8c9af55",
        "callees": [],
    },
    "func_80013328": {
        "vram": 0x80012728, "size": 0x6B4, "relocations": 29,
        "sha256": "fd14b2e3cd42eea9910d46e67c40ef15e7c88a192af92e42fbbeebffd4c2ae68",
        "callees": ["func_80011F70", "func_80075730", "func_800758F0"],
    },
    "func_80029DCC": {
        "vram": 0x800291CC, "size": 0x2A4, "relocations": 14,
        "sha256": "3071eac7762bc3b786ca4c866689d2d01b2aaa49e10f5e853ccf865275317d09",
        "callees": ["func_80012E7C"],
    },
    "func_8002A070": {
        "vram": 0x80029470, "size": 0x1B8, "relocations": 10,
        "sha256": "9607de1ee11c42e350ddb33a3422f293e7e8d8d9264079b757209298a20c60ff",
        "callees": ["func_800131A8"],
    },
    "func_8002807C": {
        "vram": 0x8002747C, "size": 0x1D4, "relocations": 4,
        "sha256": "23c8ce27b457fc2ae5404e47d97e9ef00b9f0cc98440cab7892bb393389ff6f7",
        "callees": ["func_80014D50"],
        "hooks": {0x8002751C: "{ extern int lambo_field_car(uint8_t*, int); "
                              "if (lambo_field_car(rdram, MEM_H(0, (gpr)(int32_t)0x80098398))) ctx->r1 = 1; }"},
    },
    "func_80014D50": {
        "vram": 0x80014150, "size": 0x2F4, "relocations": 6,
        "sha256": "517fde57700022d61d87b2fe6a58123dc79913de7d3b692c58630b32b5d8183a",
        "callees": ["func_80014390", "func_80037780"],
    },
    "func_80037780": {
        "vram": 0x80036B80, "size": 0x440, "relocations": 10,
        "sha256": "c1ece2fae0113e33cfc5c7b8ddb5b1986c36dee9b1d29f257de0eec14ce57968",
        "callees": ["func_80075730", "func_800758F0"],
    },
    "func_80037BC0": {
        "vram": 0x80036FC0, "size": 0x39C, "relocations": 12,
        "sha256": "e9be61cec836cea348cfa6ae0dcd0ab9dcddfee3a702926f1f05485b01e466c7",
        "callees": ["func_80075720"],
    },
    "func_8000637C": {
        "vram": 0x8000577C, "size": 0x2A8, "relocations": 1,
        "sha256": "e2e2f260268c7882916f0252b0a3a3d4aa1c4545a4be9be44f8e1a6e74e99524",
        "callees": ["func_80075C30"],
        "hooks": {0x8000577C: "{ extern int lambo_field_roster(uint8_t*); "
                              "if (lambo_field_roster(rdram)) return; }"},
    },
}

BODIES |= {
    "func_80010ED4": {
        "vram": 0x800102D4, "size": 0x83C, "relocations": 5,
        "sha256": "62294d43aa42dc921f6c1506ee088bf0b8d96dd906a03b961bd25436c0846ab4",
        "callees": ["func_80075720"],
        "hooks": {0x80010778: residual("r25", "r24", 0),
                  0x800107DC: residual("r13", "r14", 1)},
    },
    "func_80014100": {
        "vram": 0x80013500, "size": 0x290, "relocations": 1,
        "sha256": "c69bc02ad1d78da356123cd6e3894d91a35edc3fdfa055f37cdbddb8f659a766",
        "callees": ["func_80014AC0"],
        "hooks": {0x800135AC: residual("r8", "r25", 0),
                  0x800135E4: residual("r13", "r12", 1)},
    },
    "func_80014390": {
        "vram": 0x80013790, "size": 0x730, "relocations": 3,
        "sha256": "f5fcaf95b696deaecf240a6790686f3ba5784056ac6fb9dcce9de8c7aa33bb08",
        "callees": ["func_80014AC0"],
        "hooks": {0x80013868: residual("r10", "r9", 0),
                  0x800138A4: residual("r15", "r14", 1),
                  0x80013D78: residual("r9", "r10", 0),
                  0x80013DB0: residual("r15", "r14", 1)},
    },
    "func_8005A7B0": {
        "vram": 0x80059BB0, "size": 0x4D4, "relocations": 1,
        "sha256": "b169620ad2bcc068db21dc55b6982c82d58e5cfa72e80fccd6de9ab28b9640d8",
        "callees": ["func_80014AC0", "func_80075720"],
        "hooks": {0x80059C70: residual("r8", "r25", 0),
                  0x80059CAC: residual("r13", "r12", 1),
                  0x8005A014: residual("r11", "r9", 0),
                  0x8005A04C: residual("r24", "r14", 1)},
    },
    "func_800583B8": {
        "vram": 0x800577B8, "size": 0xAC, "relocations": 0,
        "sha256": "39c7cd5d51b1aedb37eca2ddc93914717120b9aaaa0fdac1d4d5a389abd38e0a",
        "callees": ["func_8004CCB4"],
        "hooks": {0x80057830: "{ extern void lambo_field_rank_text(uint8_t*, int, int); "
                              "lambo_field_rank_text(rdram, MEM_H(0x1A, ctx->r29), 1); }"},
    },
    "func_80058614": {
        "vram": 0x80057A14, "size": 0x15C, "relocations": 4,
        "sha256": "cb0a724e8c04adff74c334d2c4442e01a43e5a5ee8cbe9a7ec19c75d3667c5a6",
        "callees": ["func_8004D468", "func_8004DB08"],
    },
    "func_80058770": {
        "vram": 0x80057B70, "size": 0x4D8, "relocations": 4,
        "sha256": "1333e4bdeddf15e65b0f3ba4b75f8129eb46280e38d1ac1fadf6cf486a062d84",
        "callees": ["func_8004D468", "func_8004DB08"],
    },
    "func_8006D6C0": {
        "vram": 0x8006CAC0, "size": 0x1E4, "relocations": 2,
        "sha256": "0d2bada1da45b39a0f1b62da2935b9dce70a22d729439cdfe5cc65d5b9ab3b6b",
        "callees": ["func_8006CEC8", "func_80075278", "func_80076024"],
    },
    "func_8006D8A4": {
        "vram": 0x8006CCA4, "size": 0x1E0, "relocations": 2,
        "sha256": "25e731fa8c364498ae64ed16dd7bdf97c2789f03fd6b75d23b4c7ae259333b11",
        "callees": ["func_8006CEC8", "func_80075278", "func_80076024"],
    },
    "func_8006E26C": {
        "vram": 0x8006D66C, "size": 0x1E4, "relocations": 2,
        "sha256": "7bc92e1138c768c36776b5c5b37865fb986dd253dda1b561f1be863d5d08ad63",
        "callees": ["func_8006DA84", "func_80075278", "func_80076024"],
    },
    "func_8006E450": {
        "vram": 0x8006D850, "size": 0x1E0, "relocations": 2,
        "sha256": "0a713f0da71fa167132b5a7d0c608efec77acdd8656bad00becff4f98400eeab",
        "callees": ["func_8006DA84", "func_80075278", "func_80076024"],
    },
    "func_80070E48": {
        "vram": 0x80070248, "size": 0x1B0, "relocations": 1,
        "sha256": "4957f71314cd6b4a4053dc0f422d4c316a22c52304f0374e3c81ec2ffe146acc",
        "callees": [],
    },
    "func_800389A4": {
        "vram": 0x80037DA4, "size": 0x234, "relocations": 4,
        "sha256": "11fbe0fe153174069e47c0bb6a910731145ecbec282723d021c72f29f6726b81",
        "callees": ["func_80008E08", "func_80011710", "func_80038498"],
    },
    "func_80006018": {
        "vram": 0x80005418, "size": 0x364, "relocations": 0,
        "sha256": "64b3fd0ccaecc9358842eca29c45708e8b281039c37c20f3de760f882817ac06",
        "callees": ["func_80075A60", "osSendMesg"],
        "hooks": {0x80005728: "{ extern void lambo_graphics_task_prepare(uint8_t*, unsigned int); "
                              "lambo_graphics_task_prepare(rdram, (unsigned int)ctx->r13 + 0x10u); "
                              "extern void lambo_rt_probe_task_publish(uint8_t*); lambo_rt_probe_task_publish(rdram); }"},
    },
    "func_800256C0": {
        "vram": 0x80024AC0, "size": 0x174, "relocations": 7,
        "sha256": "7a1cfa03534f14b575fd3f2dad9a1a8b3ccb24112303c22066a91ea3a7dc51fb",
        "callees": ["func_80025834"],
    },
    "func_80025834": {
        "vram": 0x80024C34, "size": 0x9F8, "relocations": 35,
        "sha256": "595010c0cf079746859a8536b5e5146681d766eeceb62a080dbbb57d0613aa74",
        "callees": ["func_80066F84", "func_800671F8", "func_80067328", "func_800673A0"],
    },
    "func_8002A228": {
        "vram": 0x80029628, "size": 0xC6C, "relocations": 21,
        "sha256": "5ba22548e02817ad2b2f49b2b48d5e224632c6e7a8de12b695e24a8acc7f3201",
        "callees": ["func_80066F84"],
        "hooks": {0x80029C48: "{ extern void lambo_player_name_restore_for_record(uint8_t*, int); "
                              "lambo_player_name_restore_for_record(rdram, MEM_H(0x2E, ctx->r29)); }"},
    },
    "func_800657CC": {
        "vram": 0x80064BCC, "size": 0x1444, "relocations": 31,
        "sha256": "80bf2efc3aebbdbc9707aaa81d1683a979cabf86b844f0f6e9da61f915d5a657",
        "callees": ["func_80037780", "func_8005E660", "func_8005FABC", "func_80063DF8", "func_8006424C",
                    "func_80064F64", "func_80064FA8", "func_80065678", "func_80066F84", "func_80075730",
                    "func_800758F0"],
        "hooks": {pc: "{ extern int lambo_field_car(uint8_t*, int); "
                      "if (lambo_field_car(rdram, MEM_H(0x46, ctx->r29))) ctx->r1 = 1; }"
                  for pc in (0x80064C28, 0x80065A14)},
    },
    "func_8003CD84": {
        "vram": 0x8003C184, "size": 0x18FC, "relocations": 28,
        "sha256": "c28fe0d506eab5fa9f2fa7543593e8754647b70ddbd42ae414879ef2586038cd",
        "callees": ["func_80011710", "func_80013328", "func_80054BCC"],
        # Four gates of the reverse-track cheat, the player's saved name, and no
        # points after the sixth place in the port's larger race fields.
        "hooks": {
            **{pc: f"{{ extern int reverse_tracks_open; if (reverse_tracks_open) ctx->r{r} = 2; }}"
               for pc, r in ((0x8003C53C, 15), (0x8003C5E0, 8), (0x8003C684, 11), (0x8003C774, 25))},
            0x8003CE68: call("lambo_player_name_seed"),
            0x8003CFC4: "{ if (MEM_H(0, (gpr)(int32_t)0x800986D8) > 6) ctx->r15 = 0; }",
        },
    },
    "func_800152BC": {
        "vram": 0x800146BC, "size": 0xBD4, "relocations": 7,
        "sha256": "f22c9f65d9416bb745965b66a8cf66dced12320cafc970a81b9b82e870c1339c",
        "callees": ["func_80015E90", "func_800161AC", "func_80075720"],
    },
    "func_800165FC": {
        "vram": 0x800159FC, "size": 0xAC8, "relocations": 8,
        "sha256": "486ad31e793010f021fa3ef2a34e822c05fe458606f7bdf32bd3beb3f4415a0d",
        "callees": ["func_80075278", "func_80075720"],
        "hooks": {0x800159FC: emitter("begin", 0x800159FC), 0x800164B4: emitter("end", 0x800159FC)},
    },
    "func_8000F068": {
        "vram": 0x8000E468, "size": 0x1270, "relocations": 7,
        "sha256": "a80fa8c4651a5a9b7df4a1c418d73a508716966a18e0c0fd1ef3bffd7008a68a",
        "callees": ["func_80075278", "func_80075720", "func_80076024"],
        "hooks": {0x8000E468: emitter("begin", 0x8000E468), 0x8000F6C4: emitter("end", 0x8000E468)},
    },
    "func_80054FFC": {
        "vram": 0x800543FC, "size": 0x131C, "relocations": 6,
        "sha256": "fabb0f01e35184f710eebf7f2ee59a1364b211e848dd8587d714856877719048",
        "callees": ["func_80037F5C", "func_800751E4", "func_80075278", "func_80076024"],
        "hooks": {
            0x800551C8: "{ extern double lambo_wdc_map_factor(uint8_t*); ctx->f8.d *= lambo_wdc_map_factor(rdram); }",
            0x8005520C: "{ extern double lambo_wdc_map_factor(uint8_t*); ctx->f10.d *= lambo_wdc_map_factor(rdram); }",
            0x800553AC: "ctx->r24 &= 7;",
        },
    },
    "func_8004C070": {
        "vram": 0x8004B470, "size": 0xC44, "relocations": 0,
        "sha256": "126759c234aec103a50482d6c8e8115e92ce753272669f78f8d0a0ec7a5e88a7",
        "callees": [],
        # Digits 0 to 9 in place of 1 to 6.
        "instructions": {0x8004B664: 0x07200013, 0x8004B674: 0x2941000A,
                         0x8004BCE0: 0x240A0030, 0x8004C098: 0x2981003A},
        "hooks": {0x8004BDB4: "extern unsigned int lambo_field_digit_texture(uint8_t*, int, unsigned int); "
                              "ctx->r15 = (gpr)(int32_t)lambo_field_digit_texture(rdram, "
                              "MEM_HU(0x86, ctx->r29) - 48, (unsigned int)ctx->r15);"},
    },
    "func_80036854": {
        "vram": 0x80035C54, "size": 0xF2C, "relocations": 1,
        "sha256": "80aae1b7f672810ede966ee2fda484ddf59441f92c5aaad861ffcf8883d9587e",
        "callees": [],
        "hooks": {
            0x80035C54: "{ extern void lambo_rt_probe_sun_art(uint8_t*); lambo_rt_probe_sun_art(rdram); "
                        "extern unsigned lambo_rain_active(uint8_t*); if (lambo_rain_active(rdram)) return; }",
            0x800361BC: "{ extern void lambo_flare_ws_aspect_stretch(uint8_t*); lambo_flare_ws_aspect_stretch(rdram); }",
            0x80036A60: "{ extern void lambo_flare_ws_aspect_reset(uint8_t*); lambo_flare_ws_aspect_reset(rdram); }",
        },
    },
    "func_800102D8": {
        "vram": 0x8000F6D8, "size": 0xBFC, "relocations": 2,
        "sha256": "f5b6b5f4c5ed8c2c09f38ac43262511c04cd3e7f85105150499eb4c4f8d112cf",
        "callees": ["func_80037F5C", "func_80075278", "func_80076024"],
        "hooks": {
            0x8000F6D8: emitter("begin", 0x8000F6D8), 0x800102C4: emitter("end", 0x8000F6D8),
            0x8000F9AC: "{ extern void lambo_sky_panorama_start(uint8_t*); lambo_sky_panorama_start(rdram); }",
            0x8001025C: "{ extern void lambo_sky_extend_panorama(uint8_t*); lambo_sky_extend_panorama(rdram); }",
        },
    },
    # The menu background. Its former hook at 0x80043C88 moved the flag after a
    # widescreen race and is gone, so the original body runs unchanged.
    "func_8004384C": {
        "vram": 0x80042C4C, "size": 0x15E0, "relocations": 6,
        "sha256": "bce9d921109102e87ada320eb091a8d83f203c55633deb6f9154c1b593116713",
        "callees": ["func_80045BDC", "func_80075278", "func_80075500", "func_80076024",
                    "func_80076338", "func_800767F0"],
    },
    "func_80059C2C": {
        "vram": 0x8005902C, "size": 0xB80, "relocations": 5,
        "sha256": "17938799eaafa8bdb065919c666bae46e5e86b04233621e60300f4dca40e29f1",
        "callees": ["func_8004C070", "func_8004D468", "func_8005464C"],
    },
    "func_800400EC": {
        "vram": 0x8003F4EC, "size": 0x104, "relocations": 0,
        "sha256": "2fe193c57ba319be04d7a65fb650692a6374a4230be5d3f47fc25d7b7dcd76e5",
        "callees": ["func_800383A8"],
        "hooks": {0x8003F4EC: "{ extern void lambo_player_name_save(uint8_t*); lambo_player_name_save(rdram); }"},
    },
    "func_800401F0": {
        "vram": 0x8003F5F0, "size": 0x668, "relocations": 0,
        "sha256": "ed0aea20a8d0b97078332b8eb1edb08a85bfd17fcff72b68ed9b3a7a42cbdbf5",
        "callees": [],
        "hooks": {0x8003F5F0: "{ extern void lambo_player_name_restore_for_record(uint8_t*, int); "
                              "lambo_player_name_restore_for_record(rdram, (int16_t)ctx->r4); }"},
    },
    "func_80041538": {
        "vram": 0x80040938, "size": 0x244, "relocations": 1,
        "sha256": "19255eeab19462dc84479933e6d5eacb1f8833740feffa04ce844ffb9490efe5",
        "callees": ["func_800383A8", "func_800401F0", "func_80050274"],
    },
    "func_80068390": {
        "vram": 0x80067790, "size": 0x1380, "relocations": 0,
        "sha256": "50589dd19556b9febe337cf73d6b920af1fb31b41d28bb07c8f5ded7f38488c6",
        "callees": ["func_80008E08"],
    },
    "func_80056318": {
        "vram": 0x80055718, "size": 0x20A0, "relocations": 0,
        "sha256": "bfafe37d30b2fc4786768e9efa3ebf712c1113abc23d611f8e2f961dd102cda5",
        "callees": ["func_8004D468", "func_8004DB08", "func_80075278", "func_80076024"],
    },
    "func_80060DE4": {
        "vram": 0x800601E4, "size": 0x1A70, "relocations": 0,
        "sha256": "87eb3604c6b5457ee18719693841c942254867a446138d3025ad97d20587dc74",
        "callees": ["func_8005EBF4", "func_8005ED04", "func_8005EEA0", "func_8005FABC", "func_80062854",
                    "func_80062B04", "func_80062C34", "func_80062CFC", "func_80062E9C",
                    "func_800632C8", "func_800636F4", "func_80063810", "func_80063950",
                    "func_80063A60", "func_80063AE8", "func_80063D58", "func_80063DF8",
                    "func_80063F3C", "func_8006406C", "func_80064104", "func_80064184",
                    "func_8006424C", "func_80064294", "func_80064F64", "func_80064FA8"],
    },
    "func_80071A10": {
        "vram": 0x80070E10, "size": 0x14E8, "relocations": 0,
        "sha256": "e8f7de70195670a9ec31fffc229205333c83a4918677d92adcd65278425b2133",
        "callees": ["func_80066F84", "func_800673A0", "func_80072EF8", "func_80073A34", "func_80075278", "func_80076024"],
    },
    "func_80045BDC": {
        "vram": 0x80044FDC, "size": 0x2AFC, "relocations": 0,
        "sha256": "7dcd548583bd76a34c7422c30cdec3aae8d2e9c8ae10489359362b101f215e3f",
        "callees": ["func_80075720", "func_80075730"],
    },
}

BRANCH = re.compile(r"^(    // 0x(8[0-9A-F]{7}): b[a-z0-9]+ .*\n)    if \((.*)\) \{$", re.MULTILINE)


def instrument(code, bodies):
    """Report the address and outcome of every conditional branch, and each body's range."""
    addresses = []

    def replace(match):
        addresses.append(int(match[2], 16))
        return f"{match[1]}    if (reference_branch({len(addresses) - 1}, ({match[3]}) != 0)) {{"

    code = BRANCH.sub(replace, code)
    assert len(set(addresses)) == len(addresses)
    table = ", ".join(f"0x{address:08X}u" for address in addresses)
    return ("extern int reference_branch(int, int);\n"
            f"const unsigned int reference_branches[] = {{{table or '0'}}};\n"
            f"const int reference_branch_count = {len(addresses)};\n"
            "const char* const reference_body_names[] = {"
            + ", ".join(f'"{name}"' for name in bodies) + "};\n"
            "const unsigned int reference_body_ranges[][2] = {"
            + ", ".join(f"{{0x{b['vram']:08X}u, 0x{b['vram'] + b['size']:08X}u}}" for b in bodies.values())
            + f"}};\nconst int reference_body_count = {len(bodies)};\n"), code


def verify(rom, sections, name):
    """Check one body against its record and return its symbol range."""
    body = BODIES[name]
    vram, size = body["vram"], body["size"]
    offset = vram - 0x80000000 + 0xC00
    if hashlib.sha256(rom[offset:offset + size]).hexdigest() != body["sha256"]:
        raise ValueError(f"{name} oracle body differs from the verified function")
    # A recorded size that drops the final delay slot still decodes, so require
    # the return and its delay slot, followed by nothing but alignment words.
    words = struct.unpack_from(f">{size // 4}I", rom, offset)
    end = max(i for i, word in enumerate(words) if word == 0x03E00008) + 2
    if end > len(words) or any(words[end:]):
        raise ValueError(f"{name} oracle range does not end with its return")
    target = next(f for s in sections for f in s["functions"] if f["name"] == name)
    assert target["vram"] == vram and target["size"] == size


def build(names, recompiler, output):
    bodies = {name: BODIES[name] for name in names.split(",")}
    output = Path(output).resolve()
    output.mkdir(parents=True, exist_ok=True)
    rom_path = ROOT / "Automobili Lamborghini (USA).z64"
    rom = rom_path.read_bytes()
    if hashlib.sha256(rom).hexdigest() != ROM_SHA256:
        raise ValueError(f"{names} oracle requires the verified USA ROM")
    sections = tomllib.loads((ROOT / "lamborghini.syms.toml").read_text(encoding="utf-8"))["section"]
    for name in bodies:
        verify(rom, sections, name)
    callees = {callee for body in bodies.values() for callee in body["callees"]} - bodies.keys()
    # The recompiler leaves the operating system's functions to the runtime itself.
    ignored, missing = sorted(c for c in callees if not c.startswith(("os", "__os"))), set(callees)
    text = ""
    for section in sections:
        text += "[[section]]\n"
        for key, value in section.items():
            if key != "functions":
                text += f"{key}={json.dumps(value)}\n"
        selected = [f for f in section["functions"] if f["name"] in bodies or f["name"] in callees]
        missing -= {f["name"] for f in selected}
        text += "functions=[\n" + ",\n".join(
            "{name=" + json.dumps(f["name"]) + f',vram={f["vram"]},size={f["size"]}' + "}"
            for f in selected) + "\n]\n"
    assert not missing, f"Unknown callees: {sorted(missing)}"
    symbols = output / "symbols.toml"
    symbols.write_text(text, encoding="utf-8")
    text = "[input]\n" + "\n".join(f"{k}={json.dumps(str(v))}" for k, v in {
        "recomp_include": '#include "lambo_guest_calls.h"',
        "symbols_file_path": symbols.as_posix(),
        "rom_file_path": rom_path.as_posix(),
        "output_func_path": output.as_posix(),
    }.items()) + "\nsingle_file_output=true\n[patches]\nignored=" + json.dumps(ignored) + "\n"
    for name, body in bodies.items():
        relocation = references(rom, [(name, body["vram"], body["size"])])
        assert len(relocation) == body["relocations"], (name, len(relocation))
        instructions = {pc: 0 for _, pc, _, _ in relocation} | body.get("instructions", {})
        hooks = [(pc, code) for _, pc, _, code in relocation] + oracle_hooks(body.get("hooks", {}).items())
        assert len(instructions) == len(relocation) + len(body.get("instructions", {}))
        for pc, value in instructions.items():
            text += f'[[patches.instruction]]\nfunc="{name}"\nvram={pc}\nvalue={value}\n'
        for pc, code in hooks:
            text += f'[[patches.hook]]\nfunc="{name}"\nbefore_vram={pc}\ntext={json.dumps(code)}\n'
    config = output / "reference.toml"
    config.write_text(text, encoding="utf-8")
    subprocess.run([str(recompiler), str(config)], check=True)
    code = (output / ".c").read_text(encoding="utf-8")
    for name in bodies:
        definition = f"RECOMP_FUNC void {name}("
        assert code.count(definition) == 1
        code = code.replace(definition, f"RECOMP_FUNC void {name}_reference(")
    header, code = instrument(code, bodies)
    (output / "reference.c").write_text(header + code, encoding="utf-8")


if __name__ == "__main__":
    build(sys.argv[1], Path(sys.argv[2]).resolve(), sys.argv[3])
