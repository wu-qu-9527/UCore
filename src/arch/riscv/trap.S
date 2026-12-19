#include "trap_frame.h"

    .equ SSTATUS_SIE, 1 << 1
    .equ SSTATUS_SPIE, 1 << 5
    .equ SSTATUS_SUM, 1 << 18

    # sp and t0 are handled separately while switching stacks.
    .macro transfer_registers op
    \op ra, TRAP_RA_OFFSET(sp)
    \op gp, TRAP_GP_OFFSET(sp)
    \op tp, TRAP_TP_OFFSET(sp)
    \op t1, TRAP_T1_OFFSET(sp)
    \op t2, TRAP_T2_OFFSET(sp)
    \op s0, TRAP_S0_OFFSET(sp)
    \op s1, TRAP_S1_OFFSET(sp)
    \op a0, TRAP_A0_OFFSET(sp)
    \op a1, TRAP_A1_OFFSET(sp)
    \op a2, TRAP_A2_OFFSET(sp)
    \op a3, TRAP_A3_OFFSET(sp)
    \op a4, TRAP_A4_OFFSET(sp)
    \op a5, TRAP_A5_OFFSET(sp)
    \op a6, TRAP_A6_OFFSET(sp)
    \op a7, TRAP_A7_OFFSET(sp)
    \op s2, TRAP_S2_OFFSET(sp)
    \op s3, TRAP_S3_OFFSET(sp)
    \op s4, TRAP_S4_OFFSET(sp)
    \op s5, TRAP_S5_OFFSET(sp)
    \op s6, TRAP_S6_OFFSET(sp)
    \op s7, TRAP_S7_OFFSET(sp)
    \op s8, TRAP_S8_OFFSET(sp)
    \op s9, TRAP_S9_OFFSET(sp)
    \op s10, TRAP_S10_OFFSET(sp)
    \op s11, TRAP_S11_OFFSET(sp)
    \op t3, TRAP_T3_OFFSET(sp)
    \op t4, TRAP_T4_OFFSET(sp)
    \op t5, TRAP_T5_OFFSET(sp)
    \op t6, TRAP_T6_OFFSET(sp)
    .endm

    .text
    .balign 256
    .globl supervisor_trap_vector
    .type supervisor_trap_vector, @function
supervisor_trap_vector:
    # Slot zero handles exceptions. The other slots cover RV64 interrupt causes.
    # Save the assembler options for restoration after the table.
    .option push
    # Hardware indexes the table in four-byte steps, so disable compressed jumps.
    .option norvc
    # Keep table entries out of linker relaxation even if enabled for the build.
    .option norelax
    # Emit one jump per slot at assembly time.
    .rept 64
    j supervisor_trap
    .endr
    # Restore the assembler options before the common trap handler.
    .option pop
    .size supervisor_trap_vector, . - supervisor_trap_vector

    .globl supervisor_trap
    .type supervisor_trap, @function
supervisor_trap:
    # sscratch holds the kernel stack pointer during U-mode and zero during S-mode.
    csrrw sp, sscratch, sp
    bnez sp, .Ltrap_from_user
    csrrw sp, sscratch, sp
    addi sp, sp, -TRAP_FRAME_SIZE
    sd t0, TRAP_T0_OFFSET(sp)
    addi t0, sp, TRAP_FRAME_SIZE
    j .Lsave_trap

.Ltrap_from_user:
    addi sp, sp, -TRAP_FRAME_SIZE
    sd t0, TRAP_T0_OFFSET(sp)
    csrrw t0, sscratch, zero

.Lsave_trap:
    sd t0, TRAP_SP_OFFSET(sp)
    transfer_registers sd
    csrr t0, sepc
    sd t0, TRAP_SEPC_OFFSET(sp)
    csrr t0, sstatus
    sd t0, TRAP_SSTATUS_OFFSET(sp)
    andi t0, t0, SSTATUS_SPP
    bnez t0, .Lhandle_trap
    # Restore the kernel values before calling C from a user trap.
    ld gp, (TRAP_FRAME_SIZE + TRAP_GP_OFFSET)(sp)
    ld tp, (TRAP_FRAME_SIZE + TRAP_TP_OFFSET)(sp)

.Lhandle_trap:
    mv a0, sp
    call trap_handle
    bnez a0, .Luser_exit

.Lrestore_frame:
    ld t0, TRAP_SEPC_OFFSET(sp)
    csrw sepc, t0
    ld t0, TRAP_SSTATUS_OFFSET(sp)
    csrw sstatus, t0
    andi t0, t0, SSTATUS_SPP
    bnez t0, .Lreturn_from_trap
    addi t0, sp, TRAP_FRAME_SIZE
    csrw sscratch, t0

.Lreturn_from_trap:
    transfer_registers ld
    ld t0, TRAP_T0_OFFSET(sp)
    ld sp, TRAP_SP_OFFSET(sp)
    sret
    .size supervisor_trap, . - supervisor_trap

    .align 2
    .globl user_run
    .type user_run, @function
user_run:
    addi sp, sp, -TRAP_FRAME_SIZE
    transfer_registers sd
    addi t0, sp, TRAP_FRAME_SIZE
    sd t0, TRAP_SP_OFFSET(sp)
    li t0, SSTATUS_SIE | SSTATUS_SPIE | SSTATUS_SPP | SSTATUS_SUM
    csrrc t0, sstatus, t0
    sd t0, TRAP_SSTATUS_OFFSET(sp)

    # a2 是 user_run 的第三个参数 resume。为空时从 ELF 入口启动新程序。
    beqz a2, .Lfresh_user

    # 子进程首次运行时，a2 指向任务控制块中的 fork_frame。
    # task_fork 已复制父进程的用户现场，其中 sepc 已越过 ecall，
    # 保存的 a0 已改为 0，所以子进程从 fork 返回时读到 0。
    #
    # 子进程没有亲自执行这次 ecall。为复用正常的 trap 返回路径，
    # 在它自己的内核栈上再压入一份用户现场，布局与从 U 态陷入时相同：
    #   高地址  [user_run 保存的内核现场]  退出时恢复，返回 task_start
    #   低地址  [复制的用户 trap frame]   <-- 分配后的 sp
    mv a1, a2
    addi sp, sp, -TRAP_FRAME_SIZE
    mv a0, sp
    li a2, TRAP_FRAME_SIZE
    call memcpy

    # .Lrestore_frame 将 sp + TRAP_FRAME_SIZE 写入 sscratch，供下次陷入切栈，
    # 再恢复用户寄存器（包括用户 sp），通过 sret 从 ecall 的下一条指令继续。
    j .Lrestore_frame

.Lfresh_user:
    csrw sepc, a0
    csrw sscratch, sp
    mv sp, a1

    # Clear general-purpose registers before entering U-mode.
    .irp reg,ra,gp,tp,t0,t1,t2,s0,s1,a0,a1,a2,a3,a4,a5,a6,a7,s2,s3,s4,s5,s6,s7,s8,s9,s10,s11,t3,t4,t5,t6
    mv \reg, zero
    .endr
    sret

.Luser_exit:
    # Discard the trap frame and return the exit status to user_run's caller.
    ld a0, TRAP_A0_OFFSET(sp)
    addi sp, sp, TRAP_FRAME_SIZE
    sd a0, TRAP_A0_OFFSET(sp)
    transfer_registers ld
    ld t0, TRAP_SSTATUS_OFFSET(sp)
    ld sp, TRAP_SP_OFFSET(sp)
    csrw sstatus, t0
    ret
    .size user_run, . - user_run
