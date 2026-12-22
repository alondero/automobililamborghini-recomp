#ifndef LAMBO_GUEST_HUD_DECIMAL_H
#define LAMBO_GUEST_HUD_DECIMAL_H

/* Writes a signed decimal and a terminator, and returns the terminator's
 * address. The original HUD writes one character, which only fits 0 to 9;
 * larger race fields need more. docs/race-fields.md. */
static inline signed char *hud_decimal(signed char *text, int value) {
    signed char digits[10];
    unsigned int magnitude = value < 0 ? (unsigned int)-value : (unsigned int)value;
    int count = 0;
    do {
        digits[count++] = (signed char)('0' + magnitude % 10u);
        magnitude /= 10u;
    } while (magnitude != 0);
    if (value < 0) *text++ = '-';
    while (count != 0) *text++ = digits[--count];
    *text = 0;
    return text;
}

#endif
