#include "task_context.h"

    .text
    .align 2
    .globl task_switch
    .type task_switch, @function
task_switch:
    # ra and sp identify the continuation; s0-s11 are callee-saved.
#define TASK_CONTEXT_SAVE(reg, offset) sd reg, offset(a0);
    TASK_CONTEXT_FIELDS(TASK_CONTEXT_SAVE)
#undef TASK_CONTEXT_SAVE

#define TASK_CONTEXT_RESTORE(reg, offset) ld reg, offset(a1);
    TASK_CONTEXT_FIELDS(TASK_CONTEXT_RESTORE)
#undef TASK_CONTEXT_RESTORE

    ret
    .size task_switch, . - task_switch
