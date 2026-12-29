#include "game_flow.h"

/* Recovered USA main game thread, BootLoadInitialAssets, runtime 0x80000564..
 * 0x80001CD0 (ROM 0x1164..0x28D0). It starts the scheduler and the controller
 * thread, sets the defaults, checks the Controller Pak, submits one empty frame
 * and then runs the message loop for ever: one game update for each retrace
 * the scheduler can take, the race clocks for each completed frame, and the
 * buttons for each controller read. The original keeps its loop counters in
 * fixed globals. Evidence and contracts: docs/game-states-source.md. */

enum { NTSC = 1, MPAL = 2 };

#define SCHEDULER 0x80098f08u
#define SCHEDULER_STACK 0x80099198u
#define SCHEDULER_CLIENT 0x8009b1a0u
#define MESSAGES 0x80098788u                    /* from the scheduler */
#define PAD_MESSAGES 0x80098240u                /* one read has completed */
#define PAK_MESSAGES 0x80098278u
#define PAD_THREAD 0x80096030u
#define PAD_THREAD_STACK 0x800961e0u
#define PAD_THREAD_ENTRY 0x800099fcu
#define THREAD_STACK_SIZE 0x2000u
#define OS_EVENT_SI 5

#define stick_presses(port) UHALF(0x800a3a08u, port)    /* the stick acts as buttons */
#define BUTTON_START 0x1000
#define STICK_RIGHT 0x0100
#define STICK_LEFT 0x0200
#define STICK_DOWN 0x0400
#define STICK_UP 0x0800
#define STICK_LIMIT 50

#define pak_result scratch_word
#define pak_present(port) U32_AT(0x80110f08u + (u32)((s32)(port) * 4))
#define pak_flags U32_AT(0x80110f48u)
#define GAME_CODE 0x4e4c4345u                   /* NLCE */
#define COMPANY_CODE 0x3630                     /* "60" */

#define port_index counter
#define port_bit fourth_index
#define pak_notice(field) HALF(0x800986b0u, field)

#define frame_retraces(task) HALF(0x800981e0u, task)    /* retraces a task took */
#define frame_buffer(task) U32_AT(TASK_SLOTS + 0x7a48u + (u32)((task) * TASK_STRIDE))
#define frame_ready(task) S16_AT(TASK_SLOTS + 0x7a28u + (u32)((task) * TASK_STRIDE))
#define FRAME_BUFFERS 0x8036a000u
#define FRAME_BUFFER_SIZE 0x4b000u
#define DEPTH_BUFFER 0x80344800u

#define countdown arcade_time           /* seconds left, arcade race */
#define countdown_ticks S16_AT(0x800ce772u)
#define PHASE_RACING 3
#define MODE_ARCADE 1
#define TICKS_PER_SECOND 60
#define WARNING_SECONDS 8

enum { STATE_LOGO = 1, STATE_TITLE = 3, STATE_PAK = 13 };
enum { MESSAGE_RETRACE = 1, MESSAGE_TASK_DONE = 2, MESSAGE_RESET = 4 };
#define NO_MESSAGE (-1)

#define MATRIX_SCALE 0x800a2cc0u
#define MATRIX_IDENTITY 0x800a2c00u
#define MATRIX_PERSPECTIVE 0x800a2c80u
#define MATRIX_SCREEN 0x800a2c40u
#define PERSPECTIVE_SCALE 0x800a2dbcu
#define FAR_PLANE F32_AT(0x8008d60cu)           /* 550.0 */
#define physical(address) ((u32)(address) + 0x80000000u)

void osCreateMesgQueue_recomp(u32 queue, u32 messages, s32 count);
void osCreateThread_recomp(u32 thread, s32 id, u32 entry, u32 argument, u32 stack, s32 priority);
void osStartThread_recomp(u32 thread);
void osSetEventMesg_recomp(s32 event, u32 queue, s32 message);
s32 osRecvMesg_recomp(u32 queue, s16 **message, s32 block);
void start_scheduler(u32 scheduler, u32 stack, s32 priority, s32 mode, s32 fields);
u32 scheduler_task_queue(u32 scheduler);
void add_scheduler_client(u32 scheduler, u32 client, u32 queue);
void start_audio(u32 scheduler, u32 queue, s32 priority, s32 unknown);
s32 scan_paks(s32 port);
void start_reading_controllers(u32 queue);                                  /* starts a controller read */
void unpack_controller_replies(u32 pads);                                   /* takes its result */
void write_translation_entry(s32 index, u32 mask, u32 address, u32 even, s32 odd, s32 space);
void load_from_rom(u32 source, u32 target, u32 size);
void load_effect_bank(u32 bank, u32 samples);
void set_default_championship(void);
void empty_scheduler_messages(void);
s32 find_pak_note(u32 name, u32 extension, s32 company, u32 game, s32 plain_text);
void make_scale_matrix(u32 matrix, f32 x, f32 y, f32 z);
void make_move_matrix(u32 matrix, f32 x, f32 y, f32 z);
void make_parallel_view_matrix(u32 matrix, f32 left, f32 right, f32 bottom, f32 top, f32 near, f32 far, f32 scale);
void submit_graphics_task(void);
void pulse_rumble_motors(void);
void blank_picture(s32 black);
void run_game_state(void);

