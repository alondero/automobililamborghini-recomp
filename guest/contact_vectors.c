#include "car_bodies.h"

/* Recovered USA vector helpers of the car contact step, runtime
 * 0x800631F8..0x80063694 and 0x800641E0..0x800642EC. Vectors are in z, x, y
 * order and lie in the ground plane: the sums and differences set y to 0.
 * Evidence: docs/contact-math-source.md. */

#define SHORTEST_CROSS F64_AT(0x8008e810u)      /* 0.01 */
#define SMALLEST_DOT F64_AT(0x8008e818u)        /* 0.01 */
#define SHORTEST_VECTOR F64_AT(0x8008e820u)     /* 0.01 */

void build_vector(f32 z, f32 x, f32 y, Flat *result);

/* to - from */
__attribute__((noinline, section(".recomp_patch")))
Flat vector_difference(Flat from, Flat to) {
    return (Flat){to.z - from.z, to.x - from.x, 0.0f};
}

/* Sum. Nothing in the game calls it. */
__attribute__((noinline, section(".recomp_patch")))
Flat vector_sum(Flat a, Flat b) {
    return (Flat){b.z + a.z, b.x + a.x, 0.0f};
}

/* Difference of two vectors in memory. Nothing in the game calls it. */
__attribute__((noinline, section(".recomp_patch")))
Flat vector_difference_in_memory(const Flat *from, const Flat *to) {
    return (Flat){to->z - from->z, to->x - from->x, 0.0f};
}

/* Cross product; a very short one becomes 0. */
__attribute__((noinline, section(".recomp_patch")))
Flat cross_product(Flat a, Flat b) {
    Flat cross = {
        a.x * b.y - b.x * a.y,
        b.z * a.y - a.z * b.y,
        a.z * b.x - b.z * a.x,
    };
    if ((f64)vector_length(cross) < SHORTEST_CROSS) cross = (Flat){0.0f, 0.0f, 0.0f};
    return cross;
}

/* Dot product; a very small one becomes 0. */
__attribute__((noinline, section(".recomp_patch")))
f32 dot_product(Flat a, Flat b) {
    const f32 dot = a.z * b.z + a.x * b.x + a.y * b.y;
    return (f64)absolute_value(dot) < SMALLEST_DOT ? 0.0f : dot;
}

__attribute__((noinline, section(".recomp_patch")))
void build_vector(f32 z, f32 x, f32 y, Flat *result) {
    result->z = z;
    result->x = x;
    result->y = y;
}

/* Copies a vector. Nothing in the game calls it. */
__attribute__((noinline, section(".recomp_patch")))
void copy_vector(const Flat *from, Flat *to) {
    to->z = from->z;
    to->x = from->x;
    to->y = from->y;
}

__attribute__((noinline, section(".recomp_patch")))
void store_vector(Flat from, Flat *to) {
    to->z = from.z;
    to->x = from.x;
    to->y = from.y;
}

/* Makes the length 1; a very short vector becomes 0. */
__attribute__((noinline, section(".recomp_patch")))
void normalize_vector(Flat *vector) {
    const f32 length = vector_length(*vector);
    if (SHORTEST_VECTOR < (f64)length) {
        vector->z /= length;
        vector->x /= length;
        vector->y /= length;
    } else {
        build_vector(0.0f, 0.0f, 0.0f, vector);
    }
}

__attribute__((noinline, section(".recomp_patch")))
f32 vector_length(Flat vector) {
    const f32 square = vector.z * vector.z + vector.x * vector.x + vector.y * vector.y;
    f32 root;
    __asm__("sqrt.s %0, %1" : "=f"(root) : "f"(square));
    return root;
}

/* Distance from a point to the farthest of four corners. Nothing in the game
 * calls it; a car's radius is a constant instead. */
__attribute__((noinline, section(".recomp_patch")))
f32 farthest_corner_distance(const Flat *corner, Flat point) {
    f32 farthest = 0.0f;
    for (s32 i = 0; i < WHEELS; ++i) {
        const f32 distance = vector_length(vector_difference(point, corner[i]));
        if (farthest < distance) farthest = distance;
    }
    return farthest;
}
