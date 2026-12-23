# Program entry, runtime 0x80000400. The boot code in the cartridge header jumps
# here. The recompiler keeps the original as `recomp_entrypoint`, because C cannot
# set the stack pointer. Evidence: docs/system-library-source.md.

        .set    noreorder
        .set    noat
        .set    mips3

        .equ    cleared_data, 0x8008FCD0        # uninitialised data after the program
        .equ    cleared_size, 0x0008F210
        .equ    boot_stack_top, 0x80091CD0      # the idle thread's stack, until BootMain starts a thread

# Clears the uninitialised data, sets the first stack and enters BootMain.
        .section .text.BootClearDMATable, "ax"
        .globl  BootClearDMATable
BootClearDMATable:
        lui     $t0, %hi(cleared_data)
        lui     $t1, cleared_size >> 16
        addiu   $t0, $t0, %lo(cleared_data)
        ori     $t1, $t1, cleared_size & 0xFFFF
clear:
        addi    $t1, $t1, -8
        sw      $zero, 0($t0)
        sw      $zero, 4($t0)
        bnez    $t1, clear
        addi    $t0, $t0, 8
        lui     $t2, %hi(BootMain)
        lui     $sp, %hi(boot_stack_top)
        addiu   $t2, $t2, %lo(BootMain)
        jr      $t2
        addiu   $sp, $sp, %lo(boot_stack_top)
