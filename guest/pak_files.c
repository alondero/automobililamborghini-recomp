#include "race_world.h"

/* Recovered USA Controller Pak file access, runtime 0x80068B10..0x80069BA0:
 * the scan that finds a Pak and lists its notes, the text of the Pak's
 * character set, and find, save, load and delete for one note. The Pak driver
 * below these stays recompiled. Evidence: docs/save-code-source.md. */

#define PAK __attribute__((noinline, section(".recomp_patch")))

/* Results of the Pak driver, named after what the game reports for them. */
enum {
    DRIVER_OK = 0, DRIVER_NO_PAK = 1, DRIVER_NEW_PAK = 2, DRIVER_DAMAGED = 3, DRIVER_NO_CONTACT = 4,
    DRIVER_NO_ROOM = 8, DRIVER_EXISTS = 9, DRIVER_BAD_ID = 10, DRIVER_NOT_A_PAK = 11,
};

#define PORTS 4
#define scan_ready S32_AT(0x8008c1d0u)
#define pad_queue 0x80112658u
#define pad_queue_messages 0x80112678u
#define pad_status 0x80110d50u
#define pak_queue U32_AT(0x80110d60u)
#define connected_ports 0x800a39d8u
#define save_port S16_AT(0x800985f8u)
#define pak_port S32_AT(0x80110f48u)

/* Driver records: one for each port's Rumble Pak, one for the Pak in use and
 * one for the first look at a port. */
#define RUMBLE_STRIDE 0x68
#define rumble_record(port) (0x80110d68u + (u32)((s32)(port) * RUMBLE_STRIDE))
#define THE_PAK 0x80110f50u
#define PROBED_PAK 0x80110fb8u
#define rumble_pak ((s32 *)0x80110f08u)
#define motor_running ((s32 *)0x80110f18u)
#define rumble_request ((s32 *)0x80110f28u)
#define rumble_pulse ((s32 *)0x80110f38u)
#define rumble_paks S32_AT(0x80112650u)

/* The notes of the Pak in use, as the driver gives them and as listed. */
#define NAME_LENGTH 16
#define EXTENSION_LENGTH 4
typedef struct {
    s32 size;
    u32 game;
    u16 company;
    u8 extension[EXTENSION_LENGTH];
    u8 name[NAME_LENGTH];
    u8 unknown_1e[2];
} DriverNote;
_Static_assert(sizeof(DriverNote) == 32, "DriverNote stride");
typedef struct {
    u8 shown_name[NAME_LENGTH + 1], shown_extension[EXTENSION_LENGTH + 1];
    u8 name[NAME_LENGTH + 1], extension[EXTENSION_LENGTH + 1];
    s32 size;
    u16 company;
    u32 game;
} Note;
_Static_assert(sizeof(Note) == 56, "Note stride");
_Static_assert(__builtin_offsetof(Note, extension) == 0x27, "note extension");
#define pak_label ((u8 *)0x80111020u)
#define notes_allowed U32_AT(0x80111044u)
#define notes_used U32_AT(0x80111048u)
#define free_bytes 0x8011104cu
#define driver_notes ((const DriverNote *)0x80111050u)
#define notes ((Note *)0x80111850u)

/* The Pak's character set as ASCII. Codes without a character read as space. */
#define ascii_of ((const u8 *)0x8008c1d4u)
#define CODES 256
#define CODE_SPACE 15
#define FIRST_CODE 16

#define OS_EVENT_SI 5
void osCreateMesgQueue_recomp(u32 queue, u32 messages, s32 count);
void osSetEventMesg_recomp(s32 event, u32 queue, s32 value);

