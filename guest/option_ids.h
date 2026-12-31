#ifndef LAMBO_GUEST_OPTION_IDS_H
#define LAMBO_GUEST_OPTION_IDS_H

/* Settings shown on the game's own OPTIONS screens. Shared by the guest pages
 * (guest/native_options.c) and the host that owns the values
 * (src/lambo_native_options.cpp). An id crosses the boundary in a0. Meaning,
 * ranges and ownership: docs/native-options-menu.md. */
enum native_option {
    OPTION_WINDOW_MODE = 0,
    OPTION_WINDOW_SIZE,
    OPTION_ASPECT_RATIO,
    OPTION_HUD_POSITION,
    OPTION_HDR,
    OPTION_RESOLUTION,
    OPTION_SUPERSAMPLING,
    OPTION_ANTIALIASING,
    OPTION_FRAME_RATE,
    OPTION_FRAME_LIMIT,
    OPTION_TRACK_DETAIL,
    OPTION_DRAW_DISTANCE,
    OPTION_FOG,
    OPTION_SPLIT_FOG,
    OPTION_SPLIT_SKY,
    OPTION_CAMERA_DISTANCE,
    OPTION_CAMERA_HEIGHT,
    OPTION_FIELD_OF_VIEW,
    OPTION_CAR_DETAILS,
    OPTION_BLUE_HUD_BAR,
    OPTION_RACE_CARS,
    OPTION_AUTO_PIT_STOPS,
    OPTION_SLIP_RUMBLE,
    OPTION_MENU_STICK,
    OPTION_TIRE_DISPLAY,
    OPTION_ARCADE_TIME_BONUS,
    OPTION_WEATHER,
    OPTION_COUNT
};

/* Window sizes offered by both the settings overlay and the DISPLAY screen.
 * Order is the saved picker order; append only. */
#define LAMBO_WINDOW_SIZES(X) \
    X(640, 360) X(1280, 720) X(1600, 900) X(1920, 1080) X(2560, 1440) \
    X(3840, 2160) X(1280, 800) X(1920, 1200) X(1280, 960) X(1600, 1200) \
    X(1920, 1440)

/* Choices per list. The entry after the last named one is CUSTOM where a
 * hand-edited value can match no name. */
enum native_option_choices {
    WINDOW_MODE_CHOICES = 2,
    HUD_POSITION_CHOICES = 3,
    RESOLUTION_CHOICES = 3,
    ANTIALIASING_CHOICES = 4,
    FRAME_RATE_CHOICES = 3,
    ARCADE_TIME_BONUS_CHOICES = 3,
    WEATHER_CHOICES = 6,
    WINDOW_SIZE_CUSTOM = 11,
    TRACK_DETAIL_CUSTOM = 3,
    DRAW_DISTANCE_CUSTOM = 4
};

#endif
