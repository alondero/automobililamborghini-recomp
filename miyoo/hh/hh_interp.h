/* hh_interp.h: the in-between picture of LAMBO_FPS60. The game makes one display list 30 times a second. Each is drawn
 * twice: first with its matrices halfway from the previous list's, then as it is. Game time, input and N64 RAM are the
 * same as without it.
 *
 * The scene builder's host calls (hh_enhance.c) put tags in the display list that say whose matrices follow. A matrix
 * is blended only with the one at the same place of the same object in the step before. Everything without a tag, or
 * without such a partner, is drawn as it is. This file has no game or renderer dependency (tests/test_miyoo_interp.c). */
#ifndef HH_INTERP_H
#define HH_INTERP_H
#include <stdint.h>

/* A tag is an F3DEX G_NOOP command, with this in the upper half and the group in the lower half of its second word. */
#define HH_INTERP_COMMAND 0xC0000000u
#define HH_INTERP_TAG 0x494E0000u /* 'IN' */
#define HH_INTERP_IS_TAG(w1) (((w1) & 0xFFFF0000u) == HH_INTERP_TAG)

/* Groups: 0 to 255 a scene object of a viewport, then each viewport's sky. */
#define HH_INTERP_OBJECT(viewport, object) (((viewport) & 3u) << 6 | ((object) & 63u))
#define HH_INTERP_SKY(viewport) (256u + ((viewport) & 3u))
#define HH_INTERP_GROUPS 260u
#define HH_INTERP_NONE 0xFFFFu /* what follows belongs to no object */
#define HH_INTERP_CUT 0xFFFEu  /* the camera jumped: nothing of this picture is blended */

void hh_interp_reset(void);
/* A display list is about to be drawn: tagged = it has tags. An untagged one (a menu) breaks the history. */
void hh_interp_step(int tagged);
/* Each drawing of it: between = the in-between picture. The first drawing of a step also records its matrices. */
void hh_interp_draw(int between);
void hh_interp_draw_end(void);
void hh_interp_group(uint32_t group);
/* One matrix command, row vectors (translation in row 3): m is replaced in an in-between drawing. */
void hh_interp_matrix(int projection, int load, float m[4][4]);

/* Whether the device keeps up with two pictures a step. */
struct hh_interp_pace { int single, over, calm; };
int hh_interp_pace_double(const struct hh_interp_pace *pace);
void hh_interp_pace_add(struct hh_interp_pace *pace, int doubled, uint32_t work_us);
#endif
