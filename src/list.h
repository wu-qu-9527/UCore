#ifndef UCORE_LIST_H
#define UCORE_LIST_H

#include <stdbool.h>
#include <stddef.h>

/*
 * 双向循环链表。链表头是哨兵，数据节点嵌入所属结构体。
 * 同一个节点只能挂在一条链表上。并发访问由调用方同步。
 */
struct list_head {
    struct list_head *next;
    struct list_head *prev;
};

#define LIST_HEAD(name) struct list_head name = { &(name), &(name) }

static inline void list_init(struct list_head *head)
{
    head->next = head;
    head->prev = head;
}

static inline bool list_empty(const struct list_head *head)
{
    return head->next == head;
}

static inline void list_insert_between(struct list_head *node,
                                       struct list_head *prev,
                                       struct list_head *next)
{
    node->prev = prev;
    node->next = next;
    prev->next = node;
    next->prev = node;
}

/* 在链表头之后插入，参数顺序与 Linux 的 list_add 一致。 */
static inline void list_add(struct list_head *node, struct list_head *head)
{
    list_insert_between(node, head, head->next);
}

static inline void list_add_tail(struct list_head *node, struct list_head *head)
{
    list_insert_between(node, head->prev, head);
}

/* 摘除数据节点并恢复自环，不能传入链表头。 */
static inline void list_del(struct list_head *node)
{
    node->prev->next = node->next;
    node->next->prev = node->prev;
    list_init(node);
}

/* 通过嵌入成员的地址取得所属结构体，不能用于哨兵。 */
#define list_entry(ptr, type, member) \
    ((type *)((char *)(ptr) - offsetof(type, member)))

#define list_for_each(pos, head) \
    for ((pos) = (head)->next; (pos) != (head); (pos) = (pos)->next)

/* 提前保存后继，循环体可删除当前节点。 */
#define list_for_each_safe(pos, tmp, head) \
    for ((pos) = (head)->next, (tmp) = (pos)->next; \
         (pos) != (head); \
         (pos) = (tmp), (tmp) = (pos)->next)

#endif
