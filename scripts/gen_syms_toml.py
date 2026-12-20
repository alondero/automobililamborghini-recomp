#!/usr/bin/env python3
"""Generate a RUNTIME-ADDRESSED whole-ROM syms.toml for the modern metadata-driven
n64recomp (ultramodern + librecomp stack).

The long comments in this generator include historical measurement labels and
repository discussion references because they explain why individual symbol
boundaries, merges, and stubs exist. They are evidence, not current policy.
Current evidence and architectural status belong in the relevant subsystem
page or docs/architecture.md. New comments should use a descriptive label and
a durable local document link.

WHY this exists
---------------
The feasibility spike (#55) proved n64recomp ingests this game's code, but only from
`build/boot_menu_race_combined.elf`, which lives in the SPLAT address world (entry
0x80001160, the +0xC00 offset world) and omits the real ROM entrypoint. ultramodern runs
the *real* recompiled entrypoint at RUNTIME addresses. This script produces the runtime
input n64recomp needs in ROM+syms.toml mode (the drmario64 template model).

WHAT it does (validated against N64Recomp/src/config.cpp + main.cpp + elf.cpp):
  * Source of function boundaries: `--dump-context` output of the combined ELF
    (recomp/dump.toml) -> 1088 functions with n64recomp's own sizes, at splat VRAM.
  * Bake split-function merges into `size` (the top-level `function_sizes` config key is
    ELF-mode ONLY and silently IGNORED in ROM mode). We replicate ELF-mode
    `manually_sized_funcs` semantics: override size by name, then DROP any function fully
    contained in another's [vram, vram+size) range (the absorbed split tails).
  * Complete the coverage gap below splat 0x80001160: add the entrypoint prologue funcs
    BootClearDMATable (splat 0x80001000, 0xB8) and BootInitSegmentTable (0x800010B8, 0xA8)
    from splat.yaml. The func that lands at runtime 0x80000400 / rom 0x1000 is what
    n64recomp renames to `recomp_entrypoint`.
  * Shift to RUNTIME VRAM: runtime = splat - 0xC00 for every addr >= 0x80001000
    (the documented splat-shift; reconciles splat 0x80001000 -> runtime 0x80000400 = the
    ROM-header entrypoint). Splat NAMES are kept so the race stubs/ignored lists still match.
  * Emit ONE contiguous .text section (rom=0x1000, vram=0x80000400). A single code section
    means in-section jal misses self-heal into static_ funcs; only cross-section misses are
    fatal. No relocs / no datasyms needed for absolutely-linked runtime code.

Usage:  python scripts/gen_syms_toml.py  (run from repo root; reads dump.toml,
        scripts/n64recomp_race.toml, and decompilation.toml; writes lamborghini.syms.toml)
"""
import re
import struct
import sys
import tomllib
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
DUMP = REPO / "dump.toml"
RACE_TOML = Path(__file__).resolve().parent / "n64recomp_race.toml"
OUT = REPO / "lamborghini.syms.toml"
CONFIG = REPO / "lamborghini.us.toml"
DECOMPILATION = REPO / "decompilation.toml"

def load_guest_source_replacements(path=DECOMPILATION):
    data = tomllib.loads(path.read_text(encoding="utf-8"))
    return [entry["symbol"] for entry in data.get("replacement", [])]


def load_guest_source_absorbed(path=DECOMPILATION):
    """Split fragments explicitly accounted for by a replacement owner in decompilation.toml."""
    data = tomllib.loads(path.read_text(encoding="utf-8"))
    return [
        absorbed
        for entry in data.get("replacement", [])
        for absorbed in entry.get("absorbs", [])
    ]


SPLAT_SHIFT = 0xC00          # runtime = splat - 0xC00 for addrs >= SHIFT_THRESHOLD
SHIFT_THRESHOLD = 0x80001000
SECTION_ROM = 0x1000
SECTION_VRAM = 0x80000400    # runtime entrypoint (ROM header bytes 0x08-0x0B)
ROM_SIZE = 0x400000          # 4 MB; per-function rom must stay in bounds
ROM_FILE = REPO / "Automobili Lamborghini (USA).z64"
CODE_ROM_START = 0x1000      # game code region in ROM (post-IPL3)
CODE_ROM_END = 0x88CE8

# Entrypoint prologue functions missing from the combined ELF (.text starts at 0x80001160).
# splat VRAM + size from splat.yaml boot_stage2 subsegments.
#
# BootClearDMATable is really TWO functions: a DMA-clear trampoline (0x1000..0x1050) that
# ends with `jr $t2` where $t2 = EntryPoint+0x50 (a STATIC target built by lui/addiu of the
# EntryPoint symbol), jumping to the real boot body at 0x1050 (own `addiu $sp,-0x20`
# prologue; jal's into func_80072F40 etc.). N64Recomp emits the `jr` as a runtime
# get_function(0x80000450) lookup, so 0x1050 must be its own registered function entry or
# the boot aborts ("Failed to find function at 0x80000450"). Split it here.
PROLOGUE = [
    ("BootClearDMATable",     0x80001000, 0x50),
    ("BootMain",              0x80001050, 0x68),  # jr target EntryPoint+0x50; real boot body
    # splat's BootInitSegmentTable (0x10B8, 0xA8) wrongly fused an 8-byte `jr $ra; nop` leaf at 0x10B8
    # with the boot idle-thread body that starts at 0x10C0. Once osCreateThread is routed to its native,
    # ultramodern resolves the thread ENTRY POINT via get_function(0x800004C0); a thread entry passed as
    # an ARG (not a jal target) is invisible to the jal-scan, so 0x10C0 must be its own registered start
    # or boot aborts ("Failed to find function at 0x800004C0"). Split here (verified from the recompiled
    # body: 0x4B8 = jr/nop leaf; 0x4C0 = addiu $sp,-0x20 prologue, = osCreateThread(thread 0x80091CD0,
    # id=1, entry=0x800004C0, pri=0xA) target in BootMain).
    ("BootInitSegmentTable",  0x800010B8, 0x08),  # jr $ra; nop leaf (splat over-sized it to 0xA8)
    ("BootIdleThread",        0x800010C0, 0xA0),  # osCreateThread(id=1) entry @ runtime 0x800004C0
    # The big boot body that loads the initial assets. splat.yaml boot_stage2 names it at ROM 0x1160
    # (splat vram 0x80001160 .. next subseg BootStage2UnkB70 @ 0x1B70), but its glabel sits on a leading
    # `nop` at 0x80001160; the real prologue `addiu $sp,-0x98` is at 0x80001164 (asm/BootLoadInitialAssets.s).
    # Absent from the combined-ELF dump (no FUNC symbol emitted in splat 0x80001160..0x800028D0). Once
    # osSetThreadPri lets func_800740E0/the boot idle thread complete, the runtime invokes this body and
    # ultramodern's get_function(0x80000564) aborts ("Failed to find function at 0x80000564") unless it is
    # registered at the REAL prologue. Register at 0x80001164 (runtime 0x80000564) so the lookup matches;
    # the leading nop at 0x80001160 is left uncovered (never an entry target). Size = 0x1B70 - 0x1164 = 0xA0C.
    # SPLIT-MERGE (do NOT shrink to 0xA0C): splat carved the boot main-thread function into three
    # pieces (BootLoadInitialAssets 0x80001164, func_80001CD0 0x80001CD0, func_800024F8 0x800024F8)
    # that SHARE one $sp,-0x98 frame and a SINGLE jr $ra epilogue at splat 0x800028C8. Control flow
    # branches across the piece boundaries (e.g. `b .L80002510`), and the body builds the boot frame's
    # display list (writes RDP cmds 0xBC00xxxx into the render-queue head D_800A39CC at 0x80001C48+)
    # then enters the per-frame dispatch loop. With the old 0xA0C size the recompiled thread body fell
    # off the end at 0x80001B70 with NO return-into-loop, so the OS thread (entry runtime 0x80000564)
    # simply RETURNED and exited -> the game produced 0 gfx tasks (verified live: thread "0x80000564"
    # EXITs ~immediately; all event delivery already works -- the scheduler __scMain wakes every retrace).
    # Real size = 0x800028D0 - 0x80001164 = 0x176C. The two later pieces are also jal'd internally
    # (jal func_80001CD0 @ 0x80002034/0x80002074; jal func_800024F8 @ 0x80002A80), so they are also
    # registered below as overlapping alternate-entry functions ending at the shared epilogue.
    ("BootLoadInitialAssets", 0x80001164, 0x176C),  # runtime 0x80000564; boot main thread (asset load + DL build + dispatch loop)
]

# Boundary corrections (splat addrs). splat occasionally labels a function start on the
# PRECEDING function's delay-slot nop (e.g. ROM ...jr $ra / nop / <real prologue>), so the
# named start is 4 bytes early. In ELF mode this is harmless; in ROM mode a jal to the REAL
# start lands mid-function and n64recomp invents a wrongly-sized `static_` there that fails to
# recompile. Each correction drops the mislabeled symbol and claims the real boundary.
# Format: (drop_name, new_name, new_splat_vram, new_size).
BOUNDARY_FIXES = [
    ("func_800102D4", "func_800102D8", 0x800102D8, 0xBFC),  # static_0_8000F6D8
]

