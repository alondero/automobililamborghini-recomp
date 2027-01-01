#include "game_flow.h"
#include "message_queues.h"
#include "native_ticks.h"
#include "rom_ranges.h"
#include "pak_state.h"

/* Recovered USA main game thread, BootLoadInitialAssets, runtime 0x80000564..
 * 0x80001CD0 (ROM 0x1164..0x28D0). It starts the scheduler and the controller
 * thread, sets the defaults, checks the Controller Pak, submits one empty frame
 * and then runs the message loop for ever: one game update for each retrace
 * the scheduler can take, the race clocks for each completed frame, and the
 * buttons for each controller read. The original keeps its loop counters in
 * fixed globals. Evidence and contracts: docs/game-states-source.md. */


#define SCHEDULER 0x80098f08u
#define SCHEDULER_STACK 0x80099198u
#define SCHEDULER_CLIENT 0x8009b1a0u
#define PAD_THREAD 0x80096030u
#define PAD_THREAD_STACK 0x800961e0u
#define PAD_THREAD_ENTRY 0x800099fcu
#define THREAD_STACK_SIZE 0x2000u

#define stick_presses(port) (*(u16 *)&menu_repeat(port))    /* the stick acts as buttons */
#define STICK_LIMIT 50

#define pak_result scratch_word

#define port_index counter
#define port_bit fourth_index

#define frame_retraces(task) HALF(0x800981e0u, task)    /* retraces a task took */
#define FRAME_BUFFERS 0x8036a000u
#define FRAME_BUFFER_SIZE 0x4b000u

#define countdown arcade_time           /* seconds left, arcade race */
#define countdown_ticks S16_AT(0x800ce772u)
#define TICKS_PER_SECOND 60
#define WARNING_SECONDS 8

#define NOTHING_RECEIVED (-1)

/* The entry of the address translation that no other code uses. */
#define PAGE_4_MB 0x7fe000u
#define SEGMENT_ADDRESS 0x01000000u
#define SEGMENT_MEMORY 0x80100000u

#define FAR_PLANE F32_AT(0x8008d60cu)           /* 550.0 */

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
    osCreateMesgQueue_recomp(SCHEDULER_MESSAGES, SCHEDULER_MESSAGE_BUFFER, 8);
    if (television_type == NTSC)
        start_scheduler(SCHEDULER, SCHEDULER_STACK + THREAD_STACK_SIZE, 127, 4, 1);
    else if (television_type == MPAL)
        start_scheduler(SCHEDULER, SCHEDULER_STACK + THREAD_STACK_SIZE, 127, 32, 1);
    scheduler_queue = scheduler_task_queue(SCHEDULER);
    add_scheduler_client(SCHEDULER, SCHEDULER_CLIENT, SCHEDULER_MESSAGES);
    start_audio(SCHEDULER, scheduler_queue, 117, 1);
    osCreateMesgQueue_recomp(PAD_MESSAGES, PAD_MESSAGE_BUFFER, 1);
    osCreateThread_recomp(PAD_THREAD, 6, PAD_THREAD_ENTRY, 0, PAD_THREAD_STACK + THREAD_STACK_SIZE, 126);
    osStartThread_recomp(PAD_THREAD);
    osCreateMesgQueue_recomp(ROM_MESSAGES, ROM_MESSAGE_BUFFER, 1);
    pak_state = scan_paks(0);
    save_port = (s16)pak_port;
    osSetEventMesg_recomp(OS_EVENT_SI, SERIAL_MESSAGES, PAD_READ_DONE);
    start_reading_controllers(PAD_MESSAGES);

    port_index = 0;
    port_bit = 1;
    do {
        control_scheme(port_index) = (connected_ports & port_bit) != 0;
        ++port_index;
        port_bit = (s16)(port_bit << 1);
    } while (port_index < 4);

    write_translation_entry(0, PAGE_4_MB, SEGMENT_ADDRESS, SEGMENT_MEMORY, -1, -1);
    load_from_rom(SHARED_ASSETS_ROM, SHARED_ASSETS, STRINGS_ROM - SHARED_ASSETS_ROM);
    load_effect_bank(EFFECT_BANK_ROM, EFFECT_SAMPLES_ROM);
}

static void set_defaults(void) {
    u32 word;
    task_index = 0;
    tasks_in_flight = 0;
    task_slots[0].done_message = MESSAGE_TASK_DONE;
    task_slots[0].picture = FRAME_BUFFERS;
    task_slots[1].done_message = MESSAGE_TASK_DONE;
    task_slots[1].picture = FRAME_BUFFERS + FRAME_BUFFER_SIZE;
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
    pit_stop_turn = 0;
    turn_signs_off = 0;
    catch_up_setting = 0;
    show_mph = 1;
    split_layout = 0;
    /* The game's own records, until a Controller Pak replaces them. */
    for (word = 0; word < SAVED_WORDS; ++word) saved_words[word] = default_saved_words[word];
}

