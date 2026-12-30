// Developer save-state: snapshot guest RAM at a frame boundary and restore it
// later. It is a deterministic debugging aid, not a player quick-save.
// Interactive and headless usage is documented in docs/debugging.md.
//
// What is captured: the low 8 MiB of RDRAM plus the relocated race tables at
// 0x80900000..0x80924000. Developer snapshots use format v2; v1 snapshots cannot
// safely restore pointers into the old object pools and must be recreated.
// PI handles at 0x80800000 and the mod heap at 0x81000000 remain boot-static and
// are not restored. The copy preserves RDRAM's
// byte-swizzle (MEM_B's ^3). Known corrected fog words are replaced with their authored
// values in the save copy, so a new process reapplies density once (docs/HUD.md).
//
// Why this is a frame-boundary operation, not a true resumable save-state: each guest
// OSThread is a real native std::thread with its CPU register file (recomp_context) on a
// native C stack that cannot be serialised. So we snapshot/restore ONLY RDRAM, and do it at
// the entry of the per-frame dispatcher (func_800028D0, just after the warp) -- the
// point where the game is about to read the state word and rebuild the frame from RAM.
// Restoring RDRAM there and letting the dispatcher run rebuilds the frame from the restored
// world. This works because N64 games keep persistent state in RAM and derive transient
// CPU/RSP state each frame; it is a debug tool, not a play-anywhere quicksave.
//
// A load overwrites the state word (0x800CE6AC) too, so a snapshot taken mid-race is
// self-contained: loading it even from the attract screen drops straight into that race.
//
// USAGE
//   Interactive: F7 saves the current RAM to the slot file, F8 restores it.
//   Headless:    LAMBO_STATE_SAVE=<file> auto-captures a spot (state/delay gated);
//                LAMBO_STATE_LOAD=<file> auto-loads on a cold boot -> lands on the spot.
//   LAMBO_STATE_FILE overrides the F7/F8 slot path (default: the active profile's
//   lambo_savestate.lstate).
//
// RELIABILITY / THE ONE RULE: SETTLE BEFORE YOU SAVE.
//   Only guest RAM is captured; each of the game's 7 threads also has native execution state
//   (registers, native call stack) that CANNOT be snapshotted. The main game thread is safe
//   because this call pins it at a fixed frame boundary, but the background asset/PI-loader
//   thread (func_80074884) is not -- if a snapshot is taken WHILE it is streaming track/car
//   data off the cart, restoring RAM under it leaves it mid-job with mismatched native state,
//   which crashes or freezes on load (non-deterministically). The fix is procedural, not code:
//   drive to the spot, PARK and wait a few seconds until the scene has fully loaded, THEN save.
//   A settled snapshot loads reliably; a snapshot grabbed right after entering a race may not.
//
// Another consequence of the same limit: the memcpy runs on the game thread, so the cooperative
// scheduler keeps the other GUEST threads parked -- but the NATIVE RT64 renderer / VI / audio
// threads are not cooperatively scheduled and keep reading RDRAM during the copy. In practice a
// settled restore has been stable, but a mid-scene load can momentarily race those readers (a
// torn frame, or -- with the audio voice tables swapped out from under the audio thread --
// garbled sound). This is a debug tool; hardening the load against those native readers (pause
// RT64/VI + audio-quiesce like the warp does) is tracked as a follow-up.
//
// Threading mirrors src/lambo_warp.c: the SDL main thread only flips an atomic request bit
// (F7/F8 edge-detected in main.cpp's input_sample); the actual RAM copy happens on the game
// thread inside lambo_savestate_tick, at the frame boundary. The copy still has to happen
// there (guest RAM is only stable at that boundary), but the filesystem work (temporary file,
// flush, atomic rename) is handed to src/lambo_savestate_io.cpp so a slow disk cannot stall a
// frame. The worker owns the completed image buffer, so it can never outlive rdram.

#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "lambo_log.h"
#include "lambo_graphics_task.h"
#include "lambo_savestate_io.h"

#include "recomp.h"
#include "lambo_race_field.h"

