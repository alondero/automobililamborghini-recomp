"""The Miyoo register pass: which scratch registers it may take out of the context, and what it leaves alone."""
import importlib.util
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("opt_miyoo_recomp", ROOT / "scripts/opt_miyoo_recomp.py")
opt = importlib.util.module_from_spec(spec)
spec.loader.exec_module(opt)


def func(name, *lines):
    return f"RECOMP_FUNC void {name}(uint8_t* rdram, recomp_context* ctx) {{\n" + "\n".join(
        "    " + ln for ln in lines) + "\n;}"


def run(*funcs):
    out, stats = opt.optimise({"a": "\n".join(funcs) + "\n"})
    return out["a"], stats


class PromotionTests(unittest.TestCase):
    def test_scratch_becomes_local_and_other_registers_stay(self):
        text, stats = run(func("f", "ctx->r8 = MEM_W(ctx->r29, 0X4);", "ctx->r2 = ADD32(ctx->r8, 0X1);", "return;"))
        self.assertIn("gpr l_r8 = 0;", text)
        self.assertIn("l_r8 = MEM_W(ctx->r29, 0X4);", text)
        self.assertIn("ctx->r2 = ADD32(l_r8, 0X1);", text)
        self.assertIn("recomp_context* restrict ctx", text)
        self.assertEqual(stats["held"], {})

    def test_value_read_at_entry_stays_for_the_caller_and_the_callee(self):
        text, stats = run(
            func("caller", "ctx->r8 = ADD32(0, 0X1);", "callee(rdram, ctx);", "return;"),
            func("callee", "ctx->r2 = ctx->r8 | 0;", "return;"))
        self.assertEqual(stats["held"], {"caller": ["r8"], "callee": ["r8"]})
        self.assertNotIn("l_r8", text)

    def test_value_read_after_a_call_stays_down_the_call_chain(self):
        _, stats = run(
            func("top", "middle(rdram, ctx);", "ctx->r2 = ctx->r11 | 0;", "return;"),
            func("middle", "leaf(rdram, ctx);", "return;"),
            func("leaf", "ctx->r11 = ADD32(0, 0X7);", "return;"),
            func("other", "ctx->r11 = ADD32(0, 0X7);", "ctx->r2 = ctx->r11 | 0;", "return;"))
        self.assertEqual(stats["held"], {"top": ["r11"], "middle": ["r11"], "leaf": ["r11"]})

    def test_value_live_around_a_loop_with_a_call_stays(self):
        _, stats = run(
            func("f", "ctx->r9 = ADD32(0, 0X3);", "L_1:", "g(rdram, ctx);", "ctx->r9 = ADD32(ctx->r9, -0X1);",
                 "if (ctx->r9 != 0) {", "goto L_1;", "}", "return;"),
            func("g", "return;"))
        self.assertEqual(stats["held"], {"f": ["r9"], "g": ["r9"]})

    def test_one_branch_that_skips_the_write_keeps_the_register(self):
        _, stats = run(func("f", "if (ctx->r4 == 0) {", "goto L_1;", "}", "ctx->r8 = ADD32(0, 0X1);", "L_1:",
                            "ctx->r2 = ctx->r8 | 0;", "return;"))
        self.assertEqual(stats["held"], {"f": ["r8"]})

    def test_calls_through_pointers_do_not_pass_scratch(self):
        _, stats = run(
            func("f", "ctx->r25 = MEM_W(ctx->r4, 0X0);", "LOOKUP_FUNC(ctx->r25)(rdram, ctx);", "return;"),
            func("fragment", "ctx->r2 = ctx->r8 | 0;", "return;"))
        self.assertEqual(stats["held"], {"fragment": ["r8"]})

    def test_value_after_a_pointer_call_stays_everywhere(self):
        _, stats = run(
            func("f", "LOOKUP_FUNC(ctx->r4)(rdram, ctx);", "ctx->r2 = ctx->r8 | 0;", "return;"),
            func("g", "ctx->r8 = ADD32(0, 0X1);", "return;"))
        self.assertEqual(stats["held"], {"f": ["r8"], "g": ["r8"]})