static void show_pak_screen(s32 screen) {
    pak_message = (s16)screen;
    game_state = STATE_PAK;
}

static void check_pak(void) {
    osSetEventMesg_recomp(OS_EVENT_SI, SERIAL_MESSAGES, (s32)pak_event_message);
    pak_port = save_port;
    pak_result = find_pak_note(save_note_name, save_note_extension, COMPANY_CODE, GAME_CODE, 1);
    switch (pak_result) {
    case 1:                                         /* the save file exists */
        ++save_possible;
        ++save_file_exists;
        break;
    case 0:                                         /* it does not: is there room? */
        if (pak_free_bytes >> PAGE_SHIFT < SAVE_PAGES) show_pak_screen(PAK_NEEDS_PAGES);
        else if (pak_notes_used >= pak_notes_allowed) show_pak_screen(PAK_FULL);
        else ++save_possible;
        break;
    case -1:
        show_pak_screen(PAK_CHANGED);
        pak_search = SEARCH_REPORT;
        break;
    case -2:
        show_pak_screen(PAK_DAMAGED);
        pak_search = SEARCH_REPORT;
        break;
    case -3:
        show_pak_screen(PAK_REMOVED);
        pak_search = SEARCH_REPORT;
        break;
    }
    empty_scheduler_messages();
}