// After a wholesale RDRAM restore, guest RAM's OSThread.context fields hold the SAVE process's
// native pointers (dangling here). ultramodern re-points them to this process's live thread
// contexts (see lib/N64ModernRuntime patch). This is sound only for OSThreads the loading
// process already has: the game's 7 threads are all created during boot, so a cold-boot load
// covers them, but any thread the snapshot captured that this process lacks keeps a dangling
// context and the scheduler would fault on it -- another reason to snapshot only settled scenes.
extern void ultramodern_relink_thread_contexts(uint8_t* rdram);
// Queues a message for a guest queue as the hardware does. src/lambo_main_loop_idle.cpp.
extern void lambo_send_task_done(uint32_t queue, uint32_t message, int rdp);
// Host-side replay state is deliberately not part of the RDRAM snapshot. Notify the
// deterministic input harness so a load can arm an as-yet-unstarted replay, while a
// mid-replay load is reported as an explicit determinism failure.
extern void lambo_replay_state_loaded(void);
extern void lambo_achievements_state_loaded(void);
extern void lambo_mod_state_restored(void);
// Track Lab packages are process configuration, not guest RAM. Re-apply the
// active correction after restoring guest RAM, but keep this general-purpose
// save-state header independent of optional runtime packages.
extern void lambo_track_patch_on_savestate_loaded(uint8_t* rdram);
extern void lambo_wdc_on_savestate_loaded(uint8_t* rdram);
extern void lambo_rt_probe_invalidate(void);
// Rain caches decoded track geometry keyed by guest pointers a load may reuse.
extern void lambo_rain_invalidate(void);
extern void lambo_vfx_restart(void);
extern void lambo_slip_rumble_reset(void);

#define STATE_VAR   0x800CE6ACu       // game-state halfword (see lambo_warp.c cluster map)
#define RDRAM_SNAP_SIZE 0x800000u     // low 8 MiB = guest-addressable N64 RAM (osMemSize)

// On-disk header (32 bytes). Written/read host-endian: a save-state is a local debug
// artifact, not a portable format. Magic+version+size are validated before any RAM is
// touched, so a truncated or foreign file is rejected rather than corrupting the game.
#define STATE_MAGIC "LMBOSTAT"
#define STATE_VERSION 2u
// reserved[0] marks a payload whose known fog corrections were replaced with
// authored words in the save copy. The header layout is unchanged; v2 also saves relocated race tables.
#define STATE_FOG_AUTHORED 0x31474F46u /* "FOG1" in little-endian header bytes */
typedef struct {
    char     magic[8];             // "LMBOSTAT"
    uint32_t version;              // STATE_VERSION
    uint32_t rdram_size;           // RDRAM_SNAP_SIZE
    uint32_t state;                // captured state-machine word (informational)
    uint32_t reserved[3];
} state_header_t;

// LAMBO_STATE_LOAD names a one-shot boot load (headless agent entry) and is
// parsed on the first tick.

// Request bits flipped by the SDL thread, consumed on the game thread.
#define REQ_SAVE 0x1u
#define REQ_LOAD 0x2u
static _Atomic uint32_t g_req;
static _Atomic int g_env_load_applied;
static _Atomic int g_env_load_failed;

int lambo_savestate_env_load_applied(void) {
    return atomic_load_explicit(&g_env_load_applied, memory_order_acquire);
}
int lambo_savestate_env_load_failed(void) {
    return atomic_load_explicit(&g_env_load_failed, memory_order_acquire);
}

static const char* slot_path(void) {
    const char* p = getenv("LAMBO_STATE_FILE");
    return (p != NULL && p[0] != '\0') ? p : lambo_savestate_default_path();
}

