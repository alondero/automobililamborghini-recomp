/* Two threads ask for the same texture's least alpha, as the two drawing threads do. Run under ThreadSanitizer. */
#include <pthread.h>
#include <stdlib.h>
#include "../miyoo/hh/gfx/gfx_soft.c"

struct GfxDimensions gfx_current_dimensions = { 32, 32, 1.0f };
const void *gfx_last_tri_cmd;
uint32_t gPortProfFrame[PROF_COUNT];
int gfx_trace_frames;
int gfx_pc_frame_w(void) { return 32; }
void port_fb_tile_note(void *target, unsigned int bytes) { (void)target; (void)bytes; }
void port_log(const char *format, ...) { (void)format; }
void port_log_always(const char *format, ...) { (void)format; }
uint32_t port_time_us(void) { return 0; }

static void *ask(void *wrong) {
    for (uint32_t id = 1; id < 64; id++) if (alpha_low(id, &sTex[id]) != 7) *(int *)wrong = 1;
    return NULL;
}

int main(void) {
    static uint32_t texels[4] = { 0xFF000000u, 0x07000000u, 0x80000000u, 0x09000000u };
    int wrong[2] = { 0, 0 };
    pthread_t other;
    for (int id = 1; id < 64; id++) { sTex[id].px = texels; sTex[id].w = sTex[id].h = 2; }
    pthread_create(&other, NULL, ask, &wrong[1]);
    ask(&wrong[0]);
    pthread_join(other, NULL);
    return wrong[0] || wrong[1];
}
