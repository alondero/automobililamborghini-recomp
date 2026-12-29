#include "race_world.h"

/* Recovered USA Controller Pak volume code, runtime 0x80079CA0..0x80079F04,
 * 0x8007AB80..0x8007B1E0 and 0x80082610..0x80084160 without the block
 * transfers between them: opening, checking, repairing and formatting a Pak,
 * its identity and its page tables. The notes on it are guest/pak_notes.c and
 * the block transfers guest/pak_blocks.c. The record and the results below are
 * shared with those files. Evidence: docs/save-code-source.md. */

#define PAK __attribute__((noinline, section(".recomp_patch")))
/* For a local that the original reads although nothing has set it. The compiler
 * must take its contents as they are. */
#define LEFT_UNSET(object) __asm__("" : "=m"(object))

enum {
    PAK_OK = 0, PAK_CHANGED = 2, PAK_INCONSISTENT = 3, PAK_BAD_IDENTITY = 10, PAK_NO_MEMORY = 11,
};

#define BLOCK_SIZE 32
#define BLOCKS_PER_PAGE 8
#define PAGES 128                       /* in one bank */
#define MOST_BANKS 62
#define NOTES 16
#define FORCED 1

/* A page of the Pak, or what a page table says in place of the next page. */
typedef union {
    struct { u8 bank, page; };
    u16 value;
} PageLink;
enum { LAST_PAGE = 1, FREE_PAGE = 3 };
/* One bank's table: the next page of each page. Entry 0 holds the checksum of
 * the entries after the system's own. */
typedef struct { PageLink next[PAGES]; } PageTable;
_Static_assert(sizeof(PageTable) == BLOCKS_PER_PAGE * BLOCK_SIZE, "PageTable");

/* The identity of a Pak, one block with four copies. */
typedef struct {
    s32 rebuilt;                        /* -1 after a rebuild */
    u32 random;
    u32 serial[4];
    u16 device;                         /* bit 0: the Pak has memory */
    u8 banks, version;
    u16 checksum, inverted_checksum;
} Identity;
_Static_assert(sizeof(Identity) == BLOCK_SIZE, "Identity");
#define HAS_MEMORY 1
static const u16 identity_blocks[4] = {1, 3, 4, 6};
#define IDENTITY_COPIES 4
#define BANK_MARK_BLOCK 0
#define LABEL_BLOCK 7

typedef struct {
    s32 status;
    void *queue;
    s32 port;
    u8 identity[BLOCK_SIZE];
    u8 label[BLOCK_SIZE];
    s32 version;
    s32 notes;                          /* entries in the note list */
    s32 table_block, mirror_block;      /* the page tables and their copy */
    s32 notes_block;
    s32 first_page;                     /* first one a note can use, in bank 0 */
    u8 banks;
    u8 bank;                            /* the bank switched in */
    u8 unknown_66[2];
} Pak;
_Static_assert(sizeof(Pak) == 0x68, "Pak");
_Static_assert(__builtin_offsetof(Pak, first_page) == 0x60, "first_page");
enum { STATUS_OPEN = 1, STATUS_REPAIRED = 2 };

/* An entry of the note list. */
typedef struct {
    u32 game;
    u16 company;
    PageLink first;
    u8 state, unknown_09;
    u16 unknown_0a;
    u8 extension[4];
    u8 name[16];
} NoteEntry;
_Static_assert(sizeof(NoteEntry) == BLOCK_SIZE, "NoteEntry");

/* Which banks link into each group of four pages. Banks eight apart share
 * their groups. A damaged link can name a page past the end of its bank. In the
 * highest bank that group lies past the others, where nothing reads it; the
 * original puts it over the locals after this record. */
#define LINK_GROUPS 256
#define STRAY_GROUPS 32
typedef struct {
    PageTable table;                    /* the last one read */
    u8 bank;                            /* its bank */
    u8 linked_from[LINK_GROUPS + STRAY_GROUPS];
} BankLinks;
#define NO_BANK 0xff
#define LINK_GROUP(link) ((link).page / 4 + (link).bank % 8 * 32)
#define BANK_BIT(bank) (1 << (bank) % 8)

u32 read_cycle_counter(void);                                                    /* processor clock */
void take_serial_lock(void);                                                   /* takes the serial lock */
void release_serial_lock(void);                                                   /* gives it back */
s32 port_accessory_status(void *queue, s32 port);                                   /* accessory status */
s32 switch_pak_bank(Pak *pak);                                                /* switches pak->bank in */
s32 read_pak_block(void *queue, s32 port, s32 block, void *data);            /* reads a block */
s32 write_pak_block(void *queue, s32 port, s32 block, const void *data, s32 force);   /* writes one */