# Split-merge corrections discovered from n64recomp "branching outside" diagnostics (the same
# pattern PROLOGUE applies to BootLoadInitialAssets). splat occasionally mislabels ONE function as
# two: a head whose --dump-context size stops at a splat SEGMENT boundary, and a "tail" the head
# actually branches into. We grow the head to its real (spimdisasm) size and DROP the absorbed
# tail -- valid ONLY when the tail is NOT an independent jal target (verified by grep before
# adding; a kept-but-stubbed tail would also work but leaves a dead symbol). Splat names; format:
#   head_name: (real_size, [absorbed_tail_names])
SPLIT_MERGES = {
    # W133 (2026-07-03, #53): func_8006B470 (runtime 0x8006A870) is the game->audio FIRST-HOP
    # jtbl dispatcher (W130/W132: the gate between game logic and the audio cascade; voice
    # registration func_80068230 runs 32x but voice-start func_80067FB4 runs 0x). splat carved
    # the real 0x1604-byte body into three exactly-contiguous fragments 0xA04+0x454+0x7AC
    # (branch at +0x128 targets 0x8006BE58 inside the third fragment -> "unhandled branch" ->
    # force-stub). Neither tail has any independent jal or stored-pointer reference in the
    # recompiled corpus (verified: no `jal 0x8006B274`/`jal 0x8006B6C8`, no 0XB274/0XB6C8
    # constants) -> absorb both. Same proven pattern as func_800028D0 below.
    "func_8006B470": (0x1604, ["func_8006BE74", "func_8006C2C8"]),
    # W134 (2026-07-04, #53): func_80078E14 (runtime 0x80078214) = alSndpNew, the sound-player
    # constructor. splat carved its 0x180 body into SIX contiguous fragments
    # (0x6C+0x18+0x58+0x38+0x60+0xC = 0x180, epilogue `jr $ra; addiu $sp,0x40` at splat
    # 0x80078F8C matching the head's `addiu $sp,-0x40` prologue). The func_80078F28 fragment
    # (standalone body starts on a backward `bnel` -> force-stubbed, stays in force_stub.txt as
    # the standalone-neutraliser) contains the load-bearing tail: it stores the voice-handler
    # pointer runtime 0x80077A7C (= func_8007867C, already an EXTRA_FUNCS indirect target) into
    # player->node.handler and calls alSynAddPlayer (runtime jal 0x8007F3F0 -> func_8007FFF0).
    # With the head truncated at 0x6C the constructor "succeeded" without ever registering the
    # handler with the synthesizer, so alSndpPlay events (posted 11x/2400 VIs, gdb-measured
    # W134) were never consumed and voice-start func_80067FB4 ran 0x -- the missing link of the
    # W133 silence. All internal branch targets (0x80078F10, 0x80078F30) fall inside the grown
    # range; ZERO independent jal/recomp-C callers of any tail (verified: only
    # `func_80078E14(rdram` appears, funcs_8.c audio init); no COP0/MMIO in any fragment.
    "func_80078E14": (0x180, ["func_80078E80", "func_80078E98", "func_80078EF0", "func_80078F28", "func_80078F88"]),
    # W134 (2026-07-04, #53): func_80076EE4 (runtime 0x800762E4) = the SECOND sound-player
    # constructor -- the SFX player (object D_8008C1AC = static 0x800CF940) whose voice handler is
    # runtime 0x80075D9C (materialized in the func_80076FBC tail as `%lo(func_80075D80+0x1C)`).
    # ares title dump ground truth: real HW registers TWO players with the synthesizer (node
    # 0x800CF998 handler 0x80077A7C -> next 0x800CF940 handler 0x80075D9C); the port registered
    # only the first. This head was auto-added by add_missing_call_targets (jal 0x800762E4 from
    # game sound init func_80066D48, a0=*(D_8008C1AC)) and auto-sized 0xD8 -- exactly cutting off
    # the func_80076FBC tail that does node setup + alSynAddPlayer + the cmd-5 priming post. Real
    # entry is 0x76EE4 (the `addiu $sp,+0x108` at 0x76EE0 is the PREVIOUS function's severed
    # epilogue); real extent 0x76EE4..0x77018 = 0x134, epilogue `jr $ra; addiu $sp,0x48` matching
    # the head's -0x48 prologue. func_80076FBC has zero independent jal/recomp-C callers.
    "func_80076EE4": (0x134, ["func_80076FBC"]),
    # W134 (2026-07-04, #53): func_8007699C (runtime 0x80075D9C) = the SFX-player VOICE HANDLER
    # itself -- the function pointer constructor B registers (see func_80076EE4 above; ares title
    # dump shows 0x80075D9C at node+0x8 of player 0x800CF940). splat shredded it into TEN
    # fragments: the carved func_8007699C is ONLY the 9-instruction prologue (`addiu $sp,-0x108`;
    # saves ra@0x44/fp/s7..s0/f20@0x18), and the matching epilogue's `jr $ra` sits at splat
    # 0x80076EDC with its `addiu $sp,+0x108` delay slot glued onto the NEXT carving at 0x76EE0
    # (which is why constructor B's real entry is 0x76EE4). Without this merge the emitted
    # prologue-only body moved $sp by -0x108 and returned, so the FIRST dispatched handler call
    # unbalanced the caller's stack and alAudioFrame SIGSEGV'd reading its own spilled client
    # pointer (measured W134: crash at 0x800790F0 with *(sp+0xB4)=0 right after the handler's
    # first call). Extent 0x24+0x50+0x50+0x54+0x80+0xE0+0x88+0x12C+0xA8+0x70+4 = 0xA48. All nine
    # absorbed tails: zero jal/recomp-C callers, zero COP0, all ALREADY in force_stub.txt from
    # W133's warning-gated bulk (they were the "splat mis-splits needing SPLIT_MERGES later") --
    # they STAY there as standalone-decode neutralizers.
    "func_8007699C": (0xA48, ["func_800769C0", "func_80076A10", "func_80076A60", "func_80076AB4", "func_80076B34", "func_80076C14", "func_80076C9C", "func_80076DC8", "func_80076E70"]),
    # W134 (2026-07-04, #53): func_8007FDCC (runtime 0x8007F1CC) = the audio library's OWN
    # event-post ("alEvtqPostEvent"), UN-ROUTED from the native osSendMesg (entry removed from
    # LIBULTRA_NAMES below, same edit). Verified from bytes: it is NOT an osSendMesg -- it
    # early-outs when *(q+0) == 0, then does a PURE-RDRAM priority-sorted list insert (unlink
    # free node via runtime 0x80078C90, memcpy the 0x10-byte event via runtime 0x80085D90,
    # delta-sorted insert) into the SAME evtq list the (real, emitted) nextEvent func_8007FEF0
    # pops -- no thread tables, no OSMesgQueue. All 21 of its call sites are audio-library
    # functions posting to custom evtq structs (sndp setters/play, handler internal posts, boot
    # cmd-0x11 poster func_800796F0 targeting player+0x48); the REAL libultra osSendMesg copy
    # (runtime 0x80074EE0, 17 OS/scheduler/PI call sites) is untouched. Routed native (ORCH17),
    # every audio event-post hit ultramodern do_send against a non-OSMesgQueue (msgCount=0) and
    # returned -1 -- measured W134: alSndpPlay posted 21x, every send failed, voice-start 0x.
    # The busy-polling worker (W97 cooperative yield) picks list inserts up without any native
    # wake. Extent 0x4C+0x54+0x88 = 0x124 (matches the alias's old size), epilogue at splat
    # 0x8007FEE4 `jr $ra; addiu $sp,0x30` matching the -0x30 prologue; back-branch .L8007FE68
    # internal to the span. func_8007FE6C STAYS in force_stub.txt (standalone body branches
    # outside its own range -- the stub neutralizes standalone decode only, same pattern as
    # func_80078F28); func_8007FE18 emits standalone harmlessly (zero callers).
    "func_8007FDCC": (0x124, ["func_8007FE18", "func_8007FE6C"]),
    # W135 (2026-07-04, #53): func_80077E5C (runtime 0x8007725C) = the audio library's MIDI/BGM
    # EVENT DISPATCHER -- the jtbl_8008EDB0 switch on (status&0xF0)-0x80 (MIDI note-off 0x80 ..
    # system 0xE0) that handler A func_8007867C jal's 2x. The boot cmd-0x11 handshake
    # (func_800676B4 busy-wait on obj->0x2C) routes through it; while force-stubbed the case
    # body never ran, so under the real event-post (LAMBO_REAL_AUDIO_POST=1) the ack never
    # cleared and boot stuck at state 6 (W134 suspect (a), confirmed: the emitted body was `;}`).
    # splat carved the real 0x818 body into NINE pieces; the head's claimed 0x244 ends mid-body
    # (falls through into func_800780A0, whose first real instruction uses live $t7/$s0 with no
    # prologue). Real extent splat 0x77E5C..0x78674: single matching epilogue at .L80078664
    # (`lw $ra,0x24($sp); addiu $sp,+0xE0; jr $ra` vs the head's `addiu $sp,-0xE0`, ra@0x24).
    # All branch targets internal (min .L80077F4C, max .L80078668); zero COP0/MMIO in the span;
    # all six absorbed tails have ZERO jal/recomp-C callers (verified across RecompiledFuncs).
    # KEPT as overlapping entries, NOT absorbed: func_80078214 (graveyard W127 -- stays a stub,
    # overlap-proven pattern) and func_800785B8 (its 0xC4 shrink entry above; contains only this
    # function's epilogue + a stray `jr $ra; nop` at 0x78674).
    "func_80077E5C": (0x818, ["func_800780A0", "func_800781A4", "func_800783BC", "func_800783D8", "func_800783E8", "func_80078434"]),
    # W135 (2026-07-04, #53): func_800804C0 (runtime 0x800798C0) = the VOICE-EVENT POSTER the (now
    # real) MIDI dispatcher jal's on note arms: allocates an event node (jal func_80078FA0), tags
    # it type 0x10 (the handler-A voice-event arm), computes the sample deadline, then `jalr` the
    # registered voice handler with a1=3 (the kick that starts a voice -- the last missing link
    # between MIDI note-on and audible synthesis; voice-start func_80067FB4 measured 0x while this
    # was stubbed). splat cut it at 0x60 mid-body (branches to .L80080524/48 in the func_80080520
    # carving) -> force-stub. Real extent 0x804C0..0x80554 = 0x94, epilogue `jr $ra; addiu $sp,
    # +0x18` matching the -0x18 prologue; all branches internal; zero COP0/MMIO; the absorbed tail
    # func_80080520 has zero jal/recomp-C callers.
    "func_800804C0": (0x94, ["func_80080520"]),
    # W136 (2026-07-04, #53): func_80080040 (runtime 0x8007F440) = the VOICE ALLOC/STEAL SEARCH the
    # voice-start func_80080128 (runtime 0x8007F528, emitted real) jal's with a1=&outVoice on its
    # stack. Walks the synth's voice lists (free head +0x14, active +0x4, steal-by-priority
    # lh +0x16 vs the note's priority) and writes the chosen voice to *a1. While stubbed the
    # out-param stayed the prologue's zero -> func_80080128 always took its "no voice" branch ->
    # ZERO voices ever started (the W135 ACMD gap: ares's 0x1/0x3/0x5 ADPCM/ENVMIXER/RESAMPLE
    # trios missing; every func_800804C0 post early-outing on slot+0x8==0). Found live: ares Z2
    # write-watch on 0x80109A68 at music start, EPC/ra candidates runtime 0x80075E68 = the return
    # address of the handler arm's jal 0x8007F528, whose sole voice-writing callee chain is this
    # function. splat capped the head at 0xA0 (ending at 0x800800E0), severing the epilogue: the
    # forward branches to .L80080114/118 land in the func_800800E0 carving -> "branching outside"
    # -> force-stub (and W133's bulk un-stub was silently undone by force_stub.txt precedence).
    # Real extent 0x80040..0x80128 = 0xE8, epilogue `lw $ra,0x14; addiu $sp,+0x28; jr $ra`
    # matching the -0x28 prologue; all branch targets internal (min .L80080094, max .L80080118);
    # zero COP0/MMIO; callees runtime 0x78C90/0x78CC0 (splat func_80079890/func_800798C0) both
    # emitted real. Absorbed tail func_800800E0 has zero jal/recomp-C callers; it STAYS in
    # force_stub.txt as a standalone-decode neutralizer (W134 pattern).
    "func_80080040": (0xE8, ["func_800800E0"]),
    # W136 (2026-07-04, #53): func_800819BC (runtime 0x80080DBC) = the voice DECODER pull handler
    # (ADPCM/raw16), the DEEPEST source in the per-voice filter chain the synth registers at
    # voice-start (live chain walk at the crash: envmixer 0x80081C6C <- resampler 0x8008134C <-
    # decoder 0x80080DBC, source=0). While emitted-empty its vtable dispatch returned leftover $v0
    # as the "updated ACMD cursor" -> the resampler stored ACMD words through garbage (0x2e1c0) ->
    # SIGSEGV in func_80081F4C on the first started voice. splat capped the head at 0x200 (ending
    # 0x80081BBC) but the body branches to .L80081E2C -> "branching outside" -> race-stubbed.
    # Real extent 0x819BC..0x81E5C = 0x4A0: single epilogue at .L80081E2C restoring exactly the
    # prologue's saves (ra@0x4C, s0-s7@0x28-0x44, fp@0x48, sp+0xB0 vs -0xB0). All branch targets
    # internal; zero jalr/COP0/MMIO; sole jal callee runtime 0x80080C90 (splat func_80081890,
    # emitted real -- the sample-window fetch). Absorbed tail func_80081BBC: continuation fragment
    # (opens on live-register sltu, no prologue), zero jal/recomp-C callers.
    "func_800819BC": (0x4A0, ["func_80081BBC"]),
    # func_800028D0 (runtime 0x80001CD0) is the boot command-loop CONTINUATION that dispatches the
    # game state machine -- the per-frame-render blocker measured live 2026-06-26. splat capped it
    # at 0x6C8 (ending exactly at the stage3/menu ROM boundary 0x2F98); spimdisasm sizes it 0x828
    # (asm/func_800028D0.s, `nonmatching func_800028D0, 0x828`). With the short size it branched to
    # 0x80002464/6C/80 -- targets inside the spuriously-split func_80002F98 -- so n64recomp reported
    # "branching outside" and the function had to be force-stubbed (the prior "needs per-overlay
    # sections" theory; FALSIFIED -- this is a plain split-merge, no overlay machinery). func_80002F98
    # has NO independent jal anywhere in the asm corpus (verified), so absorb it. Un-stubbing
    # func_800028D0 lets the boot's msg=1 command handler advance the state machine past frame 1.
    "func_800028D0": (0x828, ["func_80002F98"]),
    # func_800785B8 (runtime 0x800779B8) is a SMALL leaf the dump over-sized to 0x258 (ending at the
    # next splat segment boundary 0x80078810). Its real body is only 0xC4: it ends with `jr $ra; nop`
    # at splat 0x80078674 (asm/race_full_functions/func_800785B8.s), immediately followed by a NEW
    # prologue `addiu $sp,-0xD0` at 0x8007867C (= func_8007867C, the state-4 indirect-call target).
    # Shrink it to its real size so func_8007867C's prologue is no longer buried inside this stub's
    # claimed range -- the entry at 0x8007867C is registered separately via EXTRA_FUNCS below. No tail
    # to absorb (func_8007867C is a distinct function, registered in its own right, not merged in here).
    "func_800785B8": (0xC4, []),
    # func_800030F8 (runtime 0x800024F8) is the ODD-state game-logic state machine -- the title-screen
    # 6->7 advancer. It owns the unconditional state=7 store at splat 0x80003EA8 (addiu $t5,0x7; sh
    # D_800CE6AC) reached through its inner jump-table dispatch on sub-state D_800CE810. splat fragmented
    # this ONE function (real prologue `addiu $sp,-0xE8` at 0x800030F8, single shared epilogue
    # `jr $ra; addiu $sp,0xE8` at splat 0x80006010) into SIX pieces at segment boundaries; the body
    # branches across them (e.g. the div-by-zero `break 7` guard at 0x80005398 belongs to the `div` at
    # 0x8000537C; the bnez at the end of the 0x80003258 piece targets 0x8000539C inside the next piece).
    # Real size = 0x80006018 - 0x800030F8 = 0x2F20. It is directly jal'd ONCE (from func_800028D0 @
    # runtime 0x80001E80, the even-state render dispatcher) at its prologue -- NOT an indirect/mid-function
    # entry (the handoff's "func_80003258 indirect call" was the +0xC00 mid-label confusion; runtime
    # 0x80002658 has zero jal callers, runtime 0x800024F8 has one). All 5 absorbed tails (func_80003258,
    # func_80005398, func_80005418, func_8000577C, func_80005A24) have ZERO independent jal callers
    # (verified by ROM scan), so dropping them is safe. Its only `ignored` callee, func_80009158 (runtime
    # 0x80008558), is itself over-split (branches outside its own 0x7C8 range) -> force-stubbed to satisfy
    # the link (TRACKER #58: un-split + emit it real next). The state=7 store is UNCONDITIONAL after the
    # jal's, so the stubbed callee does not block the 6->7 advance.
    "func_800030F8": (0x2F20, ["func_80003258", "func_80005398", "func_80005418", "func_8000577C", "func_80005A24"]),
    # boot_pad_apply_calibration (runtime 0x80005A24) is jal'd by the now-real func_800028D0 state
    # dispatch. splat capped its dump size at 0x1BE4 (ending at func_80008208); it really runs to
    # 0x80008E04 (docs/symbol_addrs.txt) -- size 0x27E0 -- absorbing the jump-table tail. With the
    # short size it branched to 0x80007D8C/765C/762C ("branching outside"). func_80008208 IS an
    # independent jal target (race loop) and stays a kept STUB, so we grow the head WITHOUT dropping
    # it (the proven "grow head, keep tail stubbed" overlap pattern). Emitted via FORCE_EMIT below.
    "boot_pad_apply_calibration": (0x27E0, []),
    # func_80075C60 (runtime 0x80075060) is osViSetMode -- verified from bytes (writes
    # __osViNext(D_8008D1A4)->modep(+0x8), state(+0x0)=1, control(+0xC)=modep->comRegs.ctrl(+0x4))
    # and from live gdb (W115, 2026-07-02): jal'd from osCreateScheduler (func_80074B90 @ splat
    # 0x80074C24) with a0=&osViModeTable[4]=0x8008C4A0 (OS_VI_NTSC_LPN2, 32bpp) at boot, then from
    # the game SM (func_80038498 @ splat 0x800384D4/EC) with &osViModeTable[6]=0x8008C540
    # (OS_VI_NTSC_LAN2) -- exactly the modep the ares title RDRAM dump holds. splat fragmented the
    # 0x68-byte body (jr at splat 0x80075CC4) into head 0x10 + func_80075C70 (0x40, race stubs) +
    # func_80075CB0 (0x18, race ignored); the empty head meant BOTH osViSetMode calls were no-ops,
    # __osViNext->modep stayed 0 forever, and ultramodern/RT64 scanned out on the dummy-mode
    # fallback (the #58 black-present root). 5 jal callers in the ROM all target the head at
    # 0x80075060; ZERO independent jals into either tail (verified by ROM scan). #58.
    "func_80075C60": (0x68, ["func_80075C70", "func_80075CB0"]),
    # func_8008286C (runtime 0x80081C6C) is the TITLE-SCREEN leaf DL emitter -- the per-child node
    # method invoked 32x by the container's vtable loop func_80082DF0 (which is reached from the title
    # event-scheduler drain func_80079BD8 -> func_80082F04 -> func_800811F0 -> func_8008733C). While
    # force-stubbed it returned the stale 0x140 (a count, a2<<1) instead of an advanced DL-buffer
    # pointer, so func_8008733C wrote GBI words to 0x140 and SIGSEGV'd at state 6 (live-measured
    # 2026-06-27, native gdb on the pivot binary). The dump over-split ONE shared-code blob
    # [0x8008286C, 0x80082DB4) into a head plus two interior carvings. func_8008286C's branches
    # reach 0x80082D44 (inside the old func_80082C84 carving), so
    # with its short 0x280 size they "branch outside" -> the force-stub. Grow it to span the whole
    # blob (0x80082DB4 - 0x8008286C = 0x548) so every branch resolves internally. The older comment
    # here claimed func_80082AEC and func_80082C84 were independent jal targets; the Stage 0 ROM
    # scan falsified that (zero jal, materialized-pointer, or stored-address references to either
    # start, no prologue, and no branch into either range from outside this single-frame owner), so
    # both are non-independent carvings and are absorbed. Its only stubbed callee, func_80081924
    # (a self-contained 0x98 leaf), is un-stubbed alongside (removed from the race stubs list); the
    # other callee func_80081BBC is already HLE'd. TRACKER #58.
    "func_8008286C": (0x548, ["func_80082AEC", "func_80082C84"]),
    # func_80011F70 (runtime 0x80011370) is the demo-race actor-system HEADER writer (sets D_800B69A8/
    # AC/AE, the control fields the actor-table populator func_80038D6C reads). splat capped it at 0x30C
    # (ending 0x8001167C); the body branches to runtime 0x80012268 (splat 0x80012E68) -> n64recomp
    # "Unhandled branch ... at 0x8001139C to 0x80012268". Real body runs to the shared epilogue
    # `jr $ra` at runtime 0x80012590, i.e. through 0x80012598 (func_80013198 is the NEXT function) ->
    # size 0x80012598 - 0x80011370 = 0x1228. Absorbed tails func_8001227C, func_800125A8, func_80012DDC
    # all have ZERO independent jal callers (verified). The lone interior jal target func_80012E7C
    # (runtime 0x8001227C, jal'd 1x from func_80029DCC) overlaps the tail end -> kept as a force-stub
    # (the proven "grow head, keep tail stubbed" overlap pattern, like boot_pad_apply_calibration's
    # func_80008208). Pure-RDRAM, no COP0/MMIO. TRACKER #64 (state 7->8 demo-race actor table).
    "func_80011F70": (0x1228, ["func_8001227C", "func_800125A8", "func_80012DDC"]),
    # func_80083F70 (runtime 0x80083370) is the VALIDATOR -- the lone stubbed callee of the audio/object
    # registration gate func_8007A8A0 (runtime 0x80079CA0). The W89/W90 handoff claimed "7 of 9 gate
    # callees are stubs"; that was the +0xC00 SPLAT-SHIFT TRAP applied to its OWN list -- it listed the
    # gate's RUNTIME jal-target names (func_8007EB10, func_80082500, ... func_80083370) and checked their
    # SPLAT-named twins. Re-checking the gate's ACTUAL bound callees (the recomp C: func_8007F710,
    # func_80083100, func_8007F754, func_80083EFC, func_8008326C, func_800836EC, func_800832D4,
    # func_80083F70, func_80084300) shows 8 of 9 are already EMITTED-REAL; func_80083F70 is the ONLY stub.
    # splat over-split it into THREE pieces: prologue func_80083F70 (0x8, `addiu $sp,-0x60` @ 0x80083F70),
    # body func_80083F78 (0x1E8), epilogue tail func_80084160 (0x2C, holds the matching `addiu $sp,0x60;
    # jr $ra` @ 0x80084180, ending 0x8008418C). Real size = 0x8008418C - 0x80083F70 = 0x21C. With the 0x8
    # size its body branched outside -> stubbed. All body branches are internal (verified .L80083FE4 ..
    # .L8008416C in [0x80083F70,0x8008418C)); both absorbed tails have ZERO independent jal callers
    # (verified). The validator is called from ~20 sites; while a no-op stub the gate's validation step
    # never ran. Removed from the race stubs list in the same change. TRACKER #64/#53.
    "func_80083F70": (0x21C, ["func_80083F78", "func_80084160"]),
    # func_80069710 (runtime 0x80068B10) is the OBJECT-SLOT REGISTRATION driver -- the populator of the
    # active-object array D_80110F08[] whose emptiness keeps the per-frame producer func_8006A7A0
    # (runtime 0x80069BA0) dormant and the boot stuck at state 6 (W91, ares-grounded: D_80110F08[] has
    # persistent non-zero slots 1/5/18/19.. in EVERY ares dump but is ALL-ZERO in every port dump).
    # ROOT CAUSE (2026-06-29): splat split this ONE function (prologue `addiu $sp,-0x38` @ 0x80069710,
    # single shared epilogue `addiu $sp,0x38; jr $ra` @ 0x80069E70) into SIX pieces at segment
    # boundaries. func_80069710's own tail sets up `$at = 0x80110000 + idx*4` and `$t0 = 1` as its LAST
    # two instructions (0x800698B0/B4) -- and the VERY NEXT instruction, the actual write
    # `sw $t0, 0xF08($at)` (= D_80110F08[idx] = 1), is the FIRST instruction of the next piece
    # func_800698BC, which was force-/race-stubbed (EMITTED-EMPTY). So the recomp ran func_80069710,
    # set up the write, then RETURNED -- the D_80110F08 write, the gate call `jal func_8007A8A0`
    # @0x80069A20, and the gate-return object-setup jump table jtbl_8008E9C0 ALL live in the severed
    # stubbed pieces and never executed -> the slot array stayed empty -> producer dormant -> state 6.
    # Real size = 0x80069E7C - 0x80069710 = 0x76C. All 5 absorbed tails (func_800698BC, func_80069A84,
    # func_80069BA0, func_80069C2C, func_80069CB4) have ZERO independent jal callers (ROM scan by runtime
    # name) and all 32 internal branch labels resolve inside [0x80069710, 0x80069E7C). NOTE the splat-shift
    # decoys: the absorbed tail splat-named func_80069BA0 is at RUNTIME 0x80068FA0 -- it is NOT the
    # producer (producer = splat func_8006A7A0 @ runtime 0x80069BA0, outside this range); likewise the
    # `jal func_80069C2C` inside this body targets RUNTIME 0x80069C2C = splat func_8006A82C, a separate
    # real function, not the absorbed tail splat func_80069C2C. TRACKER #64/#53.
    "func_80069710": (0x76C, ["func_800698BC", "func_80069A84", "func_80069BA0", "func_80069C2C", "func_80069CB4"]),
    # func_80064980 (runtime 0x80063D80) is a helper called by func_80060464 (runtime 0x8005F864,
    # the STATE-8 demo-race per-participant pairwise loop) inside its inner loop at runtime 0x8005FA9C.
    # splat OVER-SPLIT it: the head func_80064980 (splat 0x80064980) ends mid-computation at splat
    # 0x800649F8 (`addu $t7,$t9,$t6`) with NO `jr $ra` -- truncated BEFORE its epilogue. The recompiled
    # head does `addiu $sp,-0x58` at entry (0x80063D80) but never the matching `addiu $sp,0x58; jr $ra`,
    # so on return it leaves the SHARED ctx->r29 (MIPS sp) decremented by 0x58. Every subsequent
    # 0xC4(sp)/0xBC(sp) access in the caller is then off by 0x58 -> the outer participant index r8 =
    # 0xC4(sp) reads a stale float (0xc660f6f8) -> the strided store MEM_W(0x800CE8DC + 0xE0*r8) lands
    # ~350MB out of bounds -> deterministic SIGSEGV at funcs_6.c:4907 (live-measured, native gdb on the
    # pivot binary 2026-06-30; same crash sp=0x80095be0/r8=0xc660f6f8 every run). Real body runs to the
    # shared epilogue `lw $ra,0x24($sp); addiu $sp,0x58; jr $ra` at splat 0x80064DD0-0x80064DDC -> size
    # 0x80064DE0 - 0x80064980 = 0x460. Absorbed tails func_800649FC, func_80064A78, func_80064B10 all have
    # ZERO independent jal callers (verified: 0 recomp-C call sites) and start mid-computation
    # (`sw $t4,0x8($sp)` / `lw $a2,0x8($sp)` / `bc1f`) -> pure over-split fragments. Pure-RDRAM, no
    # COP0/MMIO. TRACKER #64/#53 (state-8 demo-race scene).
    "func_80064980": (0x460, ["func_800649FC", "func_80064A78", "func_80064B10"]),
    # func_8005E86C (runtime 0x8005DC6C) is a second state-8 demo-race helper with the SAME truncation
    # bug as func_80064980 (W99). func_8005E660 (the demo-race per-frame driver) calls it (line 242)
    # BETWEEN its func_80060464 call (line 75, now fixed) and its func_80060DE4 call (line 347). splat
    # capped func_8005E86C at splat 0x8005E924 -- its emitted head ends after `jal func_80064F64; sub.s`
    # (delay slot) at splat 0x8005E920, BEFORE its `addiu $sp,0x40; jr $ra` epilogue. So it does
    # `addiu $sp,-0x40` at entry but never restores -> returns to func_8005E660 with the SHARED sp
    # decremented by 0x40 -> func_80060DE4 then reads its loop index 0xB6C(sp) (init 0) at the wrong
    # offset, gets a stale float (0xc1241bc6) and SIGSEGVs on the strided load 0x800CF650+0x1C*idx
    # (funcs_6.c:6052, live-measured deterministic). Real body runs to the shared epilogue at splat
    # 0x8005EBEC -> size 0x8005EBF4 - 0x8005E86C = 0x388 (prologue/epilogue both 0x40; body branches reach
    # .L8005EB64, inside the grown range). The lone interior sub-symbol func_8005E924 (runtime 0x8005DD24)
    # is jal'd 1x and stays its existing kept STUB -- grow head, keep tail stubbed (the boot_pad_apply_
    # calibration / func_8008286C overlap pattern). Pure-RDRAM (no COP0/MMIO). TRACKER #64/#53.
    "func_8005E86C": (0x388, []),
    # func_80062854 (runtime 0x80061C54) is the THIRD state-8 demo-race truncated callee,
    # found by scanning the ACTUAL recompiled C (not the stale splat .s dump): every
    # `RECOMP_FUNC` body in recomp/RecompiledFuncs whose prologue decrements ctx->r29 but
    # never restores it anywhere in the body. Unlike func_80064980/func_8005E86C, splat
    # never gave this address its OWN glabel at all -- it sits entirely inside the combined
    # dump chunk splat named func_800626C8 (asm/race_full_functions/func_800626C8.s), right
    # after that chunk's *unrelated* `jr $ra; addiu $sp,0xB70` epilogue at splat 0x8006284C/
    # 0x80062850 (which is func_80060DE4's OWN correct epilogue -- func_80060DE4 is sized via
    # the `func_80060DE4` function_sizes entry above and is NOT truncated). n64recomp's
    # add_missing_call_targets only discovered this address because func_80060DE4 calls it
    # directly twice (funcs_6.c, both inside func_80060DE4's per-participant r16-switch loop)
    # -- it auto-sized it to the gap before the next KNOWN start (func_80062AF4, splat-dump
    # real, 0x10 bytes), 0x10 bytes SHORT of the real end, so the emitted body just fell off
    # the end of the C function with sp left -0x10 forever -> every subsequent ctx->r29-relative
    # read in func_80060DE4's SAME native-thread call chain (incl. its own 0xB6C(sp) loop
    # index) is silently corrupted -> wild load -> SIGSEGV at funcs_6.c:6052 (live-measured,
    # native gdb on the pivot binary 2026-06-30, deterministic). func_80062AF4
    # (asm/race_full_functions/func_80062AF4.s) IS the missing epilogue: `b .L80062AFC; nop;
    # jr $ra; addiu $sp,0x10` -- a pure shared-epilogue trampoline with ZERO independent jal
    # callers (verified: 0 recomp-C call sites) -> absorb it. Real size = 0x80062B04 -
    # 0x80062854 = 0x2B0. Because this head has NO dump entry, it must first be ADDED via
    # tools/n64recomp_race.toml's function_sizes override (apply_merges' "absent from dump"
    # path) at the matching size 0x2B0 -- the SPLIT_MERGES entry here re-applies that same
    # size (no-op) and does the part apply_merges can't: drop the absorbed tail. Pure-RDRAM,
    # no COP0/MMIO. TRACKER #64/#53.
    "func_80062854": (0x2B0, ["func_80062AF4"]),
    # func_80009158 (runtime 0x80008558) is the per-frame ATTRACT/DEMO SUB-MODE SEQUENCER -- a pure-
    # RDRAM zero-jal leaf (no COP0/MMIO) called UNCONDITIONALLY each states-7/8 frame by the game-logic
    # SM func_800030F8 (runtime jal 0x80008558 @ 0x80002B80 -- its ONLY caller by ROM jal scan). Its asm
    # is dominated by the attract sub-mode cell D_800CE6AA (48 refs) plus reads of D_800CE6B4 (demo
    # mode=4), D_800CE6A4, D_800CE7AC, D_800CE808, D_800CE818 and writes to D_800986D8/D_800A5EE8.
    # splat split the ONE function into THREE pieces (0x7C8 + 0x1A0 + 0xA60 = 0x13C8, contiguous,
    # syms lines 31-33); with the short 0x7C8 size it branched outside -> force-stubbed at the
    # func_800030F8 merge (9a255ba, "tracked: un-split + emit real next" -- this is that un-split).
    # Both absorbed tails (func_80009920, func_80009AC0) have ZERO independent jal callers (ROM scan).
    # W114 context: the state-7 demo-LOAD path measured FAITHFUL on the port (identical idx/mode/tables
    # vs ares; per-idx replay+track+sky DMA matches the ROM's own file table at 0x899C0), so the
    # remaining attract divergence suspects are the stubbed PER-FRAME arm callees -- this is the
    # largest (0x13C8) and shallowest (depth 1). Removed from force_stub.txt + FORCE_EMIT'd (it is
    # race-`ignored`). TRACKER #53/#54.
    "func_80009158": (0x13C8, ["func_80009920", "func_80009AC0"]),
    # func_800152BC (runtime 0x800146BC) is the SECOND unconditional per-frame callee of the states-7/8
    # game-logic SM func_800030F8 (runtime jal 0x800146BC @ 0x80002B98 -- its ONLY caller by ROM jal
    # scan). Touches D_800986A0 (14 refs) / D_8009869C / D_800CE81A; its only jal is func_80074B20
    # (force-stubbed 0x28 leaf -- partial fidelity until that blob is un-split, tracked). splat split
    # the ONE function into THREE pieces (0x2F0 + 0x450 + 0x494 = 0xBD4, contiguous to func_80015E90
    # @ runtime 0x80015290). Both absorbed tails (func_800155AC race-stub, func_800159FC force-stub)
    # have ZERO independent jal callers (ROM scan) -> absorb fully; func_800159FC also removed from
    # force_stub.txt (symbol dropped). Un-stubbed via UNSTUB (it is race-`stubs`). TRACKER #53/#54.
    "func_800152BC": (0xBD4, ["func_800155AC", "func_800159FC"]),
    # func_80079F10 (runtime 0x80079310) is the AUDIO COMMAND BUILDER -- one of the two remaining
    # cascade-head stubs (the producer for the per-frame audio scheduling path). splat capped it at
    # 0x168 (splat 0x8007A078, end of head .s file) but the body has a backwards loop branch into
    # the NEXT chunk: .L8007A0CC `bnez $at, .L8007A030` (head) targets 0x8007A030 -- inside the tail
    # func_8007A078 (asm/race_full_functions/func_8007A078.s, splat-size 0xF8, holds the loop body +
    # the matching `jr $ra; addiu $sp, 0x78` epilogue at splat 0x7A168/6C). With the short size the
    # backwards branch + the 0x8007A0D8 forward targets all "branch outside" -> the function is
    # race-stubbed (currently emits `recomp_stub_hit`). The tail func_8007A078 has ONE independent
    # caller outside this split -- func_8006A7A0 at splat 0x6A7E8 (`jal func_8007A078`, the
    # per-frame audio producer func_8006A7A0 reaches into the loop body directly), so the tail
    # CANNOT be absorbed: it must stay as its own emitted real entry. Real size = 0x8007A170 -
    # 0x80079F10 = 0x260. This is the proven "grow head, keep tail as its own real entry" overlap
    # pattern (boot_pad_apply_calibration func_80008208, func_8008286C func_80082C84 above). The
    # body is pure-RDRAM (jal func_80075CB0 allocator, sw/slt arithmetic, jal func_8007FE18
    # priority-enqueue, jal func_8007FDC4 tail-call epilogue, plus the inner-loop jals func_80078CC0/
    # func_8007FEF4/func_80080710/func_8007FE6C/func_80081260/func_8007FF9C/func_80081674/func_800821C0),
    # no COP0/MMIO -> safe to recompile. Removed from the race stubs list via UNSTUB. TRACKER #53 PR 2.
    "func_80079F10": (0x260, []),
    # func_8004F5F0 (runtime 0x8004e9f0) is the menu CONFIRM/OK-press handler for the descriptor-
    # dispatched dialog screens -- the function that fires when the player presses OK on the
    # "IF YOU WANT TO USE ANY RUMBLE PAKS, PLEASE INSERT THEM NOW." screen (menu screen id 31, #69).
    # It switches on the dialog sub-state pair D_800985F2 (jtbl_8008E47C, 6 cases) / D_800985F4
    # (jtbl_8008E494, 0x20 cases), and its cases call ONLY emitted-real code: the screen-request API
    # (encoded jal 0x800377A8 -> pivot func_800383A8), the screen-advance driver (jal 0x8004EFDC ->
    # pivot func_8004FBDC, which reaches the pak-scan callback func_8004ED64 -> scan func_80069710),
    # and jal 0x8004F254/0x8004F674 -> pivot func_8004FE54/func_80050274. splat split the ONE
    # function (prologue `addiu $sp,-0x18` @ 0x8004F5F0, single epilogue `jr $ra; addiu $sp,0x18` @
    # splat 0x8004FBD4) into FOUR pieces; both jump tables and plain branches cross the seams
    # (e.g. chunk 1's jtbl_8008E47C targets 0x8004EAxx inside chunk 2; chunk 3 branches to
    # .L8004FBA4/.L8004FBCC inside chunk 4), so the head was race-stubbed and the press dispatched
    # to an EMPTY body -- measured live (gdb, headless START pulses 2026-07-03): screens walk
    # -1->1->2->11->13->21->31 then every press hits stub func_8004F5F0 and dies; no scan, no screen
    # request, stuck exactly as reported in #69. Real size = 0x8004FBDC - 0x8004F5F0 = 0x5EC. All
    # branch targets internal to [0x8004F5F0, 0x8004FBDC) (verified, incl. both jump tables); all 3
    # absorbed tails have ZERO independent jal callers AND zero ROM data refs (the head 0x8004e9f0
    # itself has 4 descriptor-table data refs -- it is the indirect entry and stays). Pure RDRAM,
    # no COP0/MMIO. func_8004F674 (race-`ignored`) and func_8004FAC8 (race-`stubs`) drop out via the
    # present-names filter; func_8004FB78 was emitted-real but is only reachable as this function's
    # tail (0 jal callers, 0 data refs). TRACKER #69.
    "func_8004F5F0": (0x5EC, ["func_8004F674", "func_8004FAC8", "func_8004FB78"]),
    # Issue #116: func_80041538 (runtime 0x80040938) = the CHAMPIONSHIP STANDINGS 'Done' handler --
    # the action pointer screen 26's single element record carries at +0x4 (static per-screen element
    # tables, screen->records array runtime 0x801EB320; dispatched by the jalr at runtime 0x80041EAC).
    # Never jal'd anywhere (pointer-dispatch only), so the splat truncation (head 0x138 branches to
    # 0x80040B5C/0x80040B6C inside the tail -> race-stubbed) was invisible: the Done press on the
    # championship standings screen hit an EMPTY body and the season could not continue past race 1
    # (reproduced from a user save state: screen 26's record holds 0x80040938, emitted body empty).
    # Real extent 0x80040938..0x80040B7C = 0x244 (single epilogue `jr $ra; addiu $sp,0x18` matching
    # the head's -0x18 prologue). All branch targets internal (capstone sweep, zero out-of-span);
    # jal callees all emitted-real (screen-request 0x800377A8, pad-read 0x8003F5F0, advance 0x8004F674);
    # pure RDRAM, no COP0/MMIO, no jump tables. Tail func_80041670: ZERO jal callers (whole-ROM jal
    # scan) and ZERO data refs -> absorb.
    "func_80041538": (0x244, ["func_80041670"]),
    # Issue #116: func_8004EF0C (runtime 0x8004E30C) = the SECOND BUTTON handler of the two-button
    # pak/records confirm dialogs (screens 19 and 30 pair it with the OK handler func_8004F5F0 above;
    # same pointer-dispatch, records at +0x4). Same truncation class: head 0xD0 branches to 0x8004E9C4
    # and switches through 4 jump tables (0x8008E404/41C/438/450) whose cases land across the seams ->
    # race-stubbed -> the button is a dead no-op. Real extent 0x8004E30C..0x8004E9F0 = 0x6E4 (epilogue
    # `jr $ra` at 0x8004E9E8 matching the head's -0x30 prologue). All plain branches AND all 24 jump-
    # table case targets verified internal to the span (capstone + table decode); jal callees all
    # emitted-real (0x8003F5F0 pad-read, 0x8004EFDC/0x8004F254/0x8004F674/0x8004FB78 menu drivers,
    # 0x80069710 pak scan chain, 0x800698BC/0x80069A84/0x800694D4/0x8006927C save layer) or native
    # (0x800740C0 = osSetEventMesg); pure RDRAM, no COP0/MMIO. Both tails func_8004EFDC/func_8004F254:
    # ZERO jal callers (whole-ROM jal scan) and ZERO data refs -> absorb.
    "func_8004EF0C": (0x6E4, ["func_8004EFDC", "func_8004F254"]),
    # --- Controller-Pak SAVE path (#35): the osPfs file-operation layer was entirely force-stubbed
    # because splat carved every function into contiguous fragments whose branches cross the seams
    # ("branch outside" -> iterate_stubs). The save flow (records screen 30/31 -> confirm) dies in
    # the FIRST of these: the save gate func_80069E7C (runtime 0x8006927C, emitted real) does
    # `v0 = func_8007B780(pfs)` -- an empty stub leaves v0 as leftover garbage, so the game takes
    # the error path and the screen reverts without ever issuing a pak write (the traced read-loop
    # is the surviving real code re-polling around the dead layer). For every head below: all
    # branch targets verified internal to the merged span, every absorbed tail has ZERO independent
    # jal callers (whole-ROM jal scan) and ZERO stored-pointer refs in the recompiled corpus
    # (direct 0X<lo16> and negative-addiu forms), bodies are pure RDRAM + jal (no COP0/MMIO), and
    # every jal callee is emitted real (func_80083F70/func_80084EE0 read/write primitives,
    # func_80083100/func_8008326C/func_80083210/func_80083884/func_80083AE0/func_80083EFC helpers,
    # SI access pair func_8007F710/func_8007F754). TRACKER #35.
    "func_8007B780": (0x25C, ["func_8007B824"]),                                    # save-gate callee (jal 0x80069288)
    "func_8007B9E0": (0x400, ["func_8007BA88", "func_8007BB50", "func_8007BC4C"]),  # file read/write (jal'd by save writer func_80069ED8)
    "func_8007BFA0": (0x484, ["func_8007C050", "func_8007C330"]),                   # pak-scan callee (jal 0x800697a4)
    "func_8007C424": (0x264, ["func_8007C568", "func_8007C660", "func_8007C670", "func_8007C680"]),  # jal'd from inside func_8007BFA0's span; 0x264 includes its jr;nop epilogue so func_8007C680 (the bogus symbol straddling the C424/C688 boundary, zero jal callers) is absorbed cleanly
    # func_8007C688 (runtime 0x8007BA88) is the FAT-chain "get next page" helper jal'd from inside
    # func_8007C424's walk loop. splat truncated it to 0x8 (just `addiu sp,-0x28; sw a0`) and split
    # the remainder off as a bogus head func_8007C690 (which starts mid-prologue at `sw a3,0x34(sp)`,
    # NOT a real function start -- zero jal callers). While func_8007C424 was force-stubbed the call
    # never fired; un-stubbing it activated a call into the 8-byte truncated body that ran off the end
    # with no `jr ra`/sp-restore, leaving guest sp at -0x28 -> the caller's next stack read (a counter
    # out-param) came back NULL -> SIGSEGV in the records-screen pak scan (#35, gdb-confirmed). Real
    # size = 0x8007BB48 - 0x8007BA88 = 0xC0; absorbs the mislabeled tails func_8007C690 + func_8007C6E0
    # (both zero independent jal callers, zero data refs). All branches internal, pure RDRAM + jal.
    "func_8007C688": (0xC0, ["func_8007C690", "func_8007C6E0"]),
    # func_80069ED8 (runtime 0x800692D8) is the game-side SAVE-RECORDS writer: calls the pak scan
    # func_80069710 then the file writer func_8007B9E0. Reached by menu-descriptor dispatch (zero
    # jal callers), so its symbol must stay registered; splat split off its 0x24 epilogue chunk.
    "func_80069ED8": (0x6C, ["func_80069F20"]),
    # Issue #32: func_8006CEC8 (runtime 0x8006C2C8) is the MENU 3D-OVERLAY EMITTER -- reads the DL
    # cursor D_800A39CC and appends SETPRIMCOLOR + 4x MTX + gSPDisplayList(model) + POPMTX per
    # element; at the car-select screen these draw the red cursor-highlight ring around the active
    # button (model DL 0x8013C658 x4, asset verified loaded at the identical address in the port),
    # all present in an ares DL walk of the same screen and absent from the port's. splat capped it at 0x7A4
    # (ending mid-body at 0x8006CA6C, severing the last jal + epilogue into the bogus 0x54-byte tail
    # func_8006D66C which starts on live-register math, not a prologue) -> "branch outside" ->
    # force-stubbed -> empty body -> no cursor/arrows on every pre-race menu screen. Real extent
    # runtime 0x8006C2C8..0x8006CAC0 = 0x7F8, epilogue `lw $ra,0x2C; addiu $sp,+0x58; jr $ra`
    # matching the -0x58 prologue; all branch targets internal (whole-span scan); zero COP0/MMIO;
    # sole jal callee runtime 0x80070E10 (func_80071A10) emitted real with 21 existing call sites;
    # absorbed tail has ZERO independent jal callers and ZERO data refs (whole-ROM scan). Both
    # callers (runtime 0x8006CC58/0x8006CE38, inside func_8006D6C0/func_8006D8A4) emitted real.
    "func_8006CEC8": (0x7F8, ["func_8006D66C"]),
    # Issue #32 (part 2): func_8004AFD8 (runtime 0x8004A3D8) draws the menu's L/R SELECTION-ARROW
    # texrects (the `<<||`/`||>>` pairs flanking the car-select SELECT row at fb x=75/213 y=170,
    # present in an ares DL walk, absent from the port's) -- a leaf 2D-element blitter taking
    # sign-extended halfword args and appending SETTILE-CI4/SETTILESIZE/TEXRECT runs at the DL
    # cursor D_800A39CC. splat capped it at 0x498 (ending mid-emission at 0x8004A870 with no
    # epilogue) and carved the remainder as a bogus "func_8004B470" head that starts on live
    # registers mid-store; four branches from the head land in that carving -> "branch outside" ->
    # race-stubbed -> empty body -> no arrows. Real extent 0x8004A3D8..0x8004B470 = 0x1098,
    # epilogue `jr $ra; addiu $sp,+0x130` matching the -0x130 prologue; ALL branch targets internal
    # (whole-span scan); a LEAF (zero jal), zero COP0/MMIO; the absorbed carving has ZERO jal
    # callers and ZERO data refs (whole-ROM scan). Sole caller runtime 0x80041B50 (func_80042270,
    # real).
    "func_8004AFD8": (0x1098, ["func_8004B470"]),
    # Stage 0 inventory hardening: the owners below are single-frame functions with exactly one
    # epilogue matching the entry frame, no nested prologue, and no static branch/jump target
    # outside the owner. Every absorbed carving starts without a prologue and has zero direct jal,
    # materialized-pointer, jump-table, or stored-address references to its start; no direct jal
    # targets any byte inside the carving, and every static branch into the carving comes from
    # inside the owner. tests/test_boundary_analysis.py recomputes those facts from the ROM,
    # including the interior jump-table cases that remain valid once the owner is whole.
    "func_8001EC1C": (0x6AA4, ["func_80024C34", "func_8002562C"]),
    "func_8002D37C": (0x45DC, ["func_80030D98", "func_80031850"]),
    "func_8000A6C0": (0x49A8, ["func_8000E468"]),
    "func_8000F068": (0x1270, ["func_8000F6D8"]),
    "func_800102D8": (0xBFC, ["func_80010B10"]),
    "func_80050860": (0x3DEC, ["func_80053A4C", "func_80053C2C", "func_80053FCC", "func_800543FC"]),
    "func_80068390": (0x1380, ["func_80068B10", "func_8006927C", "func_80069344", "func_800694D4", "func_8006962C"]),
    "func_8006DA84": (0x7E8, ["func_8006DD68", "func_8006E064"]),
    "func_80071A10": (0x14E8, ["func_800722F8", "func_80072E34"]),
    "func_80072EF8": (0xB3C, ["func_800731D0", "func_80073240", "func_80073390", "func_80073670", "func_80073750", "func_80073780", "func_800737D0", "func_80073870"]),
    "func_80076910": (0x7C, ["func_80076950"]),
    "func_8007867C": (0x624, ["func_80078810", "func_80078868", "func_800788B8", "func_800788E8", "func_800789C0", "func_80078A00", "func_80078A40", "func_80078A80", "func_80078AC0", "func_80078AF0", "func_80078B20", "func_80078B30", "func_80078C90"]),
    "func_80078CA0": (0x104, ["func_80078CC0", "func_80078CE4", "func_80078D1C", "func_80078D50"]),
    "func_800791B8": (0x120, ["func_80079270"]),
    "func_8007A530": (0x1A0, ["func_8007A5F0"]),
    "func_8007E570": (0xE0, ["func_8007E580", "func_8007E600", "func_8007E640"]),
    "func_8007E650": (0x224, ["func_8007E680", "func_8007E6D0", "func_8007E700", "func_8007E81C"]),
    "func_8007E880": (0x490, ["func_8007E9AC", "func_8007E9F0", "func_8007EAA0", "func_8007EAC0", "func_8007EB10", "func_8007EB54", "func_8007EB80", "func_8007EC30"]),
    "func_8007EE98": (0x1CC, ["func_8007EEA0", "func_8007EFF0", "func_8007F020"]),
    "func_8007F41C": (0x190, ["func_8007F440", "func_8007F528"]),  # renamed osSpTaskLoad later
    "func_8007FAA0": (0x150, ["func_8007FB30", "func_8007FB80"]),
    "func_80083BDC": (0x320, ["func_80083DC4"]),
    "func_80084300": (0x6C4, ["func_800844E4", "func_80084660"]),
    # Stage 0 inventory hardening, second pass. func_80040868 is a pure-RDRAM leaf whose
    # callers all target its real entry; the two contiguous carvings have no independent
    # static or pointer entry. The same evidence pattern applies to the frame functions
    # func_8005F12C and func_80074AB8. The remaining entries re-apply an already-correct
    # owner size only so the bogus interior carving is dropped, except osAiSetFrequency,
    # which is shrunk at its real epilogue before the independently called func_80079890.
    "func_80040868": (0xC50, ["func_80041014", "func_80041204"]),
    "func_8005F12C": (0x3F8, ["func_8005F348", "func_8005F39C", "func_8005F42C"]),
    "func_80074AB8": (0x88, ["func_80074B20", "func_80074B30"]),
    "func_8006FC68": (0x11E0, ["func_80070548"]),
    "func_80077030": (0xF4, ["func_80077034", "func_8007707C", "func_800770F0"]),
    "func_80079730": (0x160, ["func_80079768", "func_80079838"]),  # renamed osAiSetFrequency later
    "func_8007F830": (0x100, ["func_8007F8C0"]),
    "func_8007F930": (0x88, ["func_8007F960"]),
    "func_80086540": (0x310, ["func_80086724"]),
    # The controller-pak layer is three independent frame functions, not one 0x608-byte blob.
    # func_8007CC50 ends at its matching 0x160-frame epilogue immediately before the first
    # func_8007CF30 prologue; func_8007CF30 and func_8007D168 have their own frames and direct
    # jal callers and are registered as emitted EXTRA_FUNCS. Every absorbed carving starts on
    # live registers and has zero independent static or pointer entry.
    "func_8007CC50": (0x2E0, ["func_8007CC74", "func_8007CD5C", "func_8007CE5C", "func_8007CEA4", "func_8007CEB4"]),
    "func_8007CF30": (0x238, ["func_8007D040", "func_8007D0C0", "func_8007D120"]),
    "func_8007D168": (0xF0, ["func_8007D1E8"]),
    # func_8007F5F0 is an independently called SP-task submit helper with a matching 0x28
    # frame. func_8007F670 starts mid-expression inside it and has no independent entry.
    "func_8007F5F0": (0xA8, ["func_8007F670"]),
    # func_80085290 is the complete SI/Pak manager frame ending immediately before the
    # independently entered func_80085934 helper. It remains race-stubbed because this is
    # MMIO runtime code; this correction is inventory-only, not an un-stub. Every absorbed
    # carving starts on live registers and has zero independent static or pointer entry.
    "func_80085290": (0x6A4, ["func_80085370", "func_800853D0", "func_80085420", "func_80085470", "func_800854C0", "func_80085510", "func_8008559C", "func_80085714", "func_80085788", "func_80085910", "func_80085920", "func_80085930"]),
    # Boundary-shrink corrections: these two sizes used to continue past the owner's matching
    # epilogue into a separate helper with its own frame and direct jal caller. The helper stays
    # registered and begins exactly at the corrected owner end; the dropped carvings are bogus
    # declarations inside the owner (or straddling the helper) with no independent entry evidence.
    "func_80060DE4": (0x1A70, ["func_80061C54", "func_80061F04", "func_80062034", "func_800620FC", "func_8006229C", "func_800626C8"]),
    "func_800657CC": (0x1444, ["func_800662B4", "func_80066384", "func_800664BC", "func_800665F8", "func_80066728", "func_800667A0", "func_80066828", "func_800668C0", "func_80066A30", "func_80066A58", "func_80066AB4", "func_80066B20", "func_80066B70"]),
}

