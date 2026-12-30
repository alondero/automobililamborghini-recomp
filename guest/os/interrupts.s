# Interrupt control, runtime 0x8007E4E0 and 0x8007D4E0..0x8007D51C.
# Evidence: docs/system-library-source.md. The host runs its own interrupt
# model, so the game does not use this copy.
#
# Coprocessor 0 register 12 is Status: bit 0 enables interrupts and bits 8..15
# select CPU interrupt lines. The mask word at 0x8008D090 holds what the whole
# system allows: the same CPU bits, and six RCP sources in bits 16..21.

        .set    noreorder
        .set    noat
        .set    mips3

        .equ    STATUS_IE, 0x0001
        .equ    STATUS_IM_IE, 0xFF01
        .equ    CPU_LINES, 0xFF00
        .equ    NOT_CPU_LINES, 0xFFFF00FF
        .equ    RCP_SOURCES, 0x3F
        .equ    RCP_SOURCE_BITS, 0x3F0000
        .equ    MI_INTR_MASK, 0xA430000C
        .equ    allowed_interrupts, 0x8008D090
        .equ    rcp_mask_table, 0x8008F080      # MI_INTR_MASK write value per six source bits

# u32 disable_interrupts(void): returns the old enable bit.
        .section .text.func_8007E0E0, "ax"
        .globl  func_8007E0E0
func_8007E0E0:
disable_interrupts:
        mfc0    $t0, $12
        addiu   $at, $zero, ~STATUS_IE
        and     $t1, $t0, $at
        mtc0    $t1, $12
        andi    $v0, $t0, STATUS_IE
        nop
        jr      $ra
        nop

# void restore_interrupts(u32 enable_bit)
        .section .text.func_8007E100, "ax"
        .globl  func_8007E100
func_8007E100:
restore_interrupts:
        mfc0    $t0, $12
        or      $t0, $t0, $a0
        mtc0    $t0, $12
        nop
        nop
        jr      $ra
        nop

# u32 set_interrupt_mask(u32 mask): returns the old one.
# A mask word holds the Status bits and the six RCP sources, like the system-wide
# word. A source that the system does not allow stays off in the hardware. The
# result reports it as on, so restoring the mask later keeps the request.
        .section .text.osSetIntMask, "ax"
        .globl  osSetIntMask
osSetIntMask:
        mfc0    $t4, $12                # Status
        andi    $v0, $t4, STATUS_IM_IE
        lui     $t0, %hi(allowed_interrupts)
        addiu   $t0, $t0, %lo(allowed_interrupts)
        lw      $t3, 0($t0)
        addiu   $at, $zero, -1
        xor     $t0, $t3, $at
        andi    $t0, $t0, CPU_LINES
        or      $v0, $v0, $t0
        lui     $t2, %hi(MI_INTR_MASK)
        lw      $t2, %lo(MI_INTR_MASK)($t2)
        beqz    $t2, .Lpack
        srl     $t1, $t3, 16
        addiu   $at, $zero, -1
        xor     $t1, $t1, $at
        andi    $t1, $t1, RCP_SOURCES
        or      $t2, $t2, $t1

        # With every RCP source off, the result reports them all as off.
.Lpack:
        sll     $t2, $t2, 16
        or      $v0, $v0, $t2

        # The allowed part of the new RCP mask, as an index of 16-bit register values.
        lui     $at, RCP_SOURCE_BITS >> 16
        and     $t0, $a0, $at
        and     $t0, $t0, $t3
        srl     $t0, $t0, 15
        lui     $t2, %hi(rcp_mask_table)
        addu    $t2, $t2, $t0
        lhu     $t2, %lo(rcp_mask_table)($t2)
        lui     $at, %hi(MI_INTR_MASK)
        sw      $t2, %lo(MI_INTR_MASK)($at)

        # The allowed part of the new Status bits.
        andi    $t0, $a0, STATUS_IM_IE
        andi    $t1, $t3, CPU_LINES
        and     $t0, $t0, $t1
        lui     $at, NOT_CPU_LINES >> 16
        ori     $at, $at, NOT_CPU_LINES & 0xFFFF
        and     $t4, $t4, $at
        or      $t4, $t4, $t0
        mtc0    $t4, $12                # Status
        nop
        nop
        jr      $ra
        nop
