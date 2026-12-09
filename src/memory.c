#include "memory.h"

#include <stdint.h>

void *memset(void *destination, int value, size_t size)
{
    unsigned char *out = destination;

    for (size_t i = 0; i < size; ++i) {
        out[i] = (unsigned char)value;
    }
    return destination;
}

void *memcpy(void *restrict destination, const void *restrict source, size_t size)
{
    unsigned char *out = destination;
    const unsigned char *in = source;

    for (size_t i = 0; i < size; ++i) {
        out[i] = in[i];
    }
    return destination;
}

void *memmove(void *destination, const void *source, size_t size)
{
    unsigned char *out = destination;
    const unsigned char *in = source;

    /* Order addresses even when the pointers refer to separate objects. */
    if ((uintptr_t)out <= (uintptr_t)in) {
        for (size_t i = 0; i < size; ++i) {
            out[i] = in[i];
        }
    } else {
        for (size_t i = size; i > 0; --i) {
            out[i - 1] = in[i - 1];
        }
    }
    return destination;
}

int memcmp(const void *left, const void *right, size_t size)
{
    const unsigned char *a = left;
    const unsigned char *b = right;

    for (size_t i = 0; i < size; ++i) {
        if (a[i] != b[i]) {
            return a[i] - b[i];
        }
    }
    return 0;
}

void *memchr(const void *source, int value, size_t size)
{
    const unsigned char *bytes = source;

    for (size_t i = 0; i < size; ++i) {
        if (bytes[i] == (unsigned char)value) {
            return (void *)(bytes + i);
        }
    }
    return NULL;
}

size_t strlen(const char *string)
{
    const char *end = string;

    while (*end != '\0') {
        ++end;
    }
    return end - string;
}

size_t strnlen(const char *string, size_t limit)
{
    const char *end = memchr(string, '\0', limit);
    return end == NULL ? limit : (size_t)(end - string);
}

char *strrchr(const char *string, int value)
{
    const char *last = NULL;

    do {
        if (*string == (char)value) {
            last = string;
        }
    } while (*string++ != '\0');
    return (char *)last;
}
