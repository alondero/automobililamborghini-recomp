#include "game_flow.h"

/* Recovered USA main game thread, BootLoadInitialAssets, runtime 0x80000564..
 * 0x80001CD0 (ROM 0x1164..0x28D0). It starts the scheduler and the controller
 * thread, sets the defaults, checks the Controller Pak, submits one empty frame
 * and then runs the message loop for ever: one game update for each retrace
 * the scheduler can take, the race clocks for each completed frame, and the
 * buttons for each controller read. The original keeps its loop counters in
 * fixed globals. Evidence and contracts: docs/game-states-source.md. */

#define DEFAULT(address, value) (S16_AT(address) = (value))
#define television_type U32_AT(0x80000300u)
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

#define scheduler_queue U32_AT(0x80098848u)
#define pads_present U8_AT(0x800a39d8u)         /* one bit for each port */
#define pad_buttons(port) U16_AT(0x800a39e0u + (u32)((port) * 6))
#define stick_x(port) S8_AT(0x800a39e2u + (u32)((port) * 6))
#define stick_y(port) S8_AT(0x800a39e3u + (u32)((port) * 6))
#define stick_presses(port) UHALF(0x800a3a08u, port)    /* the stick acts as buttons */
#define shared_pads S16_AT(0x800a3a28u)                 /* every pad drives the menus */
#define pad_state S32_AT(0x800a3a2cu)
#define pad_requests S16_AT(0x80098272u)
#define BUTTON_START 0x1000
#define STICK_RIGHT 0x0100
#define STICK_LEFT 0x0200
#define STICK_DOWN 0x0400
#define STICK_UP 0x0800
#define STICK_LIMIT 50

#define pak_result S32_AT(0x80098840u)
#define pak_present(port) U32_AT(0x80110f08u + (u32)((s32)(port) * 4))
#define pak_flags U32_AT(0x80110f48u)
#define saved_pak_flags S16_AT(0x800985f8u)
#define pak_notes_allowed S32_AT(0x80111044u)
#define pak_notes_used S32_AT(0x80111048u)
#define pak_free_bytes S32_AT(0x8011104cu)
#define pak_screen S16_AT(0x800985f4u)          /* message to show, 0 for none */
#define D_800985F2 S16_AT(0x800985f2u)
#define D_800985F6 S16_AT(0x800985f6u)
#define D_800A3A50 S16_AT(0x800a3a50u)
#define D_800A3A52 S16_AT(0x800a3a52u)
#define D_800A3A54 S16_AT(0x800a3a54u)
#define GAME_CODE 0x4e4c4345u                   /* NLCE */
#define COMPANY_CODE 0x3630                     /* "60" */

#define port_index S16_AT(0x800986d8u)
#define port_bit S16_AT(0x8009870au)
#define pak_notice(field) HALF(0x800986b0u, field)

#define task_index S16_AT(0x8008c184u)
#define frame_retraces(task) HALF(0x800981e0u, task)    /* retraces a task took */
#define last_frame_retraces S16_AT(0x8008c188u)
#define tasks_in_flight S16_AT(0x80098270u)
#define retrace_count U32_AT(0x800a2d00u)
#define task_matrices U32_AT(0x800a2bfcu)
#define frame_buffer(task) U32_AT(TASK_SLOTS + 0x7a48u + (u32)((task) * TASK_STRIDE))
#define frame_ready(task) S16_AT(TASK_SLOTS + 0x7a28u + (u32)((task) * TASK_STRIDE))
#define FRAME_BUFFERS 0x8036a000u
#define FRAME_BUFFER_SIZE 0x4b000u
#define DEPTH_BUFFER 0x80344800u

