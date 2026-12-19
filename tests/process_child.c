#include "../usr/syscall.h"

static volatile int marker;

void user_main(void)
{
    long pid = user_getpid();
    if (pid == 2) {
        user_exit(0);
    }
    if (marker != 0 || user_write((void *)user_brk(0), 1) != -1) {
        user_exit(100);
    }
    user_write("exec ok\n", 8);
    user_exit(pid);
}