# Functions ABSENT from the combined-ELF dump that a jal targets, so n64recomp invents a
# wrongly-handled `static_` there. We name them and route them to stubs/ignored.
# `cache`-bearing libultra cache routines (osInvalDCache-class; 9 cache insns total, in 3
# functions -- the other two are already in the race stubs) are stubbed: cache ops are PC
# no-ops. Format: (name, splat_vram, size, "stub"|"ignore").
EXTRA_FUNCS = [
    ("func_8007DC40", 0x8007DC40, 0x80, "stub"),  # static_0_8007D040, cache @ 0x8007DC78/9C
    # Controller-pak helpers absent from the combined-ELF dump but proven by their own
    # prologues and direct jal callers in the ROM. Registering them here gives them their
    # real sizes before add_missing_call_targets would otherwise size them to the next seam.
    ("func_8007CF30", 0x8007CF30, 0x238, "emit"),
    ("func_8007D168", 0x8007D168, 0xF0, "emit"),
    # func_8007F780 (runtime 0x8007EB80, the raw SI controller read) is ignored via the RACE recipe's
    # ignored list (tools/n64recomp_race.toml) -- NOT here: registering it in EXTRA_FUNCS forces a body
    # to be emitted (the real body SIGSEGVs in the raw SI leaf func_80085260), defeating the ignore. The
    # pivot BRIDGE libultra_stubs.c:func_8007F780_recomp is linked instead. See LIBULTRA_NAMES comment
    # for func_8007F780 + #64/#53.
    # func_8007867C (runtime 0x80077A7C) is the state-4 INDIRECT-call target. The boot state machine
    # (func_800028D0, state var halfword @ 0x800CE6AC) reaches state 4 and invokes it via a function
    # pointer (jalr), so the JAL-only add_missing_call_targets scan never registered it -> ultramodern
    # aborts "Failed to find function at 0x80077A7C". It is a real function: prologue `addiu $sp,-0xD0`
    # at splat 0x8007867C, body verified self-contained through its shared epilogue at func_80078C90
    # (`jr $ra; addiu $sp,0xD0` at 0x80078C98), ending at 0x80078CA0 -- real size 0x624. All its
    # internal branches stay within [0x8007867C, 0x80078CA0) (verified: lowest target .L800786BC, highest
    # .L80078C50); func_80078810/868/8B8.. are its alternate-entry pieces, already jal'd separately and
    # registered as their own (stubbed/ignored) overlapping entries by the race recipe.
    #
    # EMITTED REAL (2026-06-27): func_8007867C is the title-screen EVENT-SCHEDULER HANDLER. The state-6
    # plateau was root-caused live (gdb non-perturbing attach): at state 6 the game-logic thread
    # func_80067B98 -> func_80067CF0 -> func_80079BD8 enters an event-drain loop that calls the per-event
    # handler `node->handler` (struct offset +0x8) which == func_8007867C @ runtime 0x80077a7c. While it
    # was a no-op STUB the handler never consumed/advanced its event, so the loop never drained and (under
    # ultramodern's priority scheduler) STARVED the lower-priority state-machine thread -> state/fade/d6
    # frozen, 6->7 never reached. (The handoff's "title phase machine D_80098562 stuck at 0" model was
    # FALSE -- live probe shows phase=-1 like the real ROM; the real blocker was this scaffold stub.)
    # The earlier "real emit cascades via func_8007F2F0" worry was overstated: func_8007F2F0 is NOT a direct
    # callee; all 9 direct callees (func_80076E70/EE0/FBC, func_8007725C, func_80078434, func_8007F1CC/9E0,
    # func_800780A0, func_8007F960) are already present (real or force-stubbed), and the body is
    # self-contained ([0x8007867C, 0x80078CA0), no branch-outside). "emit" disposition = register the symbol
    # but DON'T add to stubs/ignored, so n64recomp emits the real body. TRACKER #58.
    ("func_8007867C", 0x8007867C, 0x624, "emit"),
    # func_80082524 (runtime 0x80081924) is the TITLE-SCREEN leaf DL emitter that func_8008286C jal's
    # (asm shows `jal func_80081924`, but that is the SPLAT name of the +0xC00-shifted target: the
    # recomp binds the runtime target 0x80081924 -> splat func_80082524, NOT splat func_80081924 which
    # lives at runtime 0x80080D24). While force-stubbed it returned the stale 0x140 (a count) instead of
    # the advanced DL buffer, so func_8008733C wrote GBI to 0x140 and SIGSEGV'd at state 6 (live-measured
    # 2026-06-27, native gdb). Its real body has its own prologue `addiu $sp,-0x20` at splat 0x80082524
    # (splat MIS-MERGED it into func_80082500, whose own body ends `jr $ra` at 0x8008251C); it does a
    # vtable dispatch (jalr *(a0+4)) then writes F3DEX2 words to the returned buffer, early-returning the
    # buffer t0 unchanged. It is OVER-SPLIT: branches reach 0x800827AC (inside func_800826D4), so its real
    # extent is the whole shared blob [0x80082524, 0x8008286C) = 0x348 (all branches internal: lowest
    # .L80082548, highest .L800827AC). Register it real at full size; the overlapped func_80082610/8266C/
    # 826D4 stay their own (real/stub) entries -- proven real-over-real overlap (func_8008286C already
    # overlaps the real func_80082C84). Removed from recomp/force_stub.txt in the same change. TRACKER #58.
    ("func_80082524", 0x80082524, 0x348, "emit"),
]

# Force-stub: functions whose recompiled body still "branches outside" under the linear
# single-.text ROM->runtime mapping, stubbed so the recompiler completes. This is NOT an
# overlay-region list. The USA image has one .text section (rom=0x1000, vram=0x80000400)
# and no code overlay; see docs/architecture.md. A 2026-10-29 scan of the ROM bytes over
# these functions' declared ranges found no branch target outside that section: all 89
# distinct out-of-range targets of the 75 affected stubs are covered by another declared
# symbol (86 mid-function, 3 at a symbol start). The scan decodes every static branch form
# the VR4300 has, including beql/bnel/blezl/bgtzl and the COP1 bc1f/bc1t/bc1fl/bc1tl
# forms; a scanner missing those reports no target for a function that has one. Each
# failure is a declared-size (split-merge) error -- fix it in SPLIT_MERGES above, not
# with a per-region mapping. The
# earlier "stage3/menu/race OVERLAY regions need PER-OVERLAY sections" note here was
# wrong, as the func_800028D0 entry below already records. A stub is a compliance
# measure, not proof the original body is unneeded: removing one needs a build and a
# behaviour check. Splat names (== jal-added func_<splat>).
FORCE_STUB = [
    # (func_800028D0 was here -- the per-frame-render blocker. It is NOT an overlay-section problem:
    # the "branching outside" was a splat SPLIT, fixed by the SPLIT_MERGES entry above that grows it
    # to its real 0x828 size and absorbs func_80002F98. Un-stubbed 2026-06-26.)
]
# Additional force-stubs read from force_stub.txt (edit that file to add one). Each line
# is `name disposition reason`; parse_force_stub_file() takes only the name. A name with
# no symbol in the generated table is silently dropped by the `n in present` filter below,
# so tests/test_force_stub.py keeps the file reconciled with lamborghini.syms.toml and
# re-measures every recorded reason from the ROM. See the note above FORCE_STUB.
FORCE_STUB_FILE = REPO / "force_stub.txt"


def parse_force_stub_file(path):
    """Names from force_stub.txt, one entry per line: `name disposition reason...`.

    Only the first token is a name. Blank lines and `#` comments are ignored, and
    anything after a `#` is ignored too. The disposition and the reason are the
    checked-in record of why the entry is still a stub; the generator does not
    interpret them. A name with no symbol in the generated table is dropped by the
    caller, so tests/test_force_stub.py keeps this file reconciled with the symbol
    table.
    """
    names = []
    for line in path.read_text(encoding="utf-8").splitlines():
        text = line.split("#", 1)[0].strip()
        if text:
            names.append(text.split()[0])
    return names


# Force-EMIT: functions the race recipe lists as `ignored` (not emitted) but which the
# whole-ROM link references, AND which emit as clean C under the linear mapping -> emit
# them as real code (faithful) rather than stubbing. Collected from `ld` "undefined
# reference" diagnostics, then verified to NOT branch-outside (those go to force_stub.txt
# instead). Empty today: the one referenced-ignored function found so far (func_80073F90)
# branches outside its own claimed range here, so it is force-stubbed, not emitted.
FORCE_EMIT = [
    "boot_pad_apply_calibration",  # jal'd by real func_800028D0; merged to 0x27E0 (see SPLIT_MERGES)
    "func_80009158",  # per-frame attract sub-mode sequencer; race-`ignored`; merged to 0x13C8 (see SPLIT_MERGES)
]