/* Pak and controller driver. */
void func_8007A170(u32 queue, u32 connected, u32 status);           /* starts the controllers */
void func_8007A530(u32 queue, u8 *paks);                            /* ports with an accessory */
s32 func_8007A8A0(u32 queue, u32 pak, s32 port);                    /* opens a Controller Pak */
s32 func_8007AF60(u32 queue, u32 rumble, s32 port);                 /* opens a Rumble Pak */
s32 func_8007B130(u32 pak, u8 *label, s32 *length);
s32 func_8007B1F0(u32 pak, u32 *allowed, u32 *used);
s32 func_8007B340(u32 pak, u32 bytes);                              /* free space */
s32 func_8007B490(u32 pak, u32 index, const DriverNote *note);
s32 func_8007B780(u32 pak);                                         /* repairs */
s32 func_8007B9E0(u32 pak, u32 queue, s32 port);                    /* formats */
s32 func_8007BDE0(u32 pak, s32 company, u32 game, const u8 *name, const u8 *extension, s32 *file);
s32 func_8007BFA0(u32 pak, s32 company, u32 game, const u8 *name, const u8 *extension, u32 size, s32 *file);
s32 func_8007C84C(u32 pak, s32 file, s32 write, s32 offset, u32 size, void *data);
s32 func_8007CC50(u32 pak, s32 company, u32 game, const u8 *name, const u8 *extension);

void func_8006A82C(s32 port);                                       /* stops the motor */

enum { SCAN_ALL = 0, SCAN_THIS_PORT = 1, SCAN_NEXT = 2 };
enum { PAK_READY = 0, PAK_MISSING = -1, PAK_UNREADABLE = -2 };

static void start_scanner(void) {
    if (scan_ready != 0) return;
    scan_ready = 1;
    osCreateMesgQueue_recomp(pad_queue, pad_queue_messages, 10);
    osSetEventMesg_recomp(OS_EVENT_SI, 0x80098278u, S32_AT(0x80112670u));
    func_8007A170(pad_queue, connected_ports, pad_status);
    pak_queue = pad_queue;
}

/* Finds the ports with a Rumble Pak: an accessory without a Pak's file system
 * that answers as a motor. */
static void find_rumble_paks(void) {
    rumble_paks = 0;
    for (s32 port = 0; port < PORTS; ++port) {
        if (func_8007A8A0(pak_queue, PROBED_PAK, port) != DRIVER_BAD_ID) continue;
        const s32 result = func_8007AF60(pak_queue, rumble_record(port), port);
        if (result == DRIVER_NO_PAK || result == DRIVER_NO_CONTACT || result == DRIVER_NOT_A_PAK) {
            rumble_pak[port] = 0;
            continue;
        }
        ++rumble_paks;
        rumble_pak[port] = 1;
        rumble_request[port] = 0;
        rumble_pulse[port] = 0;
        func_8006A82C(port);
        motor_running[port] = 1;
    }
}

/* Copies the raw characters, and the same text in ASCII. */
static void copy_text(u8 *raw, u8 *shown, const u8 *from, u32 length) {
    for (u32 i = 0; i < length; ++i) {
        raw[i] = from[i];
        shown[i] = ascii_of[from[i]];
    }
    raw[length] = 0;
    shown[length] = 0;
}

static void list_notes(void) {
    s32 length;
    u32 found = 0;
    func_8007B130(THE_PAK, pak_label, &length);
    pak_label[length] = 0;
    func_8007B1F0(THE_PAK, &notes_allowed, &notes_used);
    func_8007B340(THE_PAK, free_bytes);
    /* Repeats until the driver has given every note it counted. */
    while (notes_used != found) {
        found = 0;
        for (u32 i = 0; i < notes_allowed; ++i)
            if (func_8007B490(THE_PAK, i, &driver_notes[found]) == DRIVER_OK) ++found;
    }
    for (u32 i = 0; i < notes_used; ++i) {
        const DriverNote *const from = &driver_notes[i];
        Note *const note = &notes[i];
        note->size = from->size;
        note->company = from->company;
        note->game = from->game;
        copy_text(note->name, note->shown_name, from->name, NAME_LENGTH);
        copy_text(note->extension, note->shown_extension, from->extension, EXTENSION_LENGTH);
    }
}

/* Finds a Controller Pak and lists its notes. The scan starts at port 0, at the
 * port in use alone, or at the port after it. Leaves the port in pak_port. */
