"""Verify the maneuver-cap seam is owned by guest race/AI source."""
import hashlib
from pathlib import Path
import struct
import tomllib
import unittest

ROOT = Path(__file__).resolve().parents[1]
ROMS = {
    'usa': ('Automobili Lamborghini (USA).z64', 'cab2467684a58bc19c787423d704a961aa497629763367d9fe691172de58591c'),
    'japan': ('Super Speed Race 64 (Japan).z64', '06c9c992014da5982e747117c690c1590a011c0c6756b0522df126366bf8b9a1'),
}


class ThrottleBridgeTests(unittest.TestCase):
    def test_guest_source_owns_cap_seam_without_generated_hooks(self):
        config = tomllib.loads((ROOT / 'lamborghini.us.toml').read_text())
        self.assertFalse(
            [hook for hook in config['patches'].get('hook', []) if hook.get('func') == 'func_8002D37C'])
        self.assertFalse(
            [item for item in config['patches'].get('instruction', []) if item.get('func') == 'func_8002D37C'])
        source = (ROOT / 'guest/race_ai.c').read_text(encoding='utf-8')
        self.assertEqual(source.count('lambo_ai_maneuver_cap_query()'), 2)
        self.assertIn('u32 cap = lambo_ai_maneuver_cap_query();', source)
        self.assertIn('(s16) lambo_ai_maneuver_cap_query();', source)
        header = (ROOT / 'guest/host_settings.h').read_text(encoding='utf-8')
        self.assertIn('HOST_ANSWER(u32 lambo_ai_maneuver_cap_query(void), 100)', header)
        symbols = (ROOT / 'guest/symbols.ld').read_text(encoding='utf-8')
        self.assertIn('lambo_ai_maneuver_cap_query = 0x8F000014;', symbols)

    def test_verified_roms_have_matching_speed_gate_and_only_cap_difference(self):
        if any(not (ROOT / name).exists() for name, _ in ROMS.values()):
            self.skipTest('local USA and Japanese cartridges are required')
        data = {}
        for region, (name, expected_hash) in ROMS.items():
            data[region] = (ROOT / name).read_bytes()
            self.assertEqual(hashlib.sha256(data[region]).hexdigest(), expected_hash)
        def instruction(region, pc, opcode, rs, rt, immediate):
            word, = struct.unpack_from('>I', data[region], pc - 0x7FFFF400)
            self.assertEqual((word >> 26, (word >> 21) & 31, (word >> 16) & 31, word & 65535),
                             (opcode, rs, rt, immediate & 65535), f'{region} {pc:#x}')
        # Identical signed speed<60 gates, dry/US cap100 versus wet cap60.
        for region, pc, register in [('usa', 0x8002FE90, 8), ('japan', 0x80035BA4, 25), ('japan', 0x80035D08, 15)]:
            instruction(region, pc, 10, register, 1, 60)
        instruction('japan', 0x80035B6C, 33, 15, 15, 0x503C)
        instruction('japan', 0x80035B70, 9, 0, 1, 1)
        instruction('japan', 0x80035B74, 4, 15, 1, (0x80035CE0 - 0x80035B78) // 4)
        for region, compare_pc, register, cap_pc, target, limit in [
                ('usa', 0x8002FEF8, 24, 0x8002FF10, 8, 100),
                ('japan', 0x80035C0C, 12, 0x80035C24, 25, 100),
                ('japan', 0x80035D70, 11, 0x80035D88, 15, 60)]:
            instruction(region, compare_pc, 10, register, 1, limit + 1)
            instruction(region, cap_pc, 9, 0, target, limit)
        # Both acceleration and deceleration retain their signed-halfword writes.
        for region, pc, rs, rt, amount in [('usa', 0x8002FED0, 25, 9, 10), ('japan', 0x80035D48, 25, 9, 10),
                                         ('usa', 0x8002FF6C, 14, 12, -10), ('japan', 0x80035DE4, 10, 24, -10)]:
            instruction(region, pc, 9, rs, rt, amount)
        instruction('usa', 0x8002FEF4, 33, 24, 24, 0x6A52)
        instruction('japan', 0x80035D6C, 33, 11, 11, -0x5D76)
        for region, pc, base, value, displacement in [
                ('usa', 0x8002FED4, 15, 9, 0xAA), ('japan', 0x80035D4C, 14, 9, 0xAA),
                ('usa', 0x8002FF2C, 1, 8, 0x6A52), ('japan', 0x80035DA4, 1, 15, -0x5D76),
                ('usa', 0x8002FF70, 15, 12, 0xAA), ('japan', 0x80035DE8, 14, 24, 0xAA)]:
            instruction(region, pc, 41, base, value, displacement)


if __name__ == '__main__':
    unittest.main()