class FloatTests(unittest.TestCase):
    def test_halves_of_a_double_are_tracked_apart(self):
        # mtc1 to f5 then f4 makes one double; only one half written is a read of the old other half
        both, stats = run(func("f", "ctx->f_odd[(5 - 1) * 2] = ctx->r1;", "ctx->f4.u32l = 0;",
                               "ctx->f0.d = ctx->f4.d;", "return;").replace("ctx->r1", "ctx->r4"))
        self.assertEqual(stats["held"], {})
        self.assertIn("l_f4.u32h = ctx->r4;", both)
        self.assertNotIn("f_odd", both)
        _, stats = run(func("f", "ctx->f4.u32l = 0;", "ctx->f0.d = ctx->f4.d;", "return;"))
        self.assertEqual(stats["held"], {"f": ["f4"]})

    def test_rounding_mode_changes_are_fenced(self):
        text, _ = run(func("f", "ctx->f4.fl = MUL_S(ctx->f12.fl, ctx->f14.fl);", "set_cop1_cs(ctx->r5);",
                           "ctx->f6.u32l = CVT_W_S(ctx->f4.fl);", "ctx->r2 = (int32_t)ctx->f6.u32l;", "return;"))
        line = next(ln for ln in text.splitlines() if "set_cop1_cs" in ln)
        before, after = line.split("set_cop1_cs(ctx->r5);")
        for side in (before, after):
            self.assertIn("HH_FP_FENCE(l_f4.d);", side)
            self.assertIn("HH_FP_FENCE(l_f6.d);", side)


class UnalignedLoadTests(unittest.TestCase):
    LEFT = "ctx->r1 = do_lwl(rdram, ctx->r1, ctx->r25, 0X0);"
    RIGHT = "ctx->r1 = do_lwr(rdram, ctx->r1, ctx->r25, 0X3);"

    def body(self, *load):
        return func("f", "ctx->r25 = MEM_W(ctx->r4, 0X0);", *load, "MEM_W(0X0, ctx->r5) = ctx->r1;", "return;")

    def test_a_full_pair_does_not_read_the_old_register(self):
        self.assertEqual(run(self.body(self.LEFT, self.RIGHT))[1]["held"], {})

    def test_half_a_pair_or_another_word_does(self):
        self.assertEqual(run(self.body(self.LEFT))[1]["held"], {"f": ["r1"]})
        self.assertEqual(run(self.body(self.LEFT, self.RIGHT.replace("0X3", "0X7")))[1]["held"], {"f": ["r1"]})
        moved = "ctx->r25 = ADD32(ctx->r25, 0X4);"
        self.assertEqual(run(self.body(self.LEFT, moved, self.RIGHT))[1]["held"], {"f": ["r1"]})