/* Leaves the calling function with the result of a step that failed. */
#define TRY(step) do { const s32 failed = (step); if (failed != PAK_OK) return failed; } while (0)

static s32 read_block(const Pak *pak, s32 block, void *data) {
    return read_pak_block(pak->queue, pak->port, block, data);
}
static s32 write_block(const Pak *pak, s32 block, const void *data, s32 force) {
    return write_pak_block(pak->queue, pak->port, block, data, force);
}
static s32 switch_bank(Pak *pak, s32 bank) {
    pak->bank = (u8)bank;
    return switch_pak_bank(pak);
}
/* Bank 0 holds everything but the pages of the other banks. */
static s32 select_first_bank(Pak *pak) {
    return pak->bank != 0 ? switch_bank(pak, 0) : PAK_OK;
}
static s32 first_note_page(const Pak *pak, s32 bank) {
    return bank > 0 ? 1 : pak->first_page;
}
/* A page that a note can use. */
static s32 is_note_page(const Pak *pak, PageLink link) {
    return link.value >= pak->first_page && link.bank < pak->banks && link.page > 0 && link.page < PAGES;
}

/* Sum of bytes. */
PAK s32 byte_sum(const u8 *data, s32 size) {
    u32 sum = 0;
    for (s32 i = 0; i < size; ++i) sum += data[i];
    return (u16)sum;
}

/* The two checksums of an identity: the sum of its halfwords, and of their
 * inverses. */
PAK s32 identity_checksums(const u16 *identity, u16 *checksum, u16 *inverted) {
    *inverted = 0;
    *checksum = 0;
    for (u32 i = 0; i < __builtin_offsetof(Identity, checksum) / 2; ++i) {
        const u16 value = identity[i];
        *checksum += value;
        *inverted += (u16)~value;
    }
    return 0;
}

static s32 checksums_match(const Identity *identity) {
    u16 checksum, inverted;
    identity_checksums((const u16 *)identity, &checksum, &inverted);
    return identity->checksum == checksum && identity->inverted_checksum == inverted;
}

static s32 same_block(const void *left, const void *right) {
    for (s32 i = 0; i < BLOCK_SIZE; ++i)
        if (((const u8 *)left)[i] != ((const u8 *)right)[i]) return 0;
    return 1;
}

/* Makes a new identity from a damaged one and stores its four copies. The
 * banks are counted by marking the first block of each: a missing bank shows
 * the first one again, so its mark changes. The marks stay on the Pak. */
PAK s32 rebuild_pak_identity(Pak *pak, const Identity *damaged, Identity *rebuilt) {
    u8 mark[BLOCK_SIZE], check[BLOCK_SIZE];
    s32 banks;
    TRY(select_first_bank(pak));

    rebuilt->rebuilt = -1;
    rebuilt->random = read_cycle_counter();
    for (s32 i = 0; i < 4; ++i) rebuilt->serial[i] = damaged->serial[i];

    for (banks = 0; banks < MOST_BANKS; ++banks) {
        TRY(switch_bank(pak, banks));
        TRY(read_block(pak, BANK_MARK_BLOCK, mark));
        mark[0] = (u8)(banks | 0x80);
        for (s32 i = 1; i < BLOCK_SIZE; ++i) mark[i] = (u8)~mark[i];
        TRY(write_block(pak, BANK_MARK_BLOCK, mark, 0));
        TRY(read_block(pak, BANK_MARK_BLOCK, check));
        if (!same_block(mark, check)) break;
        if (banks > 0) {
            TRY(switch_bank(pak, 0));
            TRY(read_block(pak, BANK_MARK_BLOCK, mark));
            if (mark[0] != 0x80) break;
        }
    }
    TRY(switch_bank(pak, 0));

    rebuilt->device = (u16)((damaged->device & ~HAS_MEMORY) | (banks > 0 ? HAS_MEMORY : 0));
    rebuilt->banks = (u8)banks;
    rebuilt->version = damaged->version;
    identity_checksums((const u16 *)rebuilt, &rebuilt->checksum, &rebuilt->inverted_checksum);
    for (s32 i = 0; i < IDENTITY_COPIES; ++i) TRY(write_block(pak, identity_blocks[i], rebuilt, FORCED));
    TRY(read_block(pak, identity_blocks[0], mark));
    return same_block(rebuilt, mark) ? PAK_OK : PAK_BAD_IDENTITY;
}

