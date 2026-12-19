#include "../usr/syscall.h"

void user_main(void)
{
    long pid = user_getpid();
    if (user_sleep(0) != 0 || user_sleep(UINT64_MAX) >= 0 || user_getpid() != pid) {
        user_exit(1);
    }

    if (pid == 1) {
        user_write("A sleep\n", 8);
        if (user_sleep(2) != 0 || user_getpid() != pid) {
            user_exit(2);
        }
        user_write("A awake\n", 8);
    } else if (pid == 2) {
        user_write("B sleep\n", 8);
        if (user_sleep(1) != 0 || user_getpid() != pid) {
            user_exit(3);
        }
        user_write("B awake\n", 8);
        /* 在虚拟计时下持续计算超过一秒，不主动让出 CPU。 */
        for (volatile unsigned long i = 0; i < 8000000; ++i) {
        }
        user_write("B done\n", 7);
    } else {
        user_exit(4);
    }
    user_exit(0);
}
