#include "stdlib.h"
#include "syscall.h"
#include "../src/align.h"

#include <stdbool.h>

/* 块头紧邻数据区，size 只记录数据区容量。块头和数据区都按最大基本类型对齐。 */
struct block {
    _Alignas(max_align_t) size_t size;
    struct block *prev;
    struct block *next;
    bool available;
};

/* 每个用户程序在自己的 BSS 中保存链表头，所有块按地址连续排列。 */
static struct block *first;

static void split_block(struct block *block, size_t size)
{
    size_t remaining = block->size - size;
    if (remaining < sizeof(struct block) + _Alignof(max_align_t)) {
        return;
    }

    struct block *rest = (struct block *)((unsigned char *)(block + 1) + size);
    *rest = (struct block){
        .size = remaining - sizeof(struct block),
        .prev = block,
        .next = block->next,
        .available = true,
    };
    if (rest->next != NULL) {
        rest->next->prev = rest;
    }
    block->next = rest;
    block->size = size;
}

void *malloc(size_t size)
{
    /*
     * capacity 是本次请求所需的最小数据区容量，不含块头。
     * 设 A = _Alignof(max_align_t)，将 size 向上取整到 A 的倍数：
     * capacity = (size + (A - 1)) & ~(A - 1)。
     * 例如 A 为 16 时，申请 17 字节需要 32 字节，申请 32 字节仍为 32 字节。
     * 这样拆分空闲块或追加新块时，下一个块头和数据区也能保持对齐。
     * align_up_checked 检查向上取整是否溢出，随后检查加上块头是否溢出。
     */
    uintptr_t capacity;
    if (size == 0 || !align_up_checked(size, _Alignof(max_align_t), &capacity) ||
        capacity > UINTPTR_MAX - sizeof(struct block)) {
        return NULL;
    }

    struct block *last = NULL;
    for (struct block *block = first; block != NULL; block = block->next) {
        if (block->available && block->size >= capacity) {
            split_block(block, capacity);
            block->available = false;
            return block + 1;
        }
        last = block;
    }

    /* 堆顶从页边界起步，每次按对齐后的整块长度增长。扩展成功后才能写块头。 */
    uintptr_t start = user_brk(0);
    size_t bytes = sizeof(struct block) + capacity;
    if (start == 0 || !is_aligned(start, _Alignof(max_align_t)) || bytes > UINTPTR_MAX - start) {
        return NULL;
    }
    uintptr_t end = start + bytes;
    if (user_brk(end) != end) {
        return NULL;
    }

    struct block *block = (struct block *)start;
    *block = (struct block){.size = capacity, .prev = last};
    if (last == NULL) {
        first = block;
    } else {
        last->next = block;
    }
    return block + 1;
}

static void merge_next(struct block *block)
{
    struct block *next = block->next;
    block->size += sizeof(struct block) + next->size;
    block->next = next->next;
    if (block->next != NULL) {
        block->next->prev = block;
    }
}

void free(void *ptr)
{
    if (ptr == NULL) {
        return;
    }

    struct block *block = (struct block *)ptr - 1;
    block->available = true;
    if (block->next != NULL && block->next->available) {
        merge_next(block);
    }
    if (block->prev != NULL && block->prev->available) {
        block = block->prev;
        merge_next(block);
    }

    if (block->next != NULL) {
        return;
    }

    /* 收缩可能解除块头所在页的映射，须先保存前驱。失败时保留空闲块供复用。 */
    struct block *prev = block->prev;
    uintptr_t end = (uintptr_t)block;
    if (user_brk(end) != end) {
        return;
    }
    if (prev == NULL) {
        first = NULL;
    } else {
        prev->next = NULL;
    }
}