#define countdown S16_AT(0x800ce76eu)           /* seconds left, arcade race */
#define countdown_ticks S16_AT(0x800ce772u)
#define RACE_CLOCK(port) (0x80098768u + (u32)((port) * 8))
#define PIT_CLOCK(port) (0x80098850u + (u32)((port) * 8))
#define racer_pit_view(port) S16_AT(0x809020d4u + (u32)((port) * 0x84))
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
void func_80074B90(u32 scheduler, u32 stack, s32 priority, s32 mode, s32 fields);
u32 func_80074AB0(u32 scheduler);
void func_80074B40(u32 scheduler, u32 client, u32 queue);
void func_80066C10(u32 scheduler, u32 queue, s32 priority, s32 unknown);
s32 func_80069710(s32 port);
void func_80074D30(u32 queue);                                  /* starts a controller read */
void func_80074DF4(u32 pads);                                   /* takes its result */
void func_80074F90(s32 index, u32 mask, u32 address, u32 even, s32 odd, s32 space);
void func_80008E08(u32 source, u32 target, u32 size);
void func_80066D48(u32 bank, u32 samples);
void func_8003F304(void);
void func_8000A520(void);
s32 func_8006A0D4(u32 name, u32 extension, s32 company, u32 game, s32 plain_text);
void func_800751E4(u32 matrix, f32 x, f32 y, f32 z);
void func_80075278(u32 matrix, f32 x, f32 y, f32 z);
void func_800756B4(u32 matrix, f32 left, f32 right, f32 bottom, f32 top, f32 near, f32 far, f32 scale);
void func_80006018(void);
void func_8006A910(void);
void func_80073DD0(s32 black);
void func_800028D0(void);

void lambo_mod_boot(void);
void lambo_pads_read(void);
void lambo_main_loop_wait(void);
s32 lambo_is_countdown_frozen(void);
s32 lambo_is_race_clock_frozen(void);

static void draw_command(u32 first, u32 second) {
    u32 *const command = (u32 *)display_list_cursor;
    display_list_cursor = (u32)(command + 2);
    command[0] = first;
    command[1] = second;
}

static void start_system(void) {
    osCreateMesgQueue_recomp(MESSAGES, 0x800988b8u, 8);
    if (television_type == NTSC)
        func_80074B90(SCHEDULER, SCHEDULER_STACK + THREAD_STACK_SIZE, 127, 4, 1);
    else if (television_type == MPAL)
        func_80074B90(SCHEDULER, SCHEDULER_STACK + THREAD_STACK_SIZE, 127, 32, 1);
    scheduler_queue = func_80074AB0(SCHEDULER);
    func_80074B40(SCHEDULER, SCHEDULER_CLIENT, MESSAGES);
    func_80066C10(SCHEDULER, scheduler_queue, 117, 1);
    osCreateMesgQueue_recomp(PAD_MESSAGES, 0x80098258u, 1);
    osCreateThread_recomp(PAD_THREAD, 6, PAD_THREAD_ENTRY, 0, PAD_THREAD_STACK + THREAD_STACK_SIZE, 126);
    osStartThread_recomp(PAD_THREAD);
    osCreateMesgQueue_recomp(0x800987c8u, 0x800988e0u, 1);
    pad_state = func_80069710(0);
    saved_pak_flags = (s16)pak_flags;
    osSetEventMesg_recomp(OS_EVENT_SI, PAK_MESSAGES, 4321);
    func_80074D30(PAD_MESSAGES);

    port_index = 0;
    port_bit = 1;
    do {
        HALF(0x800a3a10u, port_index) = (pads_present & port_bit) != 0;
        ++port_index;
        port_bit = (s16)(port_bit << 1);
    } while (port_index < 4);

    func_80074F90(0, 0x7fe000u, 0x01000000u, 0x80100000u, -1, -1);
    func_80008E08(0x908d0u, 0x8011eee0u, 0xd8fc0u - 0x908d0u);
    func_80066D48(0x2fa130u, 0x2fca70u);
}

