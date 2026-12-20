#include "line.h"
#include "command.h"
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
        const char *name;
        switch (parse_command(line, &name)) {
        case EMPTY_LINE:
            break;
        case EXIT_SHELL:
            user_exit(0);
        case SHOW_HELP:
            user_write_all(1, "help  exit  <program>\n", 22);
            break;
        case INVALID_COMMAND:
            user_write_all(2, "invalid command\n", 16);
            break;
        case RUN_PROGRAM:
            user_write_all(2, "unknown command\n", 16);
            break;
        }
    }
}
