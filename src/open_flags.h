#ifndef UCORE_OPEN_FLAGS_H
#define UCORE_OPEN_FLAGS_H

/* Linux openat 的访问方式是枚举值，O_RDONLY 的值为零。 */
enum {
    AT_FDCWD = -100,
    O_RDONLY = 0,
    O_WRONLY = 1,
    O_RDWR = 2,
    O_ACCMODE = 3,
    O_CREAT = 0100,
    O_DIRECTORY = 00200000,
    O_EXCL = 0200,
};

#endif
