# Exceptions and thread switches.
#   handle_exception  func_8007D330, runtime 0x8007C730  exception entry, handling and events
#   give_up_processor  func_8007D95C, runtime 0x8007CD5C  the running thread gives up the processor
#   add_thread_to_list  func_8007DA5C, runtime 0x8007CE5C  puts a thread in a list by priority
#   take_first_thread  func_8007DAA4, runtime 0x8007CEA4  takes the first thread of a list
#   run_first_ready_thread  func_8007DAB4, runtime 0x8007CEB4  runs the first ready thread
# Evidence: docs/system-library-source.md. The host runs its own threads and
# interrupts, so the game does not use this copy.
#
# The first exception entry is only the 16 bytes that start-up copies to the
# processor's four exception addresses; they jump to the handler that follows.
# The symbol table also names points inside the handler. Only post_exception_event,
# func_8007D874, is a routine. func_8007D440, func_8007D4E0 and func_8007D660 are not entries: no code
# or table that was found refers to them, and they fall in the middle of a
# constant, a register save and a delay slot.

        .equ    destroy_thread, func_80085B10
        .set    noreorder
        .set    noat
        .set    mips3

        .equ    THREAD_NEXT, 0x0          # next in its list; the list head has the same layout
        .equ    THREAD_PRIORITY, 0x4      # the list end has -1
        .equ    THREAD_QUEUE, 0x8         # the list the thread is in
        .equ    THREAD_STATE, 0x10        # 16 bits
        .equ    THREAD_FAULTS, 0x12       # 16 bits
        .equ    THREAD_USES_FPU, 0x18     # 1 after its first floating-point instruction
        .equ    THREAD_AT, 0x20           # registers, 64 bits each
        .equ    THREAD_V0, 0x28
        .equ    THREAD_V1, 0x30
        .equ    THREAD_A0, 0x38
        .equ    THREAD_A1, 0x40
        .equ    THREAD_A2, 0x48
        .equ    THREAD_A3, 0x50
        .equ    THREAD_T0, 0x58
        .equ    THREAD_T1, 0x60
        .equ    THREAD_T2, 0x68
        .equ    THREAD_T3, 0x70
        .equ    THREAD_T4, 0x78
        .equ    THREAD_T5, 0x80
        .equ    THREAD_T6, 0x88
        .equ    THREAD_T7, 0x90
        .equ    THREAD_S0, 0x98
        .equ    THREAD_S1, 0xa0
        .equ    THREAD_S2, 0xa8
        .equ    THREAD_S3, 0xb0
        .equ    THREAD_S4, 0xb8
        .equ    THREAD_S5, 0xc0
        .equ    THREAD_S6, 0xc8
        .equ    THREAD_S7, 0xd0
        .equ    THREAD_T8, 0xd8
        .equ    THREAD_T9, 0xe0
        .equ    THREAD_GP, 0xe8
        .equ    THREAD_SP, 0xf0
        .equ    THREAD_FP, 0xf8
        .equ    THREAD_RA, 0x100
        .equ    THREAD_LO, 0x108
        .equ    THREAD_HI, 0x110
        .equ    THREAD_STATUS, 0x118      # Status when it stopped
        .equ    THREAD_PC, 0x11c          # EPC
        .equ    THREAD_CAUSE, 0x120
        .equ    THREAD_BADVADDR, 0x124
        .equ    THREAD_RCP_MASK, 0x128    # RCP sources it runs with
        .equ    THREAD_FPCSR, 0x12c
        .equ    THREAD_FPR, 0x130         # even registers, 64 bits each
        .equ    STATE_STOPPED, 1
        .equ    STATE_READY, 2
        .equ    STATE_RUNNING, 4
        .equ    FAULT_BREAK, 1            # values of THREAD_FAULTS
        .equ    FAULT_OTHER, 2
        .equ    QUEUE_RECEIVERS, 0        # threads that wait for a message
        .equ    QUEUE_COUNT, 8
        .equ    QUEUE_FIRST, 12
        .equ    QUEUE_CAPACITY, 16
        .equ    QUEUE_MESSAGES, 20
        .equ    events, 0x8011C5B0        # {queue, message} for each event
        .equ    EVENT_SOFTWARE_1, 0 * 8   # offsets in it
        .equ    EVENT_SOFTWARE_2, 1 * 8
        .equ    EVENT_CARTRIDGE, 2 * 8
        .equ    EVENT_TIMER, 3 * 8
        .equ    EVENT_RSP_DONE, 4 * 8
        .equ    EVENT_SERIAL, 5 * 8
        .equ    EVENT_AUDIO, 6 * 8
        .equ    EVENT_VIDEO, 7 * 8
        .equ    EVENT_TRANSFER, 8 * 8
        .equ    EVENT_DISPLAY, 9 * 8
        .equ    EVENT_BREAK, 10 * 8
        .equ    EVENT_RSP_BREAK, 11 * 8
        .equ    EVENT_FAULT, 12 * 8
        .equ    EVENT_RESET, 14 * 8
        .equ    ready_threads, 0x8008D1B8 # list head, highest priority first
        .equ    running_thread, 0x8008D1C0
        .equ    faulted_thread, 0x8008D1C4
        .equ    interrupted, 0x8011DCF0   # thread layout; only a few registers are used
        .equ    interrupt_stack, 0x8011DEA0 # 4 KB
        .equ    interrupt_hooks, 0x8008D120 # one function per interrupt line, or 0
        .equ    reset_seen, 0x8008D08C
        .equ    allowed_interrupts, 0x8008D090 # see interrupts.s
        .equ    rcp_mask_table, 0x8008F080
        .equ    line_order, 0x8008F010    # offset in line_handlers per pending line
        .equ    line_handlers, 0x8008F030
        .equ    STATUS_EXL_IE, 0x3        # in an exception, interrupts on
        .equ    STATUS_EXL, 0x2
        .equ    STATUS_FPU, 0x20000000
        .equ    CPU_LINES, 0xFF00
        .equ    NOT_CPU_LINES, 0xFFFF00FF
        .equ    LOWEST_INTEGER, 0x80000000
        .equ    RCP_SOURCES, 0x3F
        .equ    CAUSE_CODE, 0x7C
        .equ    CODE_INTERRUPT, 0 << 2
        .equ    CODE_BREAK, 9 << 2
        .equ    CODE_NO_COPROCESSOR, 11 << 2
        .equ    CAUSE_COPROCESSOR, 0x30000000
        .equ    LINE_SOFTWARE_1, 0x0100   # bits of Status and Cause
        .equ    LINE_SOFTWARE_2, 0x0200
        .equ    LINE_RCP, 0x0400
        .equ    LINE_CARTRIDGE, 0x0800
        .equ    LINE_RESET, 0x1000
        .equ    LINE_5, 0x2000
        .equ    LINE_6, 0x4000
        .equ    LINE_TIMER, 0x8000
        .equ    MI_MODE, 0xA4300000
        .equ    MI_INTR, 0xA4300008
        .equ    MI_INTR_MASK, 0xA430000C
        .equ    SP_STATUS, 0xA4040010
        .equ    VI_CURRENT, 0xA4400010
        .equ    AI_STATUS, 0xA450000C
        .equ    PI_STATUS, 0xA4600010
        .equ    SI_STATUS, 0xA4800018
        .equ    SOURCE_SP, 0x01           # bits of MI_INTR
        .equ    SOURCE_SI, 0x02
        .equ    SOURCE_AI, 0x04
        .equ    SOURCE_VI, 0x08
        .equ    SOURCE_PI, 0x10
        .equ    SOURCE_DP, 0x20
        .equ    SP_CLEAR_INTERRUPT, 0x8
        .equ    SP_TASK_SIGNALS, 0x300    # signals 1 and 2
        .equ    PI_CLEAR_INTERRUPT, 0x2
        .equ    MI_CLEAR_DP, 0x800
        .equ    NOT_LINE_TIMER, 0xFFFF7FFF

