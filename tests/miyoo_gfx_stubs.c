/* What the Miyoo display-list interpreter calls outside itself, for tests/test_miyoo_alpha_state.c. */
#include <stdbool.h>
#include <stdint.h>

char __assets_start[1], __assets_end[1], _ftext[1], _fbss[1];
float identity_matrix[4][4] = { { 1, 0, 0, 0 }, { 0, 1, 0, 0 }, { 0, 0, 1, 0 }, { 0, 0, 0, 1 } };
int gfx_soft_2d_bilin, gfx_soft_cimg_32, gfx_soft_last_frame_had_3d, gfx_soft_rect_flip;
uint32_t gfx_soft_spanskip_px, gfx_soft_spanskip_spans;
unsigned int hh_vicount;
void hh_gfx_before_swap(void) {}
void port_gfx_overlay(void) {}
void port_log(const char *format, ...) { (void)format; }
void *port_seg_to_ptr(uintptr_t address) { return (void *)address; }
uint32_t port_time_us(void) { return 0; }
int gfx_vram_space_available(void) { return 1; }
void gfx_scegu_draw_triangles_2d() {}
void gfx_scegu_note_persp() {}
void gfx_scegu_reset_texfunc_add(void) {}
void gfx_scegu_set_force_in(bool on) { (void)on; }
void gfx_scegu_set_lod_level(int level) { (void)level; }
void gfx_scegu_set_n64_filter(bool on, bool lod) { (void)on; (void)lod; }
void gfx_scegu_set_phase() {}
void gfx_scegu_set_sky_pass() {}
void gfx_scegu_set_tex_lerp(bool on, uint8_t r, uint8_t g, uint8_t b) { (void)on; (void)r; (void)g; (void)b; }
void gfx_scegu_set_texfunc_add(bool on) { (void)on; }
void gfx_scegu_set_ui_mode(bool on) { (void)on; }
void gfx_scegu_sync_pending() {}
void gfx_soft_blend_textures() {}
void gfx_soft_cimg_load(uint32_t address, int width) { (void)address; (void)width; }
void gfx_soft_cimg_store(uint32_t address, int width) { (void)address; (void)width; }
void gfx_soft_draw_bg() {}
void gfx_soft_dump_ppm(const char *path) { (void)path; }
bool gfx_soft_nearw_on() { return false; }
bool gfx_soft_pshade_on() { return false; }
void gfx_soft_set_fpmodel(bool on) { (void)on; }
void gfx_soft_set_grain() {}
void gfx_soft_set_own_edges(bool on) { (void)on; }
void texman_bind_tex() {}
bool texman_can_hold() { return true; }
void texman_clear(void) {}
int texman_usage_percent() { return 0; }
