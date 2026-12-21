#ifndef UCORE_FILE_IO_H
#define UCORE_FILE_IO_H

#include <stddef.h>
#include <stdint.h>
#include "user_apps.h"

int disk_image_parse(const char *name, struct user_image *image);

struct ucfs *root_fs(void);
long sys_getcwd(uintptr_t address, size_t size);
long sys_getdents64(long fd, uintptr_t address, size_t size);
long sys_openat(int dirfd, uintptr_t name, unsigned long flags, unsigned int mode);
long sys_skip_lf(long fd);
long sys_read(long fd, uintptr_t address, size_t size);
long sys_write(long fd, uintptr_t address, size_t size);

#endif