/* Reads the first good copy of the identity after the main one, and stores it
 * over the others. */
PAK s32 repair_identity_from_copy(Pak *pak, Identity *identity) {
    s32 good;
    TRY(select_first_bank(pak));
    for (good = 1; good < IDENTITY_COPIES; ++good) {
        TRY(read_block(pak, identity_blocks[good], identity));
        if (checksums_match(identity)) break;
    }
    if (good == IDENTITY_COPIES) return PAK_BAD_IDENTITY;
    for (s32 i = 0; i < IDENTITY_COPIES; ++i)
        if (i != good) TRY(write_block(pak, identity_blocks[i], identity, FORCED));
    return PAK_OK;
}

/* Fills in the record from a good identity and reads the label. */
static s32 describe_pak(Pak *pak, const Identity *identity) {
    for (s32 i = 0; i < BLOCK_SIZE; ++i) pak->identity[i] = ((const u8 *)identity)[i];
    pak->version = identity->version;
    pak->banks = identity->banks;
    pak->first_page = pak->banks * 2 + 3;
    pak->notes = NOTES;
    pak->table_block = BLOCKS_PER_PAGE;
    pak->mirror_block = pak->banks * BLOCKS_PER_PAGE + BLOCKS_PER_PAGE;
    pak->notes_block = pak->mirror_block + pak->banks * BLOCKS_PER_PAGE;
    return read_block(pak, LABEL_BLOCK, pak->label);
}

/* Reads the identity, repaired from a copy or made again when it is damaged,
 * and fills in the record. */
static s32 load_identity(Pak *pak) {
    Identity stored, rebuilt;
    const Identity *identity = &stored;
    TRY(select_first_bank(pak));
    TRY(read_block(pak, identity_blocks[0], &stored));
    if (!checksums_match(&stored)) {
        const s32 result = repair_identity_from_copy(pak, &stored);
        if (result == PAK_BAD_IDENTITY) {
            TRY(rebuild_pak_identity(pak, &stored, &rebuilt));
            identity = &rebuilt;
        } else if (result != PAK_OK) {
            return result;
        }
    }
    if (!(identity->device & HAS_MEMORY)) {
        TRY(rebuild_pak_identity(pak, identity, &rebuilt));
        identity = &rebuilt;
        if (!(rebuilt.device & HAS_MEMORY)) return PAK_NO_MEMORY;
    }
    return describe_pak(pak, identity);
}
/* The original has this function twice: for the driver, and for the game's
 * repair question. */
PAK s32 load_pak_identity(Pak *pak) {
    return load_identity(pak);
}
PAK s32 repair_controller_pak(Pak *pak) {
    return load_identity(pak);
}

/* PAK_CHANGED when another Pak than the opened one is there. */
PAK s32 check_pak_changed(Pak *pak) {
    u8 identity[BLOCK_SIZE];
    TRY(select_first_bank(pak));
    const s32 result = read_block(pak, identity_blocks[0], identity);
    if (result == PAK_CHANGED) TRY(read_block(pak, identity_blocks[0], identity));
    else if (result != PAK_OK) return result;
    return same_block(identity, pak->identity) ? PAK_OK : PAK_CHANGED;
}

static u8 table_checksum(const PageTable *table, s32 first) {
    return (u8)byte_sum((const u8 *)&table->next[first], (PAGES - first) * 2);
}

/* Writes a bank's page table and its copy, or reads the table. A good table
 * that was read is also stored over the copy. For a bad one the copy is used,
 * but only when its checksum fits the bad table: that helps when no more than
 * the checksum is damaged. Failed transfers count only in the first loop, and
 * there not for the main table of a write. */
