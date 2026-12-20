#include "../usr/syscall.h"

void user_main(void)
{
    unsigned char c;
    user_write("stdin ready\n", 12);

    if (user_read(0, NULL, 0) || user_read(0, NULL, 1) != -1 ||
        user_read(0, &c, 1) != 1 || c != 'a' ||
        user_read(0, &c, 1) != 1 || c != 'b') {
        user_exit(1);
    }
    long pid = user_fork();
    if (pid == 0) {
        user_write("child ready\n", 12);
        user_exit(user_read(0, &c, 1) == 1 ? c : 1);
    }
    long sleeper = user_fork();
    if (sleeper == 0) {
        user_sleep(1);
        user_write("timer awake\n", 12);
        user_exit(0);
    }
    int status;
    if (pid < 0 || sleeper < 0 || user_read(0, &c, 1) != 1 ||
        user_waitpid(pid, &status) != pid ||
        !WIFEXITED(status) ||
        !((c == 'x' && WEXITSTATUS(status) == 'y') || (c == 'y' && WEXITSTATUS(status) == 'x')) ||
        user_waitpid(sleeper, &status) != sleeper || status) {
        user_exit(2);
    }
    user_write("readers ok\n", 11);
    user_exit(0);
}
