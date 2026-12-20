#include "../src/user_layout.h"
#include "../usr/stdlib.h"
#include "../usr/syscall.h"

static volatile int data = 7;

void user_main(void)
{
    volatile long local = 8;
    volatile unsigned char *heap = malloc(8193);
    if (!heap || user_waitpid(2, NULL) != -1 || user_exec("missing") != -1 ||
        user_exec((void *)USER_STACK_GUARD) != -1) {
        user_exit(10);
    }
    data = 31;
    heap[0] = 32;
    heap[8192] = 33;
    uintptr_t top = user_brk(0);
    long pid = user_fork();
    if (pid == 0) {
        if (user_getpid() == 1 || data != 31 || local != 8 || heap[0] != 32 ||
            heap[8192] != 33 || user_brk(0) != top) {
            user_exit(11);
        }
        data = 1;
        local = 2;
        heap[0] = 3;
        heap[8192] = 4;
        free((void *)heap);
        user_exit(42);
    }
    int status = 0;
    if (pid <= 0 || user_waitpid(pid, (int *)USER_STACK_GUARD) != -1 ||
        user_waitpid(pid, &status) != pid || !WIFEXITED(status) || WEXITSTATUS(status) != 42 || user_waitpid(pid, NULL) != -1 ||
        data != 31 || local != 8 || heap[0] != 32 || heap[8192] != 33 || user_brk(0) != top) {
        user_exit(12);
    }
    user_write("fork ok\n", 8);

    pid = user_fork();
    if (pid == 0) {
        if (user_close(2) || user_exec("missing") != -1 ||
            user_write_fd(2, NULL, 0) != -1 || user_write_fd(1, NULL, 0)) {
            user_exit(22);
        }
        user_exec("test_b");
        user_exit(13);
    }
    if (pid <= 0 || user_waitpid(pid, &status) != pid || !WIFEXITED(status) || WEXITSTATUS(status) != pid) {
        user_exit(14);
    }
    if (user_write_fd(2, NULL, 0)) {
        user_exit(23);
    }
    free((void *)heap);

    /* 父进程不等待自己的子进程就退出，孤儿仍可运行并由管理器回收。 */
    pid = user_fork();
    if (pid == 0) {
        long grandchild = user_fork();
        if (grandchild == 0) {
            user_yield();
            user_write("orphan ok\n", 10);
            user_exit(0);
        }
        user_exit(grandchild > 0 ? 0 : 20);
    }
    if (pid <= 0 || user_waitpid(pid, &status) != pid || status != 0) {
        user_exit(21);
    }
    user_yield();

    /* 子进程先退出，未 wait 的退出记录仍占任务槽。 */
    long children[USER_TASK_LIMIT - 1];
    for (size_t i = 0; i < USER_TASK_LIMIT - 1; ++i) {
        children[i] = user_fork();
        if (children[i] == 0) {
            user_exit(0);
        }
        if (children[i] < 0) {
            user_exit(15);
        }
    }
    user_yield();
    if (user_fork() != -1) {
        user_exit(16);
    }
    for (size_t i = 0; i < USER_TASK_LIMIT - 1; ++i) {
        if (user_waitpid(children[i], NULL) != children[i]) {
            user_exit(17);
        }
    }
    pid = user_fork();
    if (pid == 0) {
        (void)*(volatile unsigned char *)USER_STACK_GUARD;
        user_exit(18);
    }
    if (pid <= 0 || user_waitpid(pid, &status) != pid || !WIFSIGNALED(status) || WTERMSIG(status) != SIGSEGV) {
        user_exit(19);
    }
    user_write("wait ok\n", 8);
    user_exit(0);
}