static void draw_command(u32 first, u32 second) {
    u32 *const command = (u32 *)display_list_cursor;
    display_list_cursor = (u32)(command + 2);
    command[0] = first;
    command[1] = second;
}

static void start_system(void) {
    osCreateMesgQueue_recomp(MESSAGES, 0x800988b8u, 8);
    if (television_type == NTSC)
        start_scheduler(SCHEDULER, SCHEDULER_STACK + THREAD_STACK_SIZE, 127, 4, 1);
    else if (television_type == MPAL)
        start_scheduler(SCHEDULER, SCHEDULER_STACK + THREAD_STACK_SIZE, 127, 32, 1);
    scheduler_queue = scheduler_task_queue(SCHEDULER);
    add_scheduler_client(SCHEDULER, SCHEDULER_CLIENT, MESSAGES);
    start_audio(SCHEDULER, scheduler_queue, 117, 1);
    osCreateMesgQueue_recomp(PAD_MESSAGES, 0x80098258u, 1);
    osCreateThread_recomp(PAD_THREAD, 6, PAD_THREAD_ENTRY, 0, PAD_THREAD_STACK + THREAD_STACK_SIZE, 126);
    osStartThread_recomp(PAD_THREAD);
    osCreateMesgQueue_recomp(0x800987c8u, 0x800988e0u, 1);
    pak_state = scan_paks(0);
    save_port = (s16)pak_flags;
    osSetEventMesg_recomp(OS_EVENT_SI, PAK_MESSAGES, 4321);
    start_reading_controllers(PAD_MESSAGES);

    port_index = 0;
    port_bit = 1;
    do {
        HALF(0x800a3a10u, port_index) = (connected_ports & port_bit) != 0;
        ++port_index;
        port_bit = (s16)(port_bit << 1);
    } while (port_index < 4);

    write_translation_entry(0, 0x7fe000u, 0x01000000u, 0x80100000u, -1, -1);
    load_from_rom(0x908d0u, 0x8011eee0u, 0xd8fc0u - 0x908d0u);
    load_effect_bank(0x2fa130u, 0x2fca70u);
}

static void set_defaults(void) {
    u32 word;
    task_index = 0;
    tasks_in_flight = 0;
    frame_ready(0) = 2;
    frame_buffer(0) = FRAME_BUFFERS;
    frame_ready(1) = 2;
    frame_buffer(1) = FRAME_BUFFERS + FRAME_BUFFER_SIZE;
    music_track = -1;       /* no song */
    music_volume = 80;       /* music volume */
    effects_volume = 100;      /* sound volume */
    demo_scene = 20;
    demo_circuit = 2;
    for (word = 0; word < 4; ++word) chosen_manual_gearbox[word] = 0;
    chosen_models[0] = 0;
    chosen_models[1] = 1;
    chosen_models[2] = 3;
    chosen_models[3] = 4;
    set_default_championship();
    race_difficulty = 0;
    chosen_circuit[0] = 0;
    chosen_pit_stops[0] = 1;
    chosen_laps[0] = 6;
    chosen_reversed[0] = 0;
    D_80099194 = 0;
    D_800CE7B8 = 0;
    catch_up_setting = 0;
    show_mph = 1;
    split_layout = 0;
    /* The game's own records, until a Controller Pak replaces them. */
    for (word = 0; word < 448; ++word) U32_AT(0x800a4160u + word * 4) = U32_AT(0x80120ba0u + word * 4);
}

static void show_pak_screen(s32 screen) {
    pak_message = (s16)screen;
    game_state = STATE_PAK;
}

static void check_pak(void) {
    osSetEventMesg_recomp(OS_EVENT_SI, PAK_MESSAGES, S32_AT(0x80112670u));
    pak_flags = (u32)(s32)save_port;
    pak_result = find_pak_note(U32_AT(0x80088db0u), U32_AT(0x80088db4u), COMPANY_CODE, GAME_CODE, 1);
    switch (pak_result) {
    case 1:                                         /* the save file exists */
        ++save_possible;
        ++save_file_exists;
        break;
    case 0:                                         /* it does not: is there room? */
        if (pak_free_bytes >> 8 < 7) show_pak_screen(19);
        else if (pak_notes_used >= pak_notes_allowed) show_pak_screen(21);
        else ++save_possible;
        break;
    case -1:
        show_pak_screen(16);
        pak_search = 1;
        break;
    case -2:
        show_pak_screen(2);
        pak_search = 1;
        break;
    case -3:
        show_pak_screen(15);
        pak_search = 1;
        break;
    }
    empty_scheduler_messages();
}

