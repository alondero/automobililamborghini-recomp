#!/usr/bin/env python3
"""Rewrite N64Recomp's C for the Miyoo Mini so a 32-bit ARM compiler can keep MIPS registers in host registers.

Usage: opt_miyoo_recomp.py <gen dir>/funcs

N64Recomp keeps all MIPS registers in a recomp_context. Every store to N64 RAM may then change every register as far
as the C compiler can tell, and every write to a scratch register is a store. This pass changes only how the
registers are held, never what an instruction computes:

  1. ctx->f_odd[(N - 1) * 2] becomes ctx->f<N-1>.u32h, which is what it points at in the FR=0 mode the game runs in.
     No pointer into the context is left, so ctx can be a restrict pointer.
  2. The caller-saved scratch registers (at, t0-t9, f4-f10, f16-f18) become C locals of a function, where a
     whole-program liveness analysis shows that no value passes through them across any call or return.

  3. Around a change of the FP rounding mode, HH_FP_FENCE keeps the compiler from moving arithmetic on those locals
     to the other side (a store to the context did that before).

A register that breaks the calling convention anywhere stays in the context in every function that could take part.
The analysis stops with an error on a statement it does not know. The input and output are made from the player's ROM
and stay in the build tree.
"""
import re
import sys
from collections import defaultdict
from pathlib import Path

SCRATCH_GPR = ["r1"] + [f"r{n}" for n in (8, 9, 10, 11, 12, 13, 14, 15, 24, 25)]
SCRATCH_FPR = [f"f{n}" for n in (4, 6, 8, 10, 16, 18)]
SCRATCH = frozenset(SCRATCH_GPR + SCRATCH_FPR)
# A call through a pointer passes only the standard arguments: compiled code cannot know that the function it reaches
# reads a scratch register at its entry. The functions that do are hand-written or the insides of mis-split functions;
# their direct callers, and their own reads, stay in the context.
INDIRECT = "*"

FUNC = re.compile(r"^RECOMP_FUNC void (\w+)\(uint8_t\* rdram, recomp_context\* ctx\) \{")
F_ODD = re.compile(r"ctx->f_odd\[\((\d+) - 1\) \* 2\]")
REG = re.compile(r"ctx->(r\d+|f\d+)(?:\.(\w+))?")
CALL = re.compile(r"^(\w+)\(rdram, ctx\);$")
LABEL = re.compile(r"^(\w+):$")
GOTO = re.compile(r"goto (\w+);")
ASSIGN = re.compile(r"^ctx->(r\d+|f\d+)(?:\.(\w+))? = (.*)$")
# Statements that neither call game code nor write a register of their own accord.
PLAIN = re.compile(
    r"^(CHECK_FR|NAN_CHECK|MEM_[WHB]\(.*\) = |SD\(|do_sw[lr]\(|do_sd[lr]\(|set_cop1_cs\(|do_break\(|c1cs = |lo = |hi = |"
    r"result = |gpr jr_addend_\w+ = |DDIVU?\(|DMULTU?\(|DIVU?\(|uint64_t hi = |int c1cs = |switch_error\(|"
    r"cop0_status_write\(|pause_self\()")
