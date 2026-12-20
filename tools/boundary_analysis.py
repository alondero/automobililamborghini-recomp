"""Reusable static boundary evidence for the USA Nintendo 64 ROM.

The scanner is deliberately conservative. It reports exact direct calls, static branch
edges, aligned stored words, simple absolute-pointer materialization, frame shape, and
fall-through facts without using generated C as evidence. Pointer scans are static and
therefore cannot prove that no indirect caller exists; their positive results are exact,
while negative results mean no reference of the scanned form was found.
"""
from __future__ import annotations

import struct
import tomllib
from pathlib import Path

BRANCH_OPCODES = (1, 4, 5, 6, 7, 20, 21, 22, 23)
COP1 = 17
COP1_BC = 8
JUMP = 2
JAL = 3
SPECIAL = 0
REGIMM = 1
LUI = 15
ADDIU = 9
ORI = 13
JR = 8
JALR = 9
SP = 29
RA = 31
POINTER_FLOOR = 0x80000000
POINTER_CEILING = 0x80900000


def sign_extend16(value: int) -> int:
    return value - 0x10000 if value & 0x8000 else value


def branch_target(instruction: int, at: int) -> int | None:
    """Static branch or jump target of one instruction, or None."""
    opcode = instruction >> 26
    rs = (instruction >> 21) & 0x1F
    immediate = sign_extend16(instruction & 0xFFFF)
    if opcode in BRANCH_OPCODES or (opcode == COP1 and rs == COP1_BC):
        return at + 4 + (immediate << 2)
    if opcode == JUMP:
        return ((instruction & 0x03FFFFFF) << 2) | ((at + 4) & 0xF0000000)
    return None


def jal_target(instruction: int, at: int) -> int | None:
    if instruction >> 26 != JAL:
        return None
    return ((instruction & 0x03FFFFFF) << 2) | ((at + 4) & 0xF0000000)


def encode_branch(opcode: int, immediate: int, rs: int = 0, rt: int = 0) -> int:
    return (opcode << 26) | (rs << 21) | (rt << 16) | (immediate & 0xFFFF)


def encode_lui(rt: int, immediate: int) -> int:
    return (LUI << 26) | (rt << 16) | (immediate & 0xFFFF)


def encode_addiu(rt: int, rs: int, immediate: int) -> int:
    return (ADDIU << 26) | (rs << 21) | (rt << 16) | (immediate & 0xFFFF)


def encode_ori(rt: int, rs: int, immediate: int) -> int:
    return (ORI << 26) | (rs << 21) | (rt << 16) | (immediate & 0xFFFF)


def encode_jal(address: int) -> int:
    return (JAL << 26) | ((address >> 2) & 0x03FFFFFF)


def encode_jr_ra() -> int:
    return (RA << 21) | JR


def is_jr_ra(instruction: int) -> bool:
    return (
        instruction >> 26 == SPECIAL
        and ((instruction >> 21) & 0x1F) == RA
        and (instruction & 0x3F) == JR
    )


def is_indirect_jump(instruction: int) -> bool:
    return instruction >> 26 == SPECIAL and (instruction & 0x3F) in (JR, JALR)


def is_conditional_branch(instruction: int) -> bool:
    opcode = instruction >> 26
    rs = (instruction >> 21) & 0x1F
    if opcode == COP1 and rs == COP1_BC:
        return True
    if opcode in (5, 6, 7, 21, 22, 23):
        return True
    if opcode in (4, 20):
        return ((instruction >> 21) & 0x1F) != ((instruction >> 16) & 0x1F)
    if opcode == REGIMM:
        return True
    return False


def is_unconditional_control(instruction: int) -> bool:
    opcode = instruction >> 26
    if opcode == JUMP or is_indirect_jump(instruction):
        return True
    if opcode in (4, 20):
        return ((instruction >> 21) & 0x1F) == ((instruction >> 16) & 0x1F)
    return False


def static_edge_kind(instruction: int) -> str | None:
    opcode = instruction >> 26
    rs = (instruction >> 21) & 0x1F
    if opcode == COP1 and rs == COP1_BC:
        return "cop1_branch"
    if opcode in (20, 21, 22, 23):
        return "branch_likely"
    if opcode in (1, 4, 5, 6, 7):
        return "conditional_branch"
    if opcode == JUMP:
        return "unconditional_jump"
    return None