# Present-in-dump functions whose REAL body is replaced by a NATIVE implementation in
# recomp/src/libultra_stubs.c (bare-name symbol, same pattern as the race-ignored SI bridge
# func_8007F780): added to `ignored` so n64recomp skips the body while call sites keep the name.
# W134 (#53): func_8007FFF0 (runtime 0x8007F3F0) = alSynAddPlayer. The native reproduces its four
# RDRAM ops exactly but defers the new client's first voice-handler dispatch by ONE audio frame
# (samplesLeft = curSamples + one frame instead of = curSamples). Rationale: the ROM has a latent
# race -- the SFX-player constructor func_80076EE4 links the handler, then primes the current-event
# buffer a few dozen instructions later; alAudioFrame dispatching the handler inside that window
# reads an unprimed (zero/fill) event and crashes (on real HW the window is ~us against a 16.6ms
# retrace period, so the race is never lost; a cooperative scheduler delivers backlogged retraces
# at dispatch points INSIDE the window and loses it deterministically -- measured W134, SIGSEGV in
# func_8007699C reading *(player+0x2C)=0). The <=1-frame deferral is exactly the slack real
# hardware's retrace cadence provides. NAMED TIMING ADAPTATION, not a behaviour change: remove if
# ultramodern ever gains preemptive external-message delivery.
NATIVE_OVERRIDES = [
    "func_8007FFF0",
    # W135 (2026-07-04, #53): func_80079720 (runtime 0x80078B20) = the sound-player status getter
    # (`jr $ra; lw $v0,0x2C($a0)`), sole poll of the boot stop-and-drain busy-wait func_800676B4.
    # The recompiled spin has no dispatch point, so under the cooperative scheduler it livelocks
    # (boot never yields -> handler A's stop arm never clears obj->0x2C -> state 6 wedge, 0 fps).
    # Native (recomp/src/lambo_audio.cpp) = deliver_external_and_yield + the verbatim load: the
    # poll becomes a dispatch point, modelling the AI/retrace interrupt that preempts this spin on
    # real hardware (same class as the W97 osSetIntMask yield; limitation (a) closed for this loop).
    "func_80079720",
    # Rumble (PR #108, map #95): intercept the game-level request wrappers so native rumble can
    # coexist with a guest-visible Controller Pak without fabricating the guest Rumble Pak flag.
    # func_8006A910 is the per-frame PWM engine: overridden to drop only its accessory-present
    # gate (the same word gates the save flow; see src/libultra_stubs.c). Keep the lower
    # osMotorStart/osMotorStop boundary native as a defensive fallback.
    "func_8006A7A0",
    "func_8006A82C",
    "func_8006A8B4",
    "func_8006A910",
    "func_8007AC78",
    "func_8007AB10",
]

