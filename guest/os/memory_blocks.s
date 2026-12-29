# Memory clear and copy, runtime 0x8007D440 and 0x80085940.
# Evidence: docs/system-library-source.md. The host runs its own versions, so
# the game does not use this copy.
#
# Both were written as assembly: arguments are advanced in place, $a3 or $v1
# holds an end address, and one copy loop is entered from two sides. The game's
# compiler made no such code. The four unreached instructions are what the
# assembler left behind when it copied them into the delay slots of the
# branches that skip them.

        .set    noreorder
        .set    noat
        .set    mips2

# void clear_memory(void *at, s32 size)
# Aligns `at`, then clears 32 bytes, 4 bytes and 1 byte at a time.
        .section .text.func_8007E040, "ax"
        .globl  func_8007E040
func_8007E040:
clear_memory:
        slti    $at, $a1, 12                    # too short to be worth aligning
        bnez    $at, .Lclear_bytes
        negu    $v1, $a0
        andi    $v1, $v1, 3                     # bytes up to the next word
        beqz    $v1, .Lclear_blocks
        subu    $a1, $a1, $v1
        swl     $zero, 0($a0)                   # clears exactly those bytes
        addu    $a0, $a0, $v1
.Lclear_blocks:
        addiu   $at, $zero, -32
        and     $a3, $a1, $at
        beqz    $a3, .Lclear_words
        subu    $a1, $a1, $a3
        addu    $a3, $a3, $a0
.Lclear_block:
        addiu   $a0, $a0, 32
        sw      $zero, -32($a0)
        sw      $zero, -28($a0)
        sw      $zero, -24($a0)
        sw      $zero, -20($a0)
        sw      $zero, -16($a0)
        sw      $zero, -12($a0)
        sw      $zero, -8($a0)
        bne     $a0, $a3, .Lclear_block
        sw      $zero, -4($a0)
.Lclear_words:
        addiu   $at, $zero, -4
        and     $a3, $a1, $at
        beqz    $a3, .Lclear_bytes
        subu    $a1, $a1, $a3
        addu    $a3, $a3, $a0
.Lclear_word:
        addiu   $a0, $a0, 4
        bne     $a0, $a3, .Lclear_word
        sw      $zero, -4($a0)
.Lclear_bytes:
        blez    $a1, .Lclear_done
        nop
        addu    $a1, $a1, $a0
.Lclear_byte:
        addiu   $a0, $a0, 1
        bne     $a0, $a1, .Lclear_byte
        sb      $zero, -1($a0)
.Lclear_done:
        jr      $ra
        nop

# void *copy_memory(const void *from, void *to, s32 size): returns `to`.
# Copies upwards, or downwards when `to` lies inside the source, so the blocks
# may overlap. It moves words when both addresses have the same alignment.
        .section .text.func_80086540, "ax"
        .globl  func_80086540
func_80086540:
copy_memory:
        beqz    $a2, .Lcopy_done
        move    $a3, $a1
        beq     $a0, $a1, .Lcopy_done
        slt     $at, $a1, $a0
        bnezl   $at, .Lcopy_up
        slti    $at, $a2, 16
        add     $v0, $a0, $a2
        slt     $at, $a1, $v0
        beqzl   $at, .Lcopy_up
        slti    $at, $a2, 16
        b       .Lcopy_down
        slti    $at, $a2, 16

        slti    $at, $a2, 16                    # unreached
        # $at: the size is below 16.
.Lcopy_up:
        bnez    $at, .Lup_bytes
        nop
        andi    $v0, $a0, 3
        andi    $v1, $a1, 3
        beq     $v0, $v1, .Lup_align
        nop
.Lup_bytes:
        beqz    $a2, .Lcopy_done
        nop
        addu    $v1, $a0, $a2
.Lup_byte:
        lb      $v0, 0($a0)
        addiu   $a0, $a0, 1
        addiu   $a1, $a1, 1
        bne     $a0, $v1, .Lup_byte
        sb      $v0, -1($a1)
.Lcopy_done:
        jr      $ra
        move    $v0, $a3

        # One, two or three bytes up to the next word.
.Lup_align:
        beqz    $v0, .Lup_blocks
        addiu   $at, $zero, 1
        beq     $v0, $at, .Lup_align_three
        addiu   $at, $zero, 2
        beql    $v0, $at, .Lup_align_two
        lh      $v0, 0($a0)
        lb      $v0, 0($a0)
        addiu   $a0, $a0, 1
        addiu   $a1, $a1, 1
        addiu   $a2, $a2, -1
        b       .Lup_blocks
        sb      $v0, -1($a1)
        lh      $v0, 0($a0)                     # unreached
.Lup_align_two:
        addiu   $a0, $a0, 2
        addiu   $a1, $a1, 2
        addiu   $a2, $a2, -2
        b       .Lup_blocks
        sh      $v0, -2($a1)
.Lup_align_three:
        lb      $v0, 0($a0)
        lh      $v1, 1($a0)
        addiu   $a0, $a0, 3
        addiu   $a1, $a1, 3
        addiu   $a2, $a2, -3
        sb      $v0, -3($a1)
        sh      $v1, -2($a1)