static void set_defaults(void) {
    u32 word;
    task_index = 0;
    tasks_in_flight = 0;
    frame_ready(0) = 2;
    frame_buffer(0) = FRAME_BUFFERS;
    frame_ready(1) = 2;
    frame_buffer(1) = FRAME_BUFFERS + FRAME_BUFFER_SIZE;
    DEFAULT(0x800a2be4u, -1);       /* no song */
    DEFAULT(0x800a2be0u, 80);       /* music volume */
    DEFAULT(0x800a2be2u, 100);      /* sound volume */
    DEFAULT(0x800ce778u, 20);
    DEFAULT(0x800ce774u, 2);
    for (word = 0; word < 4; ++word) HALF(0x800ce7f8u, word) = 0;
    DEFAULT(0x800ce7e8u, 0);
    DEFAULT(0x800ce7eau, 1);
    DEFAULT(0x800ce7ecu, 3);
    DEFAULT(0x800ce7eeu, 4);
    func_8003F304();
    DEFAULT(0x800ce79cu, 0);
    DEFAULT(0x800ce6c0u, 0);
    DEFAULT(0x800ce720u, 1);
    DEFAULT(0x800ce6e0u, 6);
    DEFAULT(0x800ce700u, 0);
    DEFAULT(0x80099194u, 0);
    DEFAULT(0x800ce7b8u, 0);
    DEFAULT(0x800ce7b4u, 0);
    DEFAULT(0x800ce802u, 1);
    split_layout = 0;
    /* The game's own records, until a Controller Pak replaces them. */
    for (word = 0; word < 448; ++word) U32_AT(0x800a4160u + word * 4) = U32_AT(0x80120ba0u + word * 4);
}

static void show_pak_screen(s32 screen) {
    pak_screen = (s16)screen;
    game_state = STATE_PAK;
}

static void check_pak(void) {
    osSetEventMesg_recomp(OS_EVENT_SI, PAK_MESSAGES, S32_AT(0x80112670u));
    pak_flags = (u32)(s32)saved_pak_flags;
    pak_result = func_8006A0D4(U32_AT(0x80088db0u), U32_AT(0x80088db4u), COMPANY_CODE, GAME_CODE, 1);
    switch (pak_result) {
    case 1:                                         /* the save file exists */
        ++D_800A3A50;
        ++D_800A3A54;
        break;
    case 0:                                         /* it does not: is there room? */
        if (pak_free_bytes >> 8 < 7) show_pak_screen(19);
        else if (pak_notes_used >= pak_notes_allowed) show_pak_screen(21);
        else ++D_800A3A50;
        break;
    case -1:
        show_pak_screen(16);
        D_800985F6 = 1;
        break;
    case -2:
        show_pak_screen(2);
        D_800985F6 = 1;
        break;
    case -3:
        show_pak_screen(15);
        D_800985F6 = 1;
        break;
    }
    func_8000A520();
}