def written_gpr(instruction: int) -> int | None:
    """Best-effort destination GPR for straight-line constant tracking."""
    opcode = instruction >> 26
    rt = (instruction >> 16) & 0x1F
    rd = (instruction >> 11) & 0x1F
    function = instruction & 0x3F
    if opcode == SPECIAL:
        if function in (JR, 0x0D, 0x0C, 0x0F):
            return None
        if function == JALR:
            return rd or RA
        return rd
    if opcode in (REGIMM, JUMP, JAL, 4, 5, 6, 7, 20, 21, 22, 23, COP1):
        return RA if opcode == JAL else None
    if 0x28 <= opcode <= 0x3F:
        return None
    return rt


def has_delay_slot(instruction: int) -> bool:
    opcode = instruction >> 26
    rs = (instruction >> 21) & 0x1F
    return (
        opcode in (*BRANCH_OPCODES, JUMP, JAL)
        or (opcode == COP1 and rs == COP1_BC)
        or is_indirect_jump(instruction)
    )


def sp_add_immediate(instruction: int) -> int | None:
    if (
        instruction >> 26 == ADDIU
        and ((instruction >> 21) & 0x1F) == SP
        and ((instruction >> 16) & 0x1F) == SP
    ):
        return sign_extend16(instruction & 0xFFFF)
    return None