LOAD_PART = re.compile(r"^ctx->(r\d+) = do_lw([lr])\(rdram, ctx->\1, (ctx->r\d+), (-?0X[0-9A-F]+)\);$")
# recomp.h holds registers in 32 bits, so nothing may write or read a register's upper half. A write is refused unless it
# has one of the 32-bit forms below: a form nobody listed stops the build. (The generator writes and, or, xor, the
# comparisons and the 32-bit shifts without a width: they give the same low word, or the same answer, on the
# sign-extended values that 32-bit code keeps in its registers.)
R = r"(?:ctx->r\d+|0)"
IMM = r"-?0X[0-9A-F]+"
NARROW = re.compile("|".join([
    rf"S32\({IMM} << 16\)",                                                    # lui
    rf"(?:ADD32|SUB32)\({R}, (?:{R}|{IMM})\)",                                 # add(i)(u), sub(u), neg
    rf"0 [+-] {IMM}",                                                          # daddiu from $zero: a small constant
    rf"{R} [|&^] (?:{R}|{IMM})", rf"~\({R} \| {R}\)",                          # and(i), or(i), xor(i), nor
    rf"S32\((?:{R}|U32\({R}\)|SIGNED\({R}\)) (?:<<|>>) (?:\d+|\({R} & 31\))\)",  # sll(v), srl(v), sra(v)
    rf"(?:{R}|SIGNED\({R}\)) < (?:{R}|SIGNED\({R}\)|{IMM}) \? 1 : 0",          # slt(i)(u)
    rf"MEM_(?:W|H|HU|B|BU)\({R}, {IMM}\)",                                     # not lwu, ld
    rf"do_lw[lr]\(rdram, {R}, {R}, {IMM}\)",
    r"\(int32_t\)ctx->f\d+\.u32l", r"lo", r"hi", r"get_cop1_cs\(\)", r"cop0_status_read\(ctx\)"]))
# The rest of the 64-bit instructions: stores, multiply and divide (lo and hi would hold 64 bits), and the FPU's long
# formats and register moves. LD into an FPR is ldc1, a double.
WIDE = re.compile(r"\bSD\((?:ctx->r\d|\()|\bDDIVU?\(|\bDMULTU?\(|\bdo_[ls]d[lr]\(|\bMEM_WU\(|[US]64\(ctx->r\d+\)|& 63\)|\+ 32\)|"
                  r"\bCVT_(?:[SD]_L|L_[SD])\(|\bTRUNC_L_|\bllround|\bS64\((?:ceil|floor)f?\(|ctx->f\d+\.u64 = (?!LD\()")


def narrow(target, value):
    """Is `target = value` free of 64-bit register use? (value: the right side, without its last ';')"""
    return target[0] != "r" or NARROW.fullmatch(value) is not None


HALVES = {"fl": "l", "u32l": "l", "fh": "h", "u32h": "h", "d": "lh", "u64": "lh"}


class Unknown(Exception):
    pass


def parts(reg, field):
    """The tracked pieces of one register mention: a GPR whole, an FPR as its two 32-bit halves."""
    if reg not in SCRATCH:
        return ()
    if reg[0] == "r":
        return (reg,)
    if field not in HALVES:
        raise Unknown(f"field {reg}.{field}")
    return tuple(reg + half for half in HALVES[field])


def mentions(text):
    return frozenset(p for m in REG.finditer(text) for p in parts(m.group(1), m.group(2)))


def whole_loads(text):
    """The lines that start an lwl/lwr pair of one unaligned word. The pair replaces the whole register, so the old
    value the first half merges with never reaches a result."""
    found = set()
    for i, t in enumerate(text):
        a = LOAD_PART.match(t)
        if not a or a.group(1) == a.group(3)[5:]:
            continue
        for later in text[i + 1:i + 12]:
            b = LOAD_PART.match(later)
            if b and b.group(1) == a.group(1):
                step = int(b.group(4), 16) - int(a.group(4), 16)
                if b.group(3) == a.group(3) and (a.group(2), b.group(2), step) in (("l", "r", 3), ("r", "l", -3)):
                    found.add(i)
                break
            c = ASSIGN.match(later)
            plain = later == "" or PLAIN.match(later) or c and f"ctx->{c.group(1)}" != a.group(3)
            if not plain or re.search(rf"ctx->{a.group(1)}\b", later):
                break
    return found


def base(part):
    return part if part[0] == "r" else part.rstrip("lh")


