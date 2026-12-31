#ifndef LAMBO_GUEST_MIRROR_SHAPE_H
#define LAMBO_GUEST_MIRROR_SHAPE_H

/* The rear-view mirror's glass, in pixels of the original 320 by 240 picture, and
 * its vertical field of view in degrees. Shared by guest/mirror_view.c, which draws
 * the scene, and src/lambo_mirror.cpp, which places and frames it. */
#define MIRROR_WIDTH 120
#define MIRROR_HEIGHT 30
#define MIRROR_FIELD_OF_VIEW 17.0f

/* What one frame has for all of its views; both frames share the arrays. A frame's task
 * starts with seven matrices of 64 bytes, and its list of commands follows them. */
#define FRAME_MATRICES 512
#define FRAME_LIGHTS 32
#define FRAME_LIST_START (7 * 64)
#define FRAME_LIST_WORDS 0x1e00

#endif
