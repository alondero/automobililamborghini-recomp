// The RT64 commands that guest/extended_gbi.h writes as numbers, against the
// macros of the RT64 header that the renderer is built with. The guest compiler
// does not see that header.
#include <stdint.h>
#include <stdio.h>

#include "rt64_extended_gbi.h"

typedef uint32_t u32;
#define LAMBO_GUEST_DISPLAY_LIST_H
static u32 words[8];
static unsigned count;
static void draw_command(u32 first, u32 second) {
    words[count++] = first;
    words[count++] = second;
}
#include "../guest/extended_gbi.h"

int main(void) {
    const uint32_t aspects[2][2] = {{RECT_ASPECT_STRETCH, G_EX_ASPECT_STRETCH}, {RECT_ASPECT_AUTO, G_EX_ASPECT_AUTO}};
    for (int i = 0; i < 2; ++i) {
        const uint32_t expected[4] = {
            PARAM(RT64_HOOK_OPCODE, 8, 24) | PARAM(RT64_HOOK_MAGIC_NUMBER, 24, 0),
            PARAM(RT64_HOOK_OP_ENABLE, 4, 28) | PARAM(RT64_EXTENDED_OPCODE, 8, 0),
            PARAM(RT64_EXTENDED_OPCODE, 8, 24) | PARAM(G_EX_SETRECTASPECT_V1, 24, 0),
            PARAM(aspects[i][1], 2, 0)};
        count = 0;
        set_rect_aspect(aspects[i][0]);
        for (int word = 0; word < 4; ++word) {
            if (count == 4 && words[word] == expected[word]) continue;
            fprintf(stderr, "aspect %d word %d: guest %08x, RT64 %08x\n", i, word, words[word], expected[word]);
            return 1;
        }
    }
    puts("PASS guest extended GBI words");
    return 0;
}