# Exception entry and dispatch. Interrupts are off throughout, and no register is
# kept: the thread that runs next is loaded from its own record.
        .section .text.func_8007D330, "ax"
        .globl  func_8007D330
func_8007D330:
handle_exception:
        lui     $k0, %hi(exception_handler)
        addiu   $k0, $k0, %lo(exception_handler)
        jr      $k0
        nop

        # The interrupted code still owns every register but k0 and k1. A few registers
        # go to a spare record first; then they move to the record of the running thread.
        .globl  exception_handler
exception_handler:
        lui     $k0, %hi(interrupted)
        addiu   $k0, $k0, %lo(interrupted)
        sd      $at, THREAD_AT($k0)
        mfc0    $k1, $12                # Status
        sw      $k1, THREAD_STATUS($k0)
        addiu   $at, $zero, ~STATUS_EXL_IE
        and     $k1, $k1, $at
        mtc0    $k1, $12                # Status
        sd      $t0, THREAD_T0($k0)
        sd      $t1, THREAD_T1($k0)
        sd      $t2, THREAD_T2($k0)
        sw      $zero, THREAD_USES_FPU($k0)
        # This value is replaced at once; the read has no effect.
        mfc0    $t0, $13                # Cause
        move    $t0, $k0
        lui     $k0, %hi(running_thread)
        lw      $k0, %lo(running_thread)($k0)
        ld      $t1, THREAD_AT($t0)
        sd      $t1, THREAD_AT($k0)
        ld      $t1, THREAD_STATUS($t0)
        sd      $t1, THREAD_STATUS($k0)
        ld      $t1, THREAD_T0($t0)
        sd      $t1, THREAD_T0($k0)
        ld      $t1, THREAD_T1($t0)
        sd      $t1, THREAD_T1($k0)
        ld      $t1, THREAD_T2($t0)
        sd      $t1, THREAD_T2($k0)

        # The complete integer state goes to the running thread.
        lw      $k1, THREAD_STATUS($k0)
        mflo    $t0
        sd      $t0, THREAD_LO($k0)
        mfhi    $t0
        andi    $t1, $k1, CPU_LINES
        sd      $v0, THREAD_V0($k0)
        sd      $v1, THREAD_V1($k0)
        sd      $a0, THREAD_A0($k0)
        sd      $a1, THREAD_A1($k0)
        sd      $a2, THREAD_A2($k0)
        sd      $a3, THREAD_A3($k0)
        sd      $t3, THREAD_T3($k0)
        sd      $t4, THREAD_T4($k0)
        sd      $t5, THREAD_T5($k0)
        sd      $t6, THREAD_T6($k0)
        sd      $t7, THREAD_T7($k0)
        sd      $s0, THREAD_S0($k0)
        sd      $s1, THREAD_S1($k0)
        sd      $s2, THREAD_S2($k0)
        sd      $s3, THREAD_S3($k0)
        sd      $s4, THREAD_S4($k0)
        sd      $s5, THREAD_S5($k0)
        sd      $s6, THREAD_S6($k0)
        sd      $s7, THREAD_S7($k0)
        sd      $t8, THREAD_T8($k0)
        sd      $t9, THREAD_T9($k0)
        sd      $gp, THREAD_GP($k0)
        sd      $sp, THREAD_SP($k0)
        sd      $fp, THREAD_FP($k0)
        sd      $ra, THREAD_RA($k0)
        beqz    $t1, .Lsave_rcp_mask
        sd      $t0, THREAD_HI($k0)

        # The saved mask also names the lines that are off for the whole system, as
        # in osSetIntMask. k1 keeps the lines that really can interrupt.
        lui     $t0, %hi(allowed_interrupts)
        addiu   $t0, $t0, %lo(allowed_interrupts)
        lw      $t0, 0($t0)
        addiu   $at, $zero, -1
        xor     $t2, $t0, $at
        lui     $at, NOT_CPU_LINES >> 16
        .globl  func_8007D440
