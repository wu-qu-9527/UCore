#include "line.h"
#include "syscall.h"

void user_main(void)
{
    char path[128];
    long length = user_getcwd(path, sizeof(path));
    if (length < 0) {
        user_write_all(2, "pwd: getcwd failed\n", 19);
        user_exit(1);
    }

    /* getcwd 的返回长度包含结尾 NUL，输出时将它换成换行符。 */
    path[length - 1] = '\n';
    user_exit(user_write_all(1, path, length) ? 1 : 0);
}
