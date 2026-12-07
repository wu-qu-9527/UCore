#ifndef UCORE_RISCV_TASK_CONTEXT_H
#define UCORE_RISCV_TASK_CONTEXT_H

/* Register name and byte offset shared by C and the switch routine. */
#define TASK_CONTEXT_SAVED_REGISTERS(FIELD) \
    FIELD(s0, 16) \
    FIELD(s1, 24) \
    FIELD(s2, 32) \
    FIELD(s3, 40) \
    FIELD(s4, 48) \
    FIELD(s5, 56) \
    FIELD(s6, 64) \
    FIELD(s7, 72) \
    FIELD(s8, 80) \
    FIELD(s9, 88) \
    FIELD(s10, 96) \
    FIELD(s11, 104)

#define TASK_CONTEXT_FIELDS(FIELD) \
    FIELD(ra, 0) \
    FIELD(sp, 8) \
    TASK_CONTEXT_SAVED_REGISTERS(FIELD)

#ifndef __ASSEMBLER__
#include <stddef.h>
#include <stdint.h>

#define TASK_CONTEXT_DECLARE(field, offset) uintptr_t field;
struct task_context {
    uintptr_t ra;
    uintptr_t sp;
    union {
        struct {
            TASK_CONTEXT_SAVED_REGISTERS(TASK_CONTEXT_DECLARE)
        };
        uintptr_t s[12];
    };
};
#undef TASK_CONTEXT_DECLARE

#define TASK_CONTEXT_CHECK(field, offset) \
    _Static_assert(offsetof(struct task_context, field) == offset, #field " offset");
TASK_CONTEXT_FIELDS(TASK_CONTEXT_CHECK)
#undef TASK_CONTEXT_CHECK
_Static_assert(offsetof(struct task_context, s) == offsetof(struct task_context, s0),
               "Saved register array offset");
_Static_assert(sizeof(struct task_context) == 112, "Task context size");

/* Save the current S-mode context and resume the next one. */
void task_switch(struct task_context *current, const struct task_context *next);
#endif

#endif
