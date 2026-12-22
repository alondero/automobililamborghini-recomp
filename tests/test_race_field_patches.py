"""Pin the ROM relocation inventory and parity of generated field patches."""
import hashlib
from pathlib import Path
import sys
import tomllib
import unittest
ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'scripts'))
import race_field_patches as fields  # noqa: E402 -- path set above

class RaceFieldPatchTests(unittest.TestCase):
    def test_rejects_unverified_rom(self):
        with self.assertRaises(ValueError):
            fields.references(bytes(4096), [])

    @unittest.skipUnless((ROOT / 'Automobili Lamborghini (USA).z64').exists(), 'USA ROM required')
    def test_generation_and_reference_inventory(self):
        config_text = (ROOT / 'lamborghini.us.toml').read_text(encoding='utf-8')
        config = tomllib.loads(config_text)
        excluded = set(config['patches']['stubs'] + config['patches']['ignored'])
        symbols = tomllib.loads((ROOT / 'lamborghini.syms.toml').read_text())
        functions = [(f['name'], f['vram'], f['size']) for section in symbols['section']
                     for f in section['functions'] if f['name'] not in excluded]
        rom = (ROOT / 'Automobili Lamborghini (USA).z64').read_bytes()
        refs = fields.references(rom, functions)
        def digest(rows):
            return hashlib.sha256('\n'.join(f'{pc:08x}:{word:08x}' for _,pc,word,_ in rows).encode()).hexdigest()
        fingerprint = digest(refs)
        # Compiled guest source owns the relocated fields of the bodies it
        # replaces. All remaining hook/instruction records match the
        # pre-migration map.
        names = {name for name, _, _ in functions}
        self.assertNotIn('func_8006B470', names)
        self.assertNotIn('func_80019D20', names)
        self.assertNotIn('func_8002D37C', names)
        self.assertNotIn('func_8000A6C0', names)
        self.assertEqual(fingerprint, '6f8aff461a4fbc04eac6e2b0b3b0e680a0bbe1b3b2570563b2d6152d08242563')
        # These bodies' references are the only ones that left.
        owned = {'func_8000A6C0': 88, 'func_80050860': 103, 'func_800030F8': 52,
                 'func_8001EC1C': 174, 'func_80032450': 244,
                 'boot_pad_apply_calibration': 96, 'func_8005AC84': 106,
                 'func_8002622C': 105, 'func_8002AE94': 102,
                 'func_80011F70': 75, 'func_800170C4': 80, 'func_80009158': 69,
                 'func_80028250': 55, 'func_80038D6C': 41}
        # Split fragments inside a replaced body repeat some of its references.
        fragments = {'func_80035C54', 'func_80027650'}
        for name, count in owned.items():
            restored = [(f['name'], f['vram'], f['size']) for section in symbols['section']
                        for f in section['functions']
                        if f['name'] not in excluded or f['name'] == name]
            self.assertEqual(len(fields.references(rom, restored)) - len(refs), count)
        restored = [(f['name'], f['vram'], f['size']) for section in symbols['section']
                    for f in section['functions']
                    if f['name'] not in excluded or f['name'] in owned or f['name'] in fragments]
        self.assertEqual(digest(fields.references(rom, restored)),
                         'd09b934bd8f9e42dce042f991b89b976559337e183be45798ce924c07f07ffcb')
        # Minimap aliases start at entrant one while its loop is zero-based.
        # Both the AI route point and the player-label body lookup must move.
        pcs = {pc for _, pc, _, _ in refs}
        self.assertTrue({0x8005519C, 0x8005532C, 0x80055500, 0x80055544} <= pcs)
        actual = tomllib.loads(fields.patch_blocks(rom, functions))
        checked = tomllib.loads(config_text[config_text.index('# Expanded race-field table references'):])
        self.assertEqual(actual, checked)
        hooks = {h['before_vram']: h['text'] for h in actual['patches']['hook']}
        # The dispatcher's two place string builders are guest source now.
        for pc in (0x800508C8, 0x80050A14):
            self.assertNotIn(pc, hooks)
        self.assertNotIn('func_80050860', names)
        # The pause-menu restart marker is a guest call now.
        self.assertNotIn(0x800032B0, hooks)
        self.assertNotIn('func_800030F8', names)
        self.assertFalse(names & owned.keys())
        self.assertFalse({'func_80032450', 'boot_pad_apply_calibration'} &
                         {i['func'] for i in actual['patches']['instruction']})
        self.assertEqual(hooks[0x800553AC], '{ ctx->r24 &= 7; }')
