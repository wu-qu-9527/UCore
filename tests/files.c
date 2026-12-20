#include "../usr/syscall.h"

void user_main(void)
{
    if (user_open("file", O_RDONLY) != -1 || user_open("", O_WRONLY | O_CREAT) != -1 ||
        user_open("file", O_ACCMODE) != -1 || user_open("file", 0x100000001UL) != -1) {
        user_exit(1);
    }
    long fd = user_open("file", O_RDWR | O_CREAT);
    if (fd != 3) {
        user_exit(2);
    }
    for (int i = 4; i < 16; ++i) {
        if (user_open("file", O_RDONLY) != i) {
            user_exit(3);
        }
    }
    if (user_open("absent", O_CREAT | O_WRONLY) != -1 || user_close(5) ||
        user_open("absent", O_RDONLY) != -1 || user_open("file", O_RDONLY) != 5) {
        user_exit(4);
    }
    for (int i = 4; i < 16; ++i) {
        user_close(i);
    }
    static _Alignas(4096) unsigned char data[8192];
    long write_only = user_open("file", O_WRONLY);
    if (write_only < 0 || user_read(write_only, data, 1) != -1 || user_close(write_only)) {
        user_exit(13);
    }
    long sample = user_open("sample", O_RDONLY);
    if (user_read(fd, data, 1) != 0 || sample != 4 ||
        user_read(sample, (void *)"readonly", 1) != -1 ||
        user_read(sample, data, sizeof(data)) != 4100 || user_read(sample, data, 1)) {
        user_exit(5);
    }
    for (size_t i = 0; i < 4100; ++i) {
        if (data[i] != (unsigned char)i) {
            user_exit(6);
        }
    }
    user_close(sample);
    sample = user_open("sample", O_RDONLY);
    if (user_read(sample, data + sizeof(data) - 1, 2) != 1 ||
        user_read(sample, data, 1) != 1 || data[0] != 1) {
        user_exit(7);
    }
    if (user_write_fd(sample, data, 1) != -1 || user_write_fd(fd, NULL, 1) != -1) {
        user_exit(8);
    }
    for (size_t i = 0; i < 4100; ++i) {
        data[i] = (unsigned char)i;
    }
    if (user_write_fd(fd, data, 4100) != 4100 ||
        user_write_fd(fd, data + sizeof(data) - 1, 2) != 1 || user_close(fd)) {
        user_exit(9);
    }
    fd = user_open("file", O_RDONLY);
    long independent = user_open("file", O_RDONLY);
    long pid = user_fork();
    if (pid == 0) {
        user_exit(user_read(fd, data, 4097) == 4097 && !user_close(fd) ? 0 : 10);
    }
    int status = -1;
    if (pid < 0 || user_waitpid(pid, &status) != pid || status ||
        user_read(fd, data, 8) != 4 || data[0] != 1 || data[2] != 3 ||
        user_read(independent, data, sizeof(data)) != 4101) {
        user_exit(11);
    }
    for (size_t i = 0; i < 4100; ++i) {
        if (data[i] != (unsigned char)i) {
            user_exit(12);
        }
    }
    user_exit(0);
}
