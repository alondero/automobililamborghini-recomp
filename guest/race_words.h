#ifndef LAMBO_GUEST_RACE_WORDS_H
#define LAMBO_GUEST_RACE_WORDS_H

/* Numbers of the race's large words. Shared by the guest, which keeps one for
 * each channel in `notice`, and the host's own race display. */
enum {
    NOTICE_TURN_AROUND = 1, NOTICE_WRONG_WAY, NOTICE_LAP_RECORD, NOTICE_GET_READY, NOTICE_BEST_LAP,
    NOTICE_WINNER, NOTICE_CHECKPOINT, NOTICE_FINISH, NOTICE_GAME_OVER, NOTICE_RETIRE,
    WORD_THREE, WORD_TWO, WORD_ONE, WORD_GO, NOTICE_LAST_LAP,
    NOTICE_WORN_TIRES, NOTICE_FUEL_LOW, NOTICE_ALMOST_EMPTY, WORD_PRESS_START,
    WORD_ST, WORD_ND, WORD_RD, WORD_TH, WORD_PLACE,     /* 1ST to 4TH, and what follows */
};

#endif
