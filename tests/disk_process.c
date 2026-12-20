#include "../usr/syscall.h"

static int run(const char *name, long expected)
{
    long pid = user_fork();
    if (pid == 0) {
        user_exec(name);
        user_write_fd(2, "exec failed\n", 12);
        user_exit(127);
    }
    long status = 0;
    return pid > 0 && user_waitpid(pid, &status) == pid && status == expected;
}

void user_main(void)
{
    for (int i = 0; i < 12; ++i) {
        if (!run("hello", 0)) {
            user_exit(1);
        }
    }
    if (!run("status", 42) || !run("missing", 127) || !run("fault", -1) || !run("hello", 0)) {
        user_exit(2);
    }
    user_exit(0);
}
