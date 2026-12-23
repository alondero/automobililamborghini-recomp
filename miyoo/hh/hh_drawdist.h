/* hh_drawdist.h: how far the track is drawn. The desktop port's rules (src/lambo_no_lod.cpp) on this runtime's memory
 * layout. The scene builder draws the track segments listed for the camera's segment that lie within the circuit's
 * radius. A larger setting scales that radius and, on the three basic circuits, offers every segment of the track after
 * the listed ones; the view tests still choose. The pro circuits keep their lists: there the authored lists hide
 * segments that would show through buildings and hills. */
#ifndef HH_DRAWDIST_H
#define HH_DRAWDIST_H
#include <stdint.h>

float hh_drawdist_setting(const char *text); /* LAMBO_DRAW_DISTANCE: 1 = the game's, 0 = no limit */
void hh_drawdist_begin(float scale);         /* before each walk: the radii (the game's own again at 1) */
/* The far plane of a one-player race's lens. The game's lies at the longest radius, and this renderer clips there as the
 * N64 does, so a larger radius alone shows nothing more on the first circuit. The game's fog ends at the far plane and
 * moves with it. */
void hh_drawdist_far_plane(float scale);
int32_t hh_drawdist_row_entry(int32_t authored, int32_t slot);
int hh_drawdist_row_more(int authored, int32_t next_slot);
uint32_t hh_drawdist_drawn_slot(uint32_t count);
#endif
