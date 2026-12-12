/* Run from the repository root after creating build/:
 * cc -std=c11 -Wall -Wextra tests/list.c -o build/test-list && ./build/test-list
 */
#include <assert.h>
#include "../src/list.h"

struct item {
    int value;
    struct list_head link;
};

int main(void)
{
    LIST_HEAD(head);
    struct list_head *pos, *tmp;
    struct item a = {.value = 1}, b = {.value = 2}, c = {.value = 3};

    assert(list_empty(&head));
    list_for_each_safe(pos, tmp, &head) {
        assert(0);
    }

    list_add(&b.link, &head);
    list_add(&a.link, &head);
    list_add_tail(&c.link, &head);
    int expected = 1;
    list_for_each(pos, &head) {
        assert(list_entry(pos, struct item, link)->value == expected);
        assert(pos->next->prev == pos && pos->prev->next == pos);
        ++expected;
    }
    assert(expected == 4);

    list_del(&b.link);
    assert(a.link.next == &c.link && c.link.prev == &a.link);
    assert(b.link.next == &b.link && b.link.prev == &b.link);

    struct list_head other;
    list_init(&other);
    list_add_tail(&b.link, &other);
    assert(other.next == &b.link && other.prev == &b.link);
    list_del(&b.link);
    assert(list_empty(&other) && other.prev == &other);

    int removed = 0;
    list_for_each_safe(pos, tmp, &head) {
        list_del(pos);
        ++removed;
    }
    assert(removed == 2);
    assert(list_empty(&head) && head.prev == &head);
    return 0;
}
