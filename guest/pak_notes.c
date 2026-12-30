#include "race_world.h"

/* Recovered USA Controller Pak notes, runtime 0x8007A530..0x8007AB80 and
 * 0x8007B1E0..0x8007C658: the label, the free space, and listing, finding,
 * making, reading, writing and deleting a note. guest/pak_files.c calls these
 * for the game. The page tables and the checks are guest/pak_volume.c and the
 * block transfers guest/pak_blocks.c. The record and the results below are
 * shared with those files. Evidence: docs/save-code-source.md. */

#define PAK __attribute__((noinline, section(".recomp_patch")))
/* For a local that the original uses although nothing has set all of it. The
 * compiler must take its contents as they are. */
#define LEFT_UNSET(object) __asm__("" : "=m"(object))

enum {
    PAK_OK = 0, PAK_CHANGED = 2, PAK_INCONSISTENT = 3, PAK_BAD_REQUEST = 5, PAK_NO_DATA = 6,
    PAK_FULL = 7, PAK_LIST_FULL = 8, PAK_NOTE_EXISTS = 9,
};

#define BLOCK_SIZE 32
#define BLOCKS_PER_PAGE 8
#define PAGE_SIZE 256
#define PAGES 128                       /* in one bank */
#define NAME_LENGTH 16
#define EXTENSION_LENGTH 4

/* A page of the Pak, or what a page table says in place of the next page. */
typedef union {
    struct { u8 bank, page; };
    u16 value;
} PageLink;
enum { LAST_PAGE = 1, FREE_PAGE = 3 };
#define NO_PAGE (-1)
/* One bank's table: the next page of each page. Entry 0 holds its checksum. */
typedef struct { PageLink next[PAGES]; } PageTable;

typedef struct {
    s32 status;
    void *queue;
    s32 port;
    u8 identity[BLOCK_SIZE];
    u8 label[BLOCK_SIZE];
    s32 version;
    s32 notes;                          /* entries in the note list */
    s32 table_block, mirror_block;
    s32 notes_block;
    s32 first_page;                     /* first one a note can use, in bank 0 */
    u8 banks;
    u8 bank;                            /* the bank switched in */
    u8 unknown_66[2];
} Pak;
_Static_assert(sizeof(Pak) == 0x68, "Pak");
enum { STATUS_OPEN = 1 };

/* An entry of the note list. */
typedef struct {
    u32 game;
    u16 company;
    PageLink first;
    u8 state;
    u8 unknown_09;
    u16 unknown_0a;
    u8 extension[EXTENSION_LENGTH];
    u8 name[NAME_LENGTH];
} NoteEntry;
_Static_assert(sizeof(NoteEntry) == BLOCK_SIZE, "NoteEntry");
#define NO_NOTE (-1)
enum { STATE_WRITTEN = 2 };

/* What the game is told about a note. */
typedef struct {
    s32 size;
    u32 game;
    u16 company;
    u8 extension[EXTENSION_LENGTH];
    u8 name[NAME_LENGTH];
    u8 unknown_1e[2];
} NoteState;
_Static_assert(__builtin_offsetof(NoteState, name) == 14, "name");

enum { READ = 0, WRITE = 1 };

s32 byte_sum(const u8 *data, s32 size);                                /* byte sum */
s32 check_pak_changed(Pak *pak);                                                /* PAK_CHANGED for another Pak */
s32 transfer_page_table(Pak *pak, PageTable *table, s32 write, s32 bank);         /* a bank's page table */
s32 switch_pak_bank(Pak *pak);                                                /* switches pak->bank in */
s32 read_pak_block(void *queue, s32 port, s32 block, void *data);            /* reads a block */
s32 write_pak_block(void *queue, s32 port, s32 block, const void *data, s32 force);   /* writes one */

/* Leaves the calling function with the result of a step that failed. */
#define TRY(step) do { const s32 failed = (step); if (failed != PAK_OK) return failed; } while (0)
/* Every request starts so. Only another Pak stops it here; a Pak that does not
 * answer is left to the next transfer. */
#define CHECK_SAME_PAK(pak) do { if (check_pak_changed(pak) == PAK_CHANGED) return PAK_CHANGED; } while (0)
#define CHECK_OPEN(pak) do { if (!((pak)->status & STATUS_OPEN)) return PAK_BAD_REQUEST; } while (0)

