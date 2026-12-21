#ifndef UCORE_UCFS_H
#define UCORE_UCFS_H

#include "ucfs_format.h"
#include <stddef.h>

/* 每个挂载点独占工作区，须串行访问。放在静态存储区，不能放入 4 KiB 启动栈。 */
struct ucfs {
    struct block_device disk;
    bool mounted;
    uint32_t blocks;
    unsigned char super[BLOCK_SIZE];
    unsigned char bitmap[BLOCK_SIZE];
    unsigned char inodes[BLOCK_SIZE];
    unsigned char root[BLOCK_SIZE];
    unsigned char scratch[BLOCK_SIZE];
};

/* 仅读取和验证磁盘，不格式化或修复损坏的镜像。 */
bool ucfs_mount(struct ucfs *fs, struct block_device disk);
bool ucfs_writable(const struct ucfs *fs);
bool ucfs_is_root(const char *name);
long ucfs_size(const struct ucfs *fs, const char *name);

/* 从 slot 开始跳过空槽，返回下一项的名字和 inode，并将 slot 移至其后。
 * 名字指向挂载点的目录缓存，目录末尾返回 NULL。 */
const char *ucfs_next_entry(const struct ucfs *fs, size_t *slot, uint32_t *inode);

/* 返回实际读取字节数，EOF 返回 0。名称无效、文件不存在或 I/O 失败返回 -1。 */
long ucfs_read(struct ucfs *fs, const char *name, size_t offset, void *data, size_t size);

/* 创建空文件，重名或目录已满返回 false。 */
bool ucfs_create(struct ucfs *fs, const char *name);

/* 从 offset 覆盖或追加，不允许空洞。同步成功返回 size，失败返回 -1，已写数据可能保留。 */
long ucfs_write(struct ucfs *fs, const char *name, size_t offset, const void *data, size_t size);

#endif
