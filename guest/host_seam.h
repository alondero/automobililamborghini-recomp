#ifndef LAMBO_GUEST_HOST_SEAM_H
#define LAMBO_GUEST_HOST_SEAM_H

#include "types.h"

/* How guest source calls the port. Each call is declared once, in one of
 *   host_settings.h      a value to use in place of the game's own,
 *   host_presentation.h  something the host draws, plays or measures,
 *   host_lifecycle.h     a point in the game's life that the host acts on,
 * with what the original game does there. The port binds the calls to the
 * addresses in symbols.ld. With LAMBO_GUEST_VANILLA they become that original
 * behavior, so no object refers to the host. docs/guest-host-seams.md. */

#ifdef LAMBO_GUEST_VANILLA
#pragma clang diagnostic ignored "-Wunused-parameter"
#define HOST_ANSWER(declaration, retail) static inline declaration { return retail; }
#define HOST_EVENT(declaration) static inline declaration {}
#else
#define HOST_ANSWER(declaration, retail) declaration;
#define HOST_EVENT(declaration) declaration;
#endif

#endif