static void choose_first_state(void) {
    if (pak_message != NO_MESSAGE) return;
    switch (pak_state) {
    case PAK_READY:
        if (menu_port >= 0) {                       /* START is held: manage the Pak */
            pressed_buttons(menu_port) &= (u16)~BUTTON_START;
            consumed_buttons(menu_port) |= BUTTON_START;
            show_pak_screen(NO_MESSAGE);
            save_prompt = 0;
            break;
        }
        game_state = STATE_TITLE;
        port_index = 0;
        do {
            if (rumble_pak[port_index] != 0) {     /* a Rumble Pak */
                game_state = STATE_LOGO;
                pak_notice[0] = RUMBLE_PAK_FOUND;
                pak_notice[3] = NO_NOTICE;
                pak_notice[2] = NO_NOTICE;
                pak_notice[1] = NO_NOTICE;
                break;
            }
            ++port_index;
        } while (port_index < 4);
        break;
    case PAK_MISSING:
        pak_notice[0] = PAK_NONE;
        pak_notice[1] = TEXT_NOT_SAVED;
        pak_notice[3] = NO_NOTICE;
        pak_notice[2] = NO_NOTICE;
        port_index = 0;
        do {
            if (rumble_pak[port_index] != 0) pak_notice[3] = RUMBLE_PAK_FOUND;
            ++port_index;
        } while (port_index < 4);
        game_state = STATE_LOGO;
        break;
    case PAK_UNREADABLE:
        save_prompt = 0;
        show_pak_screen(PAK_DAMAGED);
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
    pak_message = NO_MESSAGE;
    if (pak_state == PAK_READY) check_pak();
    choose_first_state();
}

/* Sets up the shared matrices and submits a frame that clears both buffers. */
static void submit_first_frame(void) {
    make_scale_matrix(WORLD_SCALE_MATRIX, 0.01f, 0.01f, 0.01f);
    make_move_matrix(IDENTITY_MATRIX, 0.0f, 0.0f, 0.0f);
    make_perspective_matrix(FIRST_FRAME_MATRIX, (u32)&perspective_scale, 43.0f, 4.0f / 3.0f, 1.0f, FAR_PLANE, 20.0f);
    make_parallel_view_matrix(SCREEN_MATRIX, -1600.0f, 1600.0f, -1200.0f, 1200.0f, 10.0f, 1000.0f, 100.0f);
    task_matrices = (u32)this_slot->matrices;
    display_list_cursor = task_matrices + sizeof this_slot->matrices;
    lambo_flow_seam(FLOW_SEAM_TASK_BEGIN);
    draw_command(SET_SEGMENT(SEGMENT_NONE), 0);
    draw_command(SET_SEGMENT(SEGMENT_ASSETS), rsp_address(asset_segment));
    draw_command(SET_SEGMENT(SEGMENT_DEPTH), rsp_address(DEPTH_BUFFER));
    draw_command(RUN_LIST, LIST_VIEW_FULL);
    draw_command(RUN_LIST, LIST_PLAIN_MODES);
    draw_command(RUN_LIST, LIST_CLEAR_DEPTH);
    draw_command(SET_FILL_COLOR, 0xff);
    draw_command(SET_SEGMENT(SEGMENT_PICTURE), rsp_address(task_slots[0].picture));
    draw_command(RUN_LIST, LIST_FILL_SCREEN);
    draw_command(SET_SEGMENT(SEGMENT_PICTURE), rsp_address(task_slots[1].picture));
    draw_command(RUN_LIST, LIST_FILL_SCREEN);
    draw_command(FULL_SYNC, 0);
    draw_command(END_LIST, 0);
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
#ifndef LAMBO_GUEST_VANILLA
    if (tick_number != 0 || wanted_tick_shift() != 0) {
        take_retrace();
        return 0;
    }
#endif
    if (tasks_in_flight >= (last_frame_retraces >= 2 ? 2 : 1)) return 0;
    frame_retraces(task_index ^ 1) = 1;
    return 1;
}

/* Hours at most 99, minutes, seconds, and ticks of a sixtieth. A completed
 * frame is worth two ticks. */
static void advance_clock(RaceTime *clock) {
    if (!lambo_is_race_clock_frozen()) clock->part[TICKS] += 2;
    if (clock->part[TICKS] < TICKS_PER_SECOND) return;
    clock->part[TICKS] -= TICKS_PER_SECOND;
    if (++clock->part[SECONDS] < 60) return;
    clock->part[SECONDS] = 0;
    if (++clock->part[MINUTES] < 60) return;
    clock->part[MINUTES] = 0;
    if (clock->part[HOURS] != 99) ++clock->part[HOURS];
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
    if (countdown < WARNING_SECONDS) play_sound(44, 0.7f, 0x4002, CENTER_PAN, 0);
    if (countdown < 0) countdown = 0;
}

static void advance_clocks(void) {
    u32 port;
    if (pause_menu != 0) return;
    advance_countdown();
    for (port = 0; port != 4; ++port) {
        if (race_phase >= PHASE_RACING) advance_clock(&lap_clock[port]);
        if (racers[port + 1].pit_view != 0 && racers[port + 1].pit_view < 3) advance_clock(&pit_clocks[port]);
    }
}

static void on_task_done(void) {
    last_frame_retraces = frame_retraces(task_index);
    --tasks_in_flight;
#ifndef LAMBO_GUEST_VANILLA
    /* An update with ticks has several pictures, and moves the clocks itself. */
    if (tick_pictures > 0) {
        --tick_pictures;
        last_frame_retraces = NATIVE_RETRACES;
        return;
    }
#endif
    advance_clocks();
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
    if (pad->stick_x < -STICK_LIMIT) buttons |= PAD_LEFT;
    if (pad->stick_x > STICK_LIMIT) buttons |= PAD_RIGHT;
    if (pad->stick_y < -STICK_LIMIT) buttons |= PAD_DOWN;
    if (pad->stick_y > STICK_LIMIT) buttons |= PAD_UP;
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
    if (osRecvMesg_recomp(SCHEDULER_MESSAGES, &message, 0) == NOTHING_RECEIVED) return 0;
    switch (*message) {
    case MESSAGE_RETRACE: return on_retrace();
    case MESSAGE_TASK_DONE: on_task_done(); break;
    case MESSAGE_RESET: on_reset(); break;
    }
    return 0;
}

static __attribute__((noinline)) void receive_pads(s32 block) {
    if (osRecvMesg_recomp(PAD_MESSAGES, 0, block) == NOTHING_RECEIVED) return;
    unpack_controller_replies((u32)controller_pads);
    lambo_pads_read();
    update_buttons();
    pad_requests = 0;
}

#ifndef LAMBO_GUEST_VANILLA
/* A tick uses the controls of its own moment, not those of the last retrace. */
static __attribute__((noinline)) s32 prepare_tick(void) {
    const s32 tick = next_tick();
    if (tick == NO_TICK || connected_ports == 0) return tick;
    if (pad_requests == 0) {
        start_reading_controllers(PAD_MESSAGES);
        ++pad_requests;
    }
    receive_pads(1);
    return tick;
}

static __attribute__((noinline)) void finish_update(void) {
    continue_update();
    if (tick_number == 0) advance_clocks();
}
#endif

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
        receive_pads(0);
#ifndef LAMBO_GUEST_VANILLA
        switch (prepare_tick()) {
        case TICK_OPENS_UPDATE: run_game_state(); break;
        case TICK_CONTINUES: finish_update(); break;
        }
#endif
        lambo_main_loop_wait();
    }
}