class Function:
    """One function's statements as a flow graph: per line its uses, defs, call target and successors."""

    def __init__(self, name, lines):
        self.name = name
        self.lines = lines
        self.uses, self.defs, self.call, self.succ = [], [], [], []
        self._build()

    def _build(self):
        text = [ln.split("//")[0].strip() for ln in self.lines]
        labels = {m.group(1): i for i, t in enumerate(text) if (m := LABEL.match(t))}
        close, stack = {}, []
        for i, t in enumerate(text):
            if t.endswith("{"):
                stack.append(i)
            elif t in ("}", ";}"):
                if stack:
                    close[stack.pop()] = i
        end = len(text)
        whole = whole_loads(text)
        for i, t in enumerate(text):
            if WIDE.search(t):
                raise Unknown(f"64-bit register use: {t}")
            uses, defs, call, succ = frozenset(), frozenset(), None, [i + 1]
            if t in ("", "}", ";", ";}") or t.startswith("#") or LABEL.match(t):
                pass
            elif t.startswith("if (") and t.endswith("{"):
                uses, succ = mentions(t), [i + 1, close[i]]
            elif t.startswith("switch (") and t.endswith("{"):
                uses = mentions(t)
                succ = [j for j in range(i + 1, close[i]) if text[j].startswith(("case ", "default:"))]
            elif t.startswith("case "):
                succ = [labels[GOTO.search(t).group(1)]]
            elif t.startswith("default:"):
                succ = []  # switch_error does not return
            elif t.startswith("goto "):
                succ = [labels[GOTO.match(t).group(1)]]
            elif t == "return;":
                succ = [end]
            elif m := CALL.match(t):
                if m.group(1) == "pause_self":
                    succ = []
                else:
                    call = m.group(1)
            elif t == "pause_self(rdram);":
                succ = []
            elif t.startswith("LOOKUP_FUNC(") and t.endswith(")(rdram, ctx);"):
                uses, call = mentions(t), INDIRECT
            elif m := ASSIGN.match(t):
                if not narrow(m.group(1), m.group(3).rstrip(";").strip()):
                    raise Unknown(f"not a 32-bit register write: {t}")
                uses, defs = mentions(m.group(3)), frozenset(parts(m.group(1), m.group(2)))
                if i in whole:
                    uses -= defs
                if ";" in m.group(3)[:-1].rstrip(";"):
                    raise Unknown(t)
            elif PLAIN.match(t):
                uses = mentions(t)
            elif t.startswith(("if (", "{")) and t.endswith("}") or t.startswith("if (") and t.endswith("return;"):
                # a hook from gen_miyoo_recomp.py: it may leave the function, and names no scratch register
                if mentions(t):
                    raise Unknown(t)
                succ = [i + 1, end]
            else:
                raise Unknown(t)
            self.uses.append(uses)
            self.defs.append(defs)
            self.call.append(call)
            self.succ.append(succ)

    def liveness(self, need):
        """(live at entry, {call target: live after a call to it}) with need(target) read by a call."""
        n = len(self.lines)
        pred = defaultdict(list)
        for i, ss in enumerate(self.succ):
            for s in ss:
                pred[s].append(i)
        live = [frozenset()] * (n + 1)  # live[n]: at return, nothing (callers are checked for the rest)
        work = list(range(n))
        queued = set(work)
        while work:
            i = work.pop()
            queued.discard(i)
            out = frozenset().union(*(live[s] for s in self.succ[i])) if self.succ[i] else frozenset()
            new = (out - self.defs[i]) | self.uses[i]
            if self.call[i]:
                new |= need(self.call[i])
            if new != live[i]:
                live[i] = new
                for p in pred[i]:
                    if p not in queued:
                        queued.add(p)
                        work.append(p)
        after = defaultdict(frozenset)
        for i in range(n):
            if self.call[i] and self.succ[i]:
                after[self.call[i]] |= live[self.succ[i][0]]
        return live[0], after


def analyse(functions):
    """{function name: scratch registers it must leave in the context}."""
    need = {name: frozenset() for name in functions}
    callers = defaultdict(set)
    for f in functions.values():
        for c in f.call:
            if c:
                callers[c].add(f.name)

    def need_of(target):
        return need.get(target, frozenset())  # INDIRECT and the runtime's functions: only the standard arguments

    after = {}
    work = set(functions)
    while work:
        name = work.pop()
        entry, after[name] = functions[name].liveness(need_of)
        if entry != need[name]:
            need[name] = entry
            work |= callers[name]

    keep = {name: {base(p) for p in need[name]} for name in functions}
    # A caller that hands a value in must do it through the context.
    for f in functions.values():
        for c in f.call:
            if c:
                keep[f.name] |= {base(p) for p in need_of(c)}
    # A value read after a call was left by the callee, by something it called, or by the caller before the call.
    pending = [(f, target, {base(p) for p in regs}) for f in functions for target, regs in after[f].items() if regs]
    seen = defaultdict(set)
    while pending:
        f, target, regs = pending.pop()
        if f is not None:
            keep[f] |= regs
        for t in (functions if target == INDIRECT else [target]):
            if t not in functions or regs <= seen[t]:
                continue
            seen[t] |= regs
            keep[t] |= regs
            pending += [(None, c, set(regs)) for c in set(functions[t].call) if c]
    return keep