class BoundaryAnalysis:
    """Cached ROM-wide static reference evidence keyed by declared symbol."""

    def __init__(self, symbols_path: Path, rom_path: Path):
        self.symbols_path = Path(symbols_path)
        self.rom_path = Path(rom_path)
        symbols = tomllib.loads(self.symbols_path.read_text(encoding="utf-8"))
        self.sections = symbols["section"]
        self.functions = {
            function["name"]: (function["vram"], function["size"], section["rom"], section["vram"])
            for section in self.sections
            for function in section.get("functions", [])
        }
        self.rom = self.rom_path.read_bytes()
        self._evidence_cache = {}
        self._scan_code_references()
        self._scan_materialized_pointers()
        self._scan_stored_words()

    def section_for(self, vram: int) -> dict | None:
        for section in self.sections:
            if section["vram"] <= vram < section["vram"] + section["size"]:
                return section
        return None

    def rom_offset(self, vram: int) -> int | None:
        section = self.section_for(vram)
        if section is None:
            return None
        return vram - section["vram"] + section["rom"]

    def vram_for_rom_offset(self, offset: int) -> int | None:
        for section in self.sections:
            if section["rom"] <= offset < section["rom"] + section["size"]:
                return offset - section["rom"] + section["vram"]
        return None

    def read_word(self, vram: int) -> int:
        offset = self.rom_offset(vram)
        if offset is None or offset + 4 > len(self.rom):
            raise ValueError(f"{vram:#x} is outside the mapped ROM sections")
        return struct.unpack_from(">I", self.rom, offset)[0]

    def read_rom_word(self, offset: int) -> int:
        return struct.unpack_from(">I", self.rom, offset)[0]

    def code_vram_ranges(self) -> list[tuple[int, int]]:
        return [
            (section["vram"], section["vram"] + section["size"])
            for section in self.sections
        ]

    def is_code_address(self, value: int) -> bool:
        return any(start <= value < end for start, end in self.code_vram_ranges())

    def _scan_code_references(self):
        branch_refs = {}
        jal_refs = {}
        for section in self.sections:
            for offset in range(0, section["size"], 4):
                at = section["vram"] + offset
                rom_offset = section["rom"] + offset
                if rom_offset + 4 > len(self.rom):
                    break
                instruction = struct.unpack_from(">I", self.rom, rom_offset)[0]
                target = branch_target(instruction, at)
                if target is not None:
                    branch_refs.setdefault(target, []).append(at)
                call_target = jal_target(instruction, at)
                if call_target is not None:
                    jal_refs.setdefault(call_target, []).append(at)
        self.static_branch_refs = {target: sorted(sites) for target, sites in branch_refs.items()}
        self.direct_jal_refs = {target: sorted(sites) for target, sites in jal_refs.items()}

    def _scan_materialized_pointers(self):
        """Track simple absolute constants through straight-line MIPS arithmetic.

        The tracker follows lui, addiu, ori, and zero-extending register copies in linear
        instruction order. It intentionally over-approximates across branches, so a positive
        result must be read as an instruction sequence that can materialize the value, not as
        proof of the dynamic path. A negative result is bounded to these common forms.
        """
        references = {}
        for section in self.sections:
            constants = {}
            for offset in range(0, section["size"], 4):
                rom_offset = section["rom"] + offset
                if rom_offset + 4 > len(self.rom):
                    break
                instruction = struct.unpack_from(">I", self.rom, rom_offset)[0]
                at = section["vram"] + offset
                opcode = instruction >> 26
                rs = (instruction >> 21) & 0x1F
                rt = (instruction >> 16) & 0x1F
                rd = (instruction >> 11) & 0x1F
                function = instruction & 0x3F
                if opcode == LUI:
                    constants[rt] = (instruction & 0xFFFF) << 16
                    continue
                if opcode in (ADDIU, ORI) and rs in constants:
                    low = instruction & 0xFFFF
                    value = (constants[rs] + (sign_extend16(low) if opcode == ADDIU else low)) & 0xFFFFFFFF
                    constants[rt] = value
                    if POINTER_FLOOR <= value < POINTER_CEILING:
                        references.setdefault(value, []).append(at)
                    continue
                if (
                    opcode == SPECIAL
                    and function in (0x21, 0x25)
                    and rs in constants
                    and rt == 0
                ):
                    constants[rd] = constants[rs]
                    continue
                written = written_gpr(instruction)
                if written is not None:
                    constants.pop(written, None)
        self.materialized_refs = {target: sorted(sites) for target, sites in references.items()}

    def _scan_stored_words(self):
        positions = {}
        for offset in range(0, len(self.rom) - 3, 4):
            value = struct.unpack_from(">I", self.rom, offset)[0]
            if POINTER_FLOOR <= value < POINTER_CEILING:
                positions.setdefault(value, []).append(offset)
        self.stored_word_positions = positions

    def table_run_length(self, rom_offset: int) -> int:
        if rom_offset % 4 or not self.is_code_address(self.read_rom_word(rom_offset)):
            return 0
        maximum_entries = 64
        start = rom_offset
        entries = 1
        while (
            entries < maximum_entries
            and start - 4 >= 0
            and self.is_code_address(self.read_rom_word(start - 4))
        ):
            start -= 4
            entries += 1
        end = rom_offset + 4
        while (
            entries < maximum_entries
            and end + 4 <= len(self.rom)
            and self.is_code_address(self.read_rom_word(end))
        ):
            end += 4
            entries += 1
        return entries

    def stored_refs_for(self, target: int) -> list[dict]:
        refs = []
        for offset in self.stored_word_positions.get(target, []):
            table_run_length = self.table_run_length(offset)
            refs.append({
                "rom_offset": offset,
                "vram": self.vram_for_rom_offset(offset),
                "table_like": table_run_length >= 2,
                "table_run_length": table_run_length,
            })
        return refs

    def covering_symbols(self, vram: int, size: int, exclude: str = "") -> list[str]:
        end = vram + size
        return sorted(
            name
            for name, (start, other_size, _, _) in self.functions.items()
            if name != exclude and start <= vram and end <= start + other_size
        )

    def overlapping_symbols(self, vram: int, size: int, exclude: str = "") -> list[str]:
        end = vram + size
        return sorted(
            name
            for name, (start, other_size, _, _) in self.functions.items()
            if name != exclude and start < end and vram < start + other_size
        )

    def prologue_shape(self, vram: int) -> dict:
        first = self.read_word(vram)
        frame_delta = sp_add_immediate(first)
        if frame_delta is not None and frame_delta < 0:
            return {"kind": "frame", "frame_size": -frame_delta, "first_instruction": first}
        return {"kind": "none", "frame_size": 0, "first_instruction": first}

    def terminal_epilogue_shape(self, vram: int, size: int) -> dict:
        instructions = []
        for offset in range(max(0, size - 16 * 4), size, 4):
            at = vram + offset
            instructions.append((at, self.read_word(at)))
        for index in range(len(instructions) - 1, -1, -1):
            at, instruction = instructions[index]
            if not is_jr_ra(instruction):
                continue
            frame_size = 0
            for check_index in (index - 2, index - 1, index + 1):
                if 0 <= check_index < len(instructions):
                    delta = sp_add_immediate(instructions[check_index][1])
                    if delta is not None and delta > 0:
                        frame_size = delta
                        break
            return {
                "kind": "matching_frame" if frame_size else "leaf_return",
                "address": at,
                "frame_size": frame_size,
            }
        return {"kind": "none", "address": 0, "frame_size": 0}

    def fallthrough_shape(self, vram: int, size: int) -> dict:
        entry_before = None
        entry_before_before = None
        previous_offset = self.rom_offset(vram - 4)
        previous_previous_offset = self.rom_offset(vram - 8)
        if previous_offset is not None:
            entry_before = self.read_word(vram - 4)
        if previous_previous_offset is not None:
            entry_before_before = self.read_word(vram - 8)
        entry_is_delay_slot = entry_before is not None and has_delay_slot(entry_before)
        blocked_by_unconditional = (
            not entry_is_delay_slot
            and entry_before_before is not None
            and is_unconditional_control(entry_before_before)
        )
        end = vram + size
        final_instruction = self.read_word(end - 4)
        penultimate = self.read_word(end - 8) if size >= 8 else 0
        exit_falls_through = not (
            is_unconditional_control(final_instruction)
            or (has_delay_slot(penultimate) and is_unconditional_control(penultimate))
        )
        return {
            "entry_is_delay_slot": entry_is_delay_slot,
            "entry_blocked_by_unconditional_control": blocked_by_unconditional,
            "entry_can_fall_through": not blocked_by_unconditional,
            "exit_can_fall_through": exit_falls_through,
        }

    def static_targets(self, vram: int, size: int) -> list[dict]:
        out = []
        starts = {start for start, _, _, _ in self.functions.values()}
        for offset in range(0, size, 4):
            at = vram + offset
            instruction = self.read_word(at)
            target = branch_target(instruction, at)
            if target is not None:
                kind = static_edge_kind(instruction)
                out.append({
                    "source": at,
                    "target": target,
                    "inside": vram <= target < vram + size,
                    "kind": kind,
                    "tail_call_like": kind == "unconditional_jump" and target in starts and not vram <= target < vram + size,
                })
        return out

    def direct_jal_edges(self, vram: int, size: int) -> list[dict]:
        starts = {start: name for name, (start, _, _, _) in self.functions.items()}
        out = []
        for offset in range(0, size, 4):
            at = vram + offset
            target = jal_target(self.read_word(at), at)
            if target is not None:
                out.append({"source": at, "target": target, "target_name": starts.get(target, "")})
        return out

    def return_shapes(self, vram: int, size: int) -> list[dict]:
        returns = []
        for offset in range(0, size, 4):
            at = vram + offset
            if not is_jr_ra(self.read_word(at)):
                continue
            frame_size = 0
            for check in (at - 8, at - 4, at + 4):
                try:
                    delta = sp_add_immediate(self.read_word(check))
                except ValueError:
                    delta = None
                if delta is not None and delta > 0:
                    frame_size = delta
                    break
            returns.append({"address": at, "frame_size": frame_size})
        return returns

    def nested_prologues(self, vram: int, size: int) -> list[dict]:
        nested = []
        for offset in range(4, size, 4):
            at = vram + offset
            delta = sp_add_immediate(self.read_word(at))
            if delta is not None and delta < 0:
                nested.append({"address": at, "frame_size": -delta})
        return nested

    def control_refs_to_range(self, start: int, end: int) -> dict:
        """Every static branch or direct call whose target is inside [start, end)."""
        branches = []
        calls = []
        for target, sites in self.static_branch_refs.items():
            if start <= target < end:
                for site in sites:
                    branches.append({
                        "site": site,
                        "target": target,
                        "kind": static_edge_kind(self.read_word(site)),
                    })
        for target, sites in self.direct_jal_refs.items():
            if start <= target < end:
                for site in sites:
                    calls.append({"site": site, "target": target})
        return {
            "branches": sorted(branches, key=lambda ref: (ref["site"], ref["target"])),
            "calls": sorted(calls, key=lambda ref: (ref["site"], ref["target"])),
        }

    def pointer_refs_to_range(self, start: int, end: int) -> dict:
        """Stored-word and materialized-pointer constants for every address in a range."""
        materialized = []
        stored = []
        for target in range(start, end, 4):
            for site in self.materialized_refs.get(target, []):
                materialized.append({"site": site, "target": target})
            for ref in self.stored_refs_for(target):
                stored.append({
                    "rom_offset": ref["rom_offset"],
                    "vram": ref["vram"],
                    "target": target,
                    "table_like": ref["table_like"],
                    "table_run_length": ref["table_run_length"],
                })
        return {
            "materialized": sorted(materialized, key=lambda ref: (ref["site"], ref["target"])),
            "stored": sorted(stored, key=lambda ref: (ref["rom_offset"], ref["target"])),
        }

    def evidence_at(self, vram: int, size: int, name: str = "<range>") -> dict:
        """Evidence for an address range, including a historical declaration dropped from the table."""
        targets = self.static_targets(vram, size)
        stored_refs = self.stored_refs_for(vram)
        return {
            "name": name,
            "vram": vram,
            "size": size,
            "end": vram + size,
            "prologue": self.prologue_shape(vram),
            "terminal_epilogue": self.terminal_epilogue_shape(vram, size),
            "fallthrough": self.fallthrough_shape(vram, size),
            "static_branch_edges": targets,
            "outside_static_targets": sorted({edge["target"] for edge in targets if not edge["inside"]}),
            "tail_call_like_edges": [edge for edge in targets if edge["tail_call_like"]],
            "incoming_static_branches": self.static_branch_refs.get(vram, []),
            "direct_jal_callers": self.direct_jal_refs.get(vram, []),
            "direct_jal_edges": self.direct_jal_edges(vram, size),
            "return_shapes": self.return_shapes(vram, size),
            "nested_prologues": self.nested_prologues(vram, size),
            "stored_address_refs": stored_refs,
            "jump_table_refs": [ref for ref in stored_refs if ref["table_like"]],
            "materialized_pointer_refs": self.materialized_refs.get(vram, []),
            "range_control_refs": self.control_refs_to_range(vram, vram + size),
            "range_pointer_refs": self.pointer_refs_to_range(vram, vram + size),
            "containing_symbols": self.covering_symbols(vram, size, exclude=name),
            "overlapping_symbols": self.overlapping_symbols(vram, size, exclude=name),
        }

    def evidence_for(self, name: str) -> dict:
        if name in self._evidence_cache:
            return self._evidence_cache[name]
        if name not in self.functions:
            raise KeyError(f"no such declared symbol: {name}")
        vram, size, _, _ = self.functions[name]
        evidence = self.evidence_at(vram, size, name)
        self._evidence_cache[name] = evidence
        return evidence

    def force_stub_names(self, force_stub_path: Path) -> list[str]:
        names = []
        for line in Path(force_stub_path).read_text(encoding="utf-8").splitlines():
            text = line.split("#", 1)[0].strip()
            if text:
                names.append(text.split()[0])
        return names


