#ifndef LAMBO_GUEST_HOST_LIFECYCLE_H
#define LAMBO_GUEST_HOST_LIFECYCLE_H

#include "host_seam.h"
#include "launch_request.h"
#include "race_seam.h"

/* Points in the game's life at which the host acts, on the game thread. These
 * calls may change guest memory: docs/game-states-source.md and
 * docs/race-core-source.md give the order and what each one changes. */

/* Main loop. */
HOST_EVENT(void lambo_mod_boot(void))
HOST_EVENT(void lambo_pads_read(void))
HOST_EVENT(void lambo_main_loop_wait(void))
/* 1 tells of a retrace. 0 asks whether half the time to the next one has passed. */
HOST_ANSWER(s32 lambo_half_retrace(s32 is_retrace), 0)

/* One game update. */
HOST_ANSWER(s32 lambo_frame_begin(void), FRAME_RUN)     /* enum frame_order */
HOST_ANSWER(s32 lambo_launch_option(s32 option), LAUNCH_KEEP)   /* enum launch_option */
HOST_EVENT(void lambo_frame_run(void))                  /* may replace all guest memory */
HOST_EVENT(void lambo_frame_end(void))
HOST_EVENT(void lambo_task_publish(u32 task))           /* before the send */

/* Race setup, scene reset and the race cameras. */
HOST_EVENT(void lambo_race_seam(s32 request))           /* enum race_seam */
HOST_ANSWER(s32 lambo_race_roster(void), 0)     /* nonzero when the host filled the roster */

/* Saved player names, and the step to an imported course. */
HOST_EVENT(void lambo_name_seed(void))
HOST_EVENT(void lambo_name_save(void))
HOST_EVENT(void lambo_name_restore(s32 player))
HOST_EVENT(void lambo_course_step(s32 step))

#endif