static void choose_first_state(void) {
    if (pak_message != 0) return;
    switch (pak_state) {
    case 0:
        if (menu_port >= 0) {                       /* START is held: manage the Pak */
            pressed_buttons(menu_port) &= (u16)~BUTTON_START;
            consumed_buttons(menu_port) |= BUTTON_START;
            show_pak_screen(0);
            save_prompt = 0;
            break;
        }
        game_state = STATE_TITLE;
        port_index = 0;
        do {
            if (pak_present(port_index) != 0) {     /* a Rumble Pak */
                game_state = STATE_LOGO;
                pak_notice(0) = 29;
                pak_notice(3) = -1;
                pak_notice(2) = -1;
                pak_notice(1) = -1;
                break;
            }
            ++port_index;
        } while (port_index < 4);
        break;
    case -1:                                        /* no controller */
        pak_notice(0) = 1;
        pak_notice(1) = 0;
        pak_notice(3) = -1;
        pak_notice(2) = -1;
        port_index = 0;
        do {
            if (pak_present(port_index) != 0) pak_notice(3) = 29;
            ++port_index;
        } while (port_index < 4);
        game_state = STATE_LOGO;
        break;
    case -2:
        save_prompt = 0;
        show_pak_screen(2);
        break;
    }
}

static void choose_first_screen(void) {
    osRecvMesg_recomp(PAD_MESSAGES, 0, 1);
    unpack_controller_replies((u32)controller_pads);
    empty_scheduler_messages();
    menu_port = -1;
    port_index = 0;
    do {
        if ((connected_ports & (1 << port_index)) != 0 && (controller_pads[port_index].buttons & BUTTON_START) != 0) {
            menu_port = port_index;
            break;
        }
        ++port_index;
    } while (port_index < 4);
    save_declined = 0;
    save_file_exists = 0;
    save_possible = 0;
    save_prompt = 0;
    pak_message = 0;
    if (pak_state == 0) check_pak();
    choose_first_state();
}

/* Sets up the shared matrices and submits a frame that clears both buffers. */
static void submit_first_frame(void) {
    make_scale_matrix(MATRIX_SCALE, 0.01f, 0.01f, 0.01f);
    make_move_matrix(MATRIX_IDENTITY, 0.0f, 0.0f, 0.0f);
    make_perspective_matrix(MATRIX_PERSPECTIVE, PERSPECTIVE_SCALE, 43.0f, 4.0f / 3.0f, 1.0f, FAR_PLANE, 20.0f);
    make_parallel_view_matrix(MATRIX_SCREEN, -1600.0f, 1600.0f, -1200.0f, 1200.0f, 10.0f, 1000.0f, 100.0f);
    task_matrices = TASK_SLOTS + (u32)(task_index * TASK_STRIDE) + 0x68;
    display_list_cursor = task_matrices + 0x1c0;
    lambo_flow_seam(FLOW_SEAM_TASK_BEGIN);
    draw_command(0xbc000006u, 0);
    draw_command(0xbc000406u, physical(asset_segment));
    draw_command(0xbc000c06u, physical(DEPTH_BUFFER));
    draw_command(0x06000000u, 0x8011efd8u);
    draw_command(0x06000000u, 0x8011ef98u);
    draw_command(0x06000000u, 0x8011f208u);
    draw_command(0xf7000000u, 0xff);
    draw_command(0xbc000806u, physical(frame_buffer(0)));
    draw_command(0x06000000u, 0x8011f100u);
    draw_command(0xbc000806u, physical(frame_buffer(1)));
    draw_command(0x06000000u, 0x8011f100u);
    draw_command(0xe9000000u, 0);
    draw_command(0xb8000000u, 0);
    submit_graphics_task();
    menu_port = 0;
}

/* One game update per retrace. When the last frame took two or more retraces,
 * the next one may start while it is still being drawn. Returns nonzero when
 * the game must update. */
static s32 on_retrace(void) {
    ++game_tick;
    ++frame_retraces(0);
    ++frame_retraces(1);
    if (pad_requests == 0) pulse_rumble_motors();
    if (connected_ports != 0 && pad_requests == 0) {
        start_reading_controllers(PAD_MESSAGES);
        ++pad_requests;
    }
    if (tasks_in_flight >= (last_frame_retraces >= 2 ? 2 : 1)) return 0;
    frame_retraces(task_index ^ 1) = 1;
    return 1;
}

/* Hours at most 99, minutes, seconds, and ticks of a sixtieth. A completed
 * frame is worth two ticks. */
