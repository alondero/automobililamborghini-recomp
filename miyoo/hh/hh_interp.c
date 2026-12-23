/* hh_interp.c: see hh_interp.h. */
#include <math.h>
#include <string.h>
#include "hh_interp.h"
#ifndef HH_INTERP_TEST
#include "savestate.h"
#else
#define SAVESTATE_EXCLUDE
#endif

#define MAX_MATRICES 1024 /* the game's own limit is 512 a display list */
#define MAX_PROJECTIONS 32
#define SKY_TILE 128.0f   /* the sky moves by up to one tile, then starts again with the next picture */

typedef struct { float m[4][4]; uint8_t load; } Matrix;
typedef struct { uint16_t start, count; } Group; /* count 0: not in this step */
typedef struct {
    int valid, matrices, projections;
    Group group[HH_INTERP_GROUPS];
    Matrix matrix[MAX_MATRICES], projection[MAX_PROJECTIONS];
} Step;

/* Host state: the last picture on the screen, not the game's */
static Step steps[2] SAVESTATE_EXCLUDE;
static int now SAVESTATE_EXCLUDE;        /* the step being drawn; the other is the one before */
static int recording SAVESTATE_EXCLUDE, blending SAVESTATE_EXCLUDE, cut SAVESTATE_EXCLUDE, in_draw SAVESTATE_EXCLUDE;
static uint32_t current SAVESTATE_EXCLUDE; /* the open group */
static int place SAVESTATE_EXCLUDE;        /* matrices seen in it */
static int projection_place SAVESTATE_EXCLUDE;
static uint8_t seen[HH_INTERP_GROUPS] SAVESTATE_EXCLUDE;

void hh_interp_reset(void)
{
    steps[0].valid = steps[1].valid = 0;
    in_draw = 0;
}

void hh_interp_step(int tagged)
{
    Step *s;
    now ^= 1;
    s = &steps[now];
    s->valid = tagged;
    s->matrices = s->projections = 0;
    memset(s->group, 0, sizeof(s->group));
    recording = tagged;
}

void hh_interp_draw(int between)
{
    in_draw = steps[now].valid;
    blending = in_draw && between && steps[now ^ 1].valid;
    cut = 0;
    current = HH_INTERP_NONE;
    place = projection_place = 0;
    memset(seen, 0, sizeof(seen));
}

void hh_interp_draw_end(void)
{
    in_draw = 0;
    recording = 0;
}

void hh_interp_group(uint32_t group)
{
    if (!in_draw)
        return;
    current = HH_INTERP_NONE;
    if (group == HH_INTERP_CUT)
        cut = 1;
    if (group >= HH_INTERP_GROUPS || seen[group]) /* an object drawn twice: which is which is not known */
        return;
    seen[group] = 1;
    current = group;
    place = 0;
    if (recording)
        steps[now].group[group].start = (uint16_t)steps[now].matrices;
}