# Self-contained leaf functions removed from the race `stubs` list (un-stubbed) because they
# are real game logic the demo-race needs, verified pure-RDRAM (no COP0/MMIO/jal), and self-
# contained (clean `jr $ra`, no branch-outside -> no n64recomp "branching outside" error).
# Removing the name lets n64recomp emit its real body instead of an empty stub.
# Hand-authored [[patches.instruction]] / [[patches.hook]] blocks appended verbatim to the
# generated lamborghini.us.toml (issues #2/#4 landed them by editing the toml directly; the
# generator must carry them or a regen silently drops the widescreen HUD + LOD patches).
PATCH_BLOCKS = """
# Optional car-select info card, drawn at the join just before the frame's
# FULLSYNC/ENDDL so it lands over the finished screen; see src/lambo_car_card.cpp.
[[patches.hook]]
func = "func_800028D0"
before_vram = 0x80002480
text = "{ extern void lambo_car_card_draw(uint8_t*); lambo_car_card_draw(rdram); }"

# Optional decorative blue-strip removal, after the complete G_DL write.
# Both sites leave the command pointer in t3; see src/lambo_hud.cpp.
[[patches.hook]]
func = "func_80050860"
before_vram = 0x8004FE78
text = "{ extern void lambo_hud_remove_blue_bar(uint8_t*, recomp_context*); lambo_hud_remove_blue_bar(rdram, ctx); }"

[[patches.hook]]
func = "func_80050860"
before_vram = 0x80051144
text = "{ extern void lambo_hud_remove_blue_bar(uint8_t*, recomp_context*); lambo_hud_remove_blue_bar(rdram, ctx); }"

# Native, session-only cheats. Evidence and contracts: docs/cheats.md.
# Setup-menu direction gates, after masking saved progress with 0x2. The
# initializer runs on menu entry, so toggling requires re-entering that menu.
[[patches.hook]]
func = "func_8003CD84"
before_vram = 0x8003C53C
text = "{ extern int lambo_cheat_reverse_tracks(void); if (lambo_cheat_reverse_tracks()) ctx->r15 = 2; }"

[[patches.hook]]
func = "func_8003CD84"
before_vram = 0x8003C5E0
text = "{ extern int lambo_cheat_reverse_tracks(void); if (lambo_cheat_reverse_tracks()) ctx->r8 = 2; }"

[[patches.hook]]
func = "func_8003CD84"
before_vram = 0x8003C684
text = "{ extern int lambo_cheat_reverse_tracks(void); if (lambo_cheat_reverse_tracks()) ctx->r11 = 2; }"

[[patches.hook]]
func = "func_8003CD84"
before_vram = 0x8003C774
text = "{ extern int lambo_cheat_reverse_tracks(void); if (lambo_cheat_reverse_tracks()) ctx->r25 = 2; }"

[[patches.hook]]
func = "BootLoadInitialAssets"
before_vram = 0x80001754
text = "{ extern void lambo_cheat_current_lap_timer(uint8_t*, recomp_context*); lambo_cheat_current_lap_timer(rdram, ctx); }"

[[patches.hook]]
func = "BootLoadInitialAssets"
before_vram = 0x80001558
text = "{ extern void lambo_cheat_countdown(uint8_t*, recomp_context*); lambo_cheat_countdown(rdram, ctx); }"

[[patches.hook]]
func = "BootLoadInitialAssets"
before_vram = 0x800015DC
text = "{ extern void lambo_cheat_lap_timer(uint8_t*, recomp_context*); lambo_cheat_lap_timer(rdram, ctx); }"

# Issue #4 — game-side geometry-LOD distance-test, NOT covered by RT64's
# renderer-level forceBranch (which only touches RSP G_BRANCH_Z/W).
# NOPs the bc1f +0xDC in func_80060464 that gates the per-car high-poly
# fall-through; threshold was 100.0 IEEE-754 at 0x42C80000. Identified
# via tools/scan_lod_patterns.py; verified via tools/probe_lod_patch.py
# (ROM byte 0x450000dc at rom 0x6063c matches).
[[patches.instruction]]
vram = 0x8005FA3C
func = "func_80060464"
value = 0x00000000

# Issue #2 — per-element widescreen HUD (gEXSetRectAlign). The 1P race screen of the 2D
# dispatcher func_80050860 draws three edge-anchored HUD elements back-to-back (verified
# live 2026-07-05 by probing every 2D helper's (x,y) args during a driven race):
#   jal 0x8004FF60 -> func_80056318 (runtime 0x80055718): speedometer dial at x=0xDC,
#                     which internally also draws the digital speed + gear texrects
#   jal 0x8004FF88 -> func_800583B8 (runtime 0x800577B8): RANK label+value block, x=0x118
#   jal 0x8004FFA0 -> func_80058464 (runtime 0x80057864): LAP label+values block, x=0x28
# Each jal is bracketed with a text hook that writes gEXEnable + gEXSetRectAlign
# (RIGHT/LEFT pin, then ORIGIN_NONE reset) into the game DL through its cursor global
# 0x800A39CC; natives in src/lambo_hud_widescreen.c. TIME stays centered (no tag needed
# under RT64 Expand); the minimap is polyline/viewport-drawn, not texrects — pinning it
# is a separate follow-up (rect-align cannot move it).
# Menu input and sensitivity are reconstructed in guest/menu_input.c.
[[patches.hook]]
func = "func_80050860"
before_vram = 0x8004FF60
text = "lambo_ws_pin_right(rdram);"

[[patches.hook]]
func = "func_80050860"
before_vram = 0x8004FF68
text = "lambo_ws_pin_reset(rdram);"

[[patches.hook]]
func = "func_80050860"
before_vram = 0x8004FF88
text = "lambo_ws_pin_right(rdram);"

[[patches.hook]]
func = "func_80050860"
before_vram = 0x8004FF90
text = "lambo_ws_pin_reset(rdram);"

[[patches.hook]]
func = "func_80050860"
before_vram = 0x8004FFA0
text = "lambo_ws_pin_left(rdram);"

[[patches.hook]]
func = "func_80050860"
before_vram = 0x8004FFA8
text = "lambo_ws_pin_reset(rdram);"

# The speedo NEEDLE (triangle geometry via a G_MTX chain built inside the dial drawer
# func_80056318) is handled natively inside the existing dial bracket: pin records the
# DL cursor and reset patches the needle's LOAD matrix translation (see
# src/lambo_hud_widescreen.c). No extra hooks needed.

# Issue #41 — pin the 1P minimap composite to the left edge. Three pieces:
#   dots + P1 label: texrects from the overlay func_80054FFC (jal 0x80050588 in the 1P
#     race section) — LEFT rect-align bracket, same mechanism as LAP/RANK above;
#   player arrow: two quads via pool G_MTX LOADs built inside the same overlay call —
#     the bracket reset shifts their translation in game space (same walker as the
#     needle, different delta);
#   track outline: 3D geometry drawn by the frame builder func_8004384C through the
#     race perspective projection; its placement translate(-2.05, -2.4, 0) is built by
#     the jal at 0x80043C88 — hook rewrites the x argument ($a1 float bits) in flight,
#     gated to frames where the 1P bracket ran (see lambo_ws_minimap_outline_x).
[[patches.hook]]
func = "func_80050860"
before_vram = 0x80050588
text = "lambo_ws_minimap_pin(rdram);"

[[patches.hook]]
func = "func_80050860"
before_vram = 0x80050590
text = "lambo_ws_minimap_reset(rdram);"

[[patches.hook]]
func = "func_8004384C"
before_vram = 0x80043C88
# Android Clang rejects hook declarations that cross generated labels. Keep
# each extern and call in a block; this is valid for desktop and preserves the
# same hook order in every generated build.
text = "{ extern unsigned int lambo_ws_minimap_outline_x(unsigned int); ctx->r5 = S32(lambo_ws_minimap_outline_x((uint32_t)ctx->r5)); }"

# Issue #42 — widescreen HUD for 2P split screen. func_80050860 keys on the player
# count at 0x800CE6A4 ($s0): ==2 branches to the top/bottom section (L_80050BEC).
# Verified live (probe printf + LAMBO_WARP=circuit:laps:car:2): in 2P only the top-half
# (y=0x10) and bottom-half (y=0x80) sections run; the 1P-style sections D/E never fire.
# Each half reuses the 1P RANK (x=0x10E right) / LAP (x=0x28 left) helpers and anchors.
#   top:    RANK jal 0x80050CE8, LAP jal 0x80050D00
#   bottom: RANK jal 0x80050F2C, LAP jal 0x80050F44
#
# The ordinary speed and place text is a different branch from the alternate dial.
# Each half loads one halfword (top 0x800A5FBC, bottom 0x800A6040; stride 0x84 from
# the 0x800A5EE8 records). Nonzero takes func_800717E0, which is bracketed below.
# Zero draws the speed and place as texrects and then RANK/LAP:
#   speed func_80058614 at x=0xEB, place func_80058770 at x=0x118.
#   top:    jal 0x80050CC0, jal 0x80050CD0 (reset before 0x80050CD8, not a delay slot)
#   bottom: jal 0x80050F04, jal 0x80050F14 (reset before 0x80050F1C)
# Both anchors are on the right. Leaving them unbracketed keeps the readout in the
# 4:3 column after RANK has travelled to the expanded edge. The helpers emit no
# G_MTX LOAD, so the reset's matrix walker does not move them a second time.
[[patches.hook]]
func = "func_80050860"
before_vram = 0x80050CC0
text = "lambo_ws_pin_right(rdram);"

[[patches.hook]]
func = "func_80050860"
before_vram = 0x80050CD8
text = "lambo_ws_pin_reset(rdram);"

[[patches.hook]]
func = "func_80050860"
before_vram = 0x80050F04
text = "lambo_ws_pin_right(rdram);"

[[patches.hook]]
func = "func_80050860"
before_vram = 0x80050F1C
text = "lambo_ws_pin_reset(rdram);"

[[patches.hook]]
func = "func_80050860"
before_vram = 0x80050CE8
text = "lambo_ws_pin_right(rdram);"

[[patches.hook]]
func = "func_80050860"
before_vram = 0x80050CF0
text = "lambo_ws_pin_reset(rdram);"

[[patches.hook]]
func = "func_80050860"
before_vram = 0x80050D00
text = "lambo_ws_pin_left(rdram);"

[[patches.hook]]
func = "func_80050860"
before_vram = 0x80050D08
text = "lambo_ws_pin_reset(rdram);"

[[patches.hook]]
func = "func_80050860"
before_vram = 0x80050F2C
text = "lambo_ws_pin_right(rdram);"

[[patches.hook]]
func = "func_80050860"
before_vram = 0x80050F34
text = "lambo_ws_pin_reset(rdram);"

[[patches.hook]]
func = "func_80050860"
before_vram = 0x80050F44
text = "lambo_ws_pin_left(rdram);"

[[patches.hook]]
func = "func_80050860"
before_vram = 0x80050F4C
text = "lambo_ws_pin_reset(rdram);"

# Nonzero gate (the halfwords above): the alternate-dial orchestrator func_800717E0
# (a0 = player index; not called in a 1P race) draws that half instead, on the right
# (x=0xDC). Bracket each call so its texrects and gauge matrix track the same edge.
#   top half (a0=0):    DIALORCH jal 0x80050E0C
#   bottom half (a0=1): DIALORCH jal 0x80051050
[[patches.hook]]
func = "func_80050860"
before_vram = 0x80050E0C
text = "lambo_ws_pin_right(rdram);"

[[patches.hook]]
func = "func_80050860"
before_vram = 0x80050E14
text = "lambo_ws_pin_reset(rdram);"

[[patches.hook]]
func = "func_80050860"
before_vram = 0x80051050
text = "lambo_ws_pin_right(rdram);"

[[patches.hook]]
func = "func_80050860"
before_vram = 0x80051058
text = "lambo_ws_pin_reset(rdram);"

# Issue #56 — pin the 2P split minimap. The game does not edge-pin the 2P minimap, so
# the whole composite floats inboard of the widened edge. Unlike 1P, the 2P minimap is
# drawn ENTIRELY as 2D by the overlay func_80054FFC (dots + P1 + player arrow + the
# track OUTLINE) — verified live: the outline moves with the LEFT rect-align bracket, and
# the 1P 3D outline builder (func_8004384C @ 0x80043F4C) never fires in 2P. So one LEFT
# bracket per viewport pins the whole composite together, no 3D camera translate needed.
# The overlay runs once per half (top jal 0x80050DB4, bottom jal 0x80050FF8); reset walks
# the arrow's LOAD matrix (reuses lambo_ws_minimap_reset, same as 1P).
[[patches.hook]]
func = "func_80050860"
before_vram = 0x80050DB4
text = "{ extern void lambo_ws_minimap_pin_2p(unsigned char*); lambo_ws_minimap_pin_2p(rdram); }"

[[patches.hook]]
func = "func_80050860"
before_vram = 0x80050DBC
text = "lambo_ws_minimap_reset(rdram);"

[[patches.hook]]
func = "func_80050860"
before_vram = 0x80050FF8
text = "{ extern void lambo_ws_minimap_pin_2p(unsigned char*); lambo_ws_minimap_pin_2p(rdram); }"

[[patches.hook]]
func = "func_80050860"
before_vram = 0x80051000
text = "lambo_ws_minimap_reset(rdram);"

# Issue #42 — widescreen HUD for TIME TRIAL (race mode 0; halfword 0x800CE6B4 == 0).
# In the 1P section the mode-0 branch (L_8004FFB0, beq at 0x8004FF70) skips RANK/LAP and
# draws its own texrect top HUD: PREVIOUS (left), LAPTIME (centre), RECORD + BEST LAP
# (right). Shared speedo (0x8004FF60) + minimap (0x80050588) are already pinned; only
# this top row floats. One rect-align bracket per side (all glyphs/table draws — reset's
# matrix walker finds no G_MTX LOAD).
#   left  (PREVIOUS):        draws 0x8004FFF8 .. 0x800501D8
#   right (RECORD/BEST LAP): draws 0x800501F4 .. 0x80050274
[[patches.hook]]
func = "func_80050860"
before_vram = 0x8004FFF8
text = "lambo_ws_pin_left(rdram);"

[[patches.hook]]
func = "func_80050860"
before_vram = 0x800501E0
text = "lambo_ws_pin_reset(rdram);"

[[patches.hook]]
func = "func_80050860"
before_vram = 0x800501F4
text = "lambo_ws_pin_right(rdram);"

[[patches.hook]]
func = "func_80050860"
before_vram = 0x8005027C
text = "lambo_ws_pin_reset(rdram);"

# Issue #3 — widescreen skybox coverage is coordinated by the ROM hooks below and RT64's
# explicit backdrop projection mode. The sky hooks tag each finite panorama projection with
# G_EX_ASPECT_BACKDROP; patch 0011 preserves the world's horizontal FOV while restoring
# independent vertical coverage. The native panorama replacement then supplies the extra
# columns/caps needed for wide viewports. This keeps sky motion tied to the world projection
# without relying on the removed zero-translation heuristic.

# Issue #12 — developer warp menu. Per-frame warp tick at the entry of the TOP-LEVEL
# state dispatcher func_800028D0 (runtime 0x80001CD0, argument-free, jump-table over
# states 1..0x10, runs every frame in every state; func_800030F8 was tried first but
# only runs in states 7/8 — too late for menu/attract warps). Consumes a Ctrl+Shift+1-6 /
# LAMBO_WARP request and performs the menu's own race-launch stores (cursor cluster +
# audio quiesce + state 7) before the dispatcher reads the state word; native in
# src/lambo_warp.c.
[[patches.hook]]
func = "func_800028D0"
before_vram = 0x80001CD0
# State 7 replaces menu asset memory. The main loop normally permits two queued
# graphics tasks, so defer this dispatch until its existing completion counter
# drains. Return before the stack prologue: the main loop must keep receiving
# task-done messages (blocking here would deadlock). Check after warp handling.
# Guest addresses and lifetime evidence: docs/sky-panorama.md.
# Reset runs at the same boundary and waits for old tasks before returning to
# the retail title initializer; its thread/address contract is in lambo_reset.c.
text = "{ extern int lambo_reset_tick(uint8_t*, recomp_context*); if (lambo_reset_tick(rdram, ctx)) return; extern void lambo_warp_tick(uint8_t*, recomp_context*); lambo_warp_tick(rdram, ctx); if (MEM_H(0, (gpr)(int32_t)0x800CE6ACu) == 7 && MEM_H(0, (gpr)(int32_t)0x80098270u) > 0) return; }"

# Issue #22 — developer save-state. Same top-level dispatcher (runs every frame in every
# state), one instruction past the warp hook: N64Recomp rejects two hooks on the exact same
# vram, and 0x80001CD4 is still the frame-boundary entry. Snapshots/restores rdram[0..8MiB)
# on an F7/F8 or LAMBO_STATE_LOAD request; native in src/lambo_savestate.c.
[[patches.hook]]
func = "func_800028D0"
before_vram = 0x80001CD4
text = "{ extern void lambo_savestate_tick(uint8_t*, recomp_context*); lambo_savestate_tick(rdram, ctx); }"

# Car-differences measurement campaign: per-frame vehicle-record trace (one
# instruction past the savestate hook). Gated behind LAMBO_CAR_TRACE; native in
# src/lambo_car_trace.c. It shares the frame-boundary hook with replay setup.
[[patches.hook]]
func = "func_800028D0"
before_vram = 0x80001CD8
text = "{ extern void lambo_replay_dispatch_begin(uint8_t*); extern void lambo_car_trace_tick(uint8_t*, recomp_context*); lambo_replay_dispatch_begin(rdram); lambo_car_trace_tick(rdram, ctx); extern void lambo_camera_sequence_probe(uint8_t*); lambo_camera_sequence_probe(rdram); extern void lambo_mod_frame(uint8_t*, recomp_context*); lambo_mod_frame(rdram, ctx); }"

[[patches.hook]]
func = "func_800028D0"
before_vram = 0x800024E8
text = "{ extern void lambo_replay_dispatch_end(uint8_t*); lambo_replay_dispatch_end(rdram); }"

# Mod init runs on a valid guest thread stack, after code loading and heap init.
# Pool initialization ends the previous race before recycled slots are touched.
# Timing, USA layouts and callback contracts: docs/modding.md.
[[patches.hook]]
func = "BootLoadInitialAssets"
before_vram = 0x80000564
text = "{ extern void lambo_mod_boot(uint8_t*, recomp_context*); lambo_mod_boot(rdram, ctx); }"

[[patches.hook]]
func = "func_80011710"
before_vram = 0x80010B10
text = "{ extern void lambo_mod_scene_reset(uint8_t*, recomp_context*); lambo_mod_scene_reset(rdram, ctx); }"

[[patches.hook]]
func = "BootLoadInitialAssets"
before_vram = 0x8000193C
text = "{ extern void lambo_driving_assists_tick(uint8_t*); extern void lambo_replay_input_tick(uint8_t*); lambo_driving_assists_tick(rdram); lambo_replay_input_tick(rdram); }"

# The dispatch loop's back-edge: both message queues were polled. On hardware the thread
# spins here; natively wait for the next external message instead of occupying a core.
[[patches.hook]]
func = "BootLoadInitialAssets"
before_vram = 0x80001CA4
text = "{ extern void lambo_main_loop_idle(uint8_t*); lambo_main_loop_idle(rdram); }"

# Pedal, steering and expanded-racer dispatch semantics live in guest/vehicle_update.c.

# Task-owned sunlight provenance probe. Capture art inputs before flare visibility
# culling. New task slots clear them even when a track does not call the flare.
# These hooks do not supply a physical light or change rendering; docs/rt-shadows.md.
[[patches.hook]]
func = "BootLoadInitialAssets"
before_vram = 0x8000102C
text = "{ extern void lambo_rt_probe_task_begin(uint8_t*); lambo_rt_probe_task_begin(rdram); extern void lambo_rain_frame(uint8_t*); lambo_rain_frame(rdram); }"

[[patches.hook]]
func = "func_800030F8"
before_vram = 0x80002560
text = "{ extern void lambo_rt_probe_task_begin(uint8_t*); lambo_rt_probe_task_begin(rdram); extern void lambo_rain_frame(uint8_t*); lambo_rain_frame(rdram); }"

[[patches.hook]]
func = "func_80036854"
before_vram = 0x80035C54
text = "{ extern void lambo_rt_probe_sun_art(uint8_t*); lambo_rt_probe_sun_art(rdram); extern unsigned lambo_rain_active(uint8_t*); if (lambo_rain_active(rdram)) return; }"

# Capture after each camera calculation even when the flare is not submitted
# (two-player/city views). Emitter spans are diagnostic PC/cursor provenance,
# never runtime caster/receiver admission. Layout/lifetime: docs/rt-shadows.md.
[[patches.hook]]
func = "func_80032450"
before_vram = 0x80035C40
text = "{ extern void lambo_rt_probe_sun_art(uint8_t*); lambo_rt_probe_sun_art(rdram); }"

# Rain producers use the same fenced task slots. The two road seams follow
# the store of SegmentRecord+4's road display-list pointer, before the wall
# list; t2/t8 still hold the segment record. Camera seams precede native HUD.
# Source witnesses and failure behavior: docs/rain.md.
# Emit with the translucent car overlay (flag 4). BF44-BF58 resolve its parent body.
[[patches.hook]]
func = "func_8000A6C0"
before_vram = 0x8000E310
text = "{ extern void lambo_rain_spray(uint8_t*, unsigned); if (MEM_H(0, (int32_t)0x80098830) & 4) lambo_rain_spray(rdram, (uint16_t)MEM_H(0, (int32_t)0x800986E8)); }"

[[patches.hook]]
func = "func_8000A6C0"
before_vram = 0x8000CF2C
text = "{ extern void lambo_rain_road(uint8_t*, uint32_t); lambo_rain_road(rdram, (uint32_t)ctx->r10); }"

[[patches.hook]]
func = "func_8000A6C0"
before_vram = 0x8000D7C0
text = "{ extern void lambo_rain_road(uint8_t*, uint32_t); lambo_rain_road(rdram, (uint32_t)ctx->r24); }"

[[patches.hook]]
func = "func_800030F8"
before_vram = 0x80005114
text = "{ extern void lambo_rain_camera(uint8_t*); lambo_rain_camera(rdram); }"

[[patches.hook]]
func = "func_800030F8"
before_vram = 0x800053F4
text = "{ extern void lambo_rain_camera(uint8_t*); lambo_rain_camera(rdram); }"

# Apply HUD/fog policy, then copy native records before osSendMesg publishes the completed task.
# At 0x80005728, t5 holds the scheduler message; OSTask begins at t5 + 0x10.
# Producer-only writes and F3DEX identity/layout evidence: docs/HUD.md. The task
# reuse fence does not protect mutable object/segment globals from later frames.
[[patches.hook]]
func = "func_80006018"
before_vram = 0x80005728
text = "{ extern void lambo_graphics_task_prepare(uint8_t*, unsigned int); lambo_graphics_task_prepare(rdram, (unsigned int)ctx->r13 + 0x10u); extern void lambo_rt_probe_task_publish(uint8_t*); lambo_rt_probe_task_publish(rdram); }"

[[patches.hook]]
func = "func_8000A6C0"
before_vram = 0x80009AC0
text = "{ extern void lambo_rt_probe_emitter_begin(uint8_t*, unsigned int); lambo_rt_probe_emitter_begin(rdram, 0x80009AC0u); }"

[[patches.hook]]
func = "func_8000A6C0"
before_vram = 0x8000E440
text = "{ extern void lambo_rt_probe_emitter_end(uint8_t*, unsigned int); lambo_rt_probe_emitter_end(rdram, 0x80009AC0u); }"

[[patches.hook]]
func = "func_800102D8"
before_vram = 0x8000F6D8
text = "{ extern void lambo_rt_probe_emitter_begin(uint8_t*, unsigned int); lambo_rt_probe_emitter_begin(rdram, 0x8000F6D8u); }"

[[patches.hook]]
func = "func_800102D8"
before_vram = 0x800102C4
text = "{ extern void lambo_rt_probe_emitter_end(uint8_t*, unsigned int); lambo_rt_probe_emitter_end(rdram, 0x8000F6D8u); }"

[[patches.hook]]
func = "func_800165FC"
before_vram = 0x800159FC
text = "{ extern void lambo_rt_probe_emitter_begin(uint8_t*, unsigned int); lambo_rt_probe_emitter_begin(rdram, 0x800159FCu); }"

[[patches.hook]]
func = "func_800165FC"
before_vram = 0x800164B4
text = "{ extern void lambo_rt_probe_emitter_end(uint8_t*, unsigned int); lambo_rt_probe_emitter_end(rdram, 0x800159FCu); }"

[[patches.hook]]
func = "func_8000F068"
before_vram = 0x8000E468
text = "{ extern void lambo_rt_probe_emitter_begin(uint8_t*, unsigned int); lambo_rt_probe_emitter_begin(rdram, 0x8000E468u); }"

[[patches.hook]]
func = "func_8000F068"
before_vram = 0x8000F6C4
text = "{ extern void lambo_rt_probe_emitter_end(uint8_t*, unsigned int); lambo_rt_probe_emitter_end(rdram, 0x8000E468u); }"

# Issue #40 — widescreen lens flare. The sun flare emitter func_80036854 draws a chain of
# 10 translucent "ghost" texrects. Under ar_option Expand RT64 squishes each small untagged
# texrect into the central 4:3 band (invRatioScale = 1/aspectRatioScale) and collapses its
# scissor the same way, so the flare is cropped instead of tracking the FOV-widened sun.
# Bracket the ghost loop with gEXSetRectAspect(STRETCH) -> invRatioScale = 1.0, which keeps
# the offset-from-centre in game pixels (matching the widened 3D sun) and widens the scissor
# to the full frame. 0x800361BC is just before the loop (after the flare's setup commands);
# 0x80036A60 is just past the loop back-edge (0x80036A58). Natives in
# src/lambo_flare_widescreen.c; no-op at 4:3. See docs/HUD.md.
[[patches.hook]]
func = "func_80036854"
before_vram = 0x800361BC
text = "lambo_flare_ws_aspect_stretch(rdram);"

[[patches.hook]]
func = "func_80036854"
before_vram = 0x80036A60
text = "lambo_flare_ws_aspect_reset(rdram);"

# Issue #42 follow-up — widescreen 3P/4P split screen. The race renderer func_800030F8
# sets up each player's 3D view as a 2x2 quadrant viewport (six perspective viewports per
# frame: four half-width quadrants + full-width sky/minimap). Each quadrant covers only half
# the framebuffer width, so under ar_option Expand RT64 squeezes it to the 4:3 centre and the
# composite is pillarboxed (dark side bars). Setting gEXSetViewportAlign(G_EX_ORIGIN_WIDE)
# makes RT64 render a tagged quadrant wide -- filling its output quarter with a Hor+-widened
# FOV (patches/0009); it is a no-op on the already-full-width viewports. The origin is sticky
# global RSP state, so WIDE is set once before the scene's DL calls (0x800044DC, the cursor
# alloc for the first gSPDisplayList of the tail) and reset at the entry of the 2D HUD
# dispatcher func_80050860 (0x8004FC60) -- which func_800030F8 calls after emitting the whole
# 3D scene -- so it spans every quadrant viewport but never reaches the HUD's 2D/ortho draws.
# The natives self-gate on the player count (0x800CE6A4 >= 3): 1P (full screen) and 2P
# (top/bottom, already full width) never set WIDE. Natives in src/lambo_hud_widescreen.c;
# no-op at 4:3. See docs/HUD.md.
[[patches.hook]]
func = "func_800030F8"
before_vram = 0x800044DC
text = "lambo_ws_split_wide_begin(rdram);"

[[patches.hook]]
func = "func_80050860"
before_vram = 0x8004FC60
text = "lambo_ws_split_wide_end(rdram);"

# Issue #84 — 3P/4P split screen skips the sky panorama (the horizon band above the fog is
# the frame-clear fill colour, authored = the near-black variant-2 fog colour). The frame
# dispatcher func_800030F8 selects environment variant 2 for players >= 3 and guards the
# per-viewport sky-emitter call (jal 0x8000F6D8 at 0x80004E9C) with `slti $at, players, 0x3`
# (0x80004E90) + `beq $at, $zero` (0x80004E94). Routing $at through the native lets the
# game's own emitter run for 3P/4P exactly as it does for 1P/2P (it builds its matrices from
# the per-viewport camera angles at 0x800A2EC0/0x800A2EE8, so it is viewport-correct).
# Native in src/lambo_sky_widescreen.cpp; graphics.json key "widescreen_sky_match".
[[patches.hook]]
func = "func_800030F8"
before_vram = 0x80004E94
text = "{ extern uint32_t lambo_sky_match_1p_guard(uint8_t*, uint32_t); ctx->r1 = lambo_sky_match_1p_guard(rdram, (uint32_t)ctx->r1); }"

# Both calls assemble the finite sky panorama with a rotation-only view and the
# current race projection. Tag the projection load as well as the emitted draw
# so RT64 allocates a backdrop-only transform; tagging after the load would also
# modify later world/HUD draws that reuse its transform index. The first load has
# two mutually-exclusive branches. The first end hook sits on the sky guard's
# merge label, so the native ignores an unmatched end.
[[patches.hook]]
func = "func_800030F8"
before_vram = 0x80004DEC
text = "{ extern void lambo_sky_backdrop_begin(uint8_t*); lambo_sky_backdrop_begin(rdram); }"

[[patches.hook]]
func = "func_800030F8"
before_vram = 0x80004E34
text = "{ extern void lambo_sky_backdrop_begin(uint8_t*); lambo_sky_backdrop_begin(rdram); }"

[[patches.hook]]
func = "func_800030F8"
before_vram = 0x80004EA4
text = "{ extern void lambo_sky_backdrop_end(uint8_t*); lambo_sky_backdrop_end(rdram); }"

[[patches.hook]]
func = "func_800030F8"
before_vram = 0x800052C0
text = "{ extern void lambo_sky_backdrop_begin(uint8_t*); lambo_sky_backdrop_begin(rdram); }"

[[patches.hook]]
func = "func_800030F8"
before_vram = 0x80005308
text = "{ extern void lambo_sky_backdrop_end(uint8_t*); lambo_sky_backdrop_end(rdram); }"

# Remember the tile commands after the sky matrices and material setup. The
# native replacement commits only after validating/building its entire list.
[[patches.hook]]
func = "func_800102D8"
before_vram = 0x8000F9AC
text = "{ extern void lambo_sky_panorama_start(uint8_t*); lambo_sky_panorama_start(rdram); }"

# Replace the flat strip with an angular panorama before its state cleanup.
[[patches.hook]]
func = "func_800102D8"
before_vram = 0x8001025C
text = "{ extern void lambo_sky_extend_panorama(uint8_t*); lambo_sky_extend_panorama(rdram); }"

# Track Lab v0 -- apply a guarded, same-size PVS correction after the stock track
# loader has populated the active context. Companion disassembly labels this point
# 0x80006C94; the whole-ROM recomp uses runtime addresses (splat - 0xC00), hence
# 0x80006094 here. The preceding runtime instruction at 0x80006090 stores the newly
# loaded 0x80251800 context in D_80098238. Applying here keeps the stock downstream
# initialization authoritative and never replaces geometry, navigation, or collision.
# Then discard rain geometry cached from the previous track; docs/rain.md.
[[patches.hook]]
func = "boot_pad_apply_calibration"
before_vram = 0x80006094
text = "{ extern void lambo_track_patch_on_track_loaded(uint8_t*); lambo_track_patch_on_track_loaded(rdram); extern void lambo_wdc_on_track_loaded(uint8_t*); lambo_wdc_on_track_loaded(rdram); extern void lambo_rain_invalidate(void); lambo_rain_invalidate(); }"

# The optional WDC carousel wraps the original arrow callbacks and map draw.
# Standalone authoring packages may still replace these three entry hooks.
[[patches.hook]]
func = "func_8003E998"
before_vram = 0x8003dd98
text = "{ extern void lambo_wdc_scroll(uint8_t*, int); lambo_wdc_scroll(rdram, -1); }"

[[patches.hook]]
func = "func_8003EA34"
before_vram = 0x8003de34
text = "{ extern void lambo_wdc_scroll(uint8_t*, int); lambo_wdc_scroll(rdram, 1); }"

[[patches.hook]]
func = "func_80044E2C"
before_vram = 0x8004422c
text = "{ extern void lambo_wdc_draw_name(uint8_t*, recomp_context*); lambo_wdc_draw_name(rdram, ctx); }"

# Keep the road around the camera visible as it crosses a WDC row boundary.
[[patches.hook]]
func = "func_8000A6C0"
before_vram = 0x8000D6B0
text = "{ extern int lambo_wdc_near_row(uint8_t*); if (!ctx->r10) ctx->r10 = lambo_wdc_near_row(rdram); }"

# Extend signed segment translations for full-size WDC courses. The two retail
# render-matrix loads still use the signed low part. The WDC scene list supplies
# their residual; CPU visibility and contact queries need the complete origin.
# Apply the per-course minimap scale after each original double-constant load.
[[patches.hook]]
func = "func_8000A6C0"
before_vram = 0x8000D25C
text = "{ extern int32_t lambo_wdc_row_residual(uint8_t*, uint32_t, unsigned); ctx->r15 = ADD32(ctx->r15, lambo_wdc_row_residual(rdram, ctx->r11, 0)); }"

[[patches.hook]]
func = "func_8000A6C0"
before_vram = 0x8000D29C
text = "{ extern int32_t lambo_wdc_row_residual(uint8_t*, uint32_t, unsigned); ctx->r12 = ADD32(ctx->r12, lambo_wdc_row_residual(rdram, ctx->r13, 1)); }"

[[patches.hook]]
func = "func_8000A6C0"
before_vram = 0x8000D430
text = "{ extern int32_t lambo_wdc_row_residual(uint8_t*, uint32_t, unsigned); ctx->r10 = ADD32(ctx->r10, lambo_wdc_row_residual(rdram, ctx->r12, 0)); }"

[[patches.hook]]
func = "func_8000A6C0"
before_vram = 0x8000D48C
text = "{ extern int32_t lambo_wdc_row_residual(uint8_t*, uint32_t, unsigned); ctx->r10 = ADD32(ctx->r10, lambo_wdc_row_residual(rdram, ctx->r12, 1)); }"

[[patches.hook]]
func = "func_80010ED4"
before_vram = 0x80010778
text = "{ extern int32_t lambo_wdc_row_residual(uint8_t*, uint32_t, unsigned); ctx->r25 = ADD32(ctx->r25, lambo_wdc_row_residual(rdram, ctx->r24, 0)); }"

[[patches.hook]]
func = "func_80010ED4"
before_vram = 0x800107DC
text = "{ extern int32_t lambo_wdc_row_residual(uint8_t*, uint32_t, unsigned); ctx->r13 = ADD32(ctx->r13, lambo_wdc_row_residual(rdram, ctx->r14, 1)); }"

[[patches.hook]]
func = "func_80014100"
before_vram = 0x800135AC
text = "{ extern int32_t lambo_wdc_row_residual(uint8_t*, uint32_t, unsigned); ctx->r8 = ADD32(ctx->r8, lambo_wdc_row_residual(rdram, ctx->r25, 0)); }"

[[patches.hook]]
func = "func_80014100"
before_vram = 0x800135E4
text = "{ extern int32_t lambo_wdc_row_residual(uint8_t*, uint32_t, unsigned); ctx->r13 = ADD32(ctx->r13, lambo_wdc_row_residual(rdram, ctx->r12, 1)); }"

[[patches.hook]]
func = "func_80014390"
before_vram = 0x80013868
text = "{ extern int32_t lambo_wdc_row_residual(uint8_t*, uint32_t, unsigned); ctx->r10 = ADD32(ctx->r10, lambo_wdc_row_residual(rdram, ctx->r9, 0)); }"

[[patches.hook]]
func = "func_80014390"
before_vram = 0x800138A4
text = "{ extern int32_t lambo_wdc_row_residual(uint8_t*, uint32_t, unsigned); ctx->r15 = ADD32(ctx->r15, lambo_wdc_row_residual(rdram, ctx->r14, 1)); }"

[[patches.hook]]
func = "func_80014390"
before_vram = 0x80013D78
text = "{ extern int32_t lambo_wdc_row_residual(uint8_t*, uint32_t, unsigned); ctx->r9 = ADD32(ctx->r9, lambo_wdc_row_residual(rdram, ctx->r10, 0)); }"

[[patches.hook]]
func = "func_80014390"
before_vram = 0x80013DB0
text = "{ extern int32_t lambo_wdc_row_residual(uint8_t*, uint32_t, unsigned); ctx->r15 = ADD32(ctx->r15, lambo_wdc_row_residual(rdram, ctx->r14, 1)); }"

[[patches.hook]]
func = "func_80054FFC"
before_vram = 0x800551C8
text = "{ extern double lambo_wdc_map_factor(uint8_t*); ctx->f8.d *= lambo_wdc_map_factor(rdram); }"

[[patches.hook]]
func = "func_80054FFC"
before_vram = 0x8005520C
text = "{ extern double lambo_wdc_map_factor(uint8_t*); ctx->f10.d *= lambo_wdc_map_factor(rdram); }"

[[patches.hook]]
func = "func_8005A7B0"
before_vram = 0x80059C70
text = "{ extern int32_t lambo_wdc_row_residual(uint8_t*, uint32_t, unsigned); ctx->r8 = ADD32(ctx->r8, lambo_wdc_row_residual(rdram, ctx->r25, 0)); }"

[[patches.hook]]
func = "func_8005A7B0"
before_vram = 0x80059CAC
text = "{ extern int32_t lambo_wdc_row_residual(uint8_t*, uint32_t, unsigned); ctx->r13 = ADD32(ctx->r13, lambo_wdc_row_residual(rdram, ctx->r12, 1)); }"

[[patches.hook]]
func = "func_8005A7B0"
before_vram = 0x8005A014
text = "{ extern int32_t lambo_wdc_row_residual(uint8_t*, uint32_t, unsigned); ctx->r11 = ADD32(ctx->r11, lambo_wdc_row_residual(rdram, ctx->r9, 0)); }"

[[patches.hook]]
func = "func_8005A7B0"
before_vram = 0x8005A04C
text = "{ extern int32_t lambo_wdc_row_residual(uint8_t*, uint32_t, unsigned); ctx->r24 = ADD32(ctx->r24, lambo_wdc_row_residual(rdram, ctx->r14, 1)); }"

# Issues #87/#91 -- no_lod: emit the per-segment scenery layer in 2P-4P like 1P. The scene
# builder func_8000A6C0 draws each track segment as up to three sub-DLs from the 64-byte
# segment record (+0x4 road, +0x8 walls, +0xC far scenery) but gates the scenery emit on
# `slti $at, players, 0x2` + `beq $at, $zero`: 0x8000CFA0/0x8000CFA4 in the segment loop
# (which also checks record+0xC != 0 first) and 0x8000D834/0x8000D838 for the camera's own
# segment. Routing $at through the native makes every mode take the branch the way 1P does;
# the scenery DLs are streamed in all modes (verified from a 3P save state), only the emit
# was skipped. Native in src/lambo_no_lod.cpp; graphics.json key "no_lod".
[[patches.hook]]
func = "func_8000A6C0"
before_vram = 0x8000CFA4
text = "{ extern uint32_t lambo_no_lod_scenery_guard(uint8_t*, uint32_t); ctx->r1 = lambo_no_lod_scenery_guard(rdram, (uint32_t)ctx->r1); }"

[[patches.hook]]
func = "func_8000A6C0"
before_vram = 0x8000D838
text = "{ extern uint32_t lambo_no_lod_scenery_guard(uint8_t*, uint32_t); ctx->r1 = lambo_no_lod_scenery_guard(rdram, (uint32_t)ctx->r1); }"

# no_lod follow-up -- distance pop-in inside a mode (worst on the city circuits). The same
# scene builder walks the camera segment's 10-slot visibility list (table ptr 0x800CE678,
# fixed 20-byte rows with negative holes) and culls each entry against a per-circuit, per-player-count
# radius from a float[6][5] table at 0x80088FD0 (coarse test 0x8000D370 with a 0.886
# forward-cone; fine 16-sub-point half-plane test 0x8000D568; circuit index 0x800CE794,
# players 0x800CE6A4). The radii are N64 fill-rate budgets -- circuits 5/6 are authored at
# 35000 vs 55000 for circuit 1 -- so whole city blocks pop in at the radius edge. The hook
# sits on the world-draw path (0x8000CD3C, after the 0x200 state gate, before the first
# table read) and rewrites the radii when no_lod() to authored * draw_distance config
# (0 = unlimited 1e9): per frame, not once at load, because a savestate restore brings
# the ROM values back. The same hook also rewrites the forward-cone cosine doubles at
# 0x8008D8C0/C8 (authored 0.886, the constants' only readers are this builder's cull
# tests) so the view cone tracks camera_fov_add -- without that, a widened projection
# renders past the authored cone and peripheral segments pop in as they cross it.
# Half-plane tests stay untouched, so nothing is synthesised --
# the game just stops hiding segments it already streamed. Native in src/lambo_no_lod.cpp.
[[patches.hook]]
func = "func_8000A6C0"
before_vram = 0x8000CD3C
text = "{ extern void lambo_no_lod_draw_distance(uint8_t*); lambo_no_lod_draw_distance(rdram); }"

# no_lod full-track walk -- the remaining pop-in axis after the radius lift. The builder
# only draws segments listed in the camera segment's authored PVS row (10 fixed slots
# with -1 holes, NOT -1 terminated: the loop always runs its cap and skips negatives),
# and the city circuits' rows are trimmed for N64 fill rate -- on circuit 5 the row can
# omit a parallel street 1k units away, which pops in on the next segment boundary. All
# segment sub-DLs stay resident for the whole race, so the fix is to widen the walk:
# override the fetched row entry (after the lh at 0x8000D058) with a native synthesized
# all-segments row (authored entries first, camera segment excluded) and stretch the
# 10-iteration cap (slti at 0x8000D904) to its length. The per-frame drawn-segment list
# at 0x800B6758 holds 21 slots (0x800B6782 is the next global), so both list-index
# computations are clamped to slot 20 -- excess appends collapse there and the -1
# terminator lands on top, keeping the stock-shaped prefix for the list's consumers.
# The per-entry forward-cone tests still run untouched. Native in src/lambo_no_lod.cpp.
[[patches.hook]]
func = "func_8000A6C0"
before_vram = 0x8000D05C
text = "{ extern uint32_t lambo_no_lod_pvs_entry(uint8_t*, uint32_t, uint32_t); ctx->r11 = (gpr)(int32_t)lambo_no_lod_pvs_entry(rdram, (uint32_t)ctx->r11, (uint32_t)ctx->r12); }"

[[patches.hook]]
func = "func_8000A6C0"
before_vram = 0x8000D908
text = "{ extern uint32_t lambo_no_lod_pvs_more(uint8_t*, uint32_t, uint32_t); ctx->r1 = lambo_no_lod_pvs_more(rdram, (uint32_t)ctx->r1, (uint32_t)ctx->r12); }"

[[patches.hook]]
func = "func_8000A6C0"
before_vram = 0x8000D8D0
text = "{ extern uint32_t lambo_no_lod_seg_list_clamp(uint8_t*, uint32_t); ctx->r25 = lambo_no_lod_seg_list_clamp(rdram, (uint32_t)ctx->r25); }"

[[patches.hook]]
func = "func_8000A6C0"
before_vram = 0x8000D920
text = "{ extern uint32_t lambo_no_lod_seg_list_clamp(uint8_t*, uint32_t); ctx->r25 = lambo_no_lod_seg_list_clamp(rdram, (uint32_t)ctx->r25); }"

# Stable scene-record identity survives culling/reordering in race and Viewer.
# The linked-list iteration enters at 0x80009AF8 and all exits converge at
# 0x8000E400 before reading record+6 into the next slot. sp+0x1B2 is that slot.
[[patches.hook]]
func = "func_8000A6C0"
before_vram = 0x80009AF8
text = "{ extern void lambo_interpolation_object_begin(uint8_t*, uint32_t); lambo_interpolation_object_begin(rdram, (uint16_t)MEM_H(0x1B2, ctx->r29)); }"

[[patches.hook]]
func = "func_8000A6C0"
before_vram = 0x8000E400
text = "{ extern void lambo_interpolation_object_end(uint8_t*); lambo_interpolation_object_end(rdram); }"

# Issue #165 -- no_lod car-model detail (the last distance axis). The scene
# builder also draws the cars and keeps a per-car scaled camera distance as a
# halfword at 0x80098720 (sqrt at 0x8000C0A4, trunc + store at 0x8000C0AC/
# 0x8000C0BC, 3P/4P x1.5 re-store at 0x8000C104). Every car-model choice reads
# that one halfword: an 8-entry threshold ladder over the car-type struct
# picks models[level] (0x8000C17C-0x8000C25C; structs are runtime asset data
# like 0x8018F0C0 whose tail entries are the simplified far meshes), a second
# overlay pass repeats the ladder at 0x8000E210-0x8000E2C4, and a >=150 check
# gates the far path (0x8000C2C4) -- this is the mechanism behind car models
# visibly swapping with distance. Hooked after both stores (0x8000C108, before
# any reader): zeroing the halfword under no_lod() makes every consumer take
# its closest/most-detailed branch. Per frame by construction; with no_lod()
# off the native leaves RDRAM untouched. Native in src/lambo_no_lod.cpp.
[[patches.hook]]
func = "func_8000A6C0"
before_vram = 0x8000C108
text = "{ extern void lambo_no_lod_car_detail(uint8_t*); lambo_no_lod_car_detail(rdram); }"

# Issue #78 — 3P/4P per-quadrant HUD text pinning. The quad section (L_800517A8) draws
# each player's RANK (x=0x20/0x110), speed readout (x=0x14-0x46 / 0xEB-0x11D), lap-notify
# glyph (x=0x19/0x118) and the inline per-player tag texrects in the outer columns, plus
# quadrant-centred message glyphs (x=0x50/0xF0) and the 3P map panel (centred 240,180).
# Control flow merges at branch labels and hook text at a label runs on every incoming
# path, so instead of per-element scissor pin/reset pairs (unbalanceable across the
# 4P-only branches) one full-width scissor spans the section (begin at 0x800517D0, popped
# flag-guarded at the shared exit L_80052C00) and the hooks in between only switch the
# sticky rect-align state: LEFT for the left column, RIGHT for the right, 25%/75%
# fractional origins for quadrant-centred elements, NONE for centre-anchored ones (LAP
# row at x=0x60/0xB4 and the 4P map overlay at screen centre are correct untagged).
# Natives in src/lambo_hud_widescreen.c; no-op at 4:3. See docs/HUD.md.

# RANK corners: Q1 left, Q2 right, Q3 left, Q4 (4P-only body) right; NONE at the merge
# label 0x80051898 before the untagged static DL 0x80166FF0.
[[patches.hook]]
func = "func_80050860"
before_vram = 0x800517D0
text = "lambo_ws_quad_text_begin(rdram);"

[[patches.hook]]
func = "func_80050860"
before_vram = 0x80051804
text = "lambo_ws_quad_right(rdram);"

[[patches.hook]]
func = "func_80050860"
before_vram = 0x80051838
text = "lambo_ws_quad_left(rdram);"

[[patches.hook]]
func = "func_80050860"
before_vram = 0x80051880
text = "lambo_ws_quad_right(rdram);"

[[patches.hook]]
func = "func_80050860"
before_vram = 0x80051898
text = "lambo_ws_quad_none(rdram);"

# Speed readouts, mph branch (unit flag 0x800CE802 != 0): P1 left, P2 right, P3 left,
# P4 (4P body) right; NONE at the branch's exit label 0x80051B30.
[[patches.hook]]
func = "func_80050860"
before_vram = 0x80051938
text = "lambo_ws_quad_left(rdram);"

[[patches.hook]]
func = "func_80050860"
before_vram = 0x800519C8
text = "lambo_ws_quad_right(rdram);"

[[patches.hook]]
func = "func_80050860"
before_vram = 0x80051A58
text = "lambo_ws_quad_left(rdram);"

[[patches.hook]]
func = "func_80050860"
before_vram = 0x80051AFC
text = "lambo_ws_quad_right(rdram);"

[[patches.hook]]
func = "func_80050860"
before_vram = 0x80051B30
text = "lambo_ws_quad_none(rdram);"

# Speed readouts, km/h branch (unit flag == 0), same shape; the exit label 0x80051CFC is
# also branch A's landing point, where align-NONE is an idempotent repeat.
[[patches.hook]]
func = "func_80050860"
before_vram = 0x80051B70
text = "lambo_ws_quad_left(rdram);"

[[patches.hook]]
func = "func_80050860"
before_vram = 0x80051BDC
text = "lambo_ws_quad_right(rdram);"

[[patches.hook]]
func = "func_80050860"
before_vram = 0x80051C48
text = "lambo_ws_quad_left(rdram);"

[[patches.hook]]
func = "func_80050860"
before_vram = 0x80051CC8
text = "lambo_ws_quad_right(rdram);"

[[patches.hook]]
func = "func_80050860"
before_vram = 0x80051CFC
text = "lambo_ws_quad_none(rdram);"

# Lap-notify glyphs (drawn after the centre-anchored LAP row): P1 left (label 0x80051DB4,
# both format paths converge before the draw), P2 right, P3 left, P4 right (labels inside
# the 4P-only body); NONE before the 4P LAP draw (x=0xB4, centre-anchored) and at the
# all-paths merge label 0x80051F90.
[[patches.hook]]
func = "func_80050860"
before_vram = 0x80051DB4
text = "lambo_ws_quad_left(rdram);"

[[patches.hook]]
func = "func_80050860"
before_vram = 0x80051E3C
text = "lambo_ws_quad_right(rdram);"

[[patches.hook]]
func = "func_80050860"
before_vram = 0x80051EC4
text = "lambo_ws_quad_left(rdram);"

[[patches.hook]]
func = "func_80050860"
before_vram = 0x80051F60
text = "lambo_ws_quad_right(rdram);"

[[patches.hook]]
func = "func_80050860"
before_vram = 0x80051F78
text = "lambo_ws_quad_none(rdram);"

[[patches.hook]]
func = "func_80050860"
before_vram = 0x80051F90
text = "lambo_ws_quad_left(rdram);"

# Inline per-player tag texrects (two per quadrant, outer columns, one shared texture
# loaded after 0x80051F90): the four blocks are bounded by labels — Q1 left from
# 0x80051F90 above, Q2 right at 0x8005245C, Q3 left at 0x80052648, Q4 right at
# 0x80052834, NONE at the merge 0x80052A34.
[[patches.hook]]
func = "func_80050860"
before_vram = 0x8005245C
text = "lambo_ws_quad_right(rdram);"

[[patches.hook]]
func = "func_80050860"
before_vram = 0x80052648
text = "lambo_ws_quad_left(rdram);"

[[patches.hook]]
func = "func_80050860"
before_vram = 0x80052834
text = "lambo_ws_quad_right(rdram);"

[[patches.hook]]
func = "func_80050860"
before_vram = 0x80052A34
text = "lambo_ws_quad_none(rdram);"

# Quadrant-centred message glyphs (x=0x50 left quadrants, 0xF0 right): pin to the 25%/75%
# fractional origins inside each conditional body, NONE at each merge label.
[[patches.hook]]
func = "func_80050860"
before_vram = 0x80052A80
text = "lambo_ws_quad_quarter_left(rdram);"

[[patches.hook]]
func = "func_80050860"
before_vram = 0x80052AA8
text = "lambo_ws_quad_none(rdram);"

[[patches.hook]]
func = "func_80050860"
before_vram = 0x80052AC0
text = "lambo_ws_quad_quarter_right(rdram);"

[[patches.hook]]
func = "func_80050860"
before_vram = 0x80052AE8
text = "lambo_ws_quad_none(rdram);"

[[patches.hook]]
func = "func_80050860"
before_vram = 0x80052B00
text = "lambo_ws_quad_quarter_left(rdram);"

[[patches.hook]]
func = "func_80050860"
before_vram = 0x80052B28
text = "lambo_ws_quad_none(rdram);"

[[patches.hook]]
func = "func_80050860"
before_vram = 0x80052B54
text = "lambo_ws_quad_quarter_right(rdram);"

[[patches.hook]]
func = "func_80050860"
before_vram = 0x80052B7C
text = "lambo_ws_quad_none(rdram);"

# 3P map panel: the overlay call at 0x80052BB4 (3P-only body) pins to the 75% origin; the
# reset also game-space-shifts any arrow LOAD matrices the overlay emitted (half an edge
# pin's travel, rightward). The 4P overlay call (0x80052BE8) is screen-centred = untagged.
[[patches.hook]]
func = "func_80050860"
before_vram = 0x80052B90
text = "lambo_ws_quad_panel_pin(rdram);"

[[patches.hook]]
func = "func_80050860"
before_vram = 0x80052BBC
text = "lambo_ws_quad_panel_reset(rdram);"

# Common exit for every dispatcher path (1P/2P jump here too): pop the section scissor,
# flag-guarded so non-quad paths are a no-op.
[[patches.hook]]
func = "func_80050860"
before_vram = 0x80052C00
text = "lambo_ws_quad_text_end(rdram);"

# 3P map-panel background: func_800030F8's tail emits the static sub-DL 0x8011F1C0
# (black fillrect over the unused 4th quadrant) at 0x800051D4-0x80005204. Stretch it
# from the output centre to the right edge (mixed-origin align + wide scissor); the
# reset sits on the merge label 0x80005208, hence flag-guarded.
[[patches.hook]]
func = "func_800030F8"
before_vram = 0x800051D4
text = "lambo_ws_quad_panel_bg_stretch(rdram);"

[[patches.hook]]
func = "func_800030F8"
before_vram = 0x80005208
text = "lambo_ws_quad_panel_bg_reset(rdram);"

# Sense of speed -- opt-in chase-camera + FOV knobs (graphics.json keys
# "camera_distance_scale" / "camera_height" / "camera_fov_add"; defaults are exactly
# the ROM's values, so stock presentation is unchanged unless configured). Natives in
# src/lambo_camera.cpp return IEEE float bits; hooks overwrite the register holding an
# authored value just before its consuming instruction.
#
# The LIVE race camera is func_80032450's L_800324C8 path (verified live: the classic
# chase math at L_800320xx and the view-matrix builder at 0x800323CC never run in a
# warped race -- a LAMBO_CAM_TRACE probe there never fires):
#   eye.x/z = car + viewdir * (per-player s16 distance, e.g. 900)
#             -- distance consumer mul.s at 0x80032708 -> scale site R
#   eye.y   = track-anchor table entry + 300.0
#             -- height adder add.s at 0x80032780 -> height site 1
# DISTANCE is therefore a SCALE knob: every site that multiplies an authored camera
# distance into an eye offset rescales it in place (ctx->fX already holds the authored
# value when the hook runs). Sites:
#   R   0x80032708 mul.s f8 = dist * dirX     (the live race path)
#   1-3 0x800320E4/0x80032124/0x800321F8      (func_80032450 chase paths; dormant in
#                                              races but kept consistent for any mode
#                                              that wakes them)
#   4   0x80031E80 c.lt.s follow-dist compare (mode-transition key; scaled to match)
#   5/6 boot_pad_apply_calibration 0x80007CF4/0x80007D4C (demo/attract camera,
#                                              absolute eye = car - dir*900)
[[patches.hook]]
func = "func_80032450"
before_vram = 0x80032708
text = "{ extern unsigned int lambo_camera_scale_bits(unsigned int, uint8_t*); ctx->f6.u32l = lambo_camera_scale_bits((uint32_t)ctx->f6.u32l, rdram); }"

[[patches.hook]]
func = "func_80032450"
before_vram = 0x800320E4
text = "{ extern unsigned int lambo_camera_scale_bits(unsigned int, uint8_t*); ctx->f6.u32l = lambo_camera_scale_bits((uint32_t)ctx->f6.u32l, rdram); }"

[[patches.hook]]
func = "func_80032450"
before_vram = 0x80032124
text = "{ extern unsigned int lambo_camera_scale_bits(unsigned int, uint8_t*); ctx->f16.u32l = lambo_camera_scale_bits((uint32_t)ctx->f16.u32l, rdram); }"

[[patches.hook]]
func = "func_80032450"
before_vram = 0x800321F8
text = "{ extern unsigned int lambo_camera_scale_bits(unsigned int, uint8_t*); ctx->f18.u32l = lambo_camera_scale_bits((uint32_t)ctx->f18.u32l, rdram); }"

[[patches.hook]]
func = "func_80032450"
before_vram = 0x80031E80
text = "{ extern unsigned int lambo_camera_scale_bits(unsigned int, uint8_t*); ctx->f6.u32l = lambo_camera_scale_bits((uint32_t)ctx->f6.u32l, rdram); }"

[[patches.hook]]
func = "boot_pad_apply_calibration"
before_vram = 0x80007CF4
text = "{ extern unsigned int lambo_camera_scale_bits(unsigned int, uint8_t*); ctx->f18.u32l = lambo_camera_scale_bits((uint32_t)ctx->f18.u32l, rdram); }"

[[patches.hook]]
func = "boot_pad_apply_calibration"
before_vram = 0x80007D4C
text = "{ extern unsigned int lambo_camera_scale_bits(unsigned int, uint8_t*); ctx->f4.u32l = lambo_camera_scale_bits((uint32_t)ctx->f4.u32l, rdram); }"

# Race-camera HEIGHT: replaces the authored +300 constant (mtc1 $at,$f6 at
# 0x80032774) right before its add.s consumer.
# Sense of speed -- opt-in chase-camera + FOV knobs (graphics.json keys
# "camera_distance_scale" / "camera_height_scale" / "camera_fov_add"; defaults are
# exactly the ROM's behaviour, so stock presentation is unchanged unless configured).
# Natives in src/lambo_camera.cpp rescale an authored value in place just before its
# consuming instruction.
#
# The LIVE race camera is func_80032450's gate==0 body (verified empirically with
# first-arrival route tracing; the flag!=0 table path and the legacy chase math never
# run during gameplay):
#   eye.x   = carX - dirX * dist   -- dist consumer mul.s at 0x80033E5C
#   eye.z   = carZ - dirZ * dist   -- dist consumer mul.s at 0x80033ED8
#             (dist = per-player s16 at 0x800A2D28[i], e.g. 900)
#   eye.y   = carY + heightParam   -- consumer add.s at 0x80034A08
#             (heightParam = per-camera-mode table s16, float-converted in $f4)
# The demo/attract camera (boot_pad_apply_calibration) uses an absolute eye =
# car - dir*900; its mul.s consumers take the same distance scale so both camera
# families respond consistently, as do func_80032450's dormant chase paths and its
# follow-distance compare keyed on the same 900.
[[patches.hook]]
func = "func_80032450"
before_vram = 0x80033E5C
text = "{ extern unsigned int lambo_camera_scale_bits(unsigned int, uint8_t*); ctx->f16.u32l = lambo_camera_scale_bits((uint32_t)ctx->f16.u32l, rdram); }"

[[patches.hook]]
func = "func_80032450"
before_vram = 0x80033ED8
text = "{ extern unsigned int lambo_camera_scale_bits(unsigned int, uint8_t*); ctx->f16.u32l = lambo_camera_scale_bits((uint32_t)ctx->f16.u32l, rdram); }"

[[patches.hook]]
func = "func_80032450"
before_vram = 0x80034A08
text = "{ extern unsigned int lambo_camera_height_bits(unsigned int, uint8_t*); ctx->f4.u32l = lambo_camera_height_bits((uint32_t)ctx->f4.u32l, rdram); }"

[[patches.hook]]
func = "func_800030F8"
before_vram = 0x800041AC
text = "{ extern unsigned int lambo_camera_fov_bits(unsigned int, uint8_t*); ctx->r6 = (gpr)(int32_t)lambo_camera_fov_bits((uint32_t)ctx->r6, rdram); }"

[[patches.hook]]
func = "func_800030F8"
before_vram = 0x80004248
text = "{ extern unsigned int lambo_camera_fov_bits(unsigned int, uint8_t*); ctx->r6 = (gpr)(int32_t)lambo_camera_fov_bits((uint32_t)ctx->r6, rdram); }"

[[patches.hook]]
func = "func_800030F8"
before_vram = 0x800042A4
text = "{ extern unsigned int lambo_camera_fov_bits(unsigned int, uint8_t*); ctx->r6 = (gpr)(int32_t)lambo_camera_fov_bits((uint32_t)ctx->r6, rdram); }"

[[patches.hook]]
func = "func_800030F8"
before_vram = 0x80004300
text = "{ extern unsigned int lambo_camera_fov_bits(unsigned int, uint8_t*); ctx->r6 = (gpr)(int32_t)lambo_camera_fov_bits((uint32_t)ctx->r6, rdram); }"

[[patches.hook]]
func = "func_800030F8"
before_vram = 0x80004374
text = "{ extern unsigned int lambo_camera_fov_bits(unsigned int, uint8_t*); ctx->r6 = (gpr)(int32_t)lambo_camera_fov_bits((uint32_t)ctx->r6, rdram); }"

# Remember player one's name across launches. The name editor owns four one-based,
# 13-byte buffers at 0x800A4819 + driver*13 (12 chars + NUL); player one is therefore
# 0x800A4826. The setup hook runs after the screen selects its driver but before the
# ROM scans the buffer to calculate its length, so a saved name is immediately reflected
# by both the text and cursor. The Done hook captures the final buffer before the ROM
# advances to the next player / pak flow. Native persistence is in player.json via
# lambo_player_name.cpp, separate from the main-thread-owned graphics configuration.
[[patches.hook]]
func = "func_8003CD84"
before_vram = 0x8003CE68
text = "{ extern void lambo_player_name_seed(uint8_t*); lambo_player_name_seed(rdram); }"

[[patches.hook]]
func = "func_800400EC"
before_vram = 0x8003F4EC
text = "{ extern void lambo_player_name_save(uint8_t*); lambo_player_name_save(rdram); }"

# No-edit runs never enter the name screen. Restore the source buffer before
# both independent ROM record writers; do not write leaderboard/history rows.
# Lap completion: 0x80029628 (symbol func_8002A228). At 0x80029C48 the
# faster-lap branch has resolved vehicle ownership to a zero-based player in
# s16[sp+0x2E]. All four mode/direction name-copy branches follow this point.
[[patches.hook]]
func = "func_8002A228"
before_vram = 0x80029C48
text = "{ extern void lambo_player_name_restore_for_record(uint8_t*, int); lambo_player_name_restore_for_record(rdram, MEM_H(0x2E, ctx->r29)); }"

[[patches.hook]]
func = "func_800401F0"
before_vram = 0x8003F5F0
text = "{ extern void lambo_player_name_restore_for_record(uint8_t*, int); lambo_player_name_restore_for_record(rdram, (int16_t)ctx->r4); }"

# Optional mod-owned maneuver cap, after the original compare/default load.
# These sites are confined to the AI speed<60 acceleration branch. Preserve
# the signed halfword reload and every vehicle-pool relocation hook. No
# registered mod means cap100 and identical register results. docs/jp-weather.md.
[[patches.hook]]
func = "func_8002D37C"
before_vram = 0x8002FEFC
text = "{ extern unsigned int lambo_ai_maneuver_cap(uint8_t*); ctx->r1 = SIGNED(ctx->r24) < (int64_t)(lambo_ai_maneuver_cap(rdram) + 1u); }"

[[patches.hook]]
func = "func_8002D37C"
before_vram = 0x8002FF14
text = "{ extern unsigned int lambo_ai_maneuver_cap(uint8_t*); ctx->r8 = lambo_ai_maneuver_cap(rdram); }"

# Engine replacement observes accepted sound-player operations and mutes only
# their cartridge amplitude. See docs/engine-audio.md; all addresses are USA runtime.
[[patches.hook]]
func = "func_80077550"
before_vram = 0x80076950
text = "{ extern void lambo_engine_sound(uint8_t*, recomp_context*, int); lambo_engine_sound(rdram, ctx, 0); }"

# Low-level volume setter is only called by the three game sound wrappers.
# Keep func_80066F84 itself unprotected for the bundled weather mod's hook.
[[patches.hook]]
func = "func_800774F0"
before_vram = 0x800768F0
text = "{ extern void lambo_engine_mute_volume(uint8_t*, recomp_context*); lambo_engine_mute_volume(rdram, ctx); }"

[[patches.hook]]
func = "func_800670BC"
before_vram = 0x80066538
text = "{ extern void lambo_engine_sound(uint8_t*, recomp_context*, int); lambo_engine_sound(rdram, ctx, 3); }"

[[patches.hook]]
func = "func_800671F8"
before_vram = 0x80066668
text = "{ extern void lambo_engine_sound(uint8_t*, recomp_context*, int); lambo_engine_sound(rdram, ctx, 1); }"

[[patches.hook]]
func = "func_800673A0"
before_vram = 0x80066804
text = "{ extern void lambo_engine_sound(uint8_t*, recomp_context*, int); lambo_engine_sound(rdram, ctx, 2); }"

[[patches.hook]]
func = "func_80066EB4"
before_vram = 0x800662B4
text = "{ extern void lambo_engine_sound_reset(void); lambo_engine_sound_reset(); }"

"""

