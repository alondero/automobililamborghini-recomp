#include "race_world.h"

/* Recovered USA audio thread, runtime 0x80066B70..0x80067790. The game thread
 * starts it at boot. From then on it makes one buffer of samples for each
 * retrace message: it lets the synthesizer fill a command list, sends the list
 * to the RSP as a task, and passes the buffer to the audio interface one
 * retrace later. The synthesizer reads the sound data through a cache of ROM
 * pages. Evidence: docs/audio-code-source.md. */

#define ENTRY __attribute__((noinline, section(".recomp_patch")))

typedef struct {
    s32 virtual_voices, voices, updates;
    s32 unknown_0c;
    u32 sample_callback;
    u32 heap;
    s32 output_rate;
} SynthesizerSetup;
typedef struct {
    s32 output_rate;                /* wanted, in samples a second */
    u32 frame_retraces;
    s32 command_limit;
} AudioFrameSetup;

/* Scheduler message with the RSP task from +0x10, as in guest/task_submit.c. */
typedef struct {
    u32 next;
    u8 unknown_04[4];
    s32 kind;
    u8 unknown_0c[4];
    u32 type, flags;
    u32 boot_code, boot_size;
    u32 code;
    u8 unknown_24[4];
    u32 data, data_size;
    u32 stack, stack_size;
    u32 output, output_end;
    u32 list, list_size;
    u32 yield, yield_size;
    u32 reply_queue, reply;
} TaskMessage;
_Static_assert(sizeof(TaskMessage) == 0x58, "TaskMessage");

/* A buffer of stereo samples and the task that fills it. The scheduler sends
 * the message at `done` when the task has ended. */
typedef struct AudioTask {
    u32 samples;
    s16 count;
    u8 unknown_06[2];
    TaskMessage message;
    u8 unknown_60[0x10];
    struct {
        s16 kind;
        u8 unknown_02[2];
        struct AudioTask *task;
        u8 unknown_08[0x18];
    } done;
} AudioTask;
_Static_assert(__builtin_offsetof(AudioTask, message.reply_queue) == 0x58, "reply queue");
_Static_assert(__builtin_offsetof(AudioTask, done) == 0x70, "done");
_Static_assert(sizeof(AudioTask) == 0x90, "AudioTask");

/* A message to the audio thread. */
typedef struct {
    s16 kind;
    u8 unknown_02[2];
    AudioTask *task;
} Message;
enum { MESSAGE_RETRACE = 1, MESSAGE_RESET = 4, MESSAGE_QUIT = 10 };

/* One cached page of the ROM, in one of two lists. */
typedef struct Page {
    struct Page *next, *previous;
    u32 rom;
    u32 last_frame;                 /* the audio frame that used it last */
    u32 memory;
} Page;
_Static_assert(sizeof(Page) == 0x14, "Page stride");
#define PAGES 20
#define PAGE_SIZE 0x800
#define PAGE_READS 15
#define pages ((Page *)0x801105e0u)
#define pages_ready U8_AT(0x801105d0u)
#define used_pages (*(Page **)0x801105d4u)      /* by rising ROM address */
#define free_pages (*(Page **)0x801105d8u)
#define read_request(index) (0x80110780u + (u32)(index) * 24)
#define READ_QUEUE 0x801108e8u                  /* nobody waits for it */
#define READ_MESSAGES 0x80110900u
#define reads_this_frame S32_AT(0x8008c1c4u)

#define audio_frame U32_AT(0x8008c1c0u)
#define command_list(index) U32_AT(0x8010e348u + (u32)(index) * 4)
#define current_list S32_AT(0x8008c1c8u)        /* 0 or 1 */
#define commands_max S32_AT(0x8011077cu)
#define AUDIO_TASKS 3
#define audio_tasks ((AudioTask **)0x8010e350u)
#define first_underrun S32_AT(0x8008c1ccu)      /* starts at 1 */

/* Samples in each retrace's buffer; a sample is four bytes, two channels. */
#define least_samples U32_AT(0x80110770u)
#define frame_samples S32_AT(0x80110774u)
#define most_samples S32_AT(0x80110778u)
#define SAMPLE_STEP 16
#define SPARE_SAMPLES 96