static void choose_first_state(void) {
    if (pak_screen != 0) return;
    switch (pad_state) {
    case 0:
        if (menu_port >= 0) {                       /* START is held: manage the Pak */
            pressed_buttons(menu_port) &= (u16)~BUTTON_START;
            consumed_buttons(menu_port) |= BUTTON_START;
            show_pak_screen(0);
            D_800985F2 = 0;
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
        D_800985F2 = 0;
        show_pak_screen(2);
        break;
    }
}

static void choose_first_screen(void) {
    osRecvMesg_recomp(PAD_MESSAGES, 0, 1);
    func_80074DF4(0x800a39e0u);
    func_8000A520();
    menu_port = -1;
    port_index = 0;
    do {
        if ((pads_present & (1 << port_index)) != 0 && (pad_buttons(port_index) & BUTTON_START) != 0) {
            menu_port = port_index;
            break;
        }
        ++port_index;
    } while (port_index < 4);
    D_800A3A52 = 0;
    D_800A3A54 = 0;
    D_800A3A50 = 0;
    D_800985F2 = 0;
    pak_screen = 0;
    if (pad_state == 0) check_pak();
    choose_first_state();
}

/* Sets up the shared matrices and submits a frame that clears both buffers. */
static void submit_first_frame(void) {
    func_800751E4(MATRIX_SCALE, 0.01f, 0.01f, 0.01f);
    func_80075278(MATRIX_IDENTITY, 0.0f, 0.0f, 0.0f);
    func_80075500(MATRIX_PERSPECTIVE, PERSPECTIVE_SCALE, 43.0f, 4.0f / 3.0f, 1.0f, FAR_PLANE, 20.0f);
    func_800756B4(MATRIX_SCREEN, -1600.0f, 1600.0f, -1200.0f, 1200.0f, 10.0f, 1000.0f, 100.0f);
    task_matrices = TASK_SLOTS + (u32)(task_index * TASK_STRIDE) + 0x68;
    display_list_cursor = task_matrices + 0x1c0;
    lambo_flow_seam(FLOW_SEAM_TASK_BEGIN);
    draw_command(0xbc000006u, 0);
    draw_command(0xbc000406u, physical(U32_AT(0x800a39c8u)));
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
    func_80006018();
    menu_port = 0;
}

/* One game update per retrace. When the last frame took two or more retraces,
 * the next one may start while it is still being drawn. Returns nonzero when
 * the game must update. */
static s32 on_retrace(void) {
    ++retrace_count;
    ++frame_retraces(0);
    ++frame_retraces(1);
    if (pad_requests == 0) func_8006A910();
    if (pads_present != 0 && pad_requests == 0) {
        func_80074D30(PAD_MESSAGES);
        ++pad_requests;
    }
    if (tasks_in_flight >= (last_frame_retraces >= 2 ? 2 : 1)) return 0;
    frame_retraces(task_index ^ 1) = 1;
    return 1;
}

/* Hours at most 99, minutes, seconds, and ticks of a sixtieth. A completed
 * frame is worth two ticks. */
static void advance_clock(u32 clock) {
    if (!lambo_is_race_clock_frozen()) HALF(clock, 3) += 2;
    if (HALF(clock, 3) < TICKS_PER_SECOND) return;
    HALF(clock, 3) -= TICKS_PER_SECOND;
    if (++HALF(clock, 2) < 60) return;
    HALF(clock, 2) = 0;
    if (++HALF(clock, 1) < 60) return;
    HALF(clock, 1) = 0;
    if (HALF(clock, 0) != 99) ++HALF(clock, 0);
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
    if (countdown < WARNING_SECONDS) func_80066F84(44, 0.7f, 0x4002, 64, 0);
    if (countdown < 0) countdown = 0;
}

static void on_task_done(void) {
    u32 port;
    last_frame_retraces = frame_retraces(task_index);
    --tasks_in_flight;
    if (pause_menu != 0) return;
    advance_countdown();
    for (port = 0; port != 4; ++port) {
        if (race_phase >= PHASE_RACING) advance_clock(RACE_CLOCK(port));
        if (racer_pit_view(port) != 0 && racer_pit_view(port) < 3) advance_clock(PIT_CLOCK(port));
    }
}

/* The RESET button: stop the motors and blank the picture. */
static void on_reset(void) {
    tasks_in_flight += 2;
    port_index = 0;
    do {
        func_8006A8B4(port_index, 5);
        ++port_index;
    } while (port_index < 4);
    func_8006A910();
    func_80073DD0(1);
    func_8006A910();
}

static u32 buttons_of(u32 port, s32 use_stick) {
    u32 buttons = pad_buttons(port);
    if (!use_stick) return buttons;
    if (stick_x(port) < -STICK_LIMIT) buttons |= STICK_LEFT;
    if (stick_x(port) > STICK_LIMIT) buttons |= STICK_RIGHT;
    if (stick_y(port) < -STICK_LIMIT) buttons |= STICK_DOWN;
    if (stick_y(port) > STICK_LIMIT) buttons |= STICK_UP;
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
    pad_buttons(0) = (u16)buttons;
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
    func_80074DF4(0x800a39e0u);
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

/* func_800028D0() can load a save state, which overwrites this thread's stack.
 * The state may come from another build of the port, with other stack frames.
 * So the update is called from here and not from a handler: this function has no
 * values of its own, and every other function has returned. */
__attribute__((section(".recomp_patch")))
void BootLoadInitialAssets(void) {
    lambo_mod_boot();
    boot();
    for (;;) {
        if (receive_message()) func_800028D0();
        receive_pads();
        lambo_main_loop_wait();
    }
}
