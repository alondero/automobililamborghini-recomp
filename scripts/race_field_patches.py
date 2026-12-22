"""USA participant-table relocation inputs; see docs/race-fields.md.

The scanner follows literal LUI bases through indexed ADDU operations. It only
rewrites direct references (large signed displacements), never accesses through
an already materialized pointer. Guest source owns every such reference of the USA
game now, so the shipped config needs no block from here. The ROM oracles of the
parity tests still relocate the original bodies with it.
"""
import hashlib
import struct

ROM_SHA256 = 'cab2467684a58bc19c787423d704a961aa497629763367d9fe691172de58591c'
# Each camera table gets room for indices 0..16. Scalar scratch between the
# two direction tables and position tables is deliberately excluded.
CAMERA = [0x2D10, 0x2D28, 0x2D40, 0x2D58, 0x2D70, 0x2D98,
          0x2DD0, 0x2DF8, 0x2E20, 0x2E48, 0x2E70, 0x2E98,
          0x2EC0, 0x2EE8]
TABLES = [(0x800A0000 + off, 2 if i < 4 else 4, 0x80900000 + i * 0x100)
          for i, off in enumerate(CAMERA)]
TABLES += [(0x800A2F10, 2, 0x80900E00), (0x80098228, 2, 0x80901000), (0x800CE818, 12 * 2, 0x80901100),
           (0x800CE740, 2, 0x80901200), (0x800CE758, 2, 0x80901300),
           (0x800A5EE8, 16 * 0x84, 0x80902000), (0x800B69A8, 0x10C, 0x80910000),
           (0x800B8910, 0x40, 0x80918000), (0x800B9818, 8, 0x8091C000),
           (0x800B9878, 0x200, 0x80920000)]

def delta_for(address):
    for old, width, new in TABLES:
        if old <= address < old + width:
            return new - old
    return None

def references(rom, functions):
    if hashlib.sha256(rom).hexdigest() != ROM_SHA256:
        raise ValueError('Race-field relocation requires the verified USA ROM')
    found = []
    for name, start, size in functions:
        bases = {}
        for pc in range(start, start + size, 4):
            word = struct.unpack_from('>I', rom, pc - 0x80000000 + 0xC00)[0]
            op, rs, rt, rd = word >> 26, (word >> 21) & 31, (word >> 16) & 31, (word >> 11) & 31
            imm = (word & 0xFFFF) - (0x10000 if word & 0x8000 else 0)
            if op == 15:  # lui
                bases[rt] = (word & 0xFFFF) << 16
                continue
            # Only the upper literal base is tracked. A materialized pointer
            # kills the tag, preventing a second relocation of its field loads.
            base = bases.get(rs)
            delta = delta_for((base + imm) & 0xFFFFFFFF) if base is not None else None
            if op in (9, 32, 33, 35, 36, 37, 40, 41, 43, 49, 57) and delta is not None:
                address = f'ADD32(ctx->r{rs}, {imm + delta})'
                if op == 9:
                    text = f'ctx->r{rt} = {address};'
                elif op in (32, 33, 35, 36, 37):
                    macro = {32: 'MEM_B', 33: 'MEM_H', 35: 'MEM_W', 36: 'MEM_BU', 37: 'MEM_HU'}[op]
                    text = f'ctx->r{rt} = {macro}(0, {address});'
                elif op in (40, 41, 43):
                    macro = {40: 'MEM_B', 41: 'MEM_H', 43: 'MEM_W'}[op]
                    text = f'{macro}(0, {address}) = ctx->r{rt};'
                elif op == 49:
                    text = f'ctx->f{rt}.u32l = MEM_W(0, {address});'
                else:
                    text = f'MEM_W(0, {address}) = ctx->f{rt}.u32l;'
                found.append((name, pc, word, text))
            if op == 0:
                fn = word & 63
                if fn in (33, 37):  # addu/or, exactly one literal base
                    a, b = bases.get(rs), bases.get(rt)
                    bases[rd] = a if b is None else b if a is None else None
                elif fn not in (8, 9, 24, 25, 26, 27):
                    bases.pop(rd, None)
            elif op in (9, 8, 12, 13, 14, 10, 11, 32, 33, 35, 36, 37):
                bases.pop(rt, None)
    return found

def patch_blocks(rom, functions):
    """Config text that redirects the references of the given bodies, if any."""
    found = references(rom, functions)
    if not found:
        return ''
    result = ['\n# Expanded race-field table references (scripts/race_field_patches.py).']
    for name, pc, word, text in found:
        result.append(f'\n[[patches.instruction]]\nfunc = "{name}"\nvram = {pc:#x}\nvalue = 0\n'
                      f'\n[[patches.hook]]\nfunc = "{name}"\nbefore_vram = {pc:#x}\ntext = "{text}"\n')
    return '\n'.join(result)
