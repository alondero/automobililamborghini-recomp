/* hh_racefield.h: 2 to 16 cars in a one-player race. The desktop port's rules (src/lambo_race_field.cpp) on this
 * runtime's memory layout (hh_xram.h). The guest sources already use the enlarged car records at 0x80900000
 * (docs/race-fields.md); these functions choose how many of them race and where they start.
 * All run on the game thread, during race setup. */
#ifndef HH_RACEFIELD_H
#define HH_RACEFIELD_H
#include <stdint.h>

#define HH_FIELD_STOCK 6

int hh_field_setting(const char *text); /* LAMBO_RACE_CARS: 2 to 16, anything else the game's 6 */
void hh_field_prepare(void);
void hh_field_count(int cars);          /* the next field's size; a championship keeps the one it began with */
int hh_field_roster(void);              /* the computer cars' models; nonzero when it filled the list */
void hh_field_grid_begin(void);
int hh_field_start_record(int entrant, int authored);
void hh_field_grid_end(void);
void hh_field_restart(void);
uint32_t hh_field_digit_texture(int digit, uint32_t original);
#endif
