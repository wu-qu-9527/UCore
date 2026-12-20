#ifndef UCORE_RISCV_SBI_H
#define UCORE_RISCV_SBI_H

#include <stdint.h>
#include <stddef.h>

/* DBCN 非阻塞读，返回读取字节数，0 表示暂时无输入，负数表示固件错误。 */
long sbi_console_read(uintptr_t physical, size_t capacity);

/* Write one byte through the SBI Debug Console extension and return SBI status. */
long sbi_console_write_byte(unsigned char ch);

/* Set the absolute timer deadline in time-counter ticks and return SBI status. */
long sbi_set_timer(uint64_t deadline);

/* Request system shutdown. Returns if the firmware rejects the request. */
void sbi_shutdown(void);

#endif