def rewrite(f, keep):
    local = sorted({m.group(1) for ln in f.lines for m in REG.finditer(ln.split("//")[0])} & SCRATCH - keep,
                   key=lambda r: (r[0], int(r[1:])))
    fence = "".join(f" HH_FP_FENCE(l_{r}.d);" for r in local if r[0] == "f")
    out = []
    for ln in f.lines:
        code, sep, comment = ln.partition("//")
        code = REG.sub(lambda m: m.group(0).replace("ctx->" + m.group(1), "l_" + m.group(1), 1)
                       if m.group(1) in local else m.group(0), code)
        if fence and code.strip().startswith("set_cop1_cs("):
            code = "   " + fence + " " + code.strip() + fence
        out.append(code + sep + comment)
    gprs = [r for r in local if r[0] == "r"]
    fprs = [r for r in local if r[0] == "f"]
    decl = []
    if gprs:
        decl.append("    gpr " + ", ".join(f"l_{r} = 0" for r in gprs) + ";")
    if fprs:
        decl.append("    fpr " + ", ".join(f"l_{r} = {{ 0 }}" for r in fprs) + ";")
    return decl + out, local


def split(text):
    """The file as [str line | Function]."""
    items, body, name = [], None, None
    text = re.sub(r"^(.*;);\}$", r"\1\n;}", text, flags=re.M)  # a last statement on the closing line
    for ln in text.split("\n"):
        if m := FUNC.match(ln):
            if body is not None:
                raise Unknown(f"{name} does not end")
            name, body = m.group(1), []
            items.append(ln.replace("recomp_context* ctx", "recomp_context* restrict ctx"))
        elif body is not None:
            if ln.strip() == ";}" and not ln.startswith(" "):
                items.append(Function(name, body))
                items.append(ln)
                body = None
            else:
                body.append(ln)
        else:
            items.append(ln)
    if body is not None:
        raise Unknown(f"{name} does not end")
    return items


def optimise(texts):
    """{file: text} -> ({file: new text}, statistics)."""
    files = {}
    for path, text in texts.items():
        try:
            files[path] = split(F_ODD.sub(lambda m: f"ctx->f{int(m.group(1)) - 1}.u32h", text))
        except Unknown as e:
            raise SystemExit(f"ERROR: {path}: statement not understood: {e}") from e
    functions = {it.name: it for items in files.values() for it in items if isinstance(it, Function)}
    keep = analyse(functions)
    out, moved = {}, 0
    for path, items in files.items():
        lines = []
        for it in items:
            if isinstance(it, Function):
                body, local = rewrite(it, keep[it.name])
                lines += body
                moved += len(local)
            else:
                lines.append(it)
        out[path] = "\n".join(lines)
    held = {name: sorted(regs) for name, regs in keep.items() if regs}
    return out, {"functions": len(functions), "moved": moved, "held": held}


def main(funcs):
    paths = sorted(funcs.glob("funcs_*.c"))
    if not paths:
        sys.exit(f"ERROR: no funcs_*.c in {funcs}")
    out, stats = optimise({p: p.read_text(encoding="utf-8") for p in paths})
    for path, text in out.items():
        path.write_text(text, encoding="utf-8", newline="\n")
    print(f"opt_miyoo_recomp: {stats['functions']} functions, {stats['moved']} scratch registers made local, "
          f"{len(stats['held'])} functions keep some in the context")
    return stats


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    main(Path(sys.argv[1]))