static s32 switch_bank(Pak *pak, s32 bank) {
    pak->bank = (u8)bank;
    return switch_pak_bank(pak);
}
static s32 select_first_bank(Pak *pak) {
    return pak->bank != 0 ? switch_bank(pak, 0) : PAK_OK;
}
static s32 read_entry(const Pak *pak, s32 index, NoteEntry *entry) {
    return read_pak_block(pak->queue, pak->port, pak->notes_block + index, entry);
}
static s32 write_entry(const Pak *pak, s32 index, const NoteEntry *entry) {
    return write_pak_block(pak->queue, pak->port, pak->notes_block + index, entry, 0);
}
static s32 first_note_page(const Pak *pak, s32 bank) {
    return bank > 0 ? 1 : pak->first_page;
}
static s32 is_note_page(const Pak *pak, PageLink link) {
    return link.value >= pak->first_page && link.bank < pak->banks && link.page > 0 && link.page < PAGES;
}

/* Copies the label up to its first zero, without an end mark. */
PAK s32 read_pak_label(Pak *pak, u8 *label, s32 *length) {
    s32 i;
    if (label == 0) return PAK_BAD_REQUEST;
    CHECK_SAME_PAK(pak);
    for (i = 0; i < BLOCK_SIZE; ++i) {
        if (pak->label[i] == 0) break;
        *label++ = pak->label[i];
    }
    *length = i;
    return PAK_OK;
}

/* Counts the notes. */
PAK s32 count_pak_notes(Pak *pak, s32 *most, s32 *used) {
    s32 count = 0;
    CHECK_OPEN(pak);
    CHECK_SAME_PAK(pak);
    TRY(select_first_bank(pak));
    for (s32 i = 0; i < pak->notes; ++i) {
        NoteEntry entry;
        TRY(read_entry(pak, i, &entry));
        if (entry.company != 0 && entry.game != 0) ++count;
    }
    *used = count;
    *most = pak->notes;
    return PAK_OK;
}

/* Free space in bytes. */
PAK s32 pak_free_space(Pak *pak, s32 *bytes) {
    PageTable table;
    s32 pages = 0;
    CHECK_OPEN(pak);
    CHECK_SAME_PAK(pak);
    for (u8 bank = 0; bank < pak->banks; ++bank) {
        TRY(transfer_page_table(pak, &table, 0, bank));
        for (s32 page = first_note_page(pak, bank); page < PAGES; ++page)
            if (table.next[page].value == FREE_PAGE) ++pages;
    }
    *bytes = pages * PAGE_SIZE;
    return PAK_OK;
}

/* Owner, name and size of a note. The size comes from counting its pages. The
 * walk checks for another bank only after the second link of a table, so a page
 * whose first link leaves the bank is followed through the wrong table. A chain
 * that ends in anything but LAST_PAGE is asked for again without end. */
PAK s32 read_note_state(Pak *pak, s32 index, NoteState *state) {
    PageTable table;
    NoteEntry entry;
    PageLink link;
    s32 pages = 0;
    LEFT_UNSET(link);
    if (index >= pak->notes || index < 0) return PAK_BAD_REQUEST;
    CHECK_OPEN(pak);
    CHECK_SAME_PAK(pak);
    TRY(select_first_bank(pak));
    TRY(read_entry(pak, index, &entry));
    if (entry.company == 0 || entry.game == 0) return PAK_BAD_REQUEST;
    if (entry.first.value < pak->first_page) return PAK_INCONSISTENT;

    PageLink at = entry.first;
    while (at.bank < pak->banks) {
        TRY(transfer_page_table(pak, &table, 0, at.bank));
        link = table.next[at.page];
        ++pages;
        while (link.value >= pak->first_page) {
            ++pages;
            link = table.next[link.page];
            if (link.bank != at.bank) {
                at = link;
                break;
            }
        }
        if (link.value == LAST_PAGE) break;
    }
    if (link.value != LAST_PAGE) return PAK_INCONSISTENT;

    state->size = pages * PAGE_SIZE;
    state->company = entry.company;
    state->game = entry.game;
    for (s32 i = 0; i < NAME_LENGTH; ++i) state->name[i] = entry.name[i];
    for (s32 i = 0; i < EXTENSION_LENGTH; ++i) state->extension[i] = entry.extension[i];
    return PAK_OK;
}