UNSTUB = [
    # Stage 0 boundary corrections: these four complete functions were race-stubbed only
    # because their splat fragments branched across the seams. func_80040868 is a pure-RDRAM
    # leaf; func_8005F12C and func_80074AB8 have matching frames, no static escape, and callees
    # that are already emitted or native-routed; func_8007F5F0 is an independently called
    # helper with a matching frame after absorbing its mid-expression tail.
    "func_80040868",
    "func_8005F12C",
    "func_80074AB8",
    "func_8007F5F0",
    # func_8006CEC8 (runtime 0x8006C2C8) = menu 3D-overlay emitter (cursor + selection arrows);
    # race-`stubs` only because splat truncated it (see its SPLIT_MERGES entry). Merged to 0x7F8;
    # emit the real body. Also removed from force_stub.txt in the same change (force_stub.txt
    # precedence would silently re-stub it, the W136 trap). TRACKER #32.
    "func_8006CEC8",
    # func_8004AFD8 (runtime 0x8004A3D8) = menu L/R selection-arrow texrect drawer; race-`stubs`
    # only because splat truncated it (see its SPLIT_MERGES entry). Merged to 0x1098; emit the
    # real body. TRACKER #32.
    "func_8004AFD8",
    # func_80011F70 (runtime 0x80011370) is the demo-race actor-system HEADER writer: it sets the
    # control fields just below the actor pointer table (D_800B69A8/AC/AE) that the actor-table
    # populator func_80038D6C READS (8 refs in its asm) to drive its populate loop. While stubbed
    # (empty body) the header stayed 0, so func_80038D6C's populate never ran and the actor table
    # 0x800B69B0 stayed NULL -> func_80014390 SIGSEGV'd dereferencing a null table entry at state 7
    # (the demo-race attract scene). Its asm (asm/race_full_functions/func_80011F70.s, size 0x30C) is
    # pure RDRAM stores + a clean `jr $ra`, no COP0/MMIO/jal -> safe to recompile. Called from the
    # state-7 handler boot_pad_apply_calibration (runtime 0x80006A30) BEFORE the func_80014390 read.
    # TRACKER #64 (state 7->8 demo-race crash).
    "func_80011F70",
    # func_800152BC (runtime 0x800146BC): second unconditional per-frame callee of the states-7/8
    # game-logic SM func_800030F8; race-`stubs` only because splat over-split it (see its
    # SPLIT_MERGES entry, W114). Merged to 0xBD4; emit the real body. TRACKER #53/#54.
    "func_800152BC",
    # func_80075C60 (runtime 0x80075060) = osViSetMode (see its SPLIT_MERGES entry, W115). Pure
    # RDRAM stores + two jals to the int-mask pair (runtime 0x8007D4E0/0x8007D500 -- the same pair
    # the emitted-real osViBlack func_80073DD0 already calls safely every boot), clean `jr $ra`.
    # Emitting the real body lands __osViNext->modep/state/control in RDRAM (converges to ares);
    # lambo::vi::promote_context (src/lambo_vi.cpp) applies it to ultramodern's native VI at retrace
    # cadence, exactly where libultra's __osViSwapContext would. TRACKER #58.
    "func_80075C60",
    # func_8004F5F0 (runtime 0x8004e9f0) = the menu confirm/OK-press handler (see its SPLIT_MERGES
    # entry): race-`stubs` only because splat quartered it and the head "branched outside". Merged
    # to 0x5EC; emit the real body so the pak-message screen's OK press actually runs the confirm
    # dispatch instead of a no-op (#69 stuck-screen root cause, measured live 2026-07-03).
    "func_8004F5F0",
    # func_80041538 (runtime 0x80040938) = championship-standings 'Done' handler (see its
    # SPLIT_MERGES entry): race-`stubs` only because splat truncated it. Merged to 0x244; emit the
    # real body so the standings screen's Done press advances the season instead of a no-op.
    # TRACKER #116.
    "func_80041538",
    # func_8004EF0C (runtime 0x8004E30C) = second-button handler of the two-button pak/records
    # confirm dialogs, screens 19/30 (see its SPLIT_MERGES entry): race-`stubs` only because splat
    # shredded it across 4 jump tables. Merged to 0x6E4; emit the real body. TRACKER #116.
    "func_8004EF0C",
    # func_8007FDC4 (runtime 0x8007F1C4) = the cascade's shared TAIL-CALL EPILOGUE, 0x8 bytes
    # (`jr $ra; addiu $sp, $sp, 0x38`). It's the audio producer cascade's shared epilogue: at
    # least func_80079F10 (audio command builder, splat asm line `0C01FF71  jal func_8007FDC4`)
    # TAIL-JUMPS to this address instead of doing its own `addiu $sp; jr $ra` -- exactly the
    # compiler tail-call optimization. Currently a stub because splat carved it out of the next
    # function (func_8007FDCC = libultra `osSendMesg`) where it has no semantic meaning. Un-
    # stubbing it (a) lets N64Recomp emit a clean 0x8-byte body, and (b) sets up the cascade
    # translation pass for func_80079F10/func_80079CA0 by removing a "stub called from stub"
    # dead link in the call graph. Body is a clean `return;`, no COP0/MMIO/jal -> safe. #53 PR 2 inc.
    "func_8007FDC4",
    # func_80079F10 (runtime 0x80079310) = the AUDIO COMMAND BUILDER, the cascade head that
    # allocates audio command structs (via func_80075CB0), fills in fields, priority-enqueues via
    # func_8007FE18, and tail-jumps to func_8007FDC4 (W127 un-stubbed epilogue). See its
    # SPLIT_MERGES entry above: the head is grown to 0x260 to absorb the inner-loop forward-
    # branch + backwards-branch targets, and the tail func_8007A078 stays as its own emitted
    # real entry (overlap pattern, the per-frame producer func_8006A7A0 jals func_8007A078
    # directly at splat 0x6A7E8). Body is pure-RDRAM + jals to already-emitted allocator /
    # queue / epilogue, no COP0/MMIO -> safe to recompile. Removing the name lets n64recomp
    # emit the real body instead of recomp_stub_hit. TRACKER #53 PR 2.
    "func_80079F10",
    # func_80079CA0 (runtime 0x800790A0) = the AUDIO SIBLING PRODUCER, the second cascade head.
    # Self-contained in splat (single 0x1D0-byte .s file ending in its own `jr $ra; addiu $sp,
    # 0xB8` epilogue at splat 0x7A568/6C) -- no SPLIT_MERGES needed. Its loop (jlrc vtable calls
    # + cvt.d.s/double arithmetic + jals to func_80078F28 + struct stores) is pure-RDRAM with
    # NO COP0/MMIO. Was race-stubbed because splat over-fragmented the cluster, not because of
    # any actual branching-outside in the head -- removing the name lets n64recomp emit the
    # real body and the audio command build chain (cascade head -> func_8007FE18 priority-enqueue
    # -> func_8006A7A0 per-frame driver -> osAiSetNextBuffer) finally produces real audio.
    # TRACKER #53 PR 2.
    "func_80079CA0",
    # W136 (2026-07-04, #53): func_800819BC (runtime 0x80080DBC) = the voice DECODER pull
    # handler -- see its SPLIT_MERGES entry (merged to 0x4A0 absorbing func_80081BBC). Emitting
    # the real body completes the per-voice filter chain (decoder -> resampler -> envmixer) so
    # started voices emit their ACMD 0x1/0x3/0x5 trio instead of poisoning the cursor.
    "func_800819BC",
    # W129 SPLAT-SHIFT-TRAP CORRECTION (2026-07-03, post-rebuild): the W129 inc 3
    # un-stub targeted func_8006A870 (splat 0x8006A870 -> runtime 0x80069C70, 0x44 bytes),
    # but the +0xC00 splat-shift rule says runtime 0x8006A870 maps to splat func_8006B470
    # (NOT splat func_8006A870). The actual recomp C call from func_800716B8 is to
    # func_8006B470(rdram, ctx) at recomp/RecompiledFuncs/funcs_9.c:12590, NOT to
    # func_8006A870. func_8006B470 is the FIRST-HOP gate (runtime 0x8006A870, 0xA04-byte
    # jtbl dispatcher, EMITTED-EMPTY, still in stubs). func_8006A870 (the function W129
    # un-stubbed) is dead code (zero direct recomp C callers). Live-measured: W129 rebuild
    # + headless boot shows the audio probe still does NOT fire -- the gate remains.
    #
    # Keeping the func_8006A870 UNSTUB entry below (no harm done, and the body is genuinely
    # a leaf-style function whose real body is now in funcs_8.c:11096 with 21 recompiled
    # instructions). The real fix for #53 PR 2 is in a follow-up session: un-stub
    # func_8006B470 (with the same risk profile check -- verify no back-branch into the
    # func_80079F10 head range BEFORE un-stubbing, since it's a 1366-instruction jtbl
    # dispatcher that may share bytes with adjacent functions).
    #
    # Original W129 comment (kept below for the audit trail):
    # func_8006A870 (splat 0x8006A870) = AUDIO CASCADE thin wrapper, 0x44 bytes. asm:
    # NO PROLOGUE (first instr `sll $t0,$t0,3`), epilogue `addiu $sp,$sp,0x18` at
    # splat 0x8006A8A4/8/C. Calls `jal func_80079F10` then stores 0 to D_80110F18[t2*4].
    # Pure-RDRAM, NO COP0/MMIO, NO back-branch into another function. W128 graveyard
    # risk profile does NOT apply. TRACKER #53 PR 2 inc 3 (UNSTUB performed; the
    # splat-shift-trap issue means this was the wrong function -- see correction note
    # above).
    "func_8006A870",
    # ------------------------------------------------------------------
    # W133 AUDIO-LIBRARY BULK UN-STUB (2026-07-03, #53). The race stubs list blanketed
    # ~182 functions across the audio driver/synthesizer range (splat 0x80066000-0x80080C90).
    # W132 proved the mixer plumbing runs but NO voices ever start; the driver dispatches
    # via RETURNED function pointers (func_80068230 returns the voice-enqueue func
    # 0x800673B4 in $v0; audio-init func_80067790 registers &func_80068230 in a table),
    # so ANY stub in the chain silently kills all sound with zero direct-jal evidence.
    # Peer N64Recomp ports (SK2/Zelda64) carry no game-code stub blanket -- this converges
    # us to that model. Selection: every audio-range race stub EXCEPT (a) privileged
    # bodies (COP0/TLB/cache, 10 funcs), (b) the libultra/scheduler block
    # 0x80073000-0x80076080 (ultramodern natives own it), (c) known-bad
    # func_8007A078/func_80078214/func_80080890, (d) force_stub.txt failures (re-added
    # by the force list below automatically). Emission warning-gated: any [Warn]
    # branching-outside candidate is reverted via force_stub.txt. Scan tool:
    # scratchpad audio_unstub_scan.py; TRACKER #53.
    "func_800662B4",
    "func_800664BC",
    "func_800665F8",
    "func_80066728",
    "func_800667A0",
    "func_80066828",
    "func_80066A30",
    "func_800670F0",
    "func_8006735C",
    "func_8006768C",
    "func_8006927C",
    "func_80069344",
    "func_8006962C",
    "func_80069ED8",
    "func_8006A720",
    "func_8006B470",
    "func_8006BE74",
    "func_8006CAC0",
    "func_8006CCA4",
    "func_8006CE84",
    "func_8006CEC8",
    "func_8006D850",
    "func_8006DA30",
    "func_8006DD68",
    "func_8006E064",
    "func_8006F068",
    "func_80070248",
    "func_800703F8",
    "func_80070548",
    "func_80070AB8",
    "func_80070BE0",
    "func_80070E10",
    "func_80076430",
    "func_80076524",
    "func_80076710",
    "func_80076760",
    "func_80076790",
    "func_800767B0",
    "func_800767D0",
    "func_80076830",
    "func_80076890",
    "func_800768F0",
    "func_80076950",
    "func_800769C0",
    "func_80076A60",
    "func_80076AB4",
    "func_80076B34",
    "func_80076C14",
    "func_80076C9C",
    "func_80076DC8",
    "func_80076E70",
    "func_80077034",
    "func_8007707C",
    "func_800770F0",
    "func_80077160",
    "func_8007725C",
    "func_80077E5C",
    "func_800781A4",
    "func_800783E8",
    "func_80078434",
    "func_800785B8",
    "func_800788B8",
    "func_800788E8",
    "func_80078A00",
    "func_80078A40",
    "func_80078A80",
    "func_80078CC0",
    "func_80078CE4",
    "func_80078D1C",
    "func_80078D50",
    "func_80078DD0",
    "func_80078E80",
    "func_80078E98",
    "func_80078F28",
    "func_80078F88",
    "func_80079570",
    "func_80079768",
    "func_80079838",
    "func_80079930",
    "func_80079AD0",
    "func_80079BCC",
    "func_8007A740",
    "func_8007A890",
    "func_8007AB80",
    "func_8007ADE0",
    "func_8007B780",
    "func_8007B9E0",
    "func_8007BB50",
    "func_8007BFA0",
    "func_8007C050",
    "func_8007C424",
    "func_8007C568",
    "func_8007C690",
    "func_8007CC74",
    "func_8007CEA4",
    "func_8007CEB4",
    "func_8007D0C0",
    "func_8007D120",
    "func_8007D1E8",
    "func_8007D2E8",
    "func_8007E470",
    "func_8007E580",
    "func_8007E600",
    "func_8007E640",
    "func_8007E680",
    "func_8007E6D0",
    "func_8007E700",
    "func_8007E81C",
    "func_8007E9AC",
    "func_8007E9F0",
    "func_8007EAA0",
    "func_8007EAC0",
    "func_8007EB10",
    "func_8007EB54",
    "func_8007EB80",
    "func_8007EC30",
    "func_8007ED30",
    "func_8007EEA0",
    "func_8007EFF0",
    "func_8007F020",
    "func_8007F0B0",
    "func_8007F1CC",
    "func_8007F37C",
    "func_8007F3F0",
    "func_8007F440",
    "func_8007F528",
    "func_8007F5F0",
    "func_8007F700",
    "func_8007F790",
    "func_8007F8C0",
    "func_8007F9E0",
    "func_8007FA90",
    "func_8007FC70",
    "func_8007FC80",
    "func_8007FC90",
    "func_8007FD50",
    "func_8007FD80",
    "func_8007FF9C",
    "func_80080040",
    "func_800804C0",
    "func_800805C0",
    "func_80080C90",
    # NOTE: func_8007A078 (runtime 0x80079478) UN-STUB ATTEMPTED but FAILED 2026-07-03 -- the
    # tail of the func_80079F10 split at 0x7A078, called by func_8006A7A0 (per-frame producer)
    # at splat 0x6A7E8. Un-stubbing it produced `state=60888` transient blip at vi=8 (recovered
    # by vi=1151). Root cause matches the W127 graveyard func_80078214 pattern: the body
    # branches cross the SPLIT_MERGES-overlap boundary in a way that corrupts D_800CE6AC
    # (g_state) at boot. N64Recomp emits a [Warn] "branching outside (to 0x80079430)" -- the
    # back-branch .L8007A030 from the tail into the head's grown range. The current emit
    # auto-merges func_8007A078 into func_8007AC78 (runtime 0x80079C78, size 0x2E8) so the per-
    # frame path DOES have a real cascade-body function -- no separate un-stub needed. Until
    # either (a) the back-branch is reorganized (move .L8007A030 forward), or (b) the head is
    # grown to absorb the tail AND the per-frame producer's call to func_8007A078 is redirected
    # into the head (the "absorb + rebind" pattern), DO NOT blanket un-stub. See graveyard
    # entry for details.
]

