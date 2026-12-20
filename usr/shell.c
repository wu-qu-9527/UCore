#include "line.h"
#include "command.h"
#include "syscall.h"
#include "../src/memory.h"

static void report_status(long status)
{
    char digits[22];
    char *p = digits + sizeof(digits);
    *--p = '\n';
    unsigned long value = status < 0 ? 0UL - (unsigned long)status : (unsigned long)status;
    do {
        *--p = '0' + value % 10;
        value /= 10;
    } while (value);
    if (status < 0) {
        *--p = '-';
    }
    user_write_all(2, "exit status ", 12);
    user_write_all(2, p, digits + sizeof(digits) - p);
}

static void run_program(const char *name)
{
    long pid = user_fork();
    if (pid < 0) {
        user_write_all(2, "fork failed\n", 12);
        return;
    }
    if (!pid) {
        user_exec(name);
        user_write_all(2, "cannot execute: ", 16);
        user_write_all(2, name, strlen(name));
        user_write_all(2, "\n", 1);
        user_exit(127);
    }

    /* 只有父进程返回命令循环。等待期间终端输入由前台子进程消费。 */
    int status;
    if (user_waitpid(pid, &status) != pid) {
        user_write_all(2, "wait failed\n", 12);
    } else if (status) {
        report_status(WIFSIGNALED(status) ? 128 + WTERMSIG(status) : WEXITSTATUS(status));
    }
}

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
            run_program(name);
            break;
        }
    }
}