func_8007D440:
        andi    $t2, $t2, CPU_LINES
        ori     $at, $at, NOT_CPU_LINES & 0xFFFF
        or      $t4, $t1, $t2
        and     $t3, $k1, $at
        andi    $t0, $t0, CPU_LINES
        or      $t3, $t3, $t4
        and     $t1, $t1, $t0
        and     $k1, $k1, $at
        sw      $t3, THREAD_STATUS($k0)
        or      $k1, $k1, $t1

        # The same for the RCP sources, but only those the thread runs with.
.Lsave_rcp_mask:
        lui     $t1, %hi(MI_INTR_MASK)
        lw      $t1, %lo(MI_INTR_MASK)($t1)
        beqz    $t1, .Lsave_pc
        nop
        lui     $t0, %hi(allowed_interrupts)
        addiu   $t0, $t0, %lo(allowed_interrupts)
        lw      $t0, 0($t0)
        lw      $t4, THREAD_RCP_MASK($k0)
        addiu   $at, $zero, -1
        srl     $t0, $t0, 16
        xor     $t0, $t0, $at
        andi    $t0, $t0, RCP_SOURCES
        and     $t0, $t0, $t4
        or      $t1, $t1, $t0
.Lsave_pc:
        sw      $t1, THREAD_RCP_MASK($k0)

        mfc0    $t0, $14                # EPC
        sw      $t0, THREAD_PC($k0)
        lw      $t0, THREAD_USES_FPU($k0)
        beqz    $t0, .Ldispatch
        nop
        cfc1    $t0, $31
        nop
        sw      $t0, THREAD_FPCSR($k0)
        sdc1    $f0, THREAD_FPR + 0($k0)
        sdc1    $f2, THREAD_FPR + 8($k0)
        sdc1    $f4, THREAD_FPR + 16($k0)
        sdc1    $f6, THREAD_FPR + 24($k0)
        sdc1    $f8, THREAD_FPR + 32($k0)
        sdc1    $f10, THREAD_FPR + 40($k0)
        sdc1    $f12, THREAD_FPR + 48($k0)
        .globl  func_8007D4E0
func_8007D4E0:
        sdc1    $f14, THREAD_FPR + 56($k0)
        sdc1    $f16, THREAD_FPR + 64($k0)
        sdc1    $f18, THREAD_FPR + 72($k0)
        sdc1    $f20, THREAD_FPR + 80($k0)
        sdc1    $f22, THREAD_FPR + 88($k0)
        sdc1    $f24, THREAD_FPR + 96($k0)
        sdc1    $f26, THREAD_FPR + 104($k0)
        sdc1    $f28, THREAD_FPR + 112($k0)
        sdc1    $f30, THREAD_FPR + 120($k0)