#define scheduler U32_AT(0x8010e340u)
#define task_queue U32_AT(0x8010e344u)
#define SYNTHESIZER 0x8010e580u
#define THREAD 0x8010e360u
#define THREAD_ID 3
#define THREAD_ENTRY 0x80066f98u                /* audio_thread */
#define THREAD_STACK_TOP (0x8010e5d0u + 0x2000u)
#define SAMPLE_CALLBACK 0x80067630u             /* get_sample_reader */
#define PAGE_CALLBACK 0x800673b4u               /* read_cached_samples */
#define RETRACE_QUEUE 0x8010e510u
#define RETRACE_MESSAGES 0x8010e528u
#define DONE_QUEUE 0x8010e548u
#define DONE_MESSAGES 0x8010e560u
#define WAIT 1

#define AUDIO_TASK 2
#define BOOT_CODE 0x80086a90u
#define BOOT_CODE_END 0x80086b60u
#define AUDIO_CODE 0x80087f90u
#define AUDIO_DATA 0x8008fa10u

/* The heap takes the source file and line of each request. */
#define NAME_PAGE 0x8008e950u                   /* LIB_AudioManager.c, five copies */
#define NAME_LAST_PAGE 0x8008e964u
#define NAME_COMMANDS 0x8008e978u
#define NAME_TASK 0x8008e98cu
#define NAME_SAMPLES 0x8008e9a0u
u32 pool_allocate(u32 source_name, s32 source_line, u32 heap, s32 count, s32 size);

void add_scheduler_client(u32 scheduler_address, u32 *client, u32 queue);      /* asks for retrace messages */
void unlink_list_item(Page *page);                 /* takes a page out of its list */
void link_list_item_after(Page *page, Page *after);    /* puts it behind another one */
void stop_audio_library(u32 synthesizer);            /* closes it */
u32 physical_address_of(u32 address);                 /* physical address */
u32 build_audio_commands(u32 commands, s32 *count, u32 samples, s32 sample_count);     /* end of the list */
void start_audio_library(u32 synthesizer, const SynthesizerSetup *setup);
s32 osAiGetLength_recomp(void);
s32 osAiSetFrequency_recomp(s32 rate);
s32 osAiSetNextBuffer_recomp(u32 samples, u32 bytes);
void osCreateMesgQueue_recomp(u32 queue, u32 messages, s32 count);
void osCreateThread_recomp(u32 thread, s32 id, u32 entry, u32 argument, u32 stack, s32 priority);
s32 osPiStartDma_recomp(u32 request, s32 priority, s32 direction, u32 rom, u32 memory, u32 size, u32 queue);
s32 osRecvMesg_recomp(u32 queue, void *message, s32 wait);
s32 osSendMesg_recomp(u32 queue, u32 message, s32 wait);
void osStartThread_recomp(u32 thread);

s32 send_audio_frame(AudioTask *task, const AudioTask *last);
void check_audio_underrun(const AudioTask *task);
void free_unused_sample_pages(void);

static f32 unsigned_to_float(s32 value) {
    f32 result = (f32)value;
    if (value < 0) result += 4294967296.0f;
    return result;
}

/* A little more than one retrace of samples, as the audio tasks work in groups
 * of 16. Each frame then asks for less when some are left. */
static void set_frame_samples(const SynthesizerSetup *synthesizer, const AudioFrameSetup *frame) {
    const f32 samples = unsigned_to_float((s32)frame->frame_retraces) * (f32)synthesizer->output_rate / 60.0f;
    frame_samples = (s32)samples;
    if (unsigned_to_float(frame_samples) < samples) ++frame_samples;
    if ((frame_samples & (SAMPLE_STEP - 1)) != 0) frame_samples = (frame_samples & -SAMPLE_STEP) + SAMPLE_STEP;
    least_samples = (u32)(frame_samples - SAMPLE_STEP);
    most_samples = frame_samples + SPARE_SAMPLES;
}