.Lup_blocks:
        slti    $at, $a2, 32
        bnezl   $at, .Lup_quads
        slti    $at, $a2, 16
        lw      $v0, 0($a0)
        lw      $v1, 4($a0)
        lw      $t0, 8($a0)
        lw      $t1, 12($a0)
        lw      $t2, 16($a0)
        lw      $t3, 20($a0)
        lw      $t4, 24($a0)
        lw      $t5, 28($a0)
        addiu   $a0, $a0, 32
        addiu   $a1, $a1, 32
        addiu   $a2, $a2, -32
        sw      $v0, -32($a1)
        sw      $v1, -28($a1)
        sw      $t0, -24($a1)
        sw      $t1, -20($a1)
        sw      $t2, -16($a1)
        sw      $t3, -12($a1)
        sw      $t4, -8($a1)
        b       .Lup_blocks
        sw      $t5, -4($a1)
.Lup_quad:
        slti    $at, $a2, 16
.Lup_quads:
        bnezl   $at, .Lup_words
        slti    $at, $a2, 4
        lw      $v0, 0($a0)
        lw      $v1, 4($a0)
        lw      $t0, 8($a0)
        lw      $t1, 12($a0)
        addiu   $a0, $a0, 16
        addiu   $a1, $a1, 16
        addiu   $a2, $a2, -16
        sw      $v0, -16($a1)
        sw      $v1, -12($a1)
        sw      $t0, -8($a1)
        b       .Lup_quad
        sw      $t1, -4($a1)
.Lup_word:
        slti    $at, $a2, 4
.Lup_words:
        bnez    $at, .Lup_bytes
        nop
        lw      $v0, 0($a0)
        addiu   $a0, $a0, 4
        addiu   $a1, $a1, 4
        addiu   $a2, $a2, -4
        b       .Lup_word
        sw      $v0, -4($a1)

        slti    $at, $a2, 16                    # unreached
        # The same steps from the ends of both blocks.
.Lcopy_down:
        add     $a0, $a0, $a2
        bnez    $at, .Ldown_bytes
        add     $a1, $a1, $a2
        andi    $v0, $a0, 3
        andi    $v1, $a1, 3
        beq     $v0, $v1, .Ldown_align
        nop
.Ldown_bytes:
        beqz    $a2, .Lcopy_done
        nop
        addiu   $a0, $a0, -1
        addiu   $a1, $a1, -1
        subu    $v1, $a0, $a2
.Ldown_byte:
        lb      $v0, 0($a0)
        addiu   $a0, $a0, -1
        addiu   $a1, $a1, -1
        bne     $a0, $v1, .Ldown_byte
        sb      $v0, 1($a1)
        jr      $ra
        move    $v0, $a3

.Ldown_align:
        beqz    $v0, .Ldown_blocks
        addiu   $at, $zero, 3
        beq     $v0, $at, .Ldown_align_three
        addiu   $at, $zero, 2
        beql    $v0, $at, .Ldown_align_two
        lh      $v0, -2($a0)
        lb      $v0, -1($a0)
        addiu   $a0, $a0, -1
        addiu   $a1, $a1, -1
        addiu   $a2, $a2, -1
        b       .Ldown_blocks
        sb      $v0, 0($a1)
        lh      $v0, -2($a0)                    # unreached
.Ldown_align_two:
        addiu   $a0, $a0, -2
        addiu   $a1, $a1, -2
        addiu   $a2, $a2, -2
        b       .Ldown_blocks
        sh      $v0, 0($a1)
.Ldown_align_three:
        lb      $v0, -1($a0)
        lh      $v1, -3($a0)
        addiu   $a0, $a0, -3
        addiu   $a1, $a1, -3
        addiu   $a2, $a2, -3
        sb      $v0, 2($a1)
        sh      $v1, 0($a1)

.Ldown_blocks:
        slti    $at, $a2, 32
        bnezl   $at, .Ldown_quads
        slti    $at, $a2, 16
        lw      $v0, -4($a0)
        lw      $v1, -8($a0)
        lw      $t0, -12($a0)
        lw      $t1, -16($a0)
        lw      $t2, -20($a0)
        lw      $t3, -24($a0)
        lw      $t4, -28($a0)
        lw      $t5, -32($a0)
        addiu   $a0, $a0, -32
        addiu   $a1, $a1, -32
        addiu   $a2, $a2, -32
        sw      $v0, 28($a1)
        sw      $v1, 24($a1)
        sw      $t0, 20($a1)
        sw      $t1, 16($a1)
        sw      $t2, 12($a1)
        sw      $t3, 8($a1)
        sw      $t4, 4($a1)
        b       .Ldown_blocks
        sw      $t5, 0($a1)
.Ldown_quad:
        slti    $at, $a2, 16
.Ldown_quads:
        bnezl   $at, .Ldown_words
        slti    $at, $a2, 4
        lw      $v0, -4($a0)
        lw      $v1, -8($a0)
        lw      $t0, -12($a0)
        lw      $t1, -16($a0)
        addiu   $a0, $a0, -16
        addiu   $a1, $a1, -16
        addiu   $a2, $a2, -16
        sw      $v0, 12($a1)
        sw      $v1, 8($a1)
        sw      $t0, 4($a1)
        b       .Ldown_quad
        sw      $t1, 0($a1)
.Ldown_word:
        slti    $at, $a2, 4
.Ldown_words:
        bnez    $at, .Ldown_bytes
        nop
        lw      $v0, -4($a0)
        addiu   $a0, $a0, -4
        addiu   $a1, $a1, -4
        addiu   $a2, $a2, -4
        b       .Ldown_word
        sw      $v0, 0($a1)