.Ldispatch:
        mfc0    $t0, $13                # Cause
        sw      $t0, THREAD_CAUSE($k0)
        addiu   $t1, $zero, STATE_READY
        sh      $t1, THREAD_STATE($k0)
        andi    $t1, $t0, CAUSE_CODE
        addiu   $t2, $zero, CODE_BREAK
        beq     $t1, $t2, .Lbreakpoint
        nop
        addiu   $t2, $zero, CODE_NO_COPROCESSOR
        beq     $t1, $t2, .Lno_coprocessor
        nop
        addiu   $t2, $zero, CODE_INTERRUPT
        bne     $t1, $t2, .Lfault
        nop

        # s0: the lines that are pending and enabled. Each pass handles the highest one
        # and clears its bit. No line left leads to .Lreschedule.
        and     $s0, $k1, $t0
.Lnext_line:
        andi    $t1, $s0, CPU_LINES
        srl     $t2, $t1, 12
        bnez    $t2, .Llookup
        nop
        srl     $t2, $t1, 8
        addi    $t2, $t2, 0x10
.Llookup:
        lui     $at, %hi(line_order)
        addu    $at, $at, $t2
        lbu     $t2, %lo(line_order)($at)
        lui     $at, %hi(line_handlers)
        addu    $at, $at, $t2
        lw      $t2, %lo(line_handlers)($at)
        jr      $t2
        nop

        # Lines 5 and 6 have no event and are ignored.
.Lline_5:
        addiu   $at, $zero, ~LINE_5
        b       .Lnext_line
        and     $s0, $s0, $at
.Lline_6:
        addiu   $at, $zero, ~LINE_6
        b       .Lnext_line
        and     $s0, $s0, $at

        # Timer: writing Compare back ends the interrupt.
.Lline_timer:
        mfc0    $t1, $11                # Compare
        mtc0    $t1, $11                # Compare
        jal     post_exception_event
        addiu   $a0, $zero, EVENT_TIMER
        lui     $at, NOT_LINE_TIMER >> 16
        ori     $at, $at, NOT_LINE_TIMER & 0xFFFF
        b       .Lnext_line
        and     $s0, $s0, $at

        # Cartridge: a hook may take the interrupt. A nonzero result ends the handling at
        # once, and other lines interrupt again.
.Lline_cartridge:
        addiu   $at, $zero, ~LINE_CARTRIDGE
        and     $s0, $s0, $at
        addiu   $t2, $zero, 4
        lui     $at, %hi(interrupt_hooks)
        addu    $at, $at, $t2
        lw      $t2, %lo(interrupt_hooks)($at)
        lui     $sp, %hi(interrupt_stack)
        addiu   $sp, $sp, %lo(interrupt_stack)
        addiu   $a0, $zero, EVENT_CARTRIDGE
        beqz    $t2, .Lpost_cartridge
        addiu   $sp, $sp, 0x1000 - 16
        jalr    $t2
        nop
        beqz    $v0, .Lpost_cartridge
        addiu   $a0, $zero, EVENT_CARTRIDGE
        b       .Lreschedule
        nop
.Lpost_cartridge:
        jal     post_exception_event
        nop
        b       .Lnext_line
        nop

        # RCP: s1 holds the allowed sources that are pending. Each one is ended at its
        # device and posted.
.Lline_rcp:
        lui     $t0, %hi(allowed_interrupts)
        addiu   $t0, $t0, %lo(allowed_interrupts)
        lw      $t0, 0($t0)
        lui     $s1, %hi(MI_INTR)
        lw      $s1, %lo(MI_INTR)($s1)
        srl     $t0, $t0, 16
        and     $s1, $s1, $t0
        andi    $t1, $s1, SOURCE_SP
        beqz    $t1, .Lvideo
        nop

        # The RSP stopped: a finished task has set a signal, a plain break has not.
        lui     $t4, %hi(SP_STATUS)
        lw      $t4, %lo(SP_STATUS)($t4)
        addiu   $t1, $zero, SP_CLEAR_INTERRUPT
        lui     $at, %hi(SP_STATUS)
        andi    $t4, $t4, SP_TASK_SIGNALS
        andi    $s1, $s1, RCP_SOURCES & ~SOURCE_SP
        beqz    $t4, .Lrsp_break
        sw      $t1, %lo(SP_STATUS)($at)
        jal     post_exception_event
        addiu   $a0, $zero, EVENT_RSP_DONE
        beqz    $s1, .Lrcp_done
        nop
        b       .Lvideo
        .globl  func_8007D660
func_8007D660:
        nop
.Lrsp_break:
        jal     post_exception_event
        addiu   $a0, $zero, EVENT_RSP_BREAK
        beqz    $s1, .Lrcp_done
        nop
