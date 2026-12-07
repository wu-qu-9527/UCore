#ifndef UCORE_RISCV_TRAP_FRAME_H
#define UCORE_RISCV_TRAP_FRAME_H

/* C field, assembly offset suffix, and byte offset in register-number order. */
#define TRAP_FRAME_FIELDS(FIELD) \
    FIELD(reserved, RESERVED, 0) \
    FIELD(ra, RA, 8) \
    FIELD(sp, SP, 16) \
    FIELD(gp, GP, 24) \
    FIELD(tp, TP, 32) \
    FIELD(t0, T0, 40) \
    FIELD(t1, T1, 48) \
    FIELD(t2, T2, 56) \
    FIELD(s0, S0, 64) \
    FIELD(s1, S1, 72) \
    FIELD(a0, A0, 80) \
    FIELD(a1, A1, 88) \
    FIELD(a2, A2, 96) \
    FIELD(a3, A3, 104) \
    FIELD(a4, A4, 112) \
    FIELD(a5, A5, 120) \
    FIELD(a6, A6, 128) \
    FIELD(a7, A7, 136) \
    FIELD(s2, S2, 144) \
    FIELD(s3, S3, 152) \
    FIELD(s4, S4, 160) \
    FIELD(s5, S5, 168) \
    FIELD(s6, S6, 176) \
    FIELD(s7, S7, 184) \
    FIELD(s8, S8, 192) \
    FIELD(s9, S9, 200) \
    FIELD(s10, S10, 208) \
    FIELD(s11, S11, 216) \
    FIELD(t3, T3, 224) \
    FIELD(t4, T4, 232) \
    FIELD(t5, T5, 240) \
    FIELD(t6, T6, 248) \
    FIELD(sepc, SEPC, 256) \
    FIELD(sstatus, SSTATUS, 264)

#define TRAP_FRAME_SIZE 272
#define SSTATUS_SPP (1 << 8)

#ifdef __ASSEMBLER__

#define TRAP_FIELD_OFFSET(field, suffix, offset) .equ TRAP_##suffix##_OFFSET, offset ;
// .equ TRAP_RA_OFFSET, 8
// .equ TRAP_SP_OFFSET, 16
TRAP_FRAME_FIELDS(TRAP_FIELD_OFFSET)
#undef TRAP_FIELD_OFFSET

#else

#include <stddef.h>
#include <stdint.h>

#define TRAP_FIELD_DECLARATION(field, suffix, offset) uintptr_t field;
struct trap_frame {
    TRAP_FRAME_FIELDS(TRAP_FIELD_DECLARATION)
};
#undef TRAP_FIELD_DECLARATION

#define TRAP_FIELD_CHECK(field, suffix, offset) \
    _Static_assert(offsetof(struct trap_frame, field) == offset, #field " offset");
TRAP_FRAME_FIELDS(TRAP_FIELD_CHECK)
#undef TRAP_FIELD_CHECK
_Static_assert(sizeof(struct trap_frame) == TRAP_FRAME_SIZE, "trap frame size");

#endif

#undef TRAP_FRAME_FIELDS
#endif