static float dot3(const float *a, const float *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

/* Halfway, each axis at its own length: right for a translation, a scale or a turn about one axis, which is what the
 * scene builder writes. An axis that turned more than 90 degrees (a fast wheel) has no known direction of turn. */
static void blend_model(const float before[4][4], float m[4][4])
{
    float out[4][4];
    int r, c;
    if (memcmp(before, m, sizeof(out)) == 0)
        return;
    memcpy(out, m, sizeof(out));
    for (r = 0; r < 3; r++) {
        const float a = dot3(before[r], before[r]), b = dot3(m[r], m[r]);
        float length;
        if (dot3(before[r], m[r]) < 0.0f)
            return;
        for (c = 0; c < 3; c++)
            out[r][c] = (before[r][c] + m[r][c]) * 0.5f;
        length = dot3(out[r], out[r]);
        if (length > 0.0f) {
            const float scale = (sqrtf(a) + sqrtf(b)) * 0.5f / sqrtf(length);
            for (c = 0; c < 3; c++)
                out[r][c] *= scale;
        }
    }
    for (c = 0; c < 3; c++)
        out[3][c] = (before[3][c] + m[3][c]) * 0.5f;
    memcpy(m, out, sizeof(out));
}

/* Columns are the camera's axes. */
static int is_view(const float m[4][4])
{
    int i, j;
    for (i = 0; i < 3; i++)
        for (j = i; j < 3; j++) {
            const float d = m[0][i] * m[0][j] + m[1][i] * m[1][j] + m[2][i] * m[2][j];
            if (fabsf(d - (i == j ? 1.0f : 0.0f)) > 0.02f)
                return 0;
        }
    return fabsf(m[3][3] - 1.0f) < 0.001f;
}

/* The camera halfway along its path, turned halfway. Averaging the matrices would swing it about the world's origin. */
static int half_view(const float before[4][4], const float m[4][4], float out[4][3])
{
    float eye[3], axis[3][3], length;
    int i, c;
    for (i = 0; i < 3; i++)
        eye[i] = -(dot3(before[3], before[i]) + dot3(m[3], m[i])) * 0.5f;
    for (c = 0; c < 3; c++)
        for (i = 0; i < 3; i++)
            axis[c][i] = before[i][c] + m[i][c];
    for (c = 2; c >= 1; c--) { /* the line of sight, then up made square to it */
        const float along = c == 1 ? dot3(axis[1], axis[2]) : 0.0f;
        for (i = 0; i < 3; i++)
            axis[c][i] -= c == 1 ? along * axis[2][i] : 0.0f;
        length = sqrtf(dot3(axis[c], axis[c]));
        if (length < 0.5f) /* turned by more than 150 degrees */
            return 0;
        for (i = 0; i < 3; i++)
            axis[c][i] /= length;
    }
    for (i = 0; i < 3; i++)
        axis[0][i] = axis[1][(i + 1) % 3] * axis[2][(i + 2) % 3] - axis[1][(i + 2) % 3] * axis[2][(i + 1) % 3];
    for (c = 0; c < 3; c++) {
        for (i = 0; i < 3; i++)
            out[i][c] = axis[c][i];
        out[3][c] = -dot3(eye, axis[c]);
    }
    return 1;
}

/* The game's matrix is fixed point: its axes are not quite square, and taking it apart far from the origin moves the
 * camera by a fraction of a pixel. The same is done to the matrix itself and only the difference used, so a camera that
 * stands still gives the very same picture. */
static void blend_view(const float before[4][4], float m[4][4])
{
    float half[4][3], self[4][3];
    int i, c;
    if (!is_view(before) || !is_view((const float (*)[4])m) || !half_view(before, (const float (*)[4])m, half) ||
        !half_view((const float (*)[4])m, (const float (*)[4])m, self))
        return;
    for (i = 0; i < 4; i++)
        for (c = 0; c < 3; c++)
            m[i][c] += half[i][c] - self[i][c];
}

static void record(Matrix *to, const float m[4][4], int load)
{
    memcpy(to->m, m, sizeof(to->m));
    to->load = (uint8_t)load;
}

void hh_interp_matrix(int projection, int load, float m[4][4])
{
    Step *s = &steps[now];
    const Step *last = &steps[now ^ 1];
    const Matrix *before = NULL;
    if (!in_draw)
        return;
    if (projection) {
        const int i = projection_place++;
        if (i >= MAX_PROJECTIONS)
            return;
        if (i < last->projections && last->projection[i].load == (load != 0))
            before = &last->projection[i];
        if (recording) {
            record(&s->projection[i], (const float (*)[4])m, load != 0);
            s->projections = i + 1;
        }
        if (blending && !cut && before != NULL && !load) /* a load is the lens; the camera is multiplied onto it */
            blend_view(before->m, m);
        return;
    }
    if (current == HH_INTERP_NONE)
        return;
    if (place < last->group[current].count) {
        before = &last->matrix[last->group[current].start + place];
        if (before->load != (load != 0))
            before = NULL;
    }
    place++;
    if (recording && s->matrices < MAX_MATRICES) {
        record(&s->matrix[s->matrices++], (const float (*)[4])m, load != 0);
        s->group[current].count++;
    }
    if (!blending || cut || before == NULL)
        return;
    if (current >= HH_INTERP_SKY(0)) {
        float wrapped[4][4];
        memcpy(wrapped, before->m, sizeof(wrapped));
        if (wrapped[3][0] - m[3][0] > SKY_TILE * 0.5f) wrapped[3][0] -= SKY_TILE;
        if (wrapped[3][0] - m[3][0] < -SKY_TILE * 0.5f) wrapped[3][0] += SKY_TILE;
        blend_model((const float (*)[4])wrapped, m);
    } else {
        blend_model(before->m, m);
    }
}

/* A step is 33.3 ms and the game's own code needs part of it. Two slow steps in a row: one picture a step, until two
 * would have fitted for two seconds. */
#define STEP_FULL_US 29000u
#define STEP_ROOM_US 26000u
#define CALM_STEPS 60

int hh_interp_pace_double(const struct hh_interp_pace *pace) { return !pace->single; }

void hh_interp_pace_add(struct hh_interp_pace *pace, int doubled, uint32_t work_us)
{
    if (doubled) {
        pace->calm = 0;
        pace->over = work_us > STEP_FULL_US ? pace->over + 1 : 0;
        if (pace->over >= 2)
            pace->single = 1;
    } else if (pace->single) {
        pace->over = 0;
        pace->calm = work_us * 2 < STEP_ROOM_US ? pace->calm + 1 : 0;
        if (pace->calm >= CALM_STEPS) {
            pace->single = 0;
            pace->calm = 0;
        }
    }
}