.Lvideo:
        andi    $t1, $s1, SOURCE_VI
        beqz    $t1, .Laudio
        lui     $at, %hi(VI_CURRENT)
        andi    $s1, $s1, RCP_SOURCES & ~SOURCE_VI
        sw      $zero, %lo(VI_CURRENT)($at)
        jal     post_exception_event
        addiu   $a0, $zero, EVENT_VIDEO
        beqz    $s1, .Lrcp_done
        nop
.Laudio:
        andi    $t1, $s1, SOURCE_AI
        beqz    $t1, .Lserial
        nop
        addiu   $t1, $zero, 1
        lui     $at, %hi(AI_STATUS)
        andi    $s1, $s1, RCP_SOURCES & ~SOURCE_AI
        sw      $t1, %lo(AI_STATUS)($at)
        jal     post_exception_event
        addiu   $a0, $zero, EVENT_AUDIO
        beqz    $s1, .Lrcp_done
        nop
.Lserial:
        andi    $t1, $s1, SOURCE_SI
        beqz    $t1, .Ltransfer
        lui     $at, %hi(SI_STATUS)
        andi    $s1, $s1, RCP_SOURCES & ~SOURCE_SI
        sw      $zero, %lo(SI_STATUS)($at)
        jal     post_exception_event
        addiu   $a0, $zero, EVENT_SERIAL
        beqz    $s1, .Lrcp_done
        nop
.Ltransfer:
        andi    $t1, $s1, SOURCE_PI
        beqz    $t1, .Ldisplay
        nop
        addiu   $t1, $zero, PI_CLEAR_INTERRUPT
        lui     $at, %hi(PI_STATUS)
        andi    $s1, $s1, RCP_SOURCES & ~SOURCE_PI
        sw      $t1, %lo(PI_STATUS)($at)
        jal     post_exception_event
        addiu   $a0, $zero, EVENT_TRANSFER
        beqz    $s1, .Lrcp_done
        nop
.Ldisplay:
        andi    $t1, $s1, SOURCE_DP
        beqz    $t1, .Lrcp_done
        nop
        addiu   $t1, $zero, MI_CLEAR_DP
        lui     $at, %hi(MI_MODE)
        andi    $s1, $s1, RCP_SOURCES & ~SOURCE_DP
        sw      $t1, %lo(MI_MODE)($at)
        jal     post_exception_event
        addiu   $a0, $zero, EVENT_DISPLAY
.Lrcp_done:
        addiu   $at, $zero, ~LINE_RCP
        b       .Lnext_line
        and     $s0, $s0, $at

        # Reset button: the line stays active until the reset, so it is masked, here and
        # in the thread that runs next. Only the first interrupt is posted.
.Lline_reset:
        lw      $k1, THREAD_STATUS($k0)
        addiu   $at, $zero, ~LINE_RESET
        lui     $t1, %hi(reset_seen)
        and     $k1, $k1, $at
        sw      $k1, THREAD_STATUS($k0)
        addiu   $t1, $t1, %lo(reset_seen)
        lw      $t2, 0($t1)
        beqz    $t2, .Lfirst_reset
        addiu   $at, $zero, ~LINE_RESET
        b       .Lreschedule
        and     $s0, $s0, $at
.Lfirst_reset:
        addiu   $t2, $zero, 1
        sw      $t2, 0($t1)
        jal     post_exception_event
        addiu   $a0, $zero, EVENT_RESET
        lui     $t2, %hi(ready_threads)
        lw      $t2, %lo(ready_threads)($t2)
        addiu   $at, $zero, ~LINE_RESET
        and     $s0, $s0, $at
        lw      $k1, THREAD_STATUS($t2)
        and     $k1, $k1, $at
        b       .Lreschedule
        sw      $k1, THREAD_STATUS($t2)

        # Software interrupts end by clearing the bit in Cause.
.Lline_software_2:
        addiu   $at, $zero, ~LINE_SOFTWARE_2
        and     $t0, $t0, $at
        mtc0    $t0, $13                # Cause
        jal     post_exception_event
        addiu   $a0, $zero, EVENT_SOFTWARE_2
        addiu   $at, $zero, ~LINE_SOFTWARE_2
        b       .Lnext_line
        and     $s0, $s0, $at
.Lline_software_1:
        addiu   $at, $zero, ~LINE_SOFTWARE_1
        and     $t0, $t0, $at
        mtc0    $t0, $13                # Cause
        jal     post_exception_event
        addiu   $a0, $zero, EVENT_SOFTWARE_1
        addiu   $at, $zero, ~LINE_SOFTWARE_1
        b       .Lnext_line
        and     $s0, $s0, $at

        # A break instruction leaves the thread ready, so it would meet the instruction
        # again unless a debugger moves it on.
.Lbreakpoint:
        addiu   $t1, $zero, FAULT_BREAK
        sh      $t1, THREAD_FAULTS($k0)
        jal     post_exception_event
        addiu   $a0, $zero, EVENT_BREAK
        b       .Lreschedule
        nop

        # k0: the interrupted thread. It goes on unless a ready thread has a higher
        # priority, so threads of equal priority do not take turns.
