#pragma once

#include "lambo_wdc.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <span>
#include <utility>

namespace lambo::wdc {

void reset_scene_memory();
uint32_t reserve_scene_memory(uint8_t* rdram, size_t size);

struct AnimatedImage {
    unsigned flags{};
    std::vector<float> times;
    std::vector<uint32_t> frames, commands;
};
using AnimatedImages = std::vector<AnimatedImage>;

// WDC leaves the video interface's gamma off unless the player turns on its "gamma
// correct" option (0x80024D38), and Lamborghini always turns it on. WDC scenery is
// drawn with an exponent that offsets it: 0 is WDC with that option off, 1 with it on.
// Patch 0081 reads the exponent, in hundredths, from K0 of G_SETCONVERT. A brightness
// that is not a number leaves the colours alone.
inline uint32_t scenery_exponent_command(double brightness) {
    if (!std::isfinite(brightness)) brightness = 1.0;
    const auto hundredths = static_cast<uint32_t>(std::lround(220.0 - 120.0 * std::clamp(brightness, 0.0, 1.0)));
    return 0xec000000 | (hundredths == 100 ? 0 : hundredths << 13);
}

// Keep guest pointers as relative byte offsets until the allocation succeeds.
class SceneLists {
    std::vector<uint32_t> words;
    std::vector<size_t> pointers;
    struct ImageSlot { uint32_t first; size_t animation; };
    struct Images { ImageSlot texels, palette; };
    ImageSlot image_slot(const std::vector<uint8_t>& pixels, const MaterialFrames& frames) {
        const auto first = image(pixels);
        if (frames.times.empty()) return {first, SIZE_MAX};
        const size_t index = animations.size();
        auto& binding = animations.emplace_back();
        binding.flags = frames.flags;
        binding.times = frames.times;
        for (size_t i = 0; i < frames.times.size(); ++i)
            binding.frames.push_back(image(std::span(frames.pixels).subspan(i * pixels.size(), pixels.size())));
        return {first, index};
    }
    void texture_address(const ImageSlot& slot) {
        if (slot.animation != SIZE_MAX) animations[slot.animation].commands.push_back(offset() + 4);
        address(0xfd100000, slot.first);
    }
    std::vector<Images> images;

    uint32_t offset() const { return static_cast<uint32_t>(words.size() * 4); }
    void emit(uint32_t op, uint32_t arg = 0) {
        words.push_back(op);
        words.push_back(arg);
    }
    void address(uint32_t op, uint32_t target) {
        pointers.push_back(words.size() + 1);
        emit(op, target);
    }
    uint32_t image(std::span<const uint8_t> data) {
        const auto start = offset();
        for (size_t i = 0; i < data.size(); i += 4) {
            uint32_t word = 0;
            for (size_t j = 0; j < 4 && i+j < data.size(); ++j)
                word |= uint32_t(data[i+j]) << (24 - 8*j);
            words.push_back(word);
        }
        if (words.size() % 2) words.push_back(0);
        return start;
    }
    void material(const Scene& scene, uint16_t id) {
        emit(0xe7000000);
        if (id == untextured) {
            emit(0xbb000000);
            emit(0xfcffffff, 0xfffe793c);
            return;
        }
        const auto& t = scene.textures[id];
        emit(0xba000e02, t.palette.empty() ? 0 : 0x8000);
        if (!t.palette.empty()) {
            texture_address(images[id].palette);
            emit(0xf5100100, 0x06000000);
            emit(0xe6000000);
            emit(0xf0000000, t.load_tlut);
            emit(0xe7000000);
        }
        texture_address(images[id].texels);
        emit(0xf5100000, 0x07000000);
        emit(0xe6000000);
        emit(0xf3000000, t.load_block);
        emit(0xe7000000);
        emit(t.tile_w0, t.tile_w1);
        emit(t.size_w0, t.size_w1);
        emit(0xbb000001, 0xffffffff);
        // WDC's two-cycle combiner either shades the texture with the vertex
        // color or interpolates the material's own primitive/environment pair.
        // Both texture inputs address the finest tile in this non-LOD pass.
        emit(t.tile_w0, t.tile_w1 | 0x01000000);
        emit(t.size_w0, t.size_w1 | 0x01000000);
        emit(0xfa001700, t.primitive);
        emit(0xfb000000, t.environment);
        emit(t.combine_w0, t.combine_w1);
    }
public:
    AnimatedImages animations;
    std::vector<uint32_t> exponents; // Commands that take scenery_exponent_command.
    std::array<uint32_t, actors_row + 1> rows{};
    uint32_t billboard_matrices{};