static void make_pages(u32 heap) {
    s32 i;
    pages[0].previous = 0;
    pages[0].next = 0;
    for (i = 0; i < PAGES - 1; ++i) {
        link_list_item_after(&pages[i + 1], &pages[i]);
        pages[i].memory = pool_allocate(NAME_PAGE, 162, heap, 1, PAGE_SIZE);
    }
    pages[i].memory = pool_allocate(NAME_LAST_PAGE, 165, heap, 1, PAGE_SIZE);
}

ENTRY void start_audio_thread(u32 scheduler_address, u32 queue, SynthesizerSetup *synthesizer, s32 priority,
                         const AudioFrameSetup *frame) {
    pages_ready = 0;
    synthesizer->sample_callback = SAMPLE_CALLBACK;
    synthesizer->output_rate = osAiSetFrequency_recomp(frame->output_rate);
    scheduler = scheduler_address;
    task_queue = queue;
    set_frame_samples(synthesizer, frame);
    start_audio_library(SYNTHESIZER, synthesizer);
    make_pages(synthesizer->heap);

    for (s32 i = 0; i < 2; ++i)
        command_list(i) = pool_allocate(NAME_COMMANDS, 169, synthesizer->heap, 1, frame->command_limit << 3);
    commands_max = frame->command_limit;
    for (s32 i = 0; i < AUDIO_TASKS; ++i) {
        audio_tasks[i] = (AudioTask *)pool_allocate(NAME_TASK, 177, synthesizer->heap, 1, sizeof(AudioTask));
        audio_tasks[i]->done.kind = 2;
        audio_tasks[i]->done.task = audio_tasks[i];
        audio_tasks[i]->samples = pool_allocate(NAME_SAMPLES, 180, synthesizer->heap, 1, most_samples << 2);
    }

    osCreateMesgQueue_recomp(DONE_QUEUE, DONE_MESSAGES, 8);
    osCreateMesgQueue_recomp(RETRACE_QUEUE, RETRACE_MESSAGES, 8);
    osCreateMesgQueue_recomp(READ_QUEUE, READ_MESSAGES, PAGE_READS);
    osCreateThread_recomp(THREAD, THREAD_ID, THREAD_ENTRY, 0, THREAD_STACK_TOP, priority);
    osStartThread_recomp(THREAD);
}

static __attribute__((noinline)) AudioTask *next_task(void) { return audio_tasks[audio_frame % AUDIO_TASKS]; }

/* The thread. The scheduler never sends the message that ends it. A save state from
 * another build can replace this thread's stack during both waits. So the values
 * that live across a wait must fit in registers, and the helpers stay calls. */
ENTRY void audio_thread(u32 argument) {
    u32 client[2];                  /* linked into the scheduler's list */
    const Message *message;
    const AudioTask *last = 0;
    s32 quit = 0;
    (void)argument;
    add_scheduler_client(scheduler, client, RETRACE_QUEUE);
    while (!quit) {
        osRecvMesg_recomp(RETRACE_QUEUE, &message, WAIT);
        switch (message->kind) {
        case MESSAGE_RETRACE:
            if (send_audio_frame(next_task(), last)) {
                osRecvMesg_recomp(DONE_QUEUE, &message, WAIT);
                check_audio_underrun(message->task);
                last = message->task;
            }
            break;
        case MESSAGE_RESET:
            break;
        case MESSAGE_QUIT:
            quit = 1;
        }
    }
    stop_audio_library(SYNTHESIZER);
}

/* Starts the buffer of the last task and sends the next task. Returns 0 when
 * the synthesizer had nothing to do, so no task was sent. */
