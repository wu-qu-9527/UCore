#ifndef UCORE_USER_LAYOUT_H
#define UCORE_USER_LAYOUT_H

/* Keep the image bounds in sync with usr/app.ld. */
#define USER_IMAGE_BASE 0x10000
#define USER_IMAGE_SIZE 0x10000
#define USER_STACK_TOP 0x40000000
#define USER_STACK_SIZE 0x1000
#define USER_STACK_BASE (USER_STACK_TOP - USER_STACK_SIZE)
#define USER_STACK_GUARD (USER_STACK_BASE - USER_STACK_SIZE)
/* 启动程序数与进程表容量分开，等待回收的子进程仍占用进程表项。 */
#define USER_TASK_COUNT 2
#define USER_TASK_LIMIT 8
/* exec 在切换成功前同时持有旧、新地址空间。 */
#define USER_SPACE_SLOTS (USER_TASK_LIMIT + 1)

#endif
