#ifndef UCORE_USER_LAYOUT_H
#define UCORE_USER_LAYOUT_H

/* Keep the code address and limit in sync with usr/app.ld. */
#define USER_CODE_BASE 0x10000
#define USER_CODE_SIZE 0x4000
#define USER_STACK_BASE 0x14000
#define USER_STACK_SIZE 0x1000
#define USER_STACK_TOP (USER_STACK_BASE + USER_STACK_SIZE)
#define USER_TASK_COUNT 2

#endif
