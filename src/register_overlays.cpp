// This TU is the only place that includes the generated recomp_overlays.inl
// (it defines section_table[] / overlay_sections_by_index[] as file-local
// statics, so they can't be referenced from anywhere else).
//
// Feed each section's FuncEntry pointers to the crash module
// before the librecomp registration, so the native-PC -> N64-vram map is
// ready by the time the game thread starts running recompiled functions.

#include "recomp_overlays.inl"

#include "librecomp/overlays.hpp"
#include "librecomp/sections.h"
#include <algorithm>
#include <vector>
#include "lambo_mod_patch_guards.inc"
#include "lambo_guest_calls.h"

#ifndef ARRLEN
#define ARRLEN(x) (sizeof(x) / sizeof((x)[0]))
#endif

extern "C" void lambo_crash_register_code_ptrs(
    uint32_t ram_addr, uint32_t size, FuncEntry* funcs, size_t num_funcs);
void lambo_register_guest_patches(const std::vector<SectionTableEntry>& protected_sections);

void register_overlays() {
    // Hook regeneration reads the original ROM, which has none of the port's
    // injected C hooks/instruction fixes. Mark these entries unhookable and
    // register them as base patches so ordinary replacements report a conflict.
    // Storage must live for the runtime's lifetime. No guest memory is changed.
    static std::vector<std::vector<FuncEntry>> patched_functions(ARRLEN(section_table));
    static std::vector<std::vector<FuncEntry>> base_functions(ARRLEN(section_table));
    static std::vector<SectionTableEntry> patched_sections;
    for (size_t i = 0; i < ARRLEN(section_table); i++) {
        SectionTableEntry& sec = section_table[i];
        // The ROM generator omits source replacements. Keep their original
        // entry addresses in the base table for indirect calls and mod lookup.
        // Nonzero size lets the runtime redirect hooks to our compiled patch
        // bytes instead of regenerating the unmodified ROM handler.
        const FuncEntry replacements[] = {
            {func_8006B470, 0x8006a870u, 0x1604},
            {func_8003F40C, 0x8003e80cu, 0x158},
            {func_8003F56C, 0x8003e96cu, 0x158},
            {func_800427D4, 0x80041bd4u, 0x1078},
            {func_80019D20, 0x80019120u, 0x4efc},
            {func_8002D37C, 0x8002c77cu, 0x45dc},
            {func_8000A6C0, 0x80009ac0u, 0x49a8},
            {func_80050860, 0x8004fc60u, 0x3dec},
            {func_800030F8, 0x800024f8u, 0x2f20},
            {func_8001EC1C, 0x8001e01cu, 0x6aa4},
            {func_80042270, 0x80041670u, 0x564},
            {func_80032450, 0x80031850u, 0x4404},
            {boot_pad_apply_calibration, 0x80005a24u, 0x27e4},
            {func_8005AC84, 0x8005a084u, 0x39dc},
            {func_8002622C, 0x8002562cu, 0x1e50},
            {func_8002AE94, 0x8002a294u, 0x24e8},
            {func_80011F70, 0x80011370u, 0xf0c},
            {func_800170C4, 0x800164c4u, 0x2c58},
            {func_80009158, 0x80008558u, 0x13c8},
            {func_80028250, 0x80027650u, 0x1b7c},
            {func_80038D6C, 0x8003816cu, 0x4018},
        };
        // Native services that guest source calls. Regenerating a hooked guest
        // body resolves its calls through this table, so each needs an entry.
        // Zero size keeps the ROM body from being regenerated over the native.
        const FuncEntry native_overrides[] = {
            {func_8006A8B4, 0x80069cb4u, 0},
        };
        base_functions[i].assign(sec.funcs, sec.funcs + sec.num_funcs);
        const auto add_entry = [&](FuncEntry entry) {
            if (entry.offset < sec.ram_addr || entry.offset >= sec.ram_addr + sec.size) return false;
            entry.offset -= sec.ram_addr;
            base_functions[i].push_back(entry);
            return true;
        };
        for (const auto& replacement : replacements) add_entry(replacement);
        for (const auto& native : native_overrides) {
            // Ordinary mod replacements of a native report a conflict.
            if (add_entry(native)) patched_functions[i].push_back(base_functions[i].back());
        }
        if (base_functions[i].size() != sec.num_funcs) {
            sec.funcs = base_functions[i].data();
            sec.num_funcs = base_functions[i].size();
        }
        lambo_crash_register_code_ptrs(sec.ram_addr, sec.size, sec.funcs, sec.num_funcs);
        for (size_t j = 0; j < sec.num_funcs; ++j) {
            auto& function = sec.funcs[j];
            if (std::binary_search(std::begin(protected_mod_functions),
                                   std::end(protected_mod_functions),
                                   sec.ram_addr + function.offset)) {
                function.rom_size = 0;
                patched_functions[i].push_back(function);
            }
        }
        if (!patched_functions[i].empty()) {
            auto patched = sec;
            patched.funcs = patched_functions[i].data();
            patched.num_funcs = patched_functions[i].size();
            patched_sections.push_back(patched);
        }
    }

    recomp::overlays::overlay_section_table_data_t sections {
        .code_sections = section_table,
        .num_code_sections = ARRLEN(section_table),
        .total_num_sections = num_sections,
    };

    recomp::overlays::overlays_by_index_t overlays {
        .table = overlay_sections_by_index,
        .len = ARRLEN(overlay_sections_by_index),
    };

    recomp::overlays::register_overlays(sections, overlays);
    lambo_register_guest_patches(patched_sections);
}
