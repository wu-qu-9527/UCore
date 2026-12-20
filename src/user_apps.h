#ifndef UCORE_USER_APPS_H
#define UCORE_USER_APPS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct user_app {
    const char *name;
    const unsigned char *start;
    const unsigned char *end;
};

/* 内嵌程序表以 name == NULL 结束。 */
extern const struct user_app user_apps[];
extern const bool embedded_exec;

enum {
    USER_MAX_SEGMENTS = 8,
    USER_EXECUTE = 1,
    USER_WRITE = 2,
    USER_READ = 4,
};

/* 保留 ELF p_flags 的位定义，由地址空间模块转换为页表权限。 */
struct user_segment {
    uintptr_t vaddr;
    size_t offset;
    size_t filesz;
    size_t memsz;
    unsigned int flags;
};

/* source 和 context 由调用方持有，直到 address_space_init 完成。 */
struct image_source {
    const void *context;
    size_t size;
    long (*read)(const void *context, size_t offset, void *data, size_t size);
};

static inline bool image_read(const struct image_source *source, size_t offset, void *data, size_t size)
{
    return source->read && offset <= source->size && size <= source->size - offset &&
           source->read(source->context, offset, data, size) == (long)size;
}

struct user_image {
    struct image_source source;
    uintptr_t entry;
    size_t segment_count;
    struct user_segment segments[USER_MAX_SEGMENTS];
};

/* 只校验并提取装载信息，不分配用户内存。失败时保持 image 不变。 */
bool user_image_parse(const struct image_source *source, struct user_image *image);
bool user_app_parse(const struct user_app *app, struct user_image *image);

#endif
