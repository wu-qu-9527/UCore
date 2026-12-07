#ifndef UCORE_USER_APPS_H
#define UCORE_USER_APPS_H

#include "user_layout.h"

#include <stdint.h>

/* Supervisor-only backing storage for the user virtual mappings. */
extern unsigned char user_code[USER_CODE_SIZE];
extern unsigned char user_stacks[USER_STACK_COUNT][USER_STACK_SIZE];

struct user_app {
    const char *name;
    const unsigned char *start;
    const unsigned char *end;
};

extern const struct user_app user_apps[];

/* Load the app into the shared code window and return its entry, or zero on error. */
uintptr_t user_app_load(const struct user_app *app);

#endif
