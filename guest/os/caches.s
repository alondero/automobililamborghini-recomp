# Cache maintenance. RAM and the caches only agree after these calls, and the RCP
# reads and writes RAM behind the caches.
#   write_back_data_cache  func_80075A60, runtime 0x80074E60  writes a range back to RAM
#   drop_data_cache  func_80075CD0, runtime 0x800750D0  drops a range from the data cache
#   empty_data_cache  func_8007F2D0, runtime 0x8007E6D0  empties the whole data cache
#   drop_code_cache  func_8007DC40, runtime 0x8007D040  drops a range from the code cache
# Evidence: docs/system-library-source.md. The host has no caches, so the game
# does not use this copy.
#
# The three range functions take (void *start, s32 size) and do nothing for a size
# of zero or less, or for a range that wraps past the end of the address space.
# A range as large as the cache is handled by walking every cache line instead,
# which affects all of memory.

        .set    noreorder
        .set    noat
        .set    mips3

        .equ    DATA_LINE, 16
        .equ    CODE_LINE, 32
        .equ    DATA_CACHE_SIZE, 0x2000
        .equ    CODE_CACHE_SIZE, 0x4000
        .equ    CACHED_RAM, 0x80000000    # index operations use any cached address
        .equ    CODE_INDEX_INVALIDATE, 0x00 # cache operation codes
        .equ    DATA_INDEX_WRITE_BACK_INVALIDATE, 0x01
        .equ    CODE_INVALIDATE, 0x10
        .equ    DATA_INVALIDATE, 0x11
        .equ    DATA_WRITE_BACK_INVALIDATE, 0x15
        .equ    DATA_WRITE_BACK, 0x19

# Data cache, write back: the RCP can then read what the processor wrote.
        .section .text.func_80075A60, "ax"
        .globl  func_80075A60
func_80075A60:
write_back_data_cache:
        blez    $a1, .Lwrite_done
        nop
        addiu   $t3, $zero, DATA_CACHE_SIZE
        sltu    $at, $a1, $t3
        beqz    $at, .Lwrite_all
        nop

        # Every line from the one that holds the first byte.
        move    $t0, $a0
        addu    $t1, $a0, $a1
        sltu    $at, $t0, $t1
        beqz    $at, .Lwrite_done
        nop
        andi    $t2, $t0, DATA_LINE - 1
        addiu   $t1, $t1, -DATA_LINE
        subu    $t0, $t0, $t2
.Lwrite_line:
        cache   DATA_WRITE_BACK, 0($t0)
        sltu    $at, $t0, $t1
        bnez    $at, .Lwrite_line
        addiu   $t0, $t0, DATA_LINE
.Lwrite_done:
        jr      $ra
        nop

        # The whole cache, by index. This also drops the lines.
.Lwrite_all:
        lui     $t0, CACHED_RAM >> 16
        addu    $t1, $t0, $t3
        addiu   $t1, $t1, -DATA_LINE
.Lwrite_index:
        cache   DATA_INDEX_WRITE_BACK_INVALIDATE, 0($t0)
        sltu    $at, $t0, $t1
        bnez    $at, .Lwrite_index
        addiu   $t0, $t0, DATA_LINE
        jr      $ra
        nop

# Data cache, drop: the processor then reads what the RCP or a transfer wrote.
# A line only partly inside the range also holds other data, so the first and the
# last such line are written back before they are dropped.
        .section .text.func_80075CD0, "ax"
        .globl  func_80075CD0
func_80075CD0:
drop_data_cache:
        blez    $a1, .Ldrop_done
        nop
        addiu   $t3, $zero, DATA_CACHE_SIZE
        sltu    $at, $a1, $t3
        beqz    $at, .Ldrop_all
        nop
        move    $t0, $a0
        addu    $t1, $a0, $a1
        sltu    $at, $t0, $t1
        beqz    $at, .Ldrop_done
        nop
        andi    $t2, $t0, DATA_LINE - 1
        beqz    $t2, .Ldrop_last
        addiu   $t1, $t1, -DATA_LINE
        subu    $t0, $t0, $t2
        cache   DATA_WRITE_BACK_INVALIDATE, 0($t0)
        sltu    $at, $t0, $t1
        beqz    $at, .Ldrop_done
        nop
        addiu   $t0, $t0, DATA_LINE

        # The end of the range, less one line. The partly covered line is the next one.
.Ldrop_last:
        andi    $t2, $t1, DATA_LINE - 1
        beqz    $t2, .Ldrop_line
        nop
        subu    $t1, $t1, $t2
        cache   DATA_WRITE_BACK_INVALIDATE, 16($t1)
        sltu    $at, $t1, $t0
        bnez    $at, .Ldrop_done
        nop

        # Whole lines.
.Ldrop_line:
        cache   DATA_INVALIDATE, 0($t0)
        sltu    $at, $t0, $t1
        bnez    $at, .Ldrop_line
        addiu   $t0, $t0, DATA_LINE
.Ldrop_done:
        jr      $ra
        nop

        # The whole cache, by index: written back, so nothing is lost.
.Ldrop_all:
        lui     $t0, CACHED_RAM >> 16
        addu    $t1, $t0, $t3
        addiu   $t1, $t1, -DATA_LINE
.Ldrop_index:
        cache   DATA_INDEX_WRITE_BACK_INVALIDATE, 0($t0)
        sltu    $at, $t0, $t1
        bnez    $at, .Ldrop_index
        addiu   $t0, $t0, DATA_LINE
        jr      $ra
        nop

# void empty_data_cache(void): writes back and drops every line.
        .section .text.func_8007F2D0, "ax"
        .globl  func_8007F2D0
func_8007F2D0:
empty_data_cache:
        lui     $t0, CACHED_RAM >> 16
        addiu   $t2, $zero, DATA_CACHE_SIZE
        addu    $t1, $t0, $t2
        addiu   $t1, $t1, -DATA_LINE
.Lempty_index:
        cache   DATA_INDEX_WRITE_BACK_INVALIDATE, 0($t0)
        sltu    $at, $t0, $t1
        bnez    $at, .Lempty_index
        addiu   $t0, $t0, DATA_LINE
        jr      $ra
        nop

# Code cache, drop: needed after code is copied to RAM.
        .section .text.func_8007DC40, "ax"
        .globl  func_8007DC40
func_8007DC40:
drop_code_cache:
        blez    $a1, .Lcode_done
        nop
        addiu   $t3, $zero, CODE_CACHE_SIZE
        sltu    $at, $a1, $t3
        beqz    $at, .Lcode_all
        nop

        # Every line from the one that holds the first byte.
        move    $t0, $a0
        addu    $t1, $a0, $a1
        sltu    $at, $t0, $t1
        beqz    $at, .Lcode_done
        nop
        andi    $t2, $t0, CODE_LINE - 1
        addiu   $t1, $t1, -CODE_LINE
        subu    $t0, $t0, $t2
.Lcode_line:
        cache   CODE_INVALIDATE, 0($t0)
        sltu    $at, $t0, $t1
        bnez    $at, .Lcode_line
        addiu   $t0, $t0, CODE_LINE
.Lcode_done:
        jr      $ra
        nop

        # The whole cache, by index.
.Lcode_all:
        lui     $t0, CACHED_RAM >> 16
        addu    $t1, $t0, $t3
        addiu   $t1, $t1, -CODE_LINE
.Lcode_index:
        cache   CODE_INDEX_INVALIDATE, 0($t0)
        sltu    $at, $t0, $t1
        bnez    $at, .Lcode_index
        addiu   $t0, $t0, CODE_LINE
        jr      $ra
        nop