// Validate the path on the game thread (the worker only appends ".tmp"), then snapshot low RAM
// and the race-field extension into one owned buffer. The worker publishes it via a temp file +
// rename, so a crash mid-write can never leave a torn state file (same atomic-write discipline
// as lambo_pak_save). Only the RAM copy needs the frame boundary; fopen/fwrite/fflush/rename do
// not, so they run off-thread.
static void do_save(uint8_t* rdram, const char* path) {
    char tmp[1100];
    if ((size_t)snprintf(tmp, sizeof(tmp), "%s.tmp", path) >= sizeof(tmp)) {
        LAMBO_LOG("state", "save: path too long: %s\n", path);
        return;
    }
    const size_t payload_size = (size_t)RDRAM_SNAP_SIZE + (size_t)LAMBO_FIELD_SIZE;
    const size_t image_size = sizeof(state_header_t) + payload_size;
    uint8_t* image = (uint8_t*)malloc(image_size);
    if (image == NULL) {
        LAMBO_LOG("state", "save: out of memory\n");
        return;
    }

    state_header_t* h = (state_header_t*)image;
    uint8_t* snapshot = image + sizeof(*h);
    const uint64_t copy_started = lambo_savestate_io_now_us();
    memcpy(snapshot, rdram, RDRAM_SNAP_SIZE);
    lambo_graphics_fog_snapshot(rdram, snapshot);
    if (LAMBO_FIELD_SIZE != 0) {
        memcpy(snapshot + RDRAM_SNAP_SIZE,
               rdram + (LAMBO_FIELD_BASE & 0xFFFFFFu), LAMBO_FIELD_SIZE);
    }
    const uint64_t copy_us = lambo_savestate_io_now_us() - copy_started;

    memset(h, 0, sizeof(*h));
    memcpy(h->magic, STATE_MAGIC, 8);
    h->version    = STATE_VERSION;
    h->rdram_size = RDRAM_SNAP_SIZE;
    h->state      = (uint16_t)MEM_H(0, (gpr)(int32_t)STATE_VAR);
    h->reserved[0] = STATE_FOG_AUTHORED;
    h->reserved[1] = 0x52414345u;

    LAMBO_LOG_DEBUG("state", "snapshot copy took %llu us (%zu bytes)\n",
                    (unsigned long long)copy_us, payload_size);
    if (lambo_savestate_io_submit(path, image, image_size) != 0) {
        /* submit releases the buffer on failure */
        LAMBO_LOG_ERROR("state", "save: could not queue %s\n", path);
    }
}

// Explicit exit paths that bypass atexit (std::_Exit) call this next to
// lambo_pak_storage_flush() so an in-flight developer snapshot is completed.
void lambo_savestate_flush(void) {
    lambo_savestate_io_flush();
}

// Exit-time variant: complete queued work and join the writer thread.
void lambo_savestate_shutdown(void) {
    lambo_savestate_io_shutdown();
}

// Work on the RSP and the RDP is not part of guest RAM. The scheduler record says which
// task each one runs (guest/task_scheduler.c), and its queue holds reports not yet read.
#define SCHEDULER       0x80098F08u
#define SCHEDULER_QUEUE (SCHEDULER + 0x40u)
#define RSP_DONE 667u
#define RDP_DONE 668u

static uint32_t guest_word(const uint8_t* rdram, uint32_t address) {
    uint32_t value;
    memcpy(&value, rdram + (address & 0x7FFFFCu), sizeof(value));
    return value;
}

// Nonzero while a processor has a task whose report is still to come.
static int report_due(const uint8_t* rdram, uint32_t task, uint32_t message) {
    if (guest_word(rdram, SCHEDULER + task) == 0) return 0;
    const uint32_t valid = guest_word(rdram, SCHEDULER_QUEUE + 8);
    const uint32_t first = guest_word(rdram, SCHEDULER_QUEUE + 12);
    const uint32_t count = guest_word(rdram, SCHEDULER_QUEUE + 16);
    const uint32_t messages = guest_word(rdram, SCHEDULER_QUEUE + 20);
    if (count == 0 || valid > count) return 1;
    for (uint32_t i = 0; i < valid; ++i) {
        if (guest_word(rdram, messages + (first + i) % count * 4) == message) return 0;
    }
    return 1;
}