# Canonical libultra naming overrides (pivot phase 3, epic #54).
# -------------------------------------------------------------
# The whole-ROM recompile labels every function `func_<splat>`. N64Recomp decides a
# function's fate purely by its NAME string (N64Recomp/src/main.cpp:430-439): a name in
# `reimplemented_funcs` (symbol_lists.cpp) routes to librecomp's native `_recomp` version;
# a name in `ignored_funcs` is skipped (no body emitted). Because our libultra functions are
# named `func_...`, their bodies are recompiled VERBATIM -- including the raw `mtc0 $a0,Status`
# in __osSetSR, which ultramodern's cop0_status_write rejects (exit(EXIT_FAILURE)). Giving these
# functions their canonical libultra names lets the recompiler route/skip them instead.
#
# KEYED BY the toml NAME (`func_<splat>`), exactly as docs/symbol_addrs.txt + force_stub.txt key
# things -- this sidesteps the +0xC00 runtime/splat confusion (the toml emits func_<splat> names
# with runtime `vram`). Source: docs/symbol_addrs.txt (each entry verified from bytes before adding).
#
# Buckets:
#   * route-to-native: canonical name IS in reimplemented_funcs -> renamed `_recomp`, links to librecomp.
#   * ignore/skip:     canonical name IS in ignored_funcs       -> body skipped (no mtc0). If the func is
#                      still CALLED and has no librecomp native (e.g. __osSetSR), we provide a no-op symbol
#                      in recomp/src/libultra_stubs.c (keeps the vendored submodule pristine).
LIBULTRA_NAMES = {
    # Boot hardware-detect init (verified from the recompiled body funcs_10.c @ runtime 0x80072F40):
    # __osGetSR -> __osSetSR(|CU1) -> __osSetFpcCsr(0x01000800) -> busy-loop probing PIF RAM 0x1FC007FC
    # via SI status (0xA4800018). That is __osInitialize_common. It is in reimplemented_funcs, so it
    # routes to librecomp's native (== ultramodern osInitialize()) -- collapsing the entire CP0+SI/PIF
    # subtree that otherwise recompiles raw `mtc0 Status` (cop0 abort) and raw SI MMIO (OOB segfault).
    "func_80073B40": "__osInitialize_common",
    # Thread primitives BootMain uses to create+start the boot idle thread (verified from bytes):
    #   func_80073E40 = osCreateThread (symbol_addrs.txt:52).
    #   func_80073F90 = osStartThread (asm/race_full_functions/func_80073F90.s: __osDisableInt ->
    #     check thread->state @+0x10 -> set RUNNABLE -> __osEnqueueThread into run-queue D_8008D1B8).
    # Both are in reimplemented_funcs -> route to librecomp natives (ultramodern's native scheduler),
    # replacing the game's cooperative run-queue. Routing func_80073F90 also retires its force_stub
    # entry (it only branched-outside because it was recompiled; as a native it isn't emitted).
    "func_80073E40": "osCreateThread",
    "func_80073F90": "osStartThread",
    # Message-queue + thread-priority primitives the boot idle thread uses (verified from bytes):
    #   func_80074350 = osCreateMesgQueue (asm/.../func_80074350.s: writes mtqueue/fullqueue =
    #     __osThreadTail D_8008D1B0, validCount=0 @+8, first=0 @+C, msgCount=a2 @+10, msg=a1 @+14).
    #   func_8007E550 = osGetThreadPri (asm/.../func_8007E550.s: `if (a0==0) a0 = __osRunningThread
    #     D_8008D1C0; return a0->priority @+4`). The recompiled getter SIGSEGVs dereferencing a thread
    #     ptr the native scheduler doesn't mirror in RDRAM; the native returns the priority directly.
    "func_80074350": "osCreateMesgQueue",
    "func_8007E550": "osGetThreadPri",
    # Thread-priority setter, sibling of osGetThreadPri (verified from bytes):
    #   func_80074270 (runtime 0x80073670) = osSetThreadPri (asm/race_full_functions/func_80074270.s:
    #     __osDisableInt (jal func_8007D4E0); `if (a0==0) a0 = __osRunningThread D_8008D1C0`; args
    #     (thread, pri)). Identical __osRunningThread dependency as osGetThreadPri: the recompiled body
    #     SIGSEGVs at 0x8007429C dereferencing the running-thread ptr the native scheduler does not
    #     mirror in RDRAM (== 0). In reimplemented_funcs (symbol_lists.cpp:86) -> the native applies the
    #     priority via ultramodern's own thread state. This is the boot idle-thread frontier crash
    #     (BootIdleThread -> func_800740E0 -> func_80074270).
    "func_80074270": "osSetThreadPri",
    # Message send/recv pair (verified from bytes; the +0xC00 alias the handoff flagged). The toml
    # `func_<splat>` names are the runtime bodies the recompiled callers actually jal:
    #   func_80075AE0 (runtime 0x80074EE0) = osSendMesg (asm: __osDisableInt; validCount@+8 < msgCount
    #     @+10 ? enqueue : block via __osRunningThread D_8008D1C0 -> state=WAITING(8)).
    #   func_80075050 (runtime 0x80074450) = osRecvMesg (validCount@+8 check + __osRunningThread block).
    # Both read/mutate __osRunningThread, which ultramodern's NATIVE scheduler does not mirror in RDRAM
    # -> recompiled bodies SIGSEGV. The natives block the calling native thread via ultramodern's queue
    # condvar instead, coherent with the now-native osCreateMesgQueue/osCreateThread.
    "func_80075AE0": "osSendMesg",
    "func_80075050": "osRecvMesg",
    # func_8007FDCC: ORCH17 (2026-06-28) routed this "second osSendMesg" to the native.
    # W134 (2026-07-04, #53) proved the routing WRONG-BUT-LOAD-BEARING: bytes say it is NOT an
    # osSendMesg -- it is the audio library's own event-post (pure-RDRAM delta-sorted list insert
    # into the evtq the real emitted nextEvent func_8007FEF0 pops; early-out when *(q+0)==0; no
    # OSMesgQueue, no thread tables). Routed native, ultramodern do_send reads msgCount=0 on the
    # custom struct and returns -1 for ALL 21 audio call sites -> every game sound request is
    # silently dropped (W134 gdb: alSndpPlay 21x, voice-start 0x). UN-ROUTING it (emit the real
    # body via its SPLIT_MERGES entry) brought the whole event pipeline ALIVE (handler A
    # func_8007867C 1016 dispatches/1800 VIs, 2538 posts, SDL sink receiving buffers) BUT the
    # boot fade-complete cmd-0x11 handshake (func_800676B4 busy-wait on obj->0x2C, obj =
    # *(D_8008C1B0)=0x800CF998) then never completes -> state machine sticks at 6 (old build
    # passed it only because the native-send no-op left obj->0x2C at its accidental-zero value).
    # W135 (2026-07-04): the LAMBO_REAL_AUDIO_POST lever is FLIPPED INTO THE DEFAULT and deleted.
    # The state-6 stick was NOT an ack-semantics problem: boot's stop-and-drain busy-wait
    # (func_800676B4) had no dispatch point, so the spinning boot thread starved the audio thread
    # whose handler-A stop arm clears obj->0x2C -- a cooperative-scheduler livelock, fixed by the
    # func_80079720 yielding native (see NATIVE_OVERRIDES). Real post + real handler + real second
    # player + real MIDI dispatcher (func_80077E5C) are now the unconditional default.
    # CP0 kernel helper: `mtc0 $a0,Status; jr $ra` (0x10 B, verified from asm/race_full_functions/
    # func_8007D260.s). In N64Recomp ignored_funcs -> body skipped; renamed `__osSetSR_recomp` at call
    # sites, no native -> we provide a no-op in recomp/src/libultra_stubs.c. Kept as a defensive route
    # in case __osSetSR is reached from a path other than __osInitialize_common (e.g. osSetIntMask).
    "func_8007D260": "__osSetSR",
    # VI hardware init, reached via osCreateScheduler (func_80074B90) -> func_8007ED10 -> here (verified
    # from bytes): func_8007E120 (runtime 0x8007D520) = __osViInit. It bzero's the 0x60 VI-context buffer
    # at D_8008D140, sets __osViCurr/__osViNext (D_8008D1A0 = buf, D_8008D1A4 = buf+0x30), reads osTvType
    # (D_80000300), then writes the VI mode registers and polls VI_CURRENT (`lw 0x10(0xA4400000)`, the
    # sltiu 0xB wait-for-vblank). That raw VI MMIO is the SIGSEGV (MEM_W(0xA4400010) is far past the 8 MB
    # RDRAM bound) -- same class as the __osInitialize_common SI/PIF MMIO. __osViInit is in ignored_funcs
    # ONLY (symbol_lists.cpp:173), NOT reimplemented -- the modern stack deliberately skips libultra's VI
    # HW init: ultramodern's VI manager doesn't use the __osViCurr/__osViNext RDRAM contexts (the per-frame
    # osViSwapBuffer/osViSetMode the game actually calls ARE reimplemented natives). So no native exists ->
    # we supply a no-op __osViInit_recomp in recomp/src/libultra_stubs.c (same pattern as __osSetSR).
    "func_8007E120": "__osViInit",
    # Interrupt-mask setter, reached via func_80074B40 (runtime 0x80073F40) from BootLoadInitialAssets
    # (verified from bytes): func_8007F0E0 (runtime 0x8007E4E0, a HANDWRITTEN libultra fn) = osSetIntMask.
    # It `mfc0 Status`, indexes the IM table D_8008F080 by the a0 mask, and writes MI_INTR_MASK
    # (`sw 0xC(0xA4300000)` = 0xA430000C), returning the previous mask. The SIGSEGV is MEM_W(0xA430000C)
    # reading MI MMIO past the 8 MB RDRAM bound -- CP0 + MI MMIO, the kernel/interrupt class ultramodern
    # owns. In reimplemented_funcs (symbol_lists.cpp:111) -> routes to librecomp's native interrupt model.
    "func_8007F0E0": "osSetIntMask",
    # Audio DAC-rate setter, reached via BootLoadInitialAssets -> func_80066C10 -> func_80067770 -> here
    # (verified from bytes + runtime registers): func_80079730 (runtime 0x80078B30) = osAiSetFrequency.
    # It float-divides the clock (D_8008D088) to compute the DAC rate, then writes AI_DACRATE
    # (`sw 0x10(0xA4500000)` = 0xA4500010) and AI_BITRATE. The SIGSEGV is that AI MMIO store: gdb showed
    # r8 = 0xA4500000 (the AI register base, NOT RDRAM) and r25 = 0x89F (dacRate-1) -- raw AI MMIO, same
    # class as the VI/MI MMIO above, which ultramodern's audio backend owns. In reimplemented_funcs
    # (symbol_lists.cpp:11). NOTE: the combined-ELF dump spuriously splits this at 0x80079768; the race
    # function_sizes override (0x190) correctly reconstitutes the whole osAiSetFrequency body, so routing
    # the func_80079730 head skips the entire primitive.
    "func_80079730": "osAiSetFrequency",
    # OS event registration the scheduler uses to wire RCP/VI interrupts to its queue
    # (verified from bytes). Without these the game deadlocks: all 7 game threads (incl.
    # __scMain func_80074884) block in osRecvMesg forever, because the recompiled ROM
    # bodies register events into the ROM's own RDRAM event tables, which ultramodern's
    # native VI/event threads never read -> retrace/SP/DP messages are never delivered ->
    # the scheduler never wakes to submit a gfx OSTask (osSpTaskStartGo is never reached).
    #   func_80074CC0 (runtime 0x800740C0) = osSetEventMesg. osCreateScheduler (func_80074B90)
    #     jal's it 3x (SP/DP/PRENMI). asm/race_full_functions/func_80074CC0.s: 3 args
    #     (event,mq,msg); __osDisableInt (jal func_8007D4E0); indexes __osEventStateTab
    #     D_8011C5B0 by (event << 3). Native osSetEventMesg_recomp registers the queue in
    #     ultramodern's events_context.{sp,dp,...} (librecomp ultra_translation.cpp:64).
    #   func_8007F070 (runtime 0x8007E470) = osViSetEvent. osCreateScheduler jal's it once,
    #     after the 3x osSetEventMesg. asm/.../func_8007F070.s: 3 args (mq,msg,retrace_count);
    #     __osDisableInt; writes mq into __osViNext [D_8008D1A4] +0x10 (the retrace event slot).
    #     Native osViSetEvent_recomp registers it in ultramodern's VI manager, whose VI thread
    #     then enqueues the retrace message each frame (ultramodern events.cpp:236), waking
    #     __scMain. Both canonical names are in N64Recomp reimplemented list (symbol_lists.cpp
    #     :23 osViSetEvent, :94 osSetEventMesg) -- same routing path as the working osRecvMesg.
    "func_80074CC0": "osSetEventMesg",
    "func_8007F070": "osViSetEvent",
    # Audio-thread AI status read (verified from bytes). Once osViSetEvent/osSetEventMesg
    # above wake the threads, the audio thread (func_80067B98 -> func_80067CF0) reaches its
    # per-frame AI poll and SIGSEGVs: func_80079A80 (runtime 0x80078E80) = osAiGetLength is a
    # 0xC-byte leaf `lui $t6,0xA450; lw $v0,0x4($t6); jr $ra` -- a raw read of AI_LEN
    # (0xA4500004), past the 8 MB RDRAM bound. Same AI-MMIO class as osAiSetFrequency above;
    # native osAiGetLength_recomp (librecomp ai.cpp:23) returns the length from ultramodern's
    # audio backend. In N64Recomp reimplemented list (symbol_lists.cpp:9).
    "func_80079A80": "osAiGetLength",
    # Audio-buffer DMA submit (verified from bytes, asm/race_full_functions/func_800799D0.s).
    # func_800799D0 (runtime 0x80078DD0) = osAiSetNextBuffer: it ping-pongs the buffer-count flag
    # at D_8008D100, calls __osAiDeviceBusy (jal func_8007FD50 == splat func_80080950, the +0xC00
    # alias) as the `if (busy) return -1` guard, calls osVirtualToPhysical (jal func_80078D50),
    # then writes AI_DRAM_ADDR (0xA4500000) and AI_LEN (0xA4500004) -- raw AI MMIO, the same class
    # as osAiSetFrequency/osAiGetLength above. The audio thread reaches this once a ucode is
    # registered for the type-2 task; the recompiled body SIGSEGVs in the __osAiDeviceBusy leaf
    # (MEM_W of AI_STATUS @ 0xA450000C, past the 8 MB RDRAM bound). Routing the PARENT primitive
    # to native osAiSetNextBuffer_recomp (librecomp ai.cpp:18, queues the buffer into ultramodern's
    # audio backend) subsumes BOTH raw-MMIO leaves: __osAiDeviceBusy (sole caller is this fn) and
    # osVirtualToPhysical are never reached. In N64Recomp reimplemented list (symbol_lists.cpp:12).
    "func_800799D0": "osAiSetNextBuffer",
    # Boot timed-delay primitive (verified from bytes + live gdb thread topology). Once the
    # event routing above wakes the threads, BootLoadInitialAssets does NOT reach gfx -- it
    # blocks in osRecvMesg inside the object-bootstrap poll: BootLoadInitialAssets ->
    # func_80069710 -> func_8007A170, which sets up a one-shot timer and waits on a LOCAL
    # stack message queue for it to fire. func_80083020 (runtime 0x80082420) = osSetTimer:
    # asm/race_full_functions/func_80083020.s writes the OSTimer struct (next/prev=0 @+0/+4,
    # value @+8/+C, interval @+10/+14, mq @+18, msg @+1C), then __osDisableInt -> indexes the
    # active-timer list __osTimerList (D_8008D5D0) -> __osRestoreInt. The caller's o32 args
    # match the native exactly (mq @ 0x18(sp), msg @ 0x1C(sp); ultra_translation.cpp:94). The
    # raw recompiled body inserts the timer into the ROM's RDRAM __osTimerList, which the modern
    # stack never services -- IDENTICAL bug class to osViSetEvent/osSetEventMesg above -> the
    # timer never expires, osRecvMesg blocks forever, boot stalls. In reimplemented_funcs
    # (symbol_lists.cpp:98); native osSetTimer (ultramodern timer.cpp:181) registers it with the
    # ultramodern timer_thread (timer.cpp:69 -- the idle "Timer Thread" in the live topology),
    # which fires the countdown and posts to the (now-native, routed osCreateMesgQueue) local mq.
    "func_80083020": "osSetTimer",
    # Controller SI read, reached once osSetTimer (above) unblocks the boot poll: the object-
    # bootstrap loop BootLoadInitialAssets -> func_80069710 -> func_8007A170 then issues a
    # controller read and SIGSEGVs (verified live: SIGSEGV in func_8007F780 -> func_80085260).
    # func_8007F780 (runtime 0x8007EB80) = osContStartReadData: asm/race_full_functions/
    # func_8007F780.s opens with `jal func_80084660` (== splat func_80085260, runtime 0x80084660,
    # __osSiDeviceBusy) -- the libultra `if (__osSiDeviceBusy()) ret = -1` busy-guard. func_80085260
    # is the crash: a 0xC-byte leaf `lui $t6,0xA480; lw 0x18($t6); jr $ra` reading SI_STATUS
    # (0xA4800018), raw SI MMIO past the 8 MB RDRAM bound -- same MMIO class as the VI/MI/AI
    # primitives above. osContStartReadData is in reimplemented_funcs (symbol_lists.cpp:34/201);
    # native osContStartReadData_recomp (librecomp cont.cpp:37) runs the whole flow via
    # ultramodern (no raw SI), returns the pad data (zeroed under the headless null poll_input),
    # AND fires ultramodern::send_si_message -> the OS_EVENT_SI queue, which also wakes the
    # boot SI-dispatcher thread func_8000A5FC (parked in osRecvMesg on OS_EVENT_SI / D_80098278).
    #
    # REBOUND 2026-06-29 (#64/#53) -> a pivot BRIDGE (libultra_stubs.c func_8007F780_recomp), now in
    # EXTRA_FUNCS as `ignore` (see below), NOT routed here. WHY: the native osContStartReadData polls
    # + send_si but does NOT fill the game's RAW PIF buffer passed in a1 (=D_8011C6D0). So func_8007A7CC
    # decoded a 0xff "no response" status -> func_80083100 returned 2 -> the object-slot gate
    # func_8007A8A0 bailed -> STUCK at state 6 (ares reaches 8: D_800CE6AC 2->3->4->6->8). The bridge
    # calls the native (keeps poll+send_si) THEN fills D_8011C6D0 + the controller-init globals
    # (count D_8011C681=4, mode D_8011C680=1, D_8011C640[i]=FF 01 04 01) from ultramodern, matching the
    # SI read's observable effect (ares D_8011C6D0[0]=FF 03 21 02 <btn> 00 00, status byte 0=clean).
    # PI cart-DMA subsystem (verified from bytes). Once the boot poll is unblocked, Game Thread 0
    # SIGSEGVs inside the recompiled PI device-manager chain doing a raw PI_STATUS read. The whole PI
    # subsystem is currently recompiled verbatim (none of it was named), so the game spins up its own
    # libultra device-manager thread and runs the raw hardware-poll leaf:
    #   func_800741F4 (runtime 0x800735F4) = osCreatePiManager. asm/race_full_functions/func_800741F4.s
    #     loads T_8007DC80 (== runtime 0x8007DC80 = func_8007E880 = __osDevMgrMain) as the thread entry
    #     and creates the device-manager thread + cmd queue at __osPiDevMgr (D_8008D0A0). In the modern
    #     stack DMA is synchronous, so no manager thread is wanted: native osCreatePiManager_recomp
    #     (librecomp pi.cpp:60) is a NO-OP -> the manager thread (__osDevMgrMain func_8007E880) and its
    #     raw leaf (__osPiRawStartDma func_8007E570, the 0xA4600010 PI_STATUS busy-poll SIGSEGV) are
    #     never created/reached. In reimplemented_funcs (symbol_lists.cpp:60).
    #   func_80075D80 (runtime 0x80075180) = osPiStartDma. asm/race_full_functions/func_80075D80.s:
    #     guard `if (__osPiDevMgr D_8008D0A0 == 0) return -1`; sets mb->hdr.type = direction ? 0xC
    #     (DMAWRITE=12) : 0xB (DMAREAD=11); fills the OSIoMesg (devAddr/dramAddr/size/retQueue); then
    #     `if (priority == 1 /*OS_MESG_PRI_HIGH*/) osJamMesg else osSendMesg` (the bne $t3,1 -> jal
    #     func_80074EE0 = osSendMesg). The recompiled body enqueues to the (now non-existent) manager
    #     cmd queue. Native osPiStartDma_recomp (librecomp pi.cpp:312) instead does the cart->RDRAM
    #     do_dma SYNCHRONOUSLY (devAddr | recomp::rom_base; needs no __osPiDevMgr handle and never
    #     checks active) and posts completion to the caller's own retQueue (the 7th arg, mq), which the
    #     caller osRecvMesg's. In reimplemented_funcs (symbol_lists.cpp:62).
    "func_800741F4": "osCreatePiManager",
    "func_80075D80": "osPiStartDma",
    # GFX-OSTASK SEAM (#58): the OSSched task dispatch func_800743D0 (osScExec-class) calls the
    # libultra RSP-task primitives, statically linked here as func_<splat>. Once BootLoadInitialAssets
    # was un-truncated (size 0x176C above) the main thread runs its dispatch loop, the scheduler
    # __scMain (func_80074884) wakes each retrace and reaches these -- which poke raw SP MMIO
    # (SP_STATUS 0xA4040010 via func_80086850=__osSpSetStatus, SP_PC 0xA4080000 via
    # func_800868A0=__osSpSetPc) past the 8 MB RDRAM bound -> SIGSEGV (verified live: crash in
    # func_80086850 from func_8007F41C from func_800743D0 from __scMain). func_800743D0 loads r18=task
    # into a0 for both calls below (verified from the recompiled body).
    #   func_8007F41C (runtime 0x8007E81C) = osSpTaskLoad: halts the RSP (__osSpSetStatus), sets PC,
    #     DMAs ucode/data. Native osSpTaskLoad_recomp (librecomp sp.cpp:6) is a NO-OP -- ultramodern
    #     reads the OSTask from RDRAM at submit time, so no SP DMA/PC setup is needed.
    #   func_8007F5AC (runtime 0x8007E9AC) = osSpTaskStartGo: waits for SP idle then writes SP_STATUS
    #     to start the RSP. Native osSpTaskStartGo_recomp (librecomp sp.cpp:12) calls
    #     ultramodern::submit_rsp_task(rdram, task) -> the gfx_thread -> renderer send_dl(OSTask*),
    #     i.e. THIS is the seam that hands the game's display list to the renderer. Both canonical
    #     names are in N64Recomp reimplemented_funcs (symbol_lists.cpp:27-28/184-185).
    "func_8007F41C": "osSpTaskLoad",
    "func_8007F5AC": "osSpTaskStartGo",
    # W136 (2026-07-04, #53): the scheduler's task-PREEMPTION arm runs for the first time once
    # audio voices actually start (real voice alloc func_80080040): __scMain's yield path
    # (func_80074704, runtime 0x80073B04) calls osSpTaskYield/osSpTaskYielded to preempt the
    # running gfx task for the audio task. Both poke raw SP MMIO (SP_STATUS 0xA4040010 via
    # func_80086850=__osSpSetStatus / func_80085930=__osSpGetStatus) -> SIGSEGV past the 8 MB
    # RDRAM bound (verified live: crash in func_80086850 <- func_8007F6A0 <- func_80074704).
    #   func_8007F6A0 (runtime 0x8007EAA0) = osSpTaskYield: `jal __osSpSetStatus(0x400)`
    #     (SP_SET_SIG0 = yield request). Native osSpTaskYield_recomp (librecomp sp.cpp:39).
    #   func_8007F180 (runtime 0x8007E580) = osSpTaskYielded: reads SP_STATUS via
    #     __osSpGetStatus, tests 0x100 (SP_STATUS_YIELDED) / 0x80 (SP_STATUS_YIELD). Native
    #     osSpTaskYielded_recomp (librecomp sp.cpp:43). Both canonical names in N64Recomp
    #     reimplemented_funcs (symbol_lists.cpp:29-30/185-186).
    "func_8007F6A0": "osSpTaskYield",
    "func_8007F180": "osSpTaskYielded",
}

