# Address translation entries, which map addresses outside the direct RAM windows.
#   write_translation_entry_31  func_8007DCC0, runtime 0x8007D0C0  writes entry 31 at start-up
#   write_translation_entry  func_80074F90, runtime 0x80074390  writes one entry
#   translate_mapped_address  func_80080890, runtime 0x8007FC90  finds the RAM address of a mapped address
# Evidence: docs/system-library-source.md. The host has no such unit, so the game
# does not use this copy.
#
# An entry maps two neighbouring pages, one per EntryLo register. EntryLo holds the
# RAM address shifted right by 6 and these flags. EntryHi holds the mapped address
# and, in its low byte, the address space the entry belongs to; every function
# keeps the current one.

        .set    noreorder
        .set    noat
        .set    mips3

        .equ    ENTRY_GLOBAL, 0x01        # valid in every address space
        .equ    ENTRY_VALID, 0x02
        .equ    ENTRY_WRITABLE, 0x04
        .equ    ENTRY_CACHED, 0x18
        .equ    ENTRY_UNCACHED, 0x10
        .equ    ADDRESS_SPACE_MASK, 0xFF
        .equ    UNMAPPED, 0x80000000      # an entry for this address is never used
        .equ    NOT_FOUND, 0x80000000     # Index bit after a failed search
        .equ    MAPPED_PAGE, 0xC0000000
        .equ    MAPPED_TARGET, 0x80000000 # physical
        .equ    PAGE_BITS, 0x1FFF         # offset within two 4 KB pages
        .equ    RAM_PAGE_BITS, 0x3FFFFFC0 # address part of EntryLo

# void map_start_page(void)
# Entry 31 maps the 4 KB page at 0xC0000000, uncached, to physical address
# 0x80000000. The page after it is not mapped. No code that was found uses it.
        .section .text.func_8007DCC0, "ax"
        .globl  func_8007DCC0
func_8007DCC0:
write_translation_entry_31:
        mfc0    $t0, $10                # EntryHi
        addiu   $t1, $zero, 31
        mtc0    $t1, $0                 # Index
        mtc0    $zero, $5               # PageMask
        addiu   $t2, $zero, ENTRY_GLOBAL | ENTRY_VALID | ENTRY_WRITABLE | ENTRY_UNCACHED
        lui     $t1, MAPPED_PAGE >> 16
        mtc0    $t1, $10                # EntryHi
        lui     $t1, MAPPED_TARGET >> 16
        srl     $t3, $t1, 6
        or      $t3, $t3, $t2
        mtc0    $t3, $2                 # EntryLo0
        addiu   $t1, $zero, ENTRY_GLOBAL
        mtc0    $t1, $3                 # EntryLo1
        nop
        tlbwi
        nop
        nop
        nop
        nop
        mtc0    $t0, $10                # EntryHi
        jr      $ra
        nop

# void map_entry(s32 index, u32 page_mask, u32 address, u32 even_page, u32 odd_page, s32 space)
# A page of -1 is not mapped. A space of -1 makes the entry valid in all of them.
        .section .text.func_80074F90, "ax"
        .globl  func_80074F90
func_80074F90:
write_translation_entry:
        mfc0    $t0, $10                # EntryHi
        mtc0    $a0, $0                 # Index
        mtc0    $a1, $5                 # PageMask
        lw      $t1, 0x14($sp)
        addiu   $at, $zero, -1
        beq     $t1, $at, .Lglobal
        addiu   $t4, $zero, ENTRY_GLOBAL
        addiu   $t2, $zero, ENTRY_VALID | ENTRY_WRITABLE | ENTRY_CACHED
        b       .Lset_address
        or      $a2, $a2, $t1
.Lglobal:
        addiu   $t2, $zero, ENTRY_GLOBAL | ENTRY_VALID | ENTRY_WRITABLE | ENTRY_CACHED
.Lset_address:
        mtc0    $a2, $10                # EntryHi
        addiu   $at, $zero, -1
        beq     $a3, $at, .Lno_even_page
        nop
        srl     $t3, $a3, 6
        or      $t3, $t3, $t2
        mtc0    $t3, $2                 # EntryLo0
        b       .Lodd_page
        nop
.Lno_even_page:
        mtc0    $t4, $2                 # EntryLo0
.Lodd_page:
        lw      $t3, 0x10($sp)
        addiu   $at, $zero, -1
        beq     $t3, $at, .Lno_odd_page
        nop
        srl     $t3, $t3, 6
        or      $t3, $t3, $t2
        mtc0    $t3, $3                 # EntryLo1
        b       .Lwrite
        nop
.Lno_odd_page:
        mtc0    $t4, $3                 # EntryLo1
        addiu   $at, $zero, -1
        bne     $a3, $at, .Lwrite
        nop
        # Neither page: the entry gets an address that is never looked up.
        lui     $t3, UNMAPPED >> 16
        mtc0    $t3, $10                # EntryHi
.Lwrite:
        nop
        tlbwi
        nop
        nop
        nop
        nop
        mtc0    $t0, $10                # EntryHi
        jr      $ra
        nop

# u32 mapped_to_ram(u32 address): returns -1 when nothing maps the address.
# PageMask gives the size of one page. That bit of the address chooses the half of
# the entry, and the bits below it are the offset within the page.
        .section .text.func_80080890, "ax"
        .globl  func_80080890
func_80080890:
translate_mapped_address:
        mfc0    $t0, $10                # EntryHi
        andi    $t1, $t0, ADDRESS_SPACE_MASK
        addiu   $at, $zero, ~PAGE_BITS
        and     $t2, $a0, $at
        or      $t1, $t1, $t2
        mtc0    $t1, $10                # EntryHi
        nop
        nop
        nop
        tlbp
        nop
        nop
        mfc0    $t3, $0                 # Index
        lui     $at, NOT_FOUND >> 16
        and     $t3, $t3, $at
        bnez    $t3, .Lnot_mapped
        nop
        tlbr
        nop
        nop
        nop

        # One page: half of (mask + two smallest pages).
        mfc0    $t3, $5                 # PageMask
        addi    $t3, $t3, PAGE_BITS + 1
        srl     $t3, $t3, 1
        and     $t4, $t3, $a0
        bnez    $t4, .Lodd
        addi    $t3, $t3, -1
        mfc0    $v0, $2                 # EntryLo0
        b       .Lcheck_valid
        nop
.Lodd:
        mfc0    $v0, $3                 # EntryLo1
.Lcheck_valid:
        andi    $t5, $v0, ENTRY_VALID
        beqz    $t5, .Lnot_mapped
        nop
        lui     $at, RAM_PAGE_BITS >> 16
        ori     $at, $at, RAM_PAGE_BITS & 0xFFFF
        and     $v0, $v0, $at
        sll     $v0, $v0, 6
        and     $t5, $a0, $t3
        add     $v0, $v0, $t5
        b       .Ldone
        nop
.Lnot_mapped:
        addiu   $v0, $zero, -1
.Ldone:
        mtc0    $t0, $10                # EntryHi
        jr      $ra
        nop