// Load <path> fully into a scratch buffer and validate BEFORE overwriting any live RAM, so
// a bad/short file aborts the load with the game untouched. Only on full success do we
// memcpy the payload over low RAM and the race-field extension.
static int do_load(uint8_t* rdram, const char* path) {
    FILE* f = fopen(path, "rb");
    if (f == NULL) {
        LAMBO_LOG("state", "load: cannot open %s\n", path);
        return 0;
    }
    state_header_t h;
    if (fread(&h, 1, sizeof(h), f) != sizeof(h) ||
        memcmp(h.magic, STATE_MAGIC, 8) != 0) {
        LAMBO_LOG("state", "load: %s is not a save-state (bad magic)\n", path);
        fclose(f);
        return 0;
    }
    if (h.version != STATE_VERSION || h.rdram_size != RDRAM_SNAP_SIZE) {
        LAMBO_LOG("state", "load: %s version/size mismatch (v%u size %u)\n",
                path, h.version, h.rdram_size);
        fclose(f);
        return 0;
    }
    if (h.reserved[1] != 0x52414345u) {
        LAMBO_LOG("state", "load: snapshot predates expanded race tables; create a new snapshot\n");
        fclose(f);
        return 0;
    }
    const size_t extension_size = LAMBO_FIELD_SIZE;
    const size_t payload_size = (size_t)RDRAM_SNAP_SIZE + extension_size;
    uint8_t* buf = (uint8_t*)malloc(payload_size);
    if (buf == NULL) {
        LAMBO_LOG("state", "load: out of memory\n");
        fclose(f);
        return 0;
    }
    size_t got = fread(buf, 1, payload_size, f);
    fclose(f);
    if (got != payload_size) {
        LAMBO_LOG("state", "load: %s truncated (%zu/%zu bytes)\n",
                path, got, payload_size);
        free(buf);
        return 0;
    }
    if (h.reserved[0] != STATE_FOG_AUTHORED && !lambo_graphics_fog_legacy_safe(buf)) {
        LAMBO_LOG_WARN("state", "load: legacy snapshot has no authored fog baseline; "
            "use default fog density or create a new save from a fresh race\n");
        free(buf);
        return 0;
    }
    const int rsp_running = report_due(rdram, 0x274, RSP_DONE);
    const int rdp_running = report_due(rdram, 0x278, RDP_DONE);
    memcpy(rdram, buf, RDRAM_SNAP_SIZE);
    if (extension_size) {
        memcpy(rdram + (LAMBO_FIELD_BASE & 0xFFFFFFu), buf + RDRAM_SNAP_SIZE, extension_size);
    }
    free(buf);
    lambo_graphics_fog_loaded(rdram);
    // Repair the native OSThread.context pointers the memcpy just clobbered with the save
    // process's addresses; without this the scheduler dereferences garbage on the next tick.
    ultramodern_relink_thread_contexts(rdram);
    // The restored scheduler may wait for a task that this process never started. Without
    // a report the picture stays frozen, so send the one that no running task will send.
    if (!rsp_running && report_due(rdram, 0x274, RSP_DONE)) lambo_send_task_done(SCHEDULER_QUEUE, RSP_DONE, 0);
    if (!rdp_running && report_due(rdram, 0x278, RDP_DONE)) lambo_send_task_done(SCHEDULER_QUEUE, RDP_DONE, 1);
    lambo_replay_state_loaded();
    lambo_achievements_state_loaded();
    lambo_mod_state_restored();
    lambo_rt_probe_invalidate();
    lambo_rain_invalidate();
    lambo_vfx_restart();
    lambo_slip_rumble_reset();
    lambo_wdc_on_savestate_loaded(rdram);
    // An active package is reapplied idempotently after the wholesale copy;
    // the patch hook decides whether the restored table is a known base or is
    // already corrected, without making the general save-state format package-aware.
    lambo_track_patch_on_savestate_loaded(rdram);
    LAMBO_LOG("state", "loaded %zu bytes from %s (state=%u)\n",
            payload_size, path, h.state);
    return 1;
}