class RefusalTests(unittest.TestCase):
    def refuses(self, *lines):
        with self.assertRaises(SystemExit):
            run(func("f", *lines))

    def test_unknown_statements_stop_the_build(self):
        self.refuses("mystery(ctx->r8);")

    def test_64_bit_registers_stop_the_build(self):
        self.refuses("ctx->r8 = LD(ctx->r29, 0X0);")
        self.refuses("SD(ctx->r8, 0X0, ctx->r29);")
        self.refuses("ctx->r3 = ctx->r2 << (0 + 32);")
        self.refuses("DDIVU(U64(ctx->r14), U64(ctx->r15), &lo, &hi);")

    def test_every_64_bit_form_of_the_generator_stops_the_build(self):
        # N64Recomp's operations.cpp and cgenerator.cpp: what it writes for each 64-bit instruction
        for name, line in {
            "ld": "ctx->r2 = LD(ctx->r29, 0X10);", "lwu": "ctx->r2 = MEM_WU(ctx->r4, 0X0);",
            "ldl": "ctx->r2 = do_ldl(rdram, ctx->r2, ctx->r4, 0X0);", "ldr": "ctx->r2 = do_ldr(rdram, ctx->r2, ctx->r4, 0X7);",
            "sd": "SD(ctx->r2, 0X0, ctx->r29);", "sdl": "do_sdl(rdram, 0X0, ctx->r4, ctx->r2);",
            "sdr": "do_sdr(rdram, 0X7, ctx->r4, ctx->r2);",
            "daddu": "ctx->r2 = ctx->r3 + ctx->r4;", "daddu from zero": "ctx->r2 = 0 + ctx->r4;",
            "daddu of zero": "ctx->r2 = ctx->r4 + 0;", "daddiu": "ctx->r2 = ctx->r3 + 0X1;",
            "dsubu": "ctx->r2 = ctx->r3 - ctx->r4;", "dnegu": "ctx->r2 = 0 - ctx->r4;",
            "dsll": "ctx->r2 = ctx->r3 << 3;", "dsrl": "ctx->r2 = ctx->r3 >> 3;", "dsra": "ctx->r2 = SIGNED(ctx->r3) >> 3;",
            "dsll32": "ctx->r2 = ctx->r3 << (0 + 32);", "dsrl32": "ctx->r2 = ctx->r3 >> (4 + 32);",
            "dsra32": "ctx->r2 = SIGNED(ctx->r3) >> (0 + 32);",
            "dsllv": "ctx->r2 = ctx->r3 << (ctx->r4 & 63);", "dsrlv": "ctx->r2 = ctx->r3 >> (ctx->r4 & 63);",
            "dsrav": "ctx->r2 = SIGNED(ctx->r3) >> (ctx->r4 & 63);",
            "dmult": "DMULT(S64(ctx->r2), S64(ctx->r3), &lo, &hi);", "dmultu": "DMULTU(U64(ctx->r2), U64(ctx->r3), &lo, &hi);",
            "ddiv": "DDIV(S64(ctx->r2), S64(ctx->r3), &lo, &hi);", "ddivu": "DDIVU(U64(ctx->r2), U64(ctx->r3), &lo, &hi);",
            "dmfc1": "ctx->r2 = ctx->f4.u64;", "dmtc1": "ctx->f4.u64 = ctx->r2;",
            "cvt.d.l": "ctx->f4.d = CVT_D_L(ctx->f6.u64);", "cvt.s.l": "ctx->f4.fl = CVT_S_L(ctx->f6.u64);",
            "cvt.l.d": "ctx->f4.u64 = CVT_L_D(ctx->f6.d);", "cvt.l.s": "ctx->f4.u64 = CVT_L_S(ctx->f6.fl);",
            "trunc.l.d": "ctx->f4.u64 = TRUNC_L_D(ctx->f6.d);", "trunc.l.s": "ctx->f4.u64 = TRUNC_L_S(ctx->f6.fl);",
            "round.l.d": "ctx->f4.u64 = llround(ctx->f6.d);", "round.l.s": "ctx->f4.u64 = llroundf(ctx->f6.fl);",
            "ceil.l.d": "ctx->f4.u64 = S64(ceil(ctx->f6.d));", "ceil.l.s": "ctx->f4.u64 = S64(ceilf(ctx->f6.fl));",
            "floor.l.d": "ctx->f4.u64 = S64(floor(ctx->f6.d));", "floor.l.s": "ctx->f4.u64 = S64(floorf(ctx->f6.fl));",
        }.items():
            with self.subTest(name):
                self.refuses(line)

    def test_a_register_write_in_no_listed_form_stops_the_build(self):
        self.refuses("ctx->r2 = NEW_HELPER(ctx->r3);")

    def test_32_bit_forms_are_accepted(self):
        run(func("f", "ctx->r2 = S32(0X8004 << 16);", "ctx->r2 = ADD32(ctx->r3, -0X8);", "ctx->r2 = SUB32(0, ctx->r3);",
                 "ctx->r2 = 0 + 0X10;", "ctx->r2 = ctx->r3 | 0;", "ctx->r2 = ctx->r3 & 0XFF;", "ctx->r2 = ~(ctx->r3 | 0);",
                 "ctx->r2 = S32(ctx->r3 << 2);", "ctx->r2 = S32(U32(ctx->r3) >> 2);", "ctx->r2 = S32(SIGNED(ctx->r3) >> 2);",
                 "ctx->r2 = S32(ctx->r3 << (ctx->r4 & 31));", "ctx->r2 = SIGNED(ctx->r3) < 0X5 ? 1 : 0;",
                 "ctx->r2 = ctx->r3 < ctx->r4 ? 1 : 0;", "ctx->r2 = MEM_BU(ctx->r4, 0X0);",
                 "ctx->r2 = (int32_t)ctx->f4.u32l;", "ctx->r2 = lo;", "ctx->f4.u64 = LD(ctx->r4, 0X0);",
                 "SD(ctx->f4.u64, 0X0, ctx->r4);", "return;"))

    def test_a_function_without_an_end_stops_the_build(self):
        with self.assertRaises(SystemExit):
            run(func("f", "return;").replace("\n;}", ""), func("g", "return;"))

    def test_an_end_on_the_last_statement_line_is_an_end(self):
        text, stats = run(func("f", "ctx->r8 = ctx->r4 | 0;", "cop0_status_write(ctx, ctx->r8);").replace("\n;}", ";}"),
                          func("g", "return;"))
        self.assertEqual(stats["functions"], 2)
        self.assertEqual(text.count("{"), text.count("}"))


if __name__ == "__main__":
    unittest.main()
