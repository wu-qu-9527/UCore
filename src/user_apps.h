#ifndef UCORE_USER_APPS_H
#define UCORE_USER_APPS_H

#include "user_layout.h"

/* Supervisor-only backing storage for the user virtual mappings. */
extern unsigned char user_code[USER_CODE_SIZE];
extern unsigned char user_stacks[USER_STACK_COUNT][USER_STACK_SIZE];

void user_apps_run(void);

#endif