// SDL-thread entry points (edge-detected in main.cpp). Only flip the request bit; the copy
// runs on the game thread at the next frame boundary.
void lambo_savestate_request_save(void) {
    atomic_fetch_or_explicit(&g_req, REQ_SAVE, memory_order_relaxed);
}
void lambo_savestate_request_load(void) {
    atomic_fetch_or_explicit(&g_req, REQ_LOAD, memory_order_relaxed);
}

// Per-frame tick, called by lambo_frame_begin (src/lambo_frame_seams.cpp) on the game
// thread. A restore replaces the guest stack of the caller; see guest/game_states.c.
void lambo_savestate_tick(uint8_t* rdram, recomp_context* ctx) {
    (void)ctx;

    // Env-driven headless triggers, parsed once. LAMBO_STATE_LOAD=<file> auto-loads at boot;
    // LAMBO_STATE_SAVE=<file> auto-saves a spot without a keypress (an agent can pair either
    // with LAMBO_WARP to capture/return to a race deterministically).
    static int env_checked;
    static const char* env_load;
    static int load_min_state;      // auto-load once state >= this (LAMBO_STATE_LOAD_STATE)
    static int load_delay;          // ticks to wait once eligible (LAMBO_STATE_LOAD_DELAY)
    static int load_ticks;          // ticks counted while eligible so far
    static const char* env_save;
    static int save_target_state;   // state to snapshot at (LAMBO_STATE_SAVE_STATE, default 8)
    static int save_delay;          // ticks to wait once in that state (LAMBO_STATE_SAVE_DELAY)
    static int save_ticks;          // ticks counted at the target state so far
    if (!env_checked) {
        env_checked = 1;
        const char* l = getenv("LAMBO_STATE_LOAD");
        env_load = (l != NULL && l[0] != '\0') ? l : NULL;
        const char* lm = getenv("LAMBO_STATE_LOAD_STATE");
        load_min_state = (lm != NULL) ? atoi(lm) : 3;   // 3 = past early boot by default
        const char* ld = getenv("LAMBO_STATE_LOAD_DELAY");
        load_delay = (ld != NULL) ? atoi(ld) : 0;
        const char* s = getenv("LAMBO_STATE_SAVE");
        env_save = (s != NULL && s[0] != '\0') ? s : NULL;
        const char* st = getenv("LAMBO_STATE_SAVE_STATE");
        save_target_state = (st != NULL) ? atoi(st) : 8;   // 8 = in-race (see lambo_warp.c)
        const char* d = getenv("LAMBO_STATE_SAVE_DELAY");
        save_delay = (d != NULL) ? atoi(d) : 0;
    }

    int state = (int16_t)MEM_H(0, (gpr)(int32_t)STATE_VAR);

    if (env_load != NULL && state >= load_min_state) {
        if (load_ticks++ >= load_delay) {
            const char* p = env_load;
            env_load = NULL;      // fire once
            if (do_load(rdram, p)) {
                atomic_store_explicit(&g_env_load_applied, 1, memory_order_release);
            } else {
                atomic_store_explicit(&g_env_load_failed, 1, memory_order_release);
            }
            return;               // don't also process a same-frame save/hotkey request
        }
    }

    if (env_save != NULL && state == save_target_state) {
        if (save_ticks++ >= save_delay) {
            const char* p = env_save;
            env_save = NULL;      // fire once
            do_save(rdram, p);
            return;
        }
    }

    // Manual F7/F8. Like lambo_warp's warpable() guard, hold the request PENDING (don't consume
    // it) until we are past early boot (state >= 3): by then the game's 7 threads exist, so a
    // load's relink can repair them, and we never restore a race snapshot over boot/attract RAM
    // that has not been set up yet. A keypress during boot simply fires on the first real frame.
    if (state < 3) return;
    uint32_t req = atomic_exchange_explicit(&g_req, 0, memory_order_relaxed);
    if (req == 0) return;
    if (req & REQ_LOAD) (void)do_load(rdram, slot_path()); // load wins if both somehow set
    else if (req & REQ_SAVE) do_save(rdram, slot_path());
}