    bool install(uint8_t* rdram, const Course& course) {
        const auto& scene = course.scene;
        if (scene.triangles.empty()) return false;
        for (const auto& t : scene.textures)
            images.push_back({image_slot(t.texels, t.texel_frames), image_slot(t.palette, t.palette_frames)});
        std::array<std::vector<const SceneTriangle*>, actors_row + 1> sectors;
        // The producer writes one orientation and translation per child for each
        // of the four viewports in each of the two fenced graphics-task slots.
        billboard_matrices = offset();
        words.resize(words.size() + (scene.billboard_pivots.size() + scene.actor_joints.size()) * 8 * 16);
        for (const auto& t : scene.triangles) {
            if (t.row >= sectors.size() || (t.texture != untextured && t.texture >= images.size()) ||
                t.billboard > (t.row == actors_row ? scene.actor_joints.size() : scene.billboard_pivots.size())) return false;
            sectors[t.row].push_back(&t);
        }
        for (size_t row = 0; row < sectors.size(); ++row) {
            auto& triangles = sectors[row];
            std::stable_sort(triangles.begin(), triangles.end(), [](auto a, auto b) {
                return std::pair{a->billboard, a->texture} < std::pair{b->billboard, b->texture};
            });
            const uint32_t vertices = offset();
            for (const auto* tri : triangles) {
                for (const auto& v : tri->vertices) {
                    emit((uint32_t(uint16_t(v.x)) << 16) | uint16_t(v.y), uint32_t(uint16_t(v.z)) << 16);
                    emit((uint32_t(uint16_t(v.s)) << 16) | uint16_t(v.t),
                         (uint32_t(v.r) << 24) | (uint32_t(v.g) << 16) | (uint32_t(v.b) << 8) | v.a);
                }
            }
            // Surrounding mountains and buildings can extend past a race sector's
            // signed vertex range. RT64 can load their original positions alongside
            // the standard vertex records used for texture coordinates and color.
            const bool wide = std::any_of(triangles.begin(), triangles.end(), [](auto triangle) {
                return std::any_of(triangle->vertices.begin(), triangle->vertices.end(), [](const SceneVertex& v) {
                    return !std::in_range<int16_t>(v.x) || !std::in_range<int16_t>(v.y) || !std::in_range<int16_t>(v.z);
                });
            });
            const uint32_t positions = offset();
            if (wide) {
                for (const auto* tri : triangles) {
                    for (const auto& v : tri->vertices) {
                        for (int32_t axis : {v.x, v.y, v.z})
                            words.push_back(std::bit_cast<uint32_t>(static_cast<float>(axis)));
                    }
                }
                if (words.size() % 2) words.push_back(0);
            }
            // The guest applies the signed 16-bit part of the sector translation.
            // Complete it at float precision before drawing a distant sector.
            auto residual = [&](size_t axis) -> int32_t {
                if (row >= sky_row) return 0;
                uint32_t value = 0;
                for (size_t i = 0; i < 4; ++i)
                    value = (value << 8) | course.row_residuals[row * 8 + axis * 4 + i];
                return std::bit_cast<int32_t>(value);
            };
            const int32_t dx = residual(0), dz = residual(1);
            const uint32_t translation = offset();
            if (dx || dz) {
                const std::array<float, 16> matrix{1,0,0,0, 0,1,0,0, 0,0,1,0,
                                                    static_cast<float>(dx),0,static_cast<float>(dz),1};
                for (float value : matrix) words.push_back(std::bit_cast<uint32_t>(value));
            }
            rows[row] = offset();
            if (dx || dz) {
                // RT64 matrixFloatV1 XORs the F3DEX push bit (4).
                emit(0x64000030, 0);
                address(0, translation);
            }
            emit(0x64000019); // RT64 push other mode, combiner, geometry mode
            emit(0x6400001b);
            emit(0x64000029);
            emit(0x6400001f); // Environment, blend and primitive colors.
            emit(0x64000021);
            emit(0x64000027);
            emit(0xe7000000);
            emit(0xb6000000, 0xffffffff);
            // WDC's world face builder rejects back-facing triangles in screen
            // space (0x80027248, 0x80027628). Both sides of signs occupy the
            // same plane and carry separate materials.
            emit(0xb7000000, row == sky_row ? 0x204 : 0x2205);
            emit(0xba000020, row == sky_row ? 0x00082000 : 0x00182000); // Bilinear, perspective-correct.
            emit(0xb9000020, row == sky_row ? 0x00552048 : 0x00552079); // AA Z-buffered cutout surfaces.
            emit(0xf9000000, 0x00000080);
            exponents.push_back(offset());
            emit(scenery_exponent_command(0));
            if (wide) {
                emit(0x64000031, 1); // gEXSetVertexSegment(G_EX_VERTEX_POSITION)
                pointers.push_back(words.size());
                pointers.push_back(words.size() + 1);
                emit(positions, vertices);
            }
            uint16_t current_instance = 0;
            for (size_t first = 0; first < triangles.size();) {
                const uint16_t instance = triangles[first]->billboard;
                if (instance != current_instance) {
                    if (current_instance) emit(0xbd000000);
                    if (instance) {
                        emit(0x64000030, 0);
                        const size_t bank = row == actors_row ? scene.billboard_pivots.size() : 0;
                        emit(0, 0x0f000000 | static_cast<uint32_t>((bank + instance - 1) * 64));
                    }
                    current_instance = instance;
                }
                const uint16_t id = triangles[first]->texture;
                material(scene, id);
                do {
                    size_t count = 1;
                    while (count < 10 && first + count < triangles.size() && triangles[first + count]->texture == id &&
                           triangles[first + count]->billboard == instance) ++count;
                    const unsigned n = static_cast<unsigned>(count * 3);
                    address(0x04000000 | (n << 10) | (n * 16 - 1), vertices + first * 48);
                    for (size_t i = 0; i < count; ++i) {
                        const unsigned a = static_cast<unsigned>(i * 6);
                        emit(0xbf000000, (a << 16) | ((a + 2) << 8) | (a + 4));
                    }
                    first += count;
                } while (first < triangles.size() && triangles[first]->texture == id && triangles[first]->billboard == instance);
            }
            if (current_instance) emit(0xbd000000);
            emit(0xe7000000);
            emit(0xec000000);
            if (wide) {
                emit(0x64000031, 0);
                emit(0, 0);
            }
            emit(0x64000028);
            emit(0x64000022);
            emit(0x64000020);
            emit(0x6400002a); // RT64 pop geometry mode, combiner, other mode
            emit(0x6400001c);
            emit(0x6400001a);
            emit(0xbb000000);
            if (dx || dz) emit(0xbd000000); // pop modelview
            emit(0xb8000000);
        }
        const uint32_t base = reserve_scene_memory(rdram, words.size() * 4);
        if (!base) return false;
        for (auto& anim : animations) {
            for (auto& pos : anim.commands) pos += base;
            for (auto& pos : anim.frames) pos += base;
        }
        for (auto& pos : exponents) pos += base;
        for (const size_t i : pointers) words[i] += base;
        for (auto& row : rows) row += base;
        billboard_matrices += base;
        std::memcpy(rdram + (base - 0x80000000u), words.data(), words.size() * 4);
        return true;
    }
};

} // namespace lambo::wdc
