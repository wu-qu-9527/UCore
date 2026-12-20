#ifndef UCORE_FILE_IO_H
#define UCORE_FILE_IO_H

#include <stddef.h>
#include <stdint.h>

struct ucfs *root_fs(void);
long sys_open(uintptr_t name, unsigned long flags);
long sys_read(long fd, uintptr_t address, size_t size);
long sys_write(long fd, uintptr_t address, size_t size);

#endif
