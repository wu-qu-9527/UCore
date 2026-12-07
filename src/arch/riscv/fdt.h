#ifndef UCORE_RISCV_FDT_H
#define UCORE_RISCV_FDT_H

#include <stdbool.h>
#include <stdint.h>

typedef void (*fdt_memory_visitor)(uint64_t base, uint64_t size);

/* Visit nonempty RAM ranges from the boot DTB and report their total on success. */
bool fdt_scan_memory(const void *dtb, fdt_memory_visitor visit, uint64_t *total_size);

#endif