PAK s32 transfer_page_table(Pak *pak, PageTable *table, s32 write, s32 bank) {
    u8 *const blocks = (u8 *)table;
    u8 *const stored = &table->next[0].page;
    const s32 table_block = pak->table_block + (u8)bank * BLOCKS_PER_PAGE;
    const s32 mirror_block = pak->mirror_block + (u8)bank * BLOCKS_PER_PAGE;
    TRY(select_first_bank(pak));
    const s32 first = first_note_page(pak, (u8)bank);
    if ((u8)write == 1) *stored = table_checksum(table, first);

    for (s32 i = 0; i < BLOCKS_PER_PAGE; ++i) {
        s32 result;
        if ((u8)write == 1) {
            write_block(pak, table_block + i, blocks + i * BLOCK_SIZE, 0);
            result = write_block(pak, mirror_block + i, blocks + i * BLOCK_SIZE, 0);
        } else {
            result = read_block(pak, table_block + i, blocks + i * BLOCK_SIZE);
        }
        if (result != PAK_OK) return result;
    }
    if ((u8)write != 0) return PAK_OK;

    const u8 checksum = table_checksum(table, first);
    if (*stored == checksum) {
        for (s32 i = 0; i < BLOCKS_PER_PAGE; ++i) write_block(pak, mirror_block + i, blocks + i * BLOCK_SIZE, 0);
        return PAK_OK;
    }
    for (s32 i = 0; i < BLOCKS_PER_PAGE; ++i) read_block(pak, mirror_block + i, blocks + i * BLOCK_SIZE);
    if (*stored != checksum) return PAK_INCONSISTENT;
    for (s32 i = 0; i < BLOCKS_PER_PAGE; ++i) write_block(pak, table_block + i, blocks + i * BLOCK_SIZE, 0);
    return PAK_OK;
}

/* Reads a table for the file system check, which also looks at a bad one. */
static s32 read_any_table(Pak *pak, PageTable *table, s32 bank) {
    const s32 result = transfer_page_table(pak, table, 0, bank);
    return result == PAK_INCONSISTENT ? PAK_OK : result;
}

/* Notes every link from one bank into another. */
PAK s32 list_bank_links(Pak *pak, BankLinks *links) {
    PageTable table;
    for (s32 i = 0; i < LINK_GROUPS; ++i) links->linked_from[i] = 0;
    links->bank = NO_BANK;
    for (u8 bank = 0; bank < pak->banks; ++bank) {
        const s32 first = first_note_page(pak, bank);
        TRY(read_any_table(pak, &table, bank));
        for (s32 page = first; page < PAGES; ++page) {
            const PageLink link = table.next[page];
            if (link.value >= pak->first_page && link.bank != bank)
                links->linked_from[LINK_GROUP(link)] |= (u8)BANK_BIT(bank);
        }
    }
    return PAK_OK;
}

/* How many pages lead to this one: 0, 1, or 2 for more. A transfer that failed
 * gives its result instead, which the caller takes for a count. */
PAK s32 count_page_references(Pak *pak, PageLink wanted, BankLinks *links) {
    const u8 *const linked_from = &links->linked_from[LINK_GROUP(wanted)];
    s32 count = 0;
    for (u8 bank = 0; bank < pak->banks; ++bank) {
        const s32 first = first_note_page(pak, bank);
        if (bank != wanted.bank && !(*linked_from & BANK_BIT(bank))) continue;
        if (bank != links->bank) {
            TRY(read_any_table(pak, &links->table, bank));
            links->bank = bank;
        }
        for (s32 page = first; count < 2 && page < PAGES; ++page)
            if (links->table.next[page].value == wanted.value) ++count;
        if (count >= 2) return 2;
    }
    return count;
}

/* Follows a note through its pages. Nonzero in `broken` when a page has other
 * links to it than the page before, or the chain does not end. */
static s32 check_chain(Pak *pak, PageLink link, BankLinks *links, PageTable *table, s32 *broken) {
    s32 excess = 0, expected = 0;
    u8 bank = NO_BANK;
    while (is_note_page(pak, link)) {
        if (bank != link.bank) {
            bank = link.bank;
            TRY(read_any_table(pak, table, bank));
        }
        excess = count_page_references(pak, link, links) - expected;
        if (excess != 0) break;
        expected = 1;                   /* the first page has no page before it */
        link = table->next[link.page];
    }
    *broken = excess != 0 || link.value != LAST_PAGE;
    return PAK_OK;
}

static s32 erase_entry(Pak *pak, s32 index, NoteEntry *entry) {
    entry->company = 0;
    entry->game = 0;
    entry->first.value = 0;
    entry->state = 0;
    entry->unknown_0a = 0;
    TRY(select_first_bank(pak));
    return write_block(pak, pak->notes_block + index, entry, 0);
}

/* The check at every opening. Removes notes with half an owner or a broken
 * chain, then frees every page that no note uses. STATUS_REPAIRED tells
 * whether a note was removed. */
