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
#include "lambo_guest_replacements.inc"

#ifndef ARRLEN
#define ARRLEN(x) (sizeof(x) / sizeof((x)[0]))
#endif

extern "C" void lambo_crash_register_code_ptrs(
    uint32_t ram_addr, uint32_t size, FuncEntry* funcs, size_t num_funcs);
void lambo_register_guest_patches(const std::vector<SectionTableEntry>& protected_sections);

void register_overlays() {
    // A mod hook regenerates the function's body. Stubs and natives have none, and
    // the ROM's would undo the port's reason for them. Mark these entries unhookable and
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
        // bytes instead of regenerating the unmodified ROM handler. The table
        // is generated from decompilation.toml.
        // Native services that guest source calls. Regenerating a hooked guest
        // body resolves its calls through this table, so each needs an entry.
        // Zero size keeps the ROM body from being regenerated over the native.
        const FuncEntry native_overrides[] = {
            {func_8006A8B4, 0x80069cb4u, 0},
            {func_8006A910, 0x80069d10u, 0},
            {func_80079720, 0x80078b20u, 0},
            {func_8006A82C, 0x80069c2cu, 0},
            {func_8007F780, 0x8007eb80u, 0},
            {func_8007FFF0, 0x8007f3f0u, 0},
        };
        base_functions[i].assign(sec.funcs, sec.funcs + sec.num_funcs);
        const auto add_entry = [&](FuncEntry entry) {
            if (entry.offset < sec.ram_addr || entry.offset >= sec.ram_addr + sec.size) return false;
            entry.offset -= sec.ram_addr;
            base_functions[i].push_back(entry);
            return true;
        };
        for (const auto& replacement : guest_replacements) add_entry(replacement);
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
