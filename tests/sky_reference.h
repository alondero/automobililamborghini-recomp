#pragma once
// Frozen copy of the per-slice sky panorama producer at 68c10ec. Tests compare
// the batched producer's effective draws against this list; do not "fix" this
// file when the production code changes.
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>

#include "lambo_camera_projection.h"
#include "lambo_config.h"
#include "lambo_sky_panorama.h"
#include "lambo_rain.h"
#include "lambo_wdc_track.h"
#include "lambo_night.h"
#include "lambo_mod_gameplay.h"
#include "librecomp/addresses.hpp"
#include "recomp.h"
#include "rt64_extended_gbi.h"

namespace sky_reference {

inline constexpr uint32_t LAMBO_DL_CURSOR = 0x800A39CCu;
inline constexpr uint32_t kFirstTask = 0x800BF1D8u + 0x68u;
inline constexpr uint32_t kTaskStride = 0x7A50u;
inline bool s_backdrop_group_open = true;
inline uint32_t s_panorama_start;

inline void emit_cmd(uint8_t* rdram, uint32_t w0, uint32_t w1) {
    const gpr cursor_address = (gpr)(int32_t)LAMBO_DL_CURSOR;
    const gpr cursor = MEM_W(0, cursor_address);
    MEM_W(0, cursor) = (int32_t)w0;
    MEM_W(4, cursor) = (int32_t)w1;
    MEM_W(0, cursor_address) = (int32_t)(cursor + 8);
}

inline void emit_group_commands(uint8_t* rdram, const GfxCommand* commands, int count) {
    for (int i = 0; i < count; ++i) {
        emit_cmd(rdram, commands[i].values.word0, commands[i].values.word1);
    }
}

inline void extend_panorama(uint8_t* rdram) {
    if (!s_backdrop_group_open) {
        return;
    }
    const float target_aspect = lambo_sky_target_aspect();
    if (!(target_aspect > 0.0f)) {
        return; // The diagnostic renderer has no extended-address sublists.
    }
    const auto word = [&](uint32_t address) -> int32_t& {
        return MEM_W(0, static_cast<gpr>(static_cast<int32_t>(address)));
    };
    const auto half = [&](uint32_t address) -> int16_t& {
        return MEM_H(0, static_cast<gpr>(static_cast<int32_t>(address)));
    };
    const int player = half(0x800CE6A6u);
    const int track = half(0x800CE794u);
    const int center = half(0x800987E0u);
    const uint32_t textures = word(0x80098238u);
    if (player < 0 || player > 4 || track < 0 || track >= 6 ||
        center < 0 || center >= 8 || textures < 0x80000000u || textures >= 0x80800000u - 0x294u) {
        return;
    }

    const uint32_t task = word(0x800A2BFCu);
    const uint32_t cursor_before = word(LAMBO_DL_CURSOR);
    // Reserve our three commands plus both original restoration commands.
    // Subtract from the verified end instead of adding to an untrusted cursor.
    if ((task != kFirstTask && task != kFirstTask + kTaskStride) ||
        (cursor_before & 7u) != 0 || cursor_before < task + 0x1C0u ||
        cursor_before > task + 0x79C0u - 40u ||
        (s_panorama_start & 7u) != 0 || s_panorama_start < task + 0x1C0u ||
        s_panorama_start > cursor_before) {
        return;
    }

    if (const uint32_t shell = lambo::wdc::active_sky(rdram)) {
        // Both viewport paths subsequently load the world view matrix at
        // task + 0xc0 + 64 * camera (0x80004ECC and 0x80005334).
        // Copy its orientation into the matrix reserved for the flat panorama.
        if (s_panorama_start < task + 0x1d8 || word(s_panorama_start - 16) != 0x01000040) return;
        const uint32_t matrix = 0x80000000u | static_cast<uint32_t>(word(s_panorama_start - 12));
        if (matrix < 0x800a6738 || matrix >= 0x800b6738 || (matrix - 0x800a6738) % 64) return;
        const int camera = half(0x800a2dbe);
        if (camera < 0 || camera >= 4) return;
        const uint32_t view = task + 0xc0 + camera * 64;
        for (unsigned i = 0; i < 16; ++i) {
            // The native projection clips beyond about 600 units. Scale the
            // shell into its depth range without changing any sightline.
            int32_t fixed = i == 15 ? 65536 : 0;
            if (i < 12 && i % 4 < 3) {
                fixed = (int32_t(half(view + i * 2)) * 65536 +
                         uint16_t(half(view + 32 + i * 2))) / 4;
            }
            half(matrix + i * 2) = static_cast<int16_t>(fixed >> 16);
            half(matrix + 32 + i * 2) = static_cast<int16_t>(fixed);
        }
        word(s_panorama_start - 16) = 0x01020040; // Load view including roll exactly once.
        word(LAMBO_DL_CURSOR) = s_panorama_start;
        GfxCommand extended{};
        gEXSetRDRAMExtended(&extended, 1);
        emit_group_commands(rdram, &extended, 1);
        emit_cmd(rdram, 0x06000000u, shell);
        gEXSetRDRAMExtended(&extended, 0);
        emit_group_commands(rdram, &extended, 1);
        return;
    }

    // Validate every texture before replacing any stock draws. A partial list
    // cannot provide continuous coverage.
    for (int tile = 0; tile < 16; ++tile) {
        const uint32_t image = word(textures + 0x254 + tile * 4);
        if (image < 0x80000000u || image > 0x80800000u - 4096u) return;
    }
    // USA emitter 0x8000F77C..F83C stores a float panorama coordinate modulo
    // 128 here; guTranslate consumes its negative at F8F8. Game-thread only.
    const int32_t phase_bits = word(0x80098E58u);
    float phase;
    std::memcpy(&phase, &phase_bits, sizeof(phase));
    if (!std::isfinite(phase) || phase < 0.0f || phase >= 128.0f) return;

    // Less than 180 degrees is visible: at most five tiles, subdivided so
    // affine N64 UV interpolation approximates the angular mapping closely.
    const bool night = lambo_night_active(rdram) != 0;
    const int divisions = night ? 4 : 1;
    const int columns_per_tile = night ? 8 : 1;
    const int image_rows = 2 * divisions;
    const int max_quads = (image_rows + 2) * 5 * kSkySlicesPerTile;
    const uint32_t buffer_size = max_quads * (64 + 9 * 8) + 96;
    static std::map<std::pair<uint32_t, int>, uint32_t> buffers;
    auto& buffer = buffers[{task, night ? player + 5 : player}];
    if (buffer == 0) {
        auto* allocation = static_cast<uint8_t*>(recomp::alloc(rdram, buffer_size));
        if (allocation == nullptr) {
            return; // Preserve the original sky if the extension cannot be allocated.
        }
        buffer = 0x80000000u + static_cast<uint32_t>(allocation - rdram);
    }
    // USA emitter passes this float to guTranslate at 0x8000F908.
    const int32_t vertical_bits = word(0x800A2F90u);
    float vertical_offset;
    std::memcpy(&vertical_offset, &vertical_bits, sizeof(vertical_offset));
    const int radius = lambo_sky_column_radius(lambo_camera_sky_vertical_fov(rdram),
        target_aspect, half(0x800CE6A4u) == 2, vertical_offset);
    uint32_t vertex = buffer;
    const uint32_t list = buffer + max_quads * 64;
    uint32_t cursor = list;
    const auto command = [&](uint32_t w0, uint32_t w1) {
        word(cursor) = static_cast<int32_t>(w0);
        word(cursor + 4) = static_cast<int32_t>(w1);
        cursor += 8;
    };
    const bool storm = lambo_rain_active(rdram) != 0;
    if (storm) {
        GfxCommand state{};
        gEXPushOtherMode(&state);
        command(state.values.word0, state.values.word1);
        command(0xBA000C02u, 0x00002000u); // Bilinear cloud sampling.
    }
    // Keep the existing coverage envelope independent of angular motion.
    const double left = lambo_sky_panorama_at_x(-radius * 128.0, phase);
    const double right = lambo_sky_panorama_at_x((radius + 1) * 128.0, phase);
    int quads = 0;
    for (int band = 0; band < image_rows + 2; ++band) {
        const bool cap = band >= image_rows;
        const int image_row = cap ? (band == image_rows ? 0 : image_rows-1) : band;
        const int row = image_row / divisions;
        const uint16_t mirrored = static_cast<uint16_t>(half(0x80089054u + track * 4 + row * 2));
        for (int slice = static_cast<int>(std::floor(left / kSkySliceWidth));
             slice < static_cast<int>(std::ceil(right / kSkySliceWidth)); ++slice) {
            // Do not commit a partial replacement if the coverage math ever
            // exceeds the allocation. The guest cursor is rewound only after
            // this loop, so returning here leaves the stock sky list intact.
            if (++quads > max_quads) {
                return;
            }
            const int column = static_cast<int>(std::floor(slice / double(kSkySlicesPerTile)));
            const double u0 = std::max(left, slice * kSkySliceWidth);
            const double u1 = std::min(right, (slice + 1) * kSkySliceWidth);
            const int tile = lambo_sky_tile_index(center, column);
            const uint32_t original_image = word(textures + 0x254 + row * 32 + tile * 4);
            const int subtile = (slice-column*kSkySlicesPerTile)*columns_per_tile/kSkySlicesPerTile;
            const uint32_t tile_image = night
                ? lambo::night::sky_tile(rdram,tile*columns_per_tile+subtile,image_row,track)
                : lambo_rain_sky(rdram,tile,row,original_image);
            if (!tile_image) return;
            // The two ROM vertex banks differ only in horizontal texture
            // orientation. Copy the middle quad, including colour and UVs.
            const uint32_t source = ((mirrored & (1u << tile)) ? 0x8011F5D0u : 0x8011F450u)
                + row * 192 + 64;
            for (int v = 0; v < 4; ++v) {
                // Caps duplicate only the top/bottom edge's UVs, so texture
                // detail stays at its original scale and edge pixels continue
                // beyond the artwork without wrapping another mountain/cloud.
                const int edge_vertex = row == 0 ? ((v == 0 || v == 3) ? 0 : 1)
                                                 : ((v == 0 || v == 3) ? 3 : 2);
                const int source_vertex = cap ? edge_vertex : v;
                for (int offset = 0; offset < 16; offset += 4) {
                    word(vertex + v * 16 + offset) = word(source + source_vertex * 16 + offset);
                }
                const double u = (v == 0 || v == 3) ? u1 : u0;
                half(vertex + v * 16) = static_cast<int16_t>(std::lround(lambo_sky_project_x(u, phase)));
                const double fraction = (u - column * 128.0) / 128.0;
                const int source_left = (source_vertex < 2) ? 1 : 2;
                const int source_right = (source_vertex < 2) ? 0 : 3;
                const double uv_left = half(source + source_left * 16 + 8);
                const double uv_right = half(source + source_right * 16 + 8);
                half(vertex + v * 16 + 8) = static_cast<int16_t>(std::lround(uv_left + fraction * (uv_right - uv_left)));
                if (tile_image != original_image)
                    half(vertex + v * 16 + 10) = source_vertex < 2 ? 31 * 32 : 0;
                if (night) {
                    half(vertex + v*16 + 8) = int16_t(std::lround((fraction*columns_per_tile-subtile)*31*32));
                    if (!cap) {
                        const int top=half(source+2), bottom=half(source+2*16+2);
                        const int step=image_row%divisions+(v>=2 ? 1 : 0);
                        half(vertex+v*16+2)=int16_t(top+(bottom-top)*step/divisions);
                    }
                }
                if (cap && ((row == 0 && v < 2) || (row == 1 && v >= 2))) {
                    half(vertex + v * 16 + 2) = row == 0 ? kSkyEdgeExtent : -kSkyEdgeExtent;
                }
            }
            // The night panorama uses 32x32 RGBA32 tiles for fine dark gradients.
            // Both formats use 4 KiB of TMEM and the same triangles as the original
            // emitter (0x8000FA48..0x8000FCDC), using vertex-cache slots 0..3.
            command(night ? 0xFD180000u : 0xFD100000u, tile_image);
            command(night ? 0xF5180000u : 0xF5100000u, night ? 0x07094050u : 0x07094060u);
            command(0xE6000000u, 0);
            command(0xF3000000u, night ? 0x073FF080u : 0x077FF080u);
            command(0xE7000000u, 0);
            command(night ? 0xF5181000u : 0xF5102000u, night ? 0x00094050u : 0x00094060u);
            command(0xF2000000u, night ? 0x0007C07Cu : 0x000FC07Cu);
            command(0x0400103Fu, vertex);
            command(0xB1000204u, 0x00040600u);
            vertex += 64;
        }
    }
    if (storm) {
        GfxCommand state{};
        gEXPopOtherMode(&state);
        command(state.values.word0, state.values.word1);
    }
    command(0xB8000000u, 0);

    word(LAMBO_DL_CURSOR) = static_cast<int32_t>(s_panorama_start);

    // The recomp heap is beyond the N64's 8 MiB. Bracket the sublist's absolute
    // KSEG0 pointers with RT64's extended-address mode; normal guest DLs retain
    // their original segmented addressing after the call.
    GfxCommand extended{};
    gEXSetRDRAMExtended(&extended, 1);
    emit_group_commands(rdram, &extended, 1);
    // F3D G_DL preserves bit 31, which RT64 needs for extended addresses.
    // gEXDisplayList stores only 28 address bits and would lose that marker.
    emit_cmd(rdram, 0x06000000u, list);
    gEXSetRDRAMExtended(&extended, 0);
    emit_group_commands(rdram, &extended, 1);
}

} // namespace sky_reference