static s32 same_text(const u8 *wanted, const u8 *stored, s32 length) {
    for (s32 i = 0; i < length; ++i)
        if (wanted[i] != stored[i]) return 0;
    return 1;
}

/* Finds a note by its owner and, when given, its name and extension. With all
 * of them zero it finds a free entry. */
PAK s32 search_pak_note(Pak *pak, s32 company, u32 game, const u8 *name, const u8 *extension, s32 *index) {
    CHECK_SAME_PAK(pak);
    for (s32 i = 0; i < pak->notes; ++i) {
        NoteEntry entry;
        TRY(read_entry(pak, i, &entry));
        if (entry.company != (u16)company || entry.game != game) continue;
        if (name != 0 && !same_text(name, entry.name, NAME_LENGTH)) continue;
        if (extension != 0 && !same_text(extension, entry.extension, EXTENSION_LENGTH)) continue;
        *index = i;
        return PAK_OK;
    }
    *index = NO_NOTE;
    return PAK_BAD_REQUEST;
}

/* Clears a page. A failed write ends the loop, but its result is lost. */
PAK s32 clear_pak_page(Pak *pak, s32 page, const u8 *zeros, s32 bank) {
    TRY(switch_bank(pak, bank));
    for (s32 i = 0; i < BLOCKS_PER_PAGE; ++i)
        if (write_pak_block(pak->queue, pak->port, page * BLOCKS_PER_PAGE + i, zeros, 0) != PAK_OK) break;
    return switch_bank(pak, 0);
}

/* Takes up to `wanted` free pages of a bank, chains them in its table and
 * clears them. Gives the first one or NO_PAGE, and how many. When the bank ran
 * out, `open_end` is the page whose link is still to be set, and that page is
 * not cleared; otherwise the chain is ended and `open_end` is 0. */
PAK s32 allocate_pak_pages(Pak *pak, PageTable *table, s32 wanted, s32 *first, s32 bank, s32 *taken, s32 *open_end) {
    u8 zeros[BLOCK_SIZE];
    s32 page = first_note_page(pak, (u8)bank), last;
    while (page < PAGES && table->next[page].value != FREE_PAGE) ++page;
    if (page == PAGES) {
        *first = NO_PAGE;
        return PAK_OK;
    }
    for (s32 i = 0; i < BLOCK_SIZE; ++i) zeros[i] = 0;

    const s32 start = page;
    *taken = 1;
    last = page++;
    while (*taken < wanted && page < PAGES) {
        if (table->next[page].value == FREE_PAGE) {
            table->next[last].bank = (u8)bank;
            table->next[last].page = (u8)page;
            TRY(clear_pak_page(pak, last, zeros, (u8)bank));
            last = page;
            ++*taken;
        }
        ++page;
    }
    *first = start;
    if (page == PAGES && *taken < wanted) {
        *open_end = last;
        return PAK_OK;
    }
    table->next[last].value = LAST_PAGE;
    const s32 result = clear_pak_page(pak, last, zeros, (u8)bank);
    *open_end = 0;
    return result;
}

/* Makes a note with room for `size` bytes and gives its index. The state byte
 * and the one after it are never set, so whether a read before the first write
 * is refused depends on what the stack held. */