# (W135, 2026-07-04, #53: the LAMBO_REAL_AUDIO_POST A/B lever introduced by W134 is FLIPPED INTO
# THE DEFAULT and DELETED. The real event-post func_8007FDCC, constructor B's merge, and the real
# MIDI dispatcher func_80077E5C are now unconditional. The W134 state-6 stick was NOT the cmd-0x11
# ack semantics: it was a cooperative-scheduler livelock in the boot stop-and-drain busy-wait --
# fixed by the func_80079720 yielding native (NATIVE_OVERRIDES above). Proven: default state walk
# 0->8 (state 8 @ vi 1139 vs 1144 pre-flip), ~30 fps sustained, real pipeline live.)

FUNC_RE = re.compile(
    r'\{\s*name\s*=\s*"(?P<name>[^"]+)"\s*,\s*vram\s*=\s*(?P<vram>0x[0-9A-Fa-f]+)\s*,'
    r'\s*size\s*=\s*(?P<size>0x[0-9A-Fa-f]+)\s*\}'
)
SIZE_RE = re.compile(
    r'name\s*=\s*"(?P<name>[^"]+)"\s*,\s*size\s*=\s*(?P<size>0x[0-9A-Fa-f]+)'
)


def parse_dump(path):
    """Return list of [name, vram, size] from a --dump-context .text section."""
    text = path.read_text()
    funcs = []
    for m in FUNC_RE.finditer(text):
        funcs.append([m["name"], int(m["vram"], 16), int(m["size"], 16)])
    if not funcs:
        sys.exit(f"ERROR: no functions parsed from {path}")
    return funcs


def parse_race_sizes(path):
    """Return {name: size} from the function_sizes array of n64recomp_race.toml."""
    text = path.read_text()
    m = re.search(r"function_sizes\s*=\s*\[(.*?)\]", text, re.DOTALL)
    if not m:
        sys.exit(f"ERROR: no function_sizes array in {path}")
    return {s["name"]: int(s["size"], 16) for s in SIZE_RE.finditer(m.group(1))}


def parse_race_name_list(path, key):
    """Return the ordered list of names from a `key = [ "a", "b", ... ]` array."""
    text = path.read_text()
    m = re.search(rf"\b{key}\s*=\s*\[(.*?)\]", text, re.DOTALL)
    if not m:
        return []
    return re.findall(r'"([^"]+)"', m.group(1))


def apply_merges(funcs, size_overrides):
    """Replicate ELF-mode manually_sized_funcs: override a head function's size by name to
    span its split tails. Crucially we KEEP the tail symbols (do NOT delete them) -- exactly
    what ELF mode does. The tails stay as valid jal targets (so n64recomp resolves calls to
    them instead of inventing wrongly-sized statics) and the race `stubs` list neutralises the
    ones whose small body would otherwise "branch outside" (stubbed funcs are not decoded).
    Override names absent from the dump (heads splat named but not emitted as FUNC symbols in
    the combined ELF) are ADDED at their name-derived splat VRAM."""
    by_name = {f[0]: f for f in funcs}
    overridden = 0
    added = []
    for name, size in size_overrides.items():
        if name in by_name:
            by_name[name][2] = size
            overridden += 1
        else:
            m = re.fullmatch(r"func_([0-9A-Fa-f]{8})", name)
            if m:
                funcs.append([name, int(m.group(1), 16), size])
                added.append(name)
    funcs.sort(key=lambda f: f[1])
    apply_merges.added = added
    return funcs, overridden, 0


def scan_jal_targets():
    """Scan the raw big-endian ROM code region for every `jal` target (runtime addresses).
    These are direct call sites; each must be a function start or n64recomp invents a
    wrongly-sized `static_` there (it auto-sizes statics and trips 'branching outside')."""
    rom = ROM_FILE.read_bytes()
    targets = set()
    for off in range(CODE_ROM_START, CODE_ROM_END, 4):
        w = struct.unpack_from(">I", rom, off)[0]
        if (w >> 26) == 3:  # JAL
            tgt = 0x80000000 | ((w & 0x03FFFFFF) << 2)
            if SECTION_VRAM <= tgt < (CODE_ROM_END + 0x7FFFF400):
                targets.add(tgt)
    return targets


def add_missing_call_targets(runtime):
    """Add a named function for every jal target that is not already a function start, so
    n64recomp resolves the call instead of creating a mis-sized static. Size = gap to the
    next start. Names keep the splat convention (func_<splat>) for consistency."""
    starts = {f[1] for f in runtime}
    all_starts = sorted(starts)
    targets = scan_jal_targets()
    missing = sorted(t for t in targets if t not in starts)
    added = []
    for t in missing:
        # size = distance to the next existing-or-added start
        nxt = next((s for s in all_starts if s > t), CODE_ROM_END + 0x7FFFF400)
        size = nxt - t
        splat = t + SPLAT_SHIFT if t >= SECTION_VRAM else t
        runtime.append([f"func_{splat:08X}", t, size])
        all_starts = sorted(set(all_starts) | {t})
        added.append(t)
    runtime.sort(key=lambda f: f[1])
    return added


def main():
    funcs = parse_dump(DUMP)
    n_dump = len(funcs)
    overrides = parse_race_sizes(RACE_TOML)
    funcs, n_over, n_dropped = apply_merges(funcs, overrides)

    # apply split-merge corrections: grow the head to its real size, drop the absorbed tail(s)
    merge_by_name = {f[0]: f for f in funcs}
    merge_drop = set()
    for head, (new_size, tails) in SPLIT_MERGES.items():
        if head in merge_by_name:
            merge_by_name[head][2] = new_size
        merge_drop.update(tails)
    funcs = [f for f in funcs if f[0] not in merge_drop]

    # apply delay-slot boundary corrections (drop mislabeled symbol, claim real start)
    drop_names = {fx[0] for fx in BOUNDARY_FIXES}
    funcs = [f for f in funcs if f[0] not in drop_names]
    funcs.extend([[name, vram, size] for _, name, vram, size in BOUNDARY_FIXES])

    # add named functions absent from the dump (would otherwise become bad statics)
    funcs.extend([[name, vram, size] for name, vram, size, _ in EXTRA_FUNCS])
    for _n, _v, _s, _disp in EXTRA_FUNCS:
        assert _disp in ("stub", "ignore", "emit"), f"EXTRA_FUNCS {_n}: bad disposition {_disp!r}"
    extra_stub = [name for name, _, _, disp in EXTRA_FUNCS if disp == "stub"]
    extra_ignore = [name for name, _, _, disp in EXTRA_FUNCS if disp == "ignore"]
    # disp == "emit": symbol registered (above) but added to neither stubs nor ignored -> n64recomp
    # emits the real body (used for func_8007867C, the title event-scheduler handler -- see EXTRA_FUNCS).

    # add prologue (splat addrs) then shift everything to runtime
    funcs.extend([list(p) for p in PROLOGUE])
    runtime = []
    for name, vram, size in funcs:
        rt = vram - SPLAT_SHIFT if vram >= SHIFT_THRESHOLD else vram
        runtime.append([name, rt, size])
    runtime.sort(key=lambda f: f[1])

    # complete coverage: add a function at every jal target that isn't already a start
    jal_added = add_missing_call_targets(runtime)

    # apply canonical libultra naming overrides (route-to-native / ignore) BEFORE building the
    # `present` set, so stub/ignored filtering and the emitted names stay consistent.
    renamed = []
    for f in runtime:
        canon = LIBULTRA_NAMES.get(f[0])
        if canon:
            renamed.append((f[0], canon))
            f[0] = canon

    # validate bounds / alignment; compute section span
    max_end = 0
    for name, vram, size in runtime:
        if vram % 4 or size % 4:
            sys.exit(f"ERROR: {name} not word-aligned vram={vram:#x} size={size:#x}")
        rom = vram - SECTION_VRAM + SECTION_ROM
        if rom < 0 or rom + size > ROM_SIZE:
            sys.exit(f"ERROR: {name} rom out of bounds rom={rom:#x} size={size:#x}")
        max_end = max(max_end, vram + size)
    section_size = (max_end - SECTION_VRAM + 0xF) & ~0xF

    lines = [
        "# Autogenerated by recomp/gen_syms_toml.py -- DO NOT EDIT BY HAND.",
        "# Runtime-addressed whole-ROM symbols for ultramodern/librecomp (ADR 0002 / #54).",
        "# Source: --dump-context of boot_menu_race_combined.elf + race split-merges + prologue,",
        "# shifted to runtime VRAM (splat - 0xC00 for addrs >= 0x80001000). Splat names kept.",
        "[[section]]",
        'name = ".text"',
        f"rom = {SECTION_ROM:#06x}",
        f"vram = {SECTION_VRAM:#010x}",
        f"size = {section_size:#x}",
        "",
        "functions = [",
    ]
    for name, vram, size in runtime:
        lines.append(f'    {{ name = "{name}", vram = {vram:#010x}, size = {size:#x} }},')
    lines.append("]")
    OUT.write_text("\n".join(lines) + "\n")

    # ---- generate the ROM-mode config with race stubs/ignored, filtered to present names ----
    # `stubs` = emitted-but-empty body; `ignored` = not emitted (split tails / problem funcs the
    # proven race recipe skips). n64recomp HARD-ERRORS if a stub/ignored name has no symbol, so we
    # filter to the names that survived the merge (absorbed tails are gone).
    present = {f[0] for f in runtime}
    replacement_absorbed = load_guest_source_absorbed()
    race_stubs = [n for n in parse_race_name_list(RACE_TOML, "stubs") if n in present and n not in UNSTUB]
    # Replacement-absorbed carvings are inventory records for bytes owned by an ignored source
    # replacement. They must not decode as standalone machine-code bodies, so they are ignored
    # rather than stubbed or emitted even when the older race recipe lists them as stubs.
    race_stubs = [n for n in race_stubs if n not in replacement_absorbed]
    race_ignored = [n for n in parse_race_name_list(RACE_TOML, "ignored") if n in present]
    race_stubs += [n for n in extra_stub if n in present and n not in race_stubs]
    race_ignored += [n for n in extra_ignore if n in present and n not in race_ignored]
    race_ignored += [n for n in NATIVE_OVERRIDES if n in present and n not in race_ignored]
    # Replaced by readable MIPS source in guest/, built by CMake.
    race_ignored += load_guest_source_replacements()
    race_ignored += [n for n in replacement_absorbed if n not in race_ignored]
    force = list(FORCE_STUB)
    if FORCE_STUB_FILE.exists():
        force += parse_force_stub_file(FORCE_STUB_FILE)
    race_stubs += [n for n in force if n in present and n not in race_stubs]
    # Emit (don't ignore) functions the whole-ROM link references and that emit cleanly.
    race_ignored = [n for n in race_ignored if n not in FORCE_EMIT]
    # A name cannot be both stubbed and ignored (n64recomp hard-errors): stub wins, since a
    # force-stubbed function must be emitted (empty) to satisfy the whole-ROM link.
    race_ignored = [n for n in race_ignored if n not in race_stubs]

    def toml_array(names):
        if not names:
            return "[]"
        return "[\n" + ",\n".join(f'    "{n}"' for n in names) + ",\n]"

    from race_field_patches import patch_blocks
    field_patches = patch_blocks(ROM_FILE.read_bytes(),
        [(n, v, s) for n, v, s in runtime if n not in race_stubs and n not in race_ignored])

    cfg = f'''# AUTOGENERATED by recomp/gen_syms_toml.py -- DO NOT EDIT BY HAND.
# Runtime-addressed whole-ROM recompile config for the modern n64recomp
# (ultramodern + librecomp stack, ADR 0002 / epic #54, pivot phase 2).
#
# ROM+syms mode (drmario64 template model): feeds the RAW big-endian .z64 + a runtime-addressed
# symbol table. n64recomp reads code bytes from the ROM at each function's derived rom offset
# (rom = vram - 0x80000400 + 0x1000) and renames the function at vram==0x80000400 && rom==0x1000
# to `recomp_entrypoint`. ALL paths are relative to THIS file's directory (the repo root).
#
# The top-level `function_sizes` key is ELF-mode ONLY (ignored here); the race split-function
# merges are already baked into the syms.toml `size` fields. stubs/ignored carried from
# tools/n64recomp_race.toml, filtered to names present after the merge.
#
# Run (see BUILDING.md step 3):
#   cmake --build build --target N64RecompCLI
#   ./build/lib/N64ModernRuntime/librecomp/N64Recomp/N64Recomp lamborghini.us.toml


[input]
entrypoint = 0x80000400
output_func_path = "RecompiledFuncs"
symbols_file_path = "lamborghini.syms.toml"
rom_file_path = "Automobili Lamborghini (USA).z64"

[patches]
stubs = {toml_array(race_stubs)}
ignored = {toml_array(race_ignored)}
{PATCH_BLOCKS}
{field_patches}'''
    CONFIG.write_text(cfg, encoding="utf-8", newline="\n")

    print(f"dump funcs:        {n_dump}")
    print(f"size overrides hit: {n_over} / {len(overrides)}")
    print(f"override funcs added (absent from dump): {getattr(apply_merges, 'added', [])}")
    print(f"split tails dropped:{n_dropped}")
    print(f"prologue added:    {len(PROLOGUE)}")
    print(f"jal targets added: {len(jal_added)}")
    print(f"libultra renamed:  {len(renamed)} {[f'{a}->{b}' for a, b in renamed]}")
    print(f"total emitted:     {len(runtime)}")
    print(f"section .text:     rom={SECTION_ROM:#x} vram={SECTION_VRAM:#x} size={section_size:#x}")
    print("entrypoint func @  0x80000400: "
          + next((n for n, v, s in runtime if v == SECTION_VRAM), "<MISSING!>"))
    print(f"stubs kept:        {len(race_stubs)}  ignored kept: {len(race_ignored)}")
    print(f"wrote {OUT}")
    print(f"wrote {CONFIG}")


if __name__ == "__main__":
    main()