static void advance_clock(RaceTime *clock) {
    if (!lambo_is_race_clock_frozen()) clock->field[3] += 2;
    if (clock->field[3] < TICKS_PER_SECOND) return;
    clock->field[3] -= TICKS_PER_SECOND;
    if (++clock->field[2] < 60) return;
    clock->field[2] = 0;
    if (++clock->field[1] < 60) return;
    clock->field[1] = 0;
    if (clock->field[0] != 99) ++clock->field[0];
}

static void advance_countdown(void) {
    if (countdown == 0 || race_phase != PHASE_RACING || race_mode != MODE_ARCADE) {
        countdown_ticks = 0;
        return;
    }
    countdown_ticks += 2;
    if (countdown_ticks < TICKS_PER_SECOND) return;
    countdown_ticks -= TICKS_PER_SECOND;
    if (!lambo_is_countdown_frozen()) --countdown;
    if (countdown < WARNING_SECONDS) play_sound(44, 0.7f, 0x4002, 64, 0);
    if (countdown < 0) countdown = 0;
}

static void on_task_done(void) {
    u32 port;
    last_frame_retraces = frame_retraces(task_index);
    --tasks_in_flight;
    if (pause_menu != 0) return;
    advance_countdown();
    for (port = 0; port != 4; ++port) {
        if (race_phase >= PHASE_RACING) advance_clock(&lap_clock[port]);
        if (racers[port + 1].pit_view != 0 && racers[port + 1].pit_view < 3) advance_clock(&pit_clocks[port]);
    }
}

/* The RESET button: stop the motors and blank the picture. */
static void on_reset(void) {
    tasks_in_flight += 2;
    port_index = 0;
    do {
        request_rumble(port_index, 5);
        ++port_index;
    } while (port_index < 4);
    pulse_rumble_motors();
    blank_picture(1);
    pulse_rumble_motors();
}

static u32 buttons_of(u32 port, s32 use_stick) {
    const Pad *const pad = &controller_pads[port];
    u32 buttons = pad->buttons;
    if (!use_stick) return buttons;
    if (pad->stick_x < -STICK_LIMIT) buttons |= STICK_LEFT;
    if (pad->stick_x > STICK_LIMIT) buttons |= STICK_RIGHT;
    if (pad->stick_y < -STICK_LIMIT) buttons |= STICK_DOWN;
    if (pad->stick_y > STICK_LIMIT) buttons |= STICK_UP;
    return buttons;
}

/* A button counts as pressed until a screen consumes it, and stays consumed
 * until it is released. */
static void update_buttons(void) {
    u32 port, buttons = 0;
    if (shared_pads == 0) {
        for (port = 0; port < 4; ++port) {
            buttons = buttons_of(port, stick_presses(port));
            consumed_buttons(port) &= (u16)buttons;
            pressed_buttons(port) = (u16)(consumed_buttons(port) ^ buttons);
        }
        return;
    }
    /* The original asks only for the first port's setting here. */
    for (port = 0; port < 4; ++port) buttons |= buttons_of(port, stick_presses(0));
    controller_pads[0].buttons = (u16)buttons;
    consumed_buttons(0) &= (u16)buttons;
    for (port = 1; port < 4; ++port) consumed_buttons(port) = consumed_buttons(0);
    for (port = 0; port < 4; ++port) pressed_buttons(port) = (u16)(consumed_buttons(0) ^ buttons);
}

static __attribute__((noinline)) s32 receive_message(void) {
    s16 *message = 0;
    if (osRecvMesg_recomp(MESSAGES, &message, 0) == NO_MESSAGE) return 0;
    switch (*message) {
    case MESSAGE_RETRACE: return on_retrace();
    case MESSAGE_TASK_DONE: on_task_done(); break;
    case MESSAGE_RESET: on_reset(); break;
    }
    return 0;
}

static __attribute__((noinline)) void receive_pads(void) {
    if (osRecvMesg_recomp(PAD_MESSAGES, 0, 0) == NO_MESSAGE) return;
    unpack_controller_replies((u32)controller_pads);
    lambo_pads_read();
    update_buttons();
    pad_requests = 0;
}

static __attribute__((noinline)) void boot(void) {
    start_system();
    set_defaults();
    choose_first_screen();
    submit_first_frame();
}

/* run_game_state() can load a save state, which overwrites this thread's stack.
 * The state may come from another build of the port, with other stack frames.
 * So the update is called from here and not from a handler: this function has no
 * values of its own, and every other function has returned. */
__attribute__((section(".recomp_patch")))
void BootLoadInitialAssets(void) {
    lambo_mod_boot();
    boot();
    for (;;) {
        if (receive_message()) run_game_state();
        receive_pads();
        lambo_main_loop_wait();
    }
}
