/* A finished picture waits for its screen refresh. The next frame must show it before drawing over it. */
#include "../miyoo/hh/gfx/gfx_pc.c"

void gfx_soft_set_alpha_cut(int threshold) { (void)threshold; }
void gfx_soft_set_cvg_x_alpha(bool on) { (void)on; }

static int shown;
static void nothing(void) {}
static void show(void) { shown++; }
static struct GfxWindowManagerAPI window = { .handle_events = nothing, .swap_buffers_begin = show, .swap_buffers_end = nothing };

int main(void) {
    gfx_wapi = &window;
    gfx_start_frame();
    if (shown != 0) { printf("FAIL: a picture was shown with none waiting\n"); return 1; }
    gfx_held = 1;
    gfx_start_frame();
    if (shown != 1 || gfx_held) { printf("FAIL: the waiting picture was shown %d times\n", shown); return 1; }
    return 0;
}
