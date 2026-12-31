/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The Ogg Vorbis decoder that RT64 ships, built once for the music player. */
#if defined(__GNUC__)
#pragma GCC diagnostic ignored "-Wall"
#pragma GCC diagnostic ignored "-Wextra"
#endif
#define STB_VORBIS_NO_PUSHDATA_API
#include "stb_vorbis.c"
