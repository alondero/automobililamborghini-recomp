/* hh_enhance.h: the player's enhancement settings (MENU > OPTIONS, debug.cfg), all at the game's own values unless
 * changed. Host state: a save state never brings back another session's settings. */
#ifndef HH_ENHANCE_H
#define HH_ENHANCE_H
#include <stdint.h>

void hh_enhance_reload(void);              /* LAMBO_FPS60 and LAMBO_DRAW_DISTANCE again, after a change */
int hh_enhance_fps60(void);
int hh_enhance_list_tagged(uint32_t list); /* does the display list at this address carry hh_interp.h's tags? */
#endif