PAK s32 create_pak_note(Pak *pak, s32 company, u32 game, const u8 *name, const u8 *extension, s32 size, s32 *index) {
    PageTable table, previous;          /* of this bank, and of the last bank used */
    NoteEntry entry;
    PageLink start;
    s32 free_bytes, first, taken, open_end, previous_end = 0, result;
    s32 runs = 0;                       /* banks that gave pages */
    u8 bank, previous_bank = 0;
    LEFT_UNSET(entry);
    /* A Pak without banks leaves these unset. It has no free space, so only a
     * negative size gets that far. */
    LEFT_UNSET(previous);
    LEFT_UNSET(start);
    LEFT_UNSET(first);
    LEFT_UNSET(taken);
    LEFT_UNSET(open_end);

    if ((u16)company == 0 || game == 0) return PAK_BAD_REQUEST;
    s32 pages = (size + PAGE_SIZE - 1) / PAGE_SIZE;
    CHECK_OPEN(pak);
    CHECK_SAME_PAK(pak);
    result = search_pak_note(pak, (u16)company, game, name, extension, index);
    if (result != PAK_OK && result != PAK_BAD_REQUEST) return result;
    if (*index != NO_NOTE) return PAK_NOTE_EXISTS;
    LEFT_UNSET(free_bytes);
    pak_free_space(pak, &free_bytes);
    if (size > free_bytes) return PAK_FULL;
    if (pages == 0) return PAK_BAD_REQUEST;
    result = search_pak_note(pak, 0, 0, 0, 0, index);
    if (result != PAK_OK && result != PAK_BAD_REQUEST) return result;
    if (*index == NO_NOTE) return PAK_LIST_FULL;

    for (bank = 0; bank < pak->banks; ++bank) {
        TRY(transfer_page_table(pak, &table, 0, bank));
        TRY(allocate_pak_pages(pak, &table, pages, &first, bank, &taken, &open_end));
        if (first == NO_PAGE) continue;
        if (runs == 0) {
            start.bank = bank;
            start.page = (u8)first;
        } else {
            previous.next[previous_end].bank = bank;
            previous.next[previous_end].page = (u8)first;
            TRY(transfer_page_table(pak, &previous, 1, previous_bank));
        }
        for (s32 i = 0; i < PAGES; ++i) previous.next[i] = table.next[i];
        ++runs;
        previous_end = open_end;
        previous_bank = bank;
        if (taken >= pages) {
            pages = 0;
            break;
        }
        pages -= taken;
    }
    if (pages > 0 || first == NO_PAGE) return PAK_INCONSISTENT;
    /* The chain is complete, so this lands in entry 0, where the checksum
     * replaces the page. The bank stays there and does no harm. */
    previous.next[previous_end].bank = bank;
    previous.next[previous_end].page = (u8)first;
    TRY(transfer_page_table(pak, &previous, 1, previous_bank));

    entry.unknown_0a = 0;
    entry.first = start;
    entry.company = (u16)company;
    entry.game = game;
    for (s32 i = 0; i < NAME_LENGTH; ++i) entry.name[i] = name[i];
    for (s32 i = 0; i < EXTENSION_LENGTH; ++i) entry.extension[i] = extension[i];
    return write_entry(pak, *index, &entry);
}

/* Steps `link` to the page after it. `bank` is the one that `table` holds. */
PAK s32 next_note_page(Pak *pak, u8 *bank, PageTable *table, PageLink *link) {
    if (*bank != link->bank) {
        *bank = link->bank;
        TRY(transfer_page_table(pak, table, 0, *bank));
    }
    *link = table->next[link->page];
    if (is_note_page(pak, *link)) return PAK_OK;
    return link->value == LAST_PAGE ? PAK_BAD_REQUEST : PAK_INCONSISTENT;
}

/* Reads or writes whole blocks of a note. The first write marks the note as
 * written; a note without the mark cannot be read. */
PAK s32 transfer_pak_note(Pak *pak, s32 index, s32 write, s32 offset, s32 size, u8 *data) {
    PageTable table;
    NoteEntry entry;
    u8 table_bank = 0xff;
    if (index >= pak->notes || index < 0) return PAK_BAD_REQUEST;
    if (size <= 0 || size % BLOCK_SIZE != 0) return PAK_BAD_REQUEST;
    if (offset < 0 || offset % BLOCK_SIZE != 0) return PAK_BAD_REQUEST;
    CHECK_OPEN(pak);
    CHECK_SAME_PAK(pak);
    TRY(select_first_bank(pak));
    TRY(read_entry(pak, index, &entry));
    if (!is_note_page(pak, entry.first))
        return entry.first.value == LAST_PAGE ? PAK_BAD_REQUEST : PAK_INCONSISTENT;
    if ((u8)write == READ && !(entry.state & STATE_WRITTEN)) return PAK_NO_DATA;

    PageLink at = entry.first;
    s32 block = offset / BLOCK_SIZE;    /* inside the page */
    for (; block >= BLOCKS_PER_PAGE; block -= BLOCKS_PER_PAGE)
        TRY(next_note_page(pak, &table_bank, &table, &at));

    for (s32 left = size / BLOCK_SIZE; left > 0; --left, ++block, data += BLOCK_SIZE) {
        if (block == BLOCKS_PER_PAGE) {
            TRY(next_note_page(pak, &table_bank, &table, &at));
            block = 0;
        }
        if (pak->bank != at.bank) TRY(switch_bank(pak, at.bank));
        const u16 position = (u16)(at.page * BLOCKS_PER_PAGE + block);
        if ((u8)write == READ) TRY(read_pak_block(pak->queue, pak->port, position, data));
        else TRY(write_pak_block(pak->queue, pak->port, position, data, 0));
    }

    if ((u8)write == WRITE && !(entry.state & STATE_WRITTEN)) {
        entry.state |= STATE_WRITTEN;
        TRY(switch_bank(pak, 0));
        TRY(write_entry(pak, index, &entry));
    }
    return PAK_OK;
}

