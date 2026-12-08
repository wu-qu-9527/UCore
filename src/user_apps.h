#ifndef UCORE_USER_APPS_H
#define UCORE_USER_APPS_H

#include <stdint.h>

struct user_app {
    const char *name;
    const unsigned char *start;
    const unsigned char *end;
};

extern const struct user_app user_apps[];

/* Load the app into a USER_CODE_SIZE buffer and return its entry, or zero on error. */
uintptr_t user_app_load(const struct user_app *app, unsigned char *code);

#endif
