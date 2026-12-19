#ifndef UCORE_RISCV_SBI_H
#define UCORE_RISCV_SBI_H

#include <stdint.h>

/* Write one byte through the SBI Debug Console extension and return SBI status. */
long sbi_console_write_byte(unsigned char ch);

/* Set the absolute timer deadline in time-counter ticks and return SBI status. */
long sbi_set_timer(uint64_t deadline);

/* Request system shutdown. Returns if the firmware rejects the request. */
void sbi_shutdown(void);

#endif