/* Adds the bytes of a page to `sum`. */
PAK s32 sum_pak_page(Pak *pak, s32 page, u16 *sum, s32 bank) {
    u8 data[BLOCK_SIZE];
    TRY(switch_bank(pak, bank));
    for (s32 i = 0; i < BLOCKS_PER_PAGE; ++i) {
        const s32 result = read_pak_block(pak->queue, pak->port, (u8)page * BLOCKS_PER_PAGE + i, data);
        if (result != PAK_OK) {
            switch_bank(pak, 0);
            return result;
        }
        *sum += (u16)byte_sum(data, BLOCK_SIZE);
    }
    return switch_bank(pak, 0);
}

/* Follows a chain through one bank, sums its pages and frees them in the table.
 * `release` 1 frees the first page too. Gives the link that left the bank
 * or ended the chain. For a link into another bank the page with the same
 * number in this bank is freed as well, whoever owns it. */
PAK s32 release_page_chain(Pak *pak, PageTable *table, s32 page, u16 *sum, s32 bank, PageLink *next, s32 release) {
    PageLink link = table->next[(u8)page];
    const s32 lowest = first_note_page(pak, link.value == LAST_PAGE ? (u8)bank : link.bank);
    if (link.page < lowest && link.value != LAST_PAGE) return PAK_INCONSISTENT;
    *next = link;
    if (release == 1) table->next[(u8)page].value = FREE_PAGE;
    TRY(sum_pak_page(pak, (u8)page, sum, (u8)bank));
    if (link.value == LAST_PAGE) return PAK_OK;

    while (link.value >= pak->first_page) {
        const u8 here = link.page;
        link = table->next[here];
        table->next[here].value = FREE_PAGE;
        TRY(sum_pak_page(pak, here, sum, (u8)bank));
        if (link.bank != (u8)bank) break;
    }
    if (link.value >= pak->first_page) table->next[link.page].value = FREE_PAGE;
    *next = link;
    return PAK_OK;
}

/* Deletes a note. It reads every page for a sum that nothing uses. */
PAK s32 remove_pak_note(Pak *pak, s32 company, u32 game, const u8 *name, const u8 *extension) {
    PageTable table;
    NoteEntry entry;
    PageLink next;
    s32 index;
    u16 sum = 0;
    if ((u16)company == 0 || game == 0) return PAK_BAD_REQUEST;
    CHECK_OPEN(pak);
    CHECK_SAME_PAK(pak);
    TRY(select_first_bank(pak));
    TRY(search_pak_note(pak, (u16)company, game, name, extension, &index));
    if (index == NO_NOTE) return PAK_BAD_REQUEST;
    TRY(read_entry(pak, index, &entry));

    PageLink at = entry.first;
    while (at.bank < pak->banks) {
        TRY(transfer_page_table(pak, &table, 0, at.bank));
        TRY(release_page_chain(pak, &table, at.page, &sum, at.bank, &next, 1));
        TRY(transfer_page_table(pak, &table, 1, at.bank));
        if (next.value == LAST_PAGE) break;
        at = next;
    }
    if (at.bank >= pak->banks) return PAK_INCONSISTENT;

    entry.game = 0;
    entry.company = 0;
    entry.first.value = 0;
    entry.unknown_0a = 0;
    for (s32 i = 0; i < NAME_LENGTH; ++i) entry.name[i] = 0;
    for (s32 i = 0; i < EXTENSION_LENGTH; ++i) entry.extension[i] = 0;
    entry.state = 0;
    return write_entry(pak, index, &entry);
}