.Lreschedule:
        lui     $t2, %hi(ready_threads)
        lw      $t2, %lo(ready_threads)($t2)
        lw      $t1, THREAD_PRIORITY($k0)
        lw      $t3, THREAD_PRIORITY($t2)
        slt     $at, $t1, $t3
        beqz    $at, .Lresume_same
        nop
        lui     $a0, %hi(ready_threads)
        move    $a1, $k0
        jal     add_thread_to_list
        addiu   $a0, $a0, %lo(ready_threads)
        j       run_first_ready_thread
        nop

        # First in the list, ahead of threads of the same priority.
.Lresume_same:
        lui     $t1, %hi(ready_threads)
        addiu   $t1, $t1, %lo(ready_threads)
        lw      $t2, 0($t1)
        sw      $t2, THREAD_NEXT($k0)
        j       run_first_ready_thread
        sw      $k0, 0($t1)

        # Any other exception stops the thread for good.
.Lfault:
        lui     $at, %hi(faulted_thread)
        sw      $k0, %lo(faulted_thread)($at)
        addiu   $t1, $zero, STATE_STOPPED
        sh      $t1, THREAD_STATE($k0)
        addiu   $t1, $zero, FAULT_OTHER
        sh      $t1, THREAD_FAULTS($k0)
        mfc0    $t2, $8                 # BadVAddr
        sw      $t2, THREAD_BADVADDR($k0)
        jal     post_exception_event
        addiu   $a0, $zero, EVENT_FAULT
        j       run_first_ready_thread
        nop

        # post_exception_event(a0 = offset in the event table). The return address waits
        # in s2, because there is no stack to save it on. A full queue loses the message. t2 holds the event.
        .globl  func_8007D874
func_8007D874:
post_exception_event:
        lui     $t2, %hi(events)
        addiu   $t2, $t2, %lo(events)
        addu    $t2, $t2, $a0
        lw      $t1, 0($t2)
        move    $s2, $ra
        beqz    $t1, .Lpost_done
        nop
        lw      $t3, QUEUE_COUNT($t1)
        lw      $t4, QUEUE_CAPACITY($t1)
        slt     $at, $t3, $t4
        beqz    $at, .Lpost_done
        nop
        lw      $t5, QUEUE_FIRST($t1)
        addu    $t5, $t5, $t3
        div     $zero, $t5, $t4
        bnez    $t4, .Lpost_divisor
        nop
        break   7
.Lpost_divisor:
        addiu   $at, $zero, -1
        bne     $t4, $at, .Lpost_store
        lui     $at, LOWEST_INTEGER >> 16
        bne     $t5, $at, .Lpost_store
        nop
        break   6

.Lpost_store:
        lw      $t4, QUEUE_MESSAGES($t1)
        mfhi    $t5
        sll     $t5, $t5, 2
        addu    $t4, $t4, $t5
        lw      $t5, 4($t2)
        addiu   $t2, $t3, 1
        sw      $t5, 0($t4)
        sw      $t2, QUEUE_COUNT($t1)
        lw      $t2, QUEUE_RECEIVERS($t1)
        lw      $t3, 0($t2)
        beqz    $t3, .Lpost_done
        nop
        jal     take_first_thread
        move    $a0, $t1
        move    $t2, $v0
        lui     $a0, %hi(ready_threads)
        move    $a1, $t2
        jal     add_thread_to_list
        addiu   $a0, $a0, %lo(ready_threads)
.Lpost_done:
        jr      $s2
        nop

        # First floating-point instruction of a thread: turn the unit on for it and run
        # the instruction again. Another coprocessor is a fault.
.Lno_coprocessor:
        lui     $at, CAUSE_COPROCESSOR >> 16
        and     $t1, $t0, $at
        srl     $t1, $t1, 28
        addiu   $t2, $zero, 1
        bne     $t1, $t2, .Lfault
        nop
        lw      $k1, THREAD_STATUS($k0)
        lui     $at, STATUS_FPU >> 16
        addiu   $t1, $zero, 1
        or      $k1, $k1, $at
        sw      $t1, THREAD_USES_FPU($k0)
        b       .Lresume_same
        sw      $k1, THREAD_STATUS($k0)

# void give_up_processor(Thread **list)
# Saves the running thread, puts it in the list by priority unless the list is 0,
# and runs the first ready thread. The call returns when the thread runs again. As
# in any call, only the registers a caller expects to keep are saved. The mask
# words are saved as in the exception handler.
        .section .text.func_8007D95C, "ax"
        .globl  func_8007D95C
