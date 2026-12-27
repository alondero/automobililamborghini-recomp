/* Draws triangles with the software rasteriser and checks which pixels reach the picture and the depth buffer. */
#include <stdlib.h>
#ifdef _WIN32
#define aligned_alloc(alignment, size) malloc(size)
#endif
#include "../miyoo/hh/gfx/gfx_soft.c"

static int failures;
#define CHECK(cond) do { if (!(cond)) { printf("FAIL line %d: %s\n", __LINE__, #cond); failures++; } } while (0)

struct GfxDimensions gfx_current_dimensions = { 32, 32, 1.0f };
const void *gfx_last_tri_cmd;
uint32_t gPortProfFrame[PROF_COUNT];
int gfx_trace_frames;
int gfx_pc_frame_w(void) { return 32; }
void port_fb_tile_note(void *target, unsigned int bytes) { (void)target; (void)bytes; }
void port_log(const char *format, ...) { (void)format; }
void port_log_always(const char *format, ...) { (void)format; }
uint32_t port_time_us(void) { return 0; }

enum { AT = 16 * 32 + 16, BACK = 0xFF000000u, FAR = 0xFFFF };

/* One triangle over the middle of the target, white at the given alpha. */
static void draw(int threshold, bool coverage, bool writes_depth, uint8_t alpha) {
    SoftVtx v[3] = { { .x = 2, .y = 2 }, { .x = 30, .y = 2, .u = 1 }, { .x = 16, .y = 30, .v = 1 } };
    for (int i = 0; i < 3; i++) { v[i].z = 0.5f; v[i].invw = 1.0f; v[i].r = v[i].g = v[i].b = 255; v[i].a = alpha; }
    for (int i = 0; i < 32 * 32; i++) { sFB[i] = BACK; sZB[i] = FAR; }
    sDepthTest = sDepthMask = writes_depth;
    sUseAlpha = true;
    gfx_soft_set_alpha_cut(threshold);
    gfx_soft_set_cvg_x_alpha(coverage);
    rs_now();
    raster_tri(&v[0], &v[1], &v[2], writes_depth);
}
static bool drawn(void) { return sFB[AT] != BACK; }
static bool depth_written(void) { return sZB[AT] != FAR; }

static void a_zero_threshold_passes_clear_pixels_to_the_depth_buffer(void) {
    draw(0, false, true, 0);
    CHECK(depth_written() && !drawn());
    draw(1, false, true, 0);
    CHECK(!depth_written() && !drawn());
}

static void the_threshold_cuts_below_itself(void) {
    draw(0x20, false, true, 0x1F);
    CHECK(!drawn() && !depth_written());
    draw(0x20, false, true, 0x20);
    CHECK(drawn() && depth_written());
}

static void a_strict_threshold_also_cuts_coverage_edges(void) {
    draw(0x80, true, true, 0x7F);
    CHECK(!drawn() && !depth_written());
    draw(0x80, true, true, 0x80);
    CHECK(drawn() && depth_written());
    draw(0x20, true, true, 0x30);
    CHECK(drawn());
}

/* The fast rows skip spans of clear texels. A clear texel that passes the compare still writes its depth. */
static void a_zero_threshold_passes_clear_texels_to_the_depth_buffer(struct ShaderProgram *shader) {
    static uint32_t clear[32 * 32];
    sTex[1].valid = true; sTex[1].px = clear; sTex[1].w = sTex[1].h = 32;
    sBoundTex[0] = 1;
    shader->rgb_tex = shader->a_tex = shader->cc.used_textures[0] = true;
    for (int smooth = 0; smooth < 2; smooth++) {
        gfx_soft_bilinear = smooth;
        draw(0, false, true, 255);
        CHECK(depth_written() && !drawn());
        draw(1, false, true, 255);
        CHECK(!depth_written() && !drawn());
    }
}

int main(void) {
    static struct ShaderProgram shader;
    gfx_soft_init();
    sVpW = sVpH = sScX1 = sScY1 = 32;
    shader.cc.opt_alpha = shader.cc.opt_texture_edge = true;
    shader.rgb_in = shader.a_in = true;
    sCurShader = &shader;
    CHECK(sW == 32 && sH == 32);
    a_zero_threshold_passes_clear_pixels_to_the_depth_buffer();
    the_threshold_cuts_below_itself();
    a_strict_threshold_also_cuts_coverage_edges();
    a_zero_threshold_passes_clear_texels_to_the_depth_buffer(&shader);
    return failures != 0;
}
