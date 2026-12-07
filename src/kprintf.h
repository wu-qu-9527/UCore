#ifndef UCORE_KPRINTF_H
#define UCORE_KPRINTF_H

/* Supports %s, %c, %d, %u, %x, %ld, %lu, %lx, %p, and %%. */
void kprintf(const char *format, ...);

#endif
