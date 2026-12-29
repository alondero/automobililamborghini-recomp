#ifndef LAMBO_GUEST_TYPES_H
#define LAMBO_GUEST_TYPES_H

#include "function_names.h"

/* Base types and address accessors for every guest source. All of guest/
 * compiles for the big-endian MIPS guest, so an accessor is a plain load or
 * store of guest memory. None of it is ever cast over host RDRAM. */
typedef signed long long s64;
typedef unsigned long long u64;
typedef signed char s8;
typedef unsigned char u8;
typedef signed short s16;
typedef unsigned short u16;
typedef signed int s32;
typedef unsigned int u32;
typedef float f32;
typedef double f64;
_Static_assert(sizeof(s16) == 2 && sizeof(s32) == 4 && sizeof(s64) == 8, "integer widths");
_Static_assert(sizeof(f32) == 4 && sizeof(f64) == 8 && sizeof(void *) == 4, "float and pointer widths");

/* One value at a guest address. */
#define S8_AT(address) (*(s8 *)(u32)(address))
#define U8_AT(address) (*(u8 *)(u32)(address))
#define S16_AT(address) (*(s16 *)(u32)(address))
#define U16_AT(address) (*(u16 *)(u32)(address))
#define S32_AT(address) (*(s32 *)(u32)(address))
#define U32_AT(address) (*(u32 *)(u32)(address))
#define U64_AT(address) (*(u64 *)(u32)(address))
#define F32_AT(address) (*(f32 *)(u32)(address))
#define F64_AT(address) (*(f64 *)(u32)(address))

/* An array at a guest address. */
#define S8S(address) ((s8 *)(u32)(address))
#define U8S(address) ((u8 *)(u32)(address))
#define S16S(address) ((s16 *)(u32)(address))
#define U16S(address) ((u16 *)(u32)(address))
#define S32S(address) ((s32 *)(u32)(address))
#define U32S(address) ((u32 *)(u32)(address))
#define F32S(address) ((f32 *)(u32)(address))

/* One element of an array of halfwords. The index is signed. */
#define HALF(base, index) S16_AT((base) + (u32)((s32)(index) * 2))
#define UHALF(base, index) U16_AT((base) + (u32)((s32)(index) * 2))

#endif
