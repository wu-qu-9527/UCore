#include "line.h"
#include "syscall.h"
#include "../src/memory.h"

void user_main(void)
{
    char line[128];
    for (;;) {
        if (user_write_all(1, "ucore> ", 7)) {
            user_exit(1);
        }
        long n = user_read_line(line, sizeof(line));
        if (n == -1) {
            user_write_all(2, "input unavailable\n", 18);
            user_exit(1);
        }
        if (n == -2) {
            user_write_all(2, "invalid line\n", 13);
            continue;
        }
        if (n == 4 && !memcmp(line, "exit", 4)) {
            user_exit(0);
        }
    }
}