func_8007D95C:
give_up_processor:
        lui     $a1, %hi(running_thread)
        lw      $a1, %lo(running_thread)($a1)

        mfc0    $t0, $12                # Status
        lw      $k1, THREAD_USES_FPU($a1)
        ori     $t0, $t0, STATUS_EXL
        sw      $t0, THREAD_STATUS($a1)
        sd      $s0, THREAD_S0($a1)
        sd      $s1, THREAD_S1($a1)
        sd      $s2, THREAD_S2($a1)
        sd      $s3, THREAD_S3($a1)
        sd      $s4, THREAD_S4($a1)
        sd      $s5, THREAD_S5($a1)
        sd      $s6, THREAD_S6($a1)
        sd      $s7, THREAD_S7($a1)
        sd      $gp, THREAD_GP($a1)
        sd      $sp, THREAD_SP($a1)
        sd      $fp, THREAD_FP($a1)
        sd      $ra, THREAD_RA($a1)
        beqz    $k1, .Lyield_mask
        sw      $ra, THREAD_PC($a1)
        cfc1    $k1, $31
        sdc1    $f20, THREAD_FPR + 80($a1)
        sdc1    $f22, THREAD_FPR + 88($a1)
        sdc1    $f24, THREAD_FPR + 96($a1)
        sdc1    $f26, THREAD_FPR + 104($a1)
        sdc1    $f28, THREAD_FPR + 112($a1)
        sdc1    $f30, THREAD_FPR + 120($a1)
        sw      $k1, THREAD_FPCSR($a1)

.Lyield_mask:
        lw      $k1, THREAD_STATUS($a1)
        andi    $t1, $k1, CPU_LINES
        beqz    $t1, .Lyield_rcp_mask
        nop
        lui     $t0, %hi(allowed_interrupts)
        addiu   $t0, $t0, %lo(allowed_interrupts)
        lw      $t0, 0($t0)
        addiu   $at, $zero, -1
        xor     $t0, $t0, $at
        lui     $at, NOT_CPU_LINES >> 16
        andi    $t0, $t0, CPU_LINES
        ori     $at, $at, NOT_CPU_LINES & 0xFFFF
        or      $t1, $t1, $t0
        and     $k1, $k1, $at
        or      $k1, $k1, $t1
        sw      $k1, THREAD_STATUS($a1)

.Lyield_rcp_mask:
        lui     $k1, %hi(MI_INTR_MASK)
        lw      $k1, %lo(MI_INTR_MASK)($k1)
        beqz    $k1, .Lyield_store
        nop
        lui     $k0, %hi(allowed_interrupts)
        addiu   $k0, $k0, %lo(allowed_interrupts)
        lw      $k0, 0($k0)
        lw      $t0, THREAD_RCP_MASK($a1)
        addiu   $at, $zero, -1
        srl     $k0, $k0, 16
        xor     $k0, $k0, $at
        andi    $k0, $k0, RCP_SOURCES
        and     $k0, $k0, $t0
        or      $k1, $k1, $k0

.Lyield_store:
        beqz    $a0, .Lyield_run
        sw      $k1, THREAD_RCP_MASK($a1)
        jal     add_thread_to_list
        nop
.Lyield_run:
        j       run_first_ready_thread
        nop

# void add_thread(Thread **list, Thread *thread)
# Highest priority first; behind the threads of the same priority. Every list ends
# in a record of priority -1, so the search always stops.
        .section .text.func_8007DA5C, "ax"
        .globl  func_8007DA5C
func_8007DA5C:
add_thread_to_list:
        lw      $t8, THREAD_NEXT($a0)
        lw      $t7, THREAD_PRIORITY($a1)
        move    $t9, $a0
        lw      $t6, THREAD_PRIORITY($t8)
        slt     $at, $t6, $t7
        bnez    $at, .Ladd_here
        nop
.Ladd_next:
        move    $t9, $t8
        lw      $t8, THREAD_NEXT($t8)
        lw      $t6, THREAD_PRIORITY($t8)
        slt     $at, $t6, $t7
        beqz    $at, .Ladd_next
        nop
.Ladd_here:
        lw      $t8, THREAD_NEXT($t9)
        sw      $t8, THREAD_NEXT($a1)
        sw      $a1, THREAD_NEXT($t9)
        jr      $ra
        sw      $a0, THREAD_QUEUE($a1)

# Thread *take_thread(Thread **list): the first one, or the end record.
        .section .text.func_8007DAA4, "ax"
        .globl  func_8007DAA4
func_8007DAA4:
take_first_thread:
        lw      $v0, THREAD_NEXT($a0)
        lw      $t9, THREAD_NEXT($v0)
        jr      $ra
        sw      $t9, THREAD_NEXT($a0)

# void run_ready_thread(void): never returns to its caller.
# Loads the whole state of the first ready thread and leaves by eret.
        .section .text.func_8007DAB4, "ax"
        .globl  func_8007DAB4
