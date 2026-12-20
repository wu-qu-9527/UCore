#include "../usr/syscall.h"
#include "../usr/line.h"
#include "../src/memory.h"

void user_main(void)
{
    char line[5];
    user_write("line> ", 6);
    if (user_read_line(line, sizeof(line)) != 0 ||
        user_read_line(line, sizeof(line)) != 2 || memcmp(line, "ad", 3) ||
        user_read_line(line, sizeof(line)) != -2 ||
        user_read_line(line, sizeof(line)) != 4 || memcmp(line, "done", 5)) {
        user_exit(1);
    }
    user_exit(0);
}
