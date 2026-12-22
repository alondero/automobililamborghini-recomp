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
        # Guest source owns every body that reads a relocated field.
        names = {name for name, _, _ in functions}
        self.assertEqual(refs, [])
        self.assertEqual(fields.patch_blocks(rom, functions), '')
        self.assertNotIn('Expanded race-field table references', config_text)
        # The references of each replaced body.
        owned = {'func_8000A6C0': 88, 'func_80050860': 103, 'func_800030F8': 52,
                 'func_8001EC1C': 174, 'func_80032450': 244,
                 'boot_pad_apply_calibration': 96, 'func_8005AC84': 106,
                 'func_8002622C': 105, 'func_8002AE94': 102,
                 'func_80011F70': 75, 'func_800170C4': 80, 'func_80009158': 69,
                 'func_80028250': 55, 'func_80038D6C': 41,
                 'func_80011710': 10, 'func_80011ADC': 21, 'func_80012E7C': 24,
                 'func_800131A8': 8, 'func_80013328': 29, 'func_80029DCC': 14,
                 'func_8002A070': 10, 'func_8002807C': 4, 'func_80014D50': 6,
                 'func_80037780': 10, 'func_80037BC0': 12, 'func_8000637C': 1,
                 'func_80010ED4': 5, 'func_80014100': 1, 'func_80014390': 3,
                 'func_8005A7B0': 1, 'func_80058614': 4, 'func_80058770': 4,
                 'func_8006D6C0': 2, 'func_8006D8A4': 2, 'func_8006E26C': 2,
                 'func_8006E450': 2, 'func_80070E48': 1, 'func_800389A4': 4,
                 'func_800256C0': 7, 'func_80041538': 1,
                 'func_80025834': 35, 'func_8002A228': 21,
                 'func_800657CC': 31, 'func_8003CD84': 28,
                 'func_800152BC': 7, 'func_800165FC': 8, 'func_8000F068': 7,
                 'func_800102D8': 2, 'func_80036854': 1, 'func_8004384C': 6,
                 'func_80054FFC': 6, 'func_80059C2C': 5,
                 'BootLoadInitialAssets': 1}
        # Split fragments inside a replaced body repeat some of its references.
        fragments = {'func_80035C54', 'func_80027650',
                     'func_80013500', 'func_80013790', 'func_80037DA4', 'func_8006D850', 'func_8006DA30',
                     'func_8005A084'}
        for name, count in owned.items():
            restored = [(f['name'], f['vram'], f['size']) for section in symbols['section']
                        for f in section['functions']
                        if f['name'] not in excluded or f['name'] == name]
            self.assertEqual(len(fields.references(rom, restored)) - len(refs), count)
        # func_80036854 was declared long enough to cover func_80037780, so the
        # earlier map listed that body's ten references twice.
        old_sizes = {'func_80036854': 0x136C}
        restored = [(f['name'], f['vram'], old_sizes.get(f['name'], f['size'])) for section in symbols['section']
                    for f in section['functions']
                    if f['name'] not in excluded or f['name'] in owned or f['name'] in fragments]
        self.assertEqual(digest(fields.references(rom, restored)),
                         'd09b934bd8f9e42dce042f991b89b976559337e183be45798ce924c07f07ffcb')
        # A body that lost its replacement would be redirected by generated blocks.
        loader = next((f['name'], f['vram'], f['size']) for section in symbols['section']
                      for f in section['functions'] if f['name'] == 'BootLoadInitialAssets')
        blocks = tomllib.loads(fields.patch_blocks(rom, [loader]))['patches']
        self.assertEqual([(h['func'], h['before_vram']) for h in blocks['hook']], [(loader[0], 0x8000171C)])
        self.assertEqual([(p['func'], p['vram']) for p in blocks['instruction']], [(loader[0], 0x8000171C)])
        self.assertFalse(names & owned.keys())


if __name__ == '__main__':
    unittest.main()