func_8007DAB4:
run_first_ready_thread:
        lui     $a0, %hi(ready_threads)
        jal     take_first_thread
        addiu   $a0, $a0, %lo(ready_threads)
        lui     $at, %hi(running_thread)
        sw      $v0, %lo(running_thread)($at)
        addiu   $t0, $zero, STATE_RUNNING
        sh      $t0, THREAD_STATE($v0)
        move    $k0, $v0

        # The thread may only use interrupt lines the system allows.
        lui     $t0, %hi(allowed_interrupts)
        lw      $k1, THREAD_STATUS($k0)
        addiu   $t0, $t0, %lo(allowed_interrupts)
        lw      $t0, 0($t0)
        lui     $at, NOT_CPU_LINES >> 16
        andi    $t1, $k1, CPU_LINES
        ori     $at, $at, NOT_CPU_LINES & 0xFFFF
        andi    $t0, $t0, CPU_LINES
        and     $t1, $t1, $t0
        and     $k1, $k1, $at
        or      $k1, $k1, $t1
        mtc0    $k1, $12                # Status
        ld      $k1, THREAD_LO($k0)
        ld      $at, THREAD_AT($k0)
        ld      $v0, THREAD_V0($k0)
        mtlo    $k1
        ld      $k1, THREAD_HI($k0)
        ld      $v1, THREAD_V1($k0)
        ld      $a0, THREAD_A0($k0)
        ld      $a1, THREAD_A1($k0)
        ld      $a2, THREAD_A2($k0)
        ld      $a3, THREAD_A3($k0)
        ld      $t0, THREAD_T0($k0)
        ld      $t1, THREAD_T1($k0)
        ld      $t2, THREAD_T2($k0)
        ld      $t3, THREAD_T3($k0)
        ld      $t4, THREAD_T4($k0)
        ld      $t5, THREAD_T5($k0)
        ld      $t6, THREAD_T6($k0)
        ld      $t7, THREAD_T7($k0)
        ld      $s0, THREAD_S0($k0)
        ld      $s1, THREAD_S1($k0)
        ld      $s2, THREAD_S2($k0)
        ld      $s3, THREAD_S3($k0)
        ld      $s4, THREAD_S4($k0)
        ld      $s5, THREAD_S5($k0)
        ld      $s6, THREAD_S6($k0)
        ld      $s7, THREAD_S7($k0)
        ld      $t8, THREAD_T8($k0)
        ld      $t9, THREAD_T9($k0)
        ld      $gp, THREAD_GP($k0)
        mthi    $k1
        ld      $sp, THREAD_SP($k0)
        ld      $fp, THREAD_FP($k0)
        ld      $ra, THREAD_RA($k0)
        lw      $k1, THREAD_PC($k0)
        mtc0    $k1, $14                # EPC
        lw      $k1, THREAD_USES_FPU($k0)
        beqz    $k1, .Lrun_rcp_mask
        nop
        lw      $k1, THREAD_FPCSR($k0)
        ctc1    $k1, $31
        ldc1    $f0, THREAD_FPR + 0($k0)
        ldc1    $f2, THREAD_FPR + 8($k0)
        ldc1    $f4, THREAD_FPR + 16($k0)
        ldc1    $f6, THREAD_FPR + 24($k0)
        ldc1    $f8, THREAD_FPR + 32($k0)
        ldc1    $f10, THREAD_FPR + 40($k0)
        ldc1    $f12, THREAD_FPR + 48($k0)
        ldc1    $f14, THREAD_FPR + 56($k0)
        ldc1    $f16, THREAD_FPR + 64($k0)
        ldc1    $f18, THREAD_FPR + 72($k0)
        ldc1    $f20, THREAD_FPR + 80($k0)
        ldc1    $f22, THREAD_FPR + 88($k0)
        ldc1    $f24, THREAD_FPR + 96($k0)
        ldc1    $f26, THREAD_FPR + 104($k0)
        ldc1    $f28, THREAD_FPR + 112($k0)
        ldc1    $f30, THREAD_FPR + 120($k0)

        # The RCP mask comes last, once the thread record is no longer needed.
.Lrun_rcp_mask:
        lw      $k1, THREAD_RCP_MASK($k0)
        lui     $k0, %hi(allowed_interrupts)
        addiu   $k0, $k0, %lo(allowed_interrupts)
        lw      $k0, 0($k0)
        srl     $k0, $k0, 16
        and     $k1, $k1, $k0
        sll     $k1, $k1, 1
        lui     $k0, %hi(rcp_mask_table)
        addiu   $k0, $k0, %lo(rcp_mask_table)
        addu    $k1, $k1, $k0
        lhu     $k1, 0($k1)
        lui     $k0, %hi(MI_INTR_MASK)
        addiu   $k0, $k0, %lo(MI_INTR_MASK)
        sw      $k1, 0($k0)
        nop
        nop
        nop
        nop
        eret

        # A new thread has this as its return address, so a thread whose function ends
        # is destroyed.
        .globl  thread_returned
thread_returned:
        jal     destroy_thread
        move    $a0, $zero