__attribute__((noinline)) ENTRY s32 send_audio_frame(AudioTask *task, const AudioTask *last) {
    free_unused_sample_pages();
    const u32 samples = physical_address_of(task->samples);
    if (last != 0) osAiSetNextBuffer_recomp(last->samples, (u32)(last->count << 2));

    const s32 left = (s32)((u32)osAiGetLength_recomp() >> 2);
    task->count = (s16)((frame_samples - left + SPARE_SAMPLES) & -SAMPLE_STEP);
    if ((u32)(s32)task->count < least_samples) task->count = (s16)least_samples;
    s32 commands;
    const u32 end = build_audio_commands(command_list(current_list), &commands, samples, task->count);
    if (commands == 0) return 0;

    TaskMessage *const message = &task->message;
    message->next = 0;
    message->reply_queue = DONE_QUEUE;
    message->reply = (u32)&task->done;
    message->kind = 2;
    message->list = command_list(current_list);
    message->list_size = (u32)((s32)(end - command_list(current_list)) >> 3 << 3);
    message->type = AUDIO_TASK;
    message->boot_code = BOOT_CODE;
    message->boot_size = BOOT_CODE_END - BOOT_CODE;
    message->flags = 0;
    message->code = AUDIO_CODE;
    message->data = AUDIO_DATA;
    message->data_size = 0x800;
    message->stack = 0;
    message->stack_size = 0;
    message->output = 0;
    message->output_end = 0;
    message->yield = 0;
    message->yield_size = 0;
    osSendMesg_recomp(task_queue, (u32)message, WAIT);
    current_list ^= 1;
    return 1;
}

/* Meant to notice that the audio ran dry. What is left of it changes nothing:
 * the flag is cleared only when it is clear already. */
__attribute__((noinline)) ENTRY void check_audio_underrun(const AudioTask *task) {
    (void)task;
    if ((u32)osAiGetLength_recomp() >> 2 == 0 && first_underrun == 0) first_underrun = 0;
}

/* Called by the synthesizer for `size` bytes of sound data at a ROM address.
 * Returns the physical address of the bytes, which may still be on their way. */
ENTRY u32 read_cached_samples(u32 rom, s32 size, u32 state) {
    (void)state;
    const s32 end = (s32)rom + size;
    Page *before = 0;
    for (Page *page = used_pages; page != 0; page = page->next) {
        const s32 page_end = (s32)(page->rom + PAGE_SIZE);
        if (rom < page->rom) break;
        if (page_end >= end) {
            page->last_frame = audio_frame;
            return physical_address_of(page->memory + rom - page->rom);
        }
        before = page;
    }

    Page *const page = free_pages;
    /* Out of pages: the original answers with a list record instead of sound data. */
    if (page == 0) return physical_address_of((u32)used_pages);
    free_pages = page->next;
    unlink_list_item(page);
    if (before != 0) {
        link_list_item_after(page, before);
    } else if (used_pages != 0) {
        Page *const first = used_pages;
        used_pages = page;
        page->next = first;
        page->previous = 0;
        first->previous = page;
    } else {
        used_pages = page;
        page->next = 0;
        page->previous = 0;
    }

    const u32 memory = page->memory, odd = rom & 1;
    page->rom = rom - odd;
    page->last_frame = audio_frame;
    const u32 request = read_request(reads_this_frame);
    ++reads_this_frame;
    osPiStartDma_recomp(request, 0, 0, rom - odd, memory, PAGE_SIZE, READ_QUEUE);
    return physical_address_of(memory) + odd;
}

/* Tells the synthesizer which function reads the sound data. */
ENTRY u32 get_sample_reader(u32 *state) {
    if (pages_ready == 0) {
        used_pages = 0;
        free_pages = pages;
        pages_ready = 1;
    }
    *state = 0x801105d0u;
    return PAGE_CALLBACK;
}

/* Starts an audio frame: frees the pages that the frame before did not use. */
ENTRY void free_unused_sample_pages(void) {
    Page *next;
    for (Page *page = used_pages; page != 0; page = next) {
        next = page->next;
        if (page->last_frame + 1 >= audio_frame) continue;
        if (used_pages == page) used_pages = next;
        unlink_list_item(page);
        if (free_pages != 0) {
            link_list_item_after(page, free_pages);
        } else {
            free_pages = page;
            page->next = 0;
            page->previous = 0;
        }
    }
    reads_this_frame = 0;
    ++audio_frame;
}
