#include <limits.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>

#include "arch/riscv/sbi.h"
#include "kprintf.h"

static void console_write(const char *text)
{
    for (; *text != '\0'; ++text) {
        sbi_console_write_byte((unsigned char)*text);
    }
}

static void print_unsigned(unsigned long value, unsigned int base)
{
    static const char digits[] = "0123456789abcdef";
    char buffer[sizeof(value) * CHAR_BIT];
    char *end = buffer + sizeof(buffer);
    char *next = end;

    do {
        *--next = digits[value % base];
        value /= base;
    } while (value != 0);

    while (next != end) {
        sbi_console_write_byte((unsigned char)*next++);
    }
}

static void print_signed(long value)
{
    unsigned long magnitude = (unsigned long)value;

    if (value < 0) {
        sbi_console_write_byte('-');
        magnitude = 0UL - magnitude;
    }
    print_unsigned(magnitude, 10);
}

void kprintf(const char *format, ...)
{
    va_list args;
    va_start(args, format);

    for (const char *ch = format; *ch != '\0'; ++ch) {
        if (*ch != '%') {
            sbi_console_write_byte((unsigned char)*ch);
            continue;
        }

        bool long_arg = ch[1] == 'l';
        const char *specifier = ch + (long_arg ? 2 : 1);
        if (long_arg && *specifier != 'd' && *specifier != 'u' && *specifier != 'x') {
            sbi_console_write_byte('%');
            continue;
        }

        switch (*specifier) {
        case 's': {
            const char *text = va_arg(args, const char *);
            console_write(text ? text : "(null)");
            break;
        }
        case 'c':
            sbi_console_write_byte((unsigned char)va_arg(args, int));
            break;
        case 'd':
            print_signed(long_arg ? va_arg(args, long) : va_arg(args, int));
            break;
        case 'u':
        case 'x': {
            unsigned long value = long_arg ? va_arg(args, unsigned long) : va_arg(args, unsigned int);
            print_unsigned(value, *specifier == 'u' ? 10 : 16);
            break;
        }
        case 'p':
            console_write("0x");
            print_unsigned((uintptr_t)va_arg(args, void *), 16);
            break;
        case '%':
            sbi_console_write_byte('%');
            break;
        default:
            sbi_console_write_byte('%');
            continue;
        }
        ch = specifier;
    }

    va_end(args);
}
