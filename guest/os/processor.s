# Access to processor control registers.
#   __osSetSR      runtime 0x8007C660  writes Status
#   read_status_register  func_8007D270, runtime 0x8007C670  reads Status
#   swap_float_control  func_8007D280, runtime 0x8007C680  swaps the floating-point control register
#   read_cycle_counter  func_80086520, runtime 0x80085920  reads the cycle counter
#   set_timer_compare  func_80087680, runtime 0x80086A80  sets the next timer interrupt
# Evidence: docs/system-library-source.md. The host has no such registers, so the
# game does not use this copy.

        .set    noreorder
        .set    noat
        .set    mips3


# void set_status(u32 status)
        .section .text.__osSetSR, "ax"
        .globl  __osSetSR
__osSetSR:
        mtc0    $a0, $12                # Status
        nop
        jr      $ra
        nop

# u32 get_status(void)
        .section .text.func_8007D270, "ax"
        .globl  func_8007D270
func_8007D270:
read_status_register:
        mfc0    $v0, $12                # Status
        jr      $ra
        nop

# u32 set_fpu_control(u32 control): returns the old value.
        .section .text.func_8007D280, "ax"
        .globl  func_8007D280
func_8007D280:
swap_float_control:
        cfc1    $v0, $31
        ctc1    $a0, $31
        jr      $ra
        nop

# u32 get_count(void): Count goes up once every two processor cycles.
        .section .text.func_80086520, "ax"
        .globl  func_80086520
func_80086520:
read_cycle_counter:
        mfc0    $v0, $9                 # Count
        jr      $ra
        nop

# void set_compare(u32 count): the timer interrupt comes when Count reaches this.
# The write also clears a pending timer interrupt.
        .section .text.func_80087680, "ax"
        .globl  func_80087680
func_80087680:
set_timer_compare:
        mtc0    $a0, $11                # Compare
        jr      $ra
        nop
