#ifndef LAMBO_CAR_PAINT_REQUEST_H
#define LAMBO_CAR_PAINT_REQUEST_H

/* What the guest can ask for of a car with paint of the player's own. Each answer is the
 * address of a copy in place of one field of CarModel, or 0 for the game's own. Shared with
 * the host. docs/paint-shop.md */
enum car_paint_part {
    CAR_PAINT_TEXTURE = 0,      /* texture: the pictures of a car in a race */
    CAR_PAINT_BODY = 1,         /* body: its parts, with other wheels */
    CAR_PAINT_MENU = 2          /* menu_texture: the car on the menu screens */
};

#endif