PAK s32 func_80069710(s32 mode) {
    u8 paks = 0xff;
    s32 port = 0;

    start_scanner();
    if (mode == SCAN_ALL || mode == SCAN_NEXT) {
        func_8007A530(pak_queue, &paks);
        for (s32 i = 0; i < PORTS; ++i) rumble_pak[i] = 0;
    }
    find_rumble_paks();

    if (paks != 0) {
        if (mode == SCAN_NEXT) {
            port = pak_port + 1;
            if ((u32)port >= PORTS) port = 0;
            save_port = -1;
            mode = SCAN_ALL;
        }
        for (s32 tries = 0; tries < PORTS; ++tries) {
            if (mode == SCAN_ALL ? (paks & (1 << port)) != 0 : port == pak_port) {
                pak_port = port;
                switch (func_8007A8A0(pak_queue, THE_PAK, pak_port)) {
                case DRIVER_OK:
                    list_notes();
                    return PAK_READY;
                case DRIVER_BAD_ID:
                    if (rumble_pak[port] != 0) break;
                    /* fall through */
                case DRIVER_NO_CONTACT:
                    if (save_port < 0 || save_port == pak_port) return PAK_UNREADABLE;
                    break;
                }
            }
            if ((u32)++port >= PORTS) port = 0;
        }
    }
    pak_port = -1;
    return PAK_MISSING;
}

/* Repairs the Pak in use; 0, or the driver's result when it failed. */
PAK s32 func_80069E7C(void) {
    const s32 result = func_8007B780(THE_PAK);
    if (result != DRIVER_OK) return result;
    func_80069710(SCAN_THIS_PORT);
    return 0;
}

/* Formats the Pak in use. Nothing in the game calls this. */
PAK s32 func_80069ED8(void) {
    const s32 result = func_8007B9E0(THE_PAK, pak_queue, pak_port);
    if (result != DRIVER_OK) return result;
    func_80069710(SCAN_THIS_PORT);
    return 0;
}

/* ASCII to the Pak's characters. Small letters become capitals, and anything
 * the set does not have becomes a space. */
PAK void func_80069F44(u8 *codes, const u8 *text) {
    u32 length = 0;
    for (; text[length] != 0; ++length) {
        u8 letter = text[length];
        u8 code = CODE_SPACE;
        if (letter != ' ') {
            if (letter >= 'a' && letter <= 'z') letter -= 'a' - 'A';
            for (u32 i = FIRST_CODE; i < CODES; ++i) {
                if (ascii_of[i] != letter) continue;
                code = (u8)i;
                break;
            }
        }
        codes[length] = code;
    }
    codes[length] = 0;
}

/* The Pak's characters to ASCII. Nothing in the game calls this. */
PAK void func_8006A05C(u8 *text, const u8 *codes) {
    u32 length = 0;
    for (; codes[length] != 0; ++length) text[length] = ascii_of[codes[length]];
    text[length] = 0;
}

/* A file name in the Pak's characters. The fields touch as in the original,
 * where the end mark of a full name or extension falls on the next field. */
typedef struct {
    u8 extension[EXTENSION_LENGTH];
    u8 name[NAME_LENGTH];
    s32 file;
} FileName;
#define NAME_OFFSET 4
_Static_assert(__builtin_offsetof(FileName, name) == NAME_OFFSET, "name follows extension");

static void encode_name(FileName *to, const u8 *name, const u8 *extension) {
    u8 *const bytes = (u8 *)to;
    for (s32 i = 0; i < NAME_LENGTH; ++i) to->name[i] = 0;
    func_80069F44(bytes + NAME_OFFSET, name);
    for (s32 i = 0; i < EXTENSION_LENGTH; ++i) to->extension[i] = 0;
    func_80069F44(bytes, extension);
}

s32 func_8006A684(const u8 *name, const u8 *extension, s32 company, u32 game, s32 plain_text);

/* Finds a note: 1 when it is there, 0 when it is not. The name is plain text,
 * or already in the Pak's characters. */
PAK s32 func_8006A0D4(const u8 *name, const u8 *extension, s32 company, u32 game, s32 plain_text) {
    FileName encoded;
    s32 result;
    if ((u8)plain_text != 0) {
        encode_name(&encoded, name, extension);
        result = func_8007BDE0(THE_PAK, (u16)company, game, encoded.name, encoded.extension, &encoded.file);
    } else {
        result = func_8007BDE0(THE_PAK, (u16)company, game, name, extension, &encoded.file);
    }
    switch (result) {
    case DRIVER_OK: return 1;
    case DRIVER_NEW_PAK: return -1;
    case DRIVER_DAMAGED: return -2;
    case DRIVER_NO_CONTACT: return -3;
    case DRIVER_NO_PAK: return -4;
    default: return 0;
    }
}

