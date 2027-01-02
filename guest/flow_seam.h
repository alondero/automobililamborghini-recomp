#ifndef LAMBO_GUEST_FLOW_SEAM_H
#define LAMBO_GUEST_FLOW_SEAM_H

/* Requests sent by guest/game_flow.c and guest/mirror_view.c through lambo_flow_seam(). Shared by the
 * guest source, the host switch in src/lambo_game_flow.cpp and the parity
 * harness. Values are append-only: they cross the guest/host boundary in a0.
 * Meaning and ordering: docs/game-flow-source.md. */
enum flow_seam {
    FLOW_SEAM_TASK_BEGIN = 0,
    FLOW_SEAM_SPLIT_WIDE_BEGIN = 1,
    FLOW_SEAM_SKY_BEGIN = 2,
    FLOW_SEAM_SKY_END = 3,
    FLOW_SEAM_CAMERA_OVERLAY = 4,
    FLOW_SEAM_PANEL_BEGIN = 5,
    FLOW_SEAM_PANEL_END = 6,
    FLOW_SEAM_RACE_RESTART = 7,
    FLOW_SEAM_MIRROR_BEGIN = 8,
    FLOW_SEAM_MIRROR_END = 9,
    FLOW_SEAM_VIEWS_END = 10,
    FLOW_SEAM_COUNT = 11
};

#endif