def format_evidence(evidence: dict) -> str:
    """Compact machine-readable-key display for one evidence dictionary."""
    lines = [
        f"name: {evidence['name']}",
        f"range: {evidence['vram']:#x}..{evidence['end']:#x} size={evidence['size']:#x}",
        f"prologue: {evidence['prologue']['kind']} frame={evidence['prologue']['frame_size']:#x}",
        f"terminal_epilogue: {evidence['terminal_epilogue']['kind']} frame={evidence['terminal_epilogue']['frame_size']:#x}",
        "outside_static_targets: " + ",".join(hex(target) for target in evidence["outside_static_targets"]),
        "incoming_static_branches: " + ",".join(hex(site) for site in evidence["incoming_static_branches"]),
        "direct_jal_callers: " + ",".join(hex(site) for site in evidence["direct_jal_callers"]),
        "stored_address_refs: " + ",".join(hex(ref["rom_offset"]) for ref in evidence["stored_address_refs"]),
        "jump_table_refs: " + ",".join(hex(ref["rom_offset"]) for ref in evidence["jump_table_refs"]),
        "materialized_pointer_refs: " + ",".join(hex(site) for site in evidence["materialized_pointer_refs"]),
        "containing_symbols: " + ",".join(evidence["containing_symbols"]),
        "fallthrough: " + ",".join(
            f"{key}={value}"
            for key, value in evidence["fallthrough"].items()
        ),
    ]
    return "\n".join(lines)


def main(argv=None) -> int:
    import argparse
    import json

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("symbols", type=Path)
    parser.add_argument("rom", type=Path)
    parser.add_argument("names", nargs="+")
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args(argv)
    analysis = BoundaryAnalysis(args.symbols, args.rom)
    reports = [analysis.evidence_for(name) for name in args.names]
    if args.json:
        print(json.dumps(reports, indent=2, sort_keys=True))
    else:
        print("\n\n".join(format_evidence(report) for report in reports))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