/* The Pak stores whole blocks of 32 bytes. */
static u32 whole_blocks(u32 size) {
    if (size >> 5 << 5 != size) size = (size >> 5 << 5) + 32;
    return size;
}

/* Results of a save. */
enum {
    SAVE_DELETE_FAILED = -1, SAVE_NEW_PAK = -2, SAVE_DAMAGED = -3, SAVE_NO_ROOM = -4,
    SAVE_FAILED = -5, SAVE_NO_CONTACT = -6, SAVE_NO_PAK = -7,
};

static s32 save_result(s32 result) {
    switch (result) {
    case DRIVER_NO_PAK: return SAVE_NO_PAK;
    case DRIVER_NEW_PAK: return SAVE_NEW_PAK;
    case DRIVER_DAMAGED: return SAVE_DAMAGED;
    case DRIVER_NO_CONTACT: return SAVE_NO_CONTACT;
    default: return SAVE_FAILED;
    }
}

/* Saves a file, in place of an older one with the same name. */
PAK s32 func_8006A22C(const u8 *name, const u8 *extension, s32 company, u32 game, void *data, u32 size) {
    FileName encoded;
    encode_name(&encoded, name, extension);
    size = whole_blocks(size);
    switch (func_8006A0D4(name, extension, (u16)company, game, 1)) {
    case 1:
        if (func_8006A684(name, extension, (u16)company, game, 1) != 0) return SAVE_DELETE_FAILED;
        break;
    case -1: return SAVE_NEW_PAK;
    case -2: return SAVE_DAMAGED;
    case -3: return SAVE_NO_CONTACT;
    case -4: return SAVE_NO_PAK;
    }
    s32 result = func_8007BFA0(THE_PAK, (u16)company, game, encoded.name, encoded.extension, size, &encoded.file);
    if (result == DRIVER_NO_ROOM) return SAVE_NO_ROOM;
    if (result == DRIVER_EXISTS) return SAVE_DELETE_FAILED;
    if (result != DRIVER_OK) return save_result(result);
    result = func_8007C84C(THE_PAK, encoded.file, 1, 0, size, data);
    if (result != DRIVER_OK) return save_result(result);
    func_80069710(SCAN_THIS_PORT);
    return 0;
}

/* Results of a load. */
enum {
    LOAD_NOT_FOUND = -1, LOAD_NEW_PAK = -2, LOAD_DAMAGED = -3, LOAD_FAILED = -4, LOAD_NO_CONTACT = -5,
    LOAD_NO_PAK = -6,
};

static s32 load_result(s32 result, s32 otherwise) {
    switch (result) {
    case DRIVER_OK: return 0;
    case DRIVER_NO_PAK: return LOAD_NO_PAK;
    case DRIVER_NEW_PAK: return LOAD_NEW_PAK;
    case DRIVER_DAMAGED: return LOAD_DAMAGED;
    case DRIVER_NO_CONTACT: return LOAD_NO_CONTACT;
    default: return otherwise;
    }
}

PAK s32 func_8006A4BC(const u8 *name, const u8 *extension, s32 company, u32 game, void *data, u32 size) {
    FileName encoded;
    encode_name(&encoded, name, extension);
    size = whole_blocks(size);
    const s32 result = func_8007BDE0(THE_PAK, (u16)company, game, encoded.name, encoded.extension, &encoded.file);
    if (result != DRIVER_OK) return load_result(result, LOAD_NOT_FOUND);
    return load_result(func_8007C84C(THE_PAK, encoded.file, 0, 0, size, data), LOAD_FAILED);
}

/* Deletes a note; 0 when that worked. */
PAK s32 func_8006A684(const u8 *name, const u8 *extension, s32 company, u32 game, s32 plain_text) {
    FileName encoded;
    s32 result;
    if ((u8)plain_text != 0) {
        encode_name(&encoded, name, extension);
        result = func_8007CC50(THE_PAK, (u16)company, game, encoded.name, encoded.extension);
    } else {
        result = func_8007CC50(THE_PAK, (u16)company, game, name, extension);
    }
    if (result != DRIVER_OK) return -1;
    func_80069710(SCAN_THIS_PORT);
    return 0;
}
