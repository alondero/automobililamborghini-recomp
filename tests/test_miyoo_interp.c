/* The in-between picture (miyoo/hh/hh_interp.c): what is blended, how, and what is left alone. */
#undef NDEBUG
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "hh_interp.h"

typedef float M[4][4];
static int near(float a, float b) { return fabsf(a - b) < 1e-3f; }
static void place(M m, float turn, float scale, float x, float z)
{
    memset(m, 0, sizeof(M));
    m[0][0] = cosf(turn) * scale; m[0][2] = -sinf(turn) * scale;
    m[1][1] = scale;
    m[2][0] = sinf(turn) * scale; m[2][2] = cosf(turn) * scale;
    m[3][0] = x; m[3][2] = z; m[3][3] = 1;
}
/* A camera at (x, z) turned by an angle: the inverse of its own placement. */
static void look(M m, float turn, float x, float z)
{
    M p;
    int r, c;
    place(p, turn, 1, 0, 0);
    memset(m, 0, sizeof(M));
    for (r = 0; r < 3; r++) for (c = 0; c < 3; c++) m[r][c] = p[c][r];
    for (c = 0; c < 3; c++) m[3][c] = -(x * p[c][0] + z * p[c][2]);
    m[3][3] = 1;
}
static void same(M a, M b) { int r, c; for (r = 0; r < 4; r++) for (c = 0; c < 4; c++) assert(near(a[r][c], b[r][c])); }

struct scene { M lens, view, sky, body, wheel, loose; int cut, twice; };
static struct scene drawn;
static void draw(const struct scene *s, int between)
{
    drawn = *s;
    hh_interp_draw(between);
    hh_interp_matrix(1, 1, drawn.lens);
    hh_interp_matrix(1, 0, drawn.view);
    if (s->cut) hh_interp_group(HH_INTERP_CUT);
    hh_interp_group(HH_INTERP_SKY(0)); hh_interp_matrix(0, 1, drawn.sky);
    hh_interp_group(HH_INTERP_NONE); hh_interp_matrix(0, 1, drawn.loose);
    hh_interp_group(HH_INTERP_OBJECT(0, 7)); hh_interp_matrix(0, 1, drawn.body); hh_interp_matrix(0, 0, drawn.wheel);
    if (s->twice) { hh_interp_group(HH_INTERP_OBJECT(0, 7)); hh_interp_matrix(0, 1, drawn.loose); }
    hh_interp_group(HH_INTERP_NONE);
    hh_interp_draw_end();
}
static void make(struct scene *s, float turn, float x)
{
    memset(s, 0, sizeof(*s));
    place(s->lens, 0, 2 + x, 0, 1);
    look(s->view, turn, 1000 + x, 2000);
    place(s->sky, 0, 1, x, 0);
    place(s->body, turn, 0.01f, x, 5);
    place(s->wheel, turn * 4, 1, 0.5f, 0);
    place(s->loose, turn, 1, x, x);
}

int main(void)
{
    struct scene a, b, want;
    struct hh_interp_pace pace = { 0, 0, 0 };
    int i;

    make(&a, 0.1f, 2); make(&b, 0.3f, 4); make(&want, 0.2f, 3);
    hh_interp_step(1); draw(&a, 1); same(drawn.body, a.body); draw(&a, 0); same(drawn.body, a.body); /* no step before */
    hh_interp_step(1); draw(&b, 1);
    same(drawn.view, want.view);   /* the camera halfway along its path, not swung about the origin */
    same(drawn.body, want.body);   /* half the turn, the same size */
    same(drawn.wheel, want.wheel);
    same(drawn.sky, want.sky);
    same(drawn.lens, b.lens);
    same(drawn.loose, b.loose);    /* no tag */
    draw(&b, 0); same(drawn.view, b.view); same(drawn.body, b.body); /* the game's own picture */

    /* the partner is the step before, also when that was drawn once */
    hh_interp_step(1); draw(&a, 0); hh_interp_step(1); draw(&b, 1); same(drawn.body, want.body);

    /* a wheel turned by more than a quarter, the sky starting again, an object drawn twice */
    place(b.wheel, 0.4f + 2.0f, 1, 0.5f, 0); place(a.sky, 0, 1, 127, 0); place(b.sky, 0, 1, 1, 0); b.twice = 1;
    hh_interp_step(1); draw(&a, 0); hh_interp_step(1); draw(&b, 1);
    same(drawn.wheel, b.wheel); assert(near(drawn.sky[3][0], 0)); same(drawn.loose, b.loose);

    /* what stands still is drawn exactly as it is, also with the game's fixed-point matrices */
    for (i = 0; i < 16; i++) a.view[i / 4][i % 4] = floorf(a.view[i / 4][i % 4] * 65536) / 65536 + (i % 4 < 3 ? 3e-5f : 0);
    hh_interp_step(1); draw(&a, 0); hh_interp_step(1); draw(&a, 1);
    assert(memcmp(drawn.view, a.view, sizeof(M)) == 0 && memcmp(drawn.body, a.body, sizeof(M)) == 0);

    b.cut = 1;
    hh_interp_step(1); draw(&a, 0); hh_interp_step(1); draw(&b, 1);
    same(drawn.body, b.body); same(drawn.sky, b.sky);

    b.cut = 0;                     /* a menu between, or a loaded state */
    hh_interp_step(1); draw(&a, 0); hh_interp_step(0); draw(&a, 0); hh_interp_step(1); draw(&b, 1);
    same(drawn.body, b.body); same(drawn.view, b.view);
    hh_interp_step(1); draw(&a, 0); hh_interp_reset(); hh_interp_step(1); draw(&b, 1); same(drawn.body, b.body);

    /* more matrices than there is room for */
    hh_interp_step(1); hh_interp_draw(0); hh_interp_group(1);
    for (i = 0; i < 5000; i++) { hh_interp_matrix(0, 1, a.body); hh_interp_matrix(1, 1, a.lens); }
    hh_interp_draw_end();
    hh_interp_step(1); hh_interp_draw(1); hh_interp_group(1);
    for (i = 0; i < 5000; i++) hh_interp_matrix(0, 1, a.body);
    hh_interp_draw_end();

    /* one slow step is forgiven, two are not; two fast seconds bring the option back */
    hh_interp_pace_add(&pace, 1, 40000); assert(hh_interp_pace_double(&pace));
    hh_interp_pace_add(&pace, 1, 20000); hh_interp_pace_add(&pace, 1, 40000); assert(hh_interp_pace_double(&pace));
    hh_interp_pace_add(&pace, 1, 40000); assert(!hh_interp_pace_double(&pace));
    for (i = 0; i < 59; i++) hh_interp_pace_add(&pace, 0, 10000);
    hh_interp_pace_add(&pace, 0, 20000);
    for (i = 0; i < 59; i++) hh_interp_pace_add(&pace, 0, 10000);
    assert(!hh_interp_pace_double(&pace));
    hh_interp_pace_add(&pace, 0, 10000); assert(hh_interp_pace_double(&pace));
    puts("miyoo interpolation: ok");
    return 0;
}
