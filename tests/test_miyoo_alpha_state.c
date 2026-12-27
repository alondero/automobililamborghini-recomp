/* Runs display-list commands through the interpreter and records the alpha threshold each batch is drawn with. */
#include "../miyoo/hh/gfx/gfx_pc.c"

static int failures;
#define CHECK(cond) do { if (!(cond)) { printf("FAIL line %d: %s\n", __LINE__, #cond); failures++; } } while (0)

static int cut_now = -99, cuts[8], ncuts;
static bool coverage_now, coverages[8];
void gfx_soft_set_alpha_cut(int threshold) { cut_now = threshold; }
void gfx_soft_set_cvg_x_alpha(bool on) { coverage_now = on; }

static struct ShaderProgram program;
static uint32_t program_id;
static void nothing(void) {}
static bool yes(void) { return true; }
static void on_shader(struct ShaderProgram *p) { (void)p; }
static struct ShaderProgram *make_shader(uint32_t id) { program_id = id; return &program; }
static struct ShaderProgram *find_shader(uint32_t id) { return program_id == id ? &program : NULL; }
static void shader_info(struct ShaderProgram *p, uint8_t *inputs, bool used[2]) { (void)p; *inputs = 1; used[0] = used[1] = false; }
static void on_bool(bool on) { (void)on; }
static void on_rect(int x, int y, int w, int h) { (void)x; (void)y; (void)w; (void)h; }
static void on_draw(float *v, size_t n, size_t tris) {
    (void)v; (void)n; (void)tris;
    if (ncuts < 8) { coverages[ncuts] = coverage_now; cuts[ncuts++] = cut_now; }
}
static struct GfxRenderingAPI recorder = {
    .unload_shader = on_shader, .load_shader = on_shader, .create_and_load_new_shader = make_shader,
    .lookup_shader = find_shader, .shader_get_info = shader_info, .set_depth_test = on_bool, .set_depth_mask = on_bool,
    .set_zmode_decal = on_bool, .set_viewport = on_rect, .set_scissor = on_rect, .set_use_alpha = on_bool,
    .draw_triangles = on_draw, .z_is_from_0_to_1 = yes, .init = nothing, .start_frame = nothing, .end_frame = nothing,
};

#define CMD(op, w1) { .words = { (uint32_t)(uint8_t)(op) << 24, (w1) } }
#define TRIANGLE CMD(G_TRI1, 0 << 16 | 2 << 8 | 4)
#define BLEND_ALPHA(a) CMD(G_SETBLENDCOLOR, (a))
#define END CMD(G_ENDDL, 0)

static void run(Gfx *list, uint32_t mode_l, uint32_t mode_h) {
    rdp.other_mode_l = mode_l; rdp.other_mode_h = mode_h;
    tri_state.valid = false;
    ncuts = 0;
    gfx_run_dl(list);
    gfx_flush();
}

/* The threshold is part of the draw: a new one between two triangles ends the first batch. */
static void a_new_blend_alpha_reaches_the_next_triangle(void) {
    Gfx list[] = { BLEND_ALPHA(0x20), TRIANGLE, BLEND_ALPHA(0x80), TRIANGLE, END };
    run(list, G_AC_THRESHOLD, 0);
    CHECK(ncuts == 2 && cuts[0] == 0x20 && cuts[1] == 0x80);
}

static void the_same_blend_alpha_keeps_the_batch(void) {
    Gfx list[] = { BLEND_ALPHA(0x20), TRIANGLE, BLEND_ALPHA(0x20), TRIANGLE, END };
    run(list, G_AC_THRESHOLD, 0);
    CHECK(ncuts == 1 && cuts[0] == 0x20);
}

static void a_zero_threshold_is_not_a_missing_one(void) {
    Gfx list[] = { BLEND_ALPHA(0), TRIANGLE, END };
    run(list, G_AC_THRESHOLD, 0);
    CHECK(ncuts == 1 && cuts[0] == 0);
    run(list, 0, 0);
    CHECK(ncuts == 1 && cuts[0] == -1);
}

static void coverage_edges_keep_the_threshold(void) {
    Gfx list[] = { BLEND_ALPHA(0x80), TRIANGLE, END };
    run(list, G_AC_THRESHOLD | CVG_X_ALPHA, 0);
    CHECK(ncuts == 1 && cuts[0] == 0x80 && coverages[0]);
    run(list, G_AC_THRESHOLD, 0);
    CHECK(ncuts == 1 && cuts[0] == 0x80 && !coverages[0]);
}

int main(void) {
    static const float at[3][2] = { { -0.5f, -0.5f }, { 0.5f, -0.5f }, { 0.0f, 0.5f } };
    gfx_rapi = &recorder;
    gfx_current_dimensions.width = 320; gfx_current_dimensions.height = 240;
    for (int i = 0; i < 3; i++) {
        struct LoadedVertex *v = &rsp.loaded_vertices[i];
        v->x = v->_x = at[i][0]; v->y = v->_y = at[i][1]; v->w = v->_w = 1.0f;
        v->color.r = v->color.g = v->color.b = v->color.a = 255;
    }
    a_new_blend_alpha_reaches_the_next_triangle();
    the_same_blend_alpha_keeps_the_batch();
    a_zero_threshold_is_not_a_missing_one();
    coverage_edges_keep_the_threshold();
    return failures != 0;
}