PAK s32 check_pak_file_system(Pak *pak) {
    BankLinks links;
    PageTable table, checked;
    NoteEntry entry;
    PageLink at[NOTES];
    s32 removed = 0;

    s32 result = check_pak_changed(pak);
    if (result == PAK_CHANGED) result = load_pak_identity(pak);
    if (result != PAK_OK) return result;
    TRY(list_bank_links(pak, &links));

    for (s32 i = 0; i < pak->notes; ++i) {
        s32 broken;
        TRY(read_block(pak, pak->notes_block + i, &entry));
        if (entry.company == 0 && entry.game == 0) continue;
        if (entry.company != 0 && entry.game != 0) {
            TRY(check_chain(pak, entry.first, &links, &table, &broken));
            if (!broken) continue;
        }
        TRY(erase_entry(pak, i, &entry));
        ++removed;
    }

    for (s32 i = 0; i < pak->notes; ++i) {
        TRY(read_block(pak, pak->notes_block + i, &entry));
        const s32 used = entry.company != 0 && entry.game != 0 && entry.first.value >= (u16)pak->first_page;
        at[i].value = used ? entry.first.value : 0;
    }

    /* New tables with the chains of the notes alone. A chain that leaves the
     * bank goes on when its next bank comes up, if that is a later one. */
    for (u8 bank = 0; bank < pak->banks; ++bank) {
        TRY(read_any_table(pak, &table, bank));
        const s32 first = first_note_page(pak, bank);
        for (s32 page = 0; page < PAGES; ++page) {
            if (page < first) checked.next[page] = table.next[page];
            else checked.next[page].value = FREE_PAGE;
        }
        for (s32 i = 0; i < pak->notes; ++i) {
            while (at[i].bank == bank && at[i].value >= (u16)pak->first_page) {
                const u8 page = at[i].page;
                checked.next[page] = table.next[page];
                at[i] = table.next[page];
            }
        }
        TRY(transfer_page_table(pak, &checked, 1, bank));
    }

    if (removed != 0) pak->status |= STATUS_REPAIRED;
    else pak->status &= ~STATUS_REPAIRED;
    return PAK_OK;
}

/* Opens the Pak of a port. The original checks an identity here that it never
 * read. What the stack holds does not pass, so every opening restores the main
 * identity from its first copy. */
PAK s32 open_controller_pak(void *queue, Pak *pak, s32 port) {
    Identity unread, rebuilt;
    const Identity *identity = &unread;
    LEFT_UNSET(unread);

    take_serial_lock();
    const s32 accessory = port_accessory_status(queue, port);
    release_serial_lock();
    if (accessory != PAK_OK) return accessory;

    pak->queue = queue;
    pak->port = port;
    pak->status = 0;
    TRY(switch_bank(pak, 0));
    if (!checksums_match(&unread)) TRY(repair_identity_from_copy(pak, &unread));
    if (!(identity->device & HAS_MEMORY)) {
        TRY(rebuild_pak_identity(pak, identity, &rebuilt));
        identity = &rebuilt;
        if (!(rebuilt.device & HAS_MEMORY)) return PAK_NO_MEMORY;
    }
    TRY(describe_pak(pak, identity));
    const s32 result = check_pak_file_system(pak);
    pak->status |= STATUS_OPEN;
    return result;
}

/* Empties a Pak: no notes and all pages free. A port that cannot be used is
 * reported with the serial lock still taken. */
PAK s32 format_controller_pak(Pak *pak, void *queue, s32 port) {
    NoteEntry blank;
    PageTable table;
    const u8 *const blocks = (const u8 *)&table;

    take_serial_lock();
    TRY(port_accessory_status(queue, port));
    pak->status ^= STATUS_OPEN;
    pak->queue = queue;
    pak->port = port;
    release_serial_lock();
    TRY(load_pak_identity(pak));
    TRY(select_first_bank(pak));

    for (s32 i = 0; i < BLOCK_SIZE; ++i) ((u8 *)&blank)[i] = 0;
    for (s32 i = 0; i < pak->notes; ++i)
        TRY(write_pak_block(queue, port, pak->notes_block + i, &blank, 0));

    for (s32 bank = 0; bank == 0 || bank < pak->banks; ++bank) {
        const s32 first = first_note_page(pak, bank);
        for (s32 page = bank == 0 ? 0 : 1; page < PAGES; ++page)
            table.next[page].value = page < first ? 0 : FREE_PAGE;
        table.next[0].value = (u16)byte_sum((const u8 *)&table.next[first], (PAGES - first) * 2);
        for (s32 i = 0; i < BLOCKS_PER_PAGE; ++i) {
            const s32 block = bank * BLOCKS_PER_PAGE + i;
            TRY(write_pak_block(queue, port, pak->table_block + block, blocks + i * BLOCK_SIZE, 0));
            TRY(write_pak_block(queue, port, pak->mirror_block + block, blocks + i * BLOCK_SIZE, 0));
        }
    }
    return PAK_OK;
}
