#include "sv39.h"
#include "../../align.h"
#include "../../memory.h"
#include "../../page_pool.h"
#include "../../user_layout.h"

/*
 * UCore 只建立 4 KiB 映射。一次地址转换要从根页表依次查到 0 级页表。
 * 每张页表占一页，含 512 个 8 字节的页表项（PTE），所以每级索引占 9 位。
 *
 * 虚拟地址     [38:30]     [29:21]     [20:12]     [11:0]
 *              VPN[2]      VPN[1]      VPN[0]      页内偏移
 *                 |           |           |
 * root ------> 2 级表 ----> 1 级表 ----> 0 级表 ----> 物理页基址 + 页内偏移
 *
 * 前两级选中的表项存放下一级页表的物理页号，最后一级存放目标物理页号。
 * 可从 sv39_init() 看内核映射了哪些区间，再看 sv39_map_range() 如何写入表项。
 */
enum {
    VPN_BITS = 9,
    TABLE_ENTRIES = 1 << VPN_BITS,
    LEVEL0_SPAN = TABLE_ENTRIES * SV39_PAGE_SIZE,  /* 一张 0 级页表覆盖 2 MiB。 */
    ROOT_SPAN = TABLE_ENTRIES * LEVEL0_SPAN,       /* 一个根表项覆盖 1 GiB。 */
    PTE_PPN_SHIFT = 10,
    PTE_VALID = 1 << 0,
    PTE_ACCESSED = 1 << 6,
    PTE_DIRTY = 1 << 7,
    PTE_LEAF = PTE_READ | PTE_WRITE | PTE_EXECUTE,
};

/* Sv39 虚拟地址的第 63 至 39 位均须与第 38 位相同，高、低两个合法区间各占 2^38 字节。 */
#define VA_HALF_SIZE (1UL << 38)
/* Sv39 页表项的 44 位物理页号与 12 位页内偏移组成 56 位物理地址，范围为 [0, PA_LIMIT)。 */
#define PA_LIMIT (1UL << 56)

extern const char __kernel_start[];
extern const char __kernel_rw_start[];
extern const char __kernel_end[];

/*
 * 内核和每个任务各有一张根页表。任务另有一张静态 1 级表，管理最低的 1 GiB。
 * 内核的下级页表和任务的 0 级页表按需从物理页池分配。
 */
static _Alignas(SV39_PAGE_SIZE) uint64_t kernel_level2[TABLE_ENTRIES];
static _Alignas(SV39_PAGE_SIZE) uint64_t user_level2[USER_SPACE_SLOTS][TABLE_ENTRIES];
static _Alignas(SV39_PAGE_SIZE) uint64_t user_level1[USER_SPACE_SLOTS][TABLE_ENTRIES];

_Static_assert(USER_STACK_TOP <= ROOT_SPAN, "User stack must fit under root entry 0");

/* 跳过页内偏移和更低级的索引，再取低 9 位。例如 level=1 时取地址的第 29 至 21 位。 */
static unsigned int vpn_index(uintptr_t address, unsigned int level)
{
    return (address >> (SV39_PAGE_SHIFT + level * VPN_BITS)) & (TABLE_ENTRIES - 1);
}

/*
 * 物理地址的页号从第 12 位开始，PTE 的页号从第 10 位开始。
 * 对本文件创建的 PTE，右移 10 位去掉标志和软件保留位，再左移 12 位还原页基址。
 * make_pte() 做相反的转换，传入的物理地址必须已经按页对齐。
 */
static uintptr_t pte_address(uint64_t entry)
{
    return (entry >> PTE_PPN_SHIFT) << SV39_PAGE_SHIFT;
}

static uint64_t make_pte(uintptr_t physical_address, unsigned int flags)
{
    return ((uint64_t)(physical_address >> SV39_PAGE_SHIFT) << PTE_PPN_SHIFT) | flags;
}

static bool valid_range(uintptr_t root, uintptr_t va, size_t size)
{
    if (root == 0 || root >= PA_LIMIT || !is_aligned(root, SV39_PAGE_SIZE) ||
        size == 0 || !is_aligned(va, SV39_PAGE_SIZE) || !is_aligned(size, SV39_PAGE_SIZE) ||
        size - 1 > UINTPTR_MAX - va) {
        return false;
    }
    /* 用最后一个字节做边界检查，允许映射一直延伸到 UINTPTR_MAX 的最后一页。 */
    uintptr_t last = va + (size - 1);
    /* Sv39 的两个合法地址区间之间有空洞，整个映射必须位于同一侧。 */
    if (last >= VA_HALF_SIZE && va < ~(VA_HALF_SIZE - 1)) {
        return false;
    }
    /*
     * 通过根页表地址判断是否在操作某个任务。任务只能修改根表第 0 项下的映射，
     * 否则会改到与内核共享的下级页表。第 0 项为零表示该槽尚未初始化或已回收。
     */
    uintptr_t users = (uintptr_t)user_level2;
    if (root >= users && root - users < sizeof(user_level2)) {
        return last < ROOT_SPAN && ((uint64_t *)root)[0] != 0;
    }
    return true;
}

/*
 * 只查找，不分配。返回表项本身的地址，调用方可以通过它读写 PTE。
 * 输出参数 level 表示查找停在哪一级。
 *
 *   level = 2    根表项为空，缺少 1 级表和 0 级表。
 *   level = 1    1 级表项为空，只缺少 0 级表。
 *   level = 0    已找到目标表项，仍需检查它是否为空。
 *
 * 在上两级，只有 V=1 且 R/W/X 全为零的表项才能指向下级页表。
 * 遇到大页叶子或非零的无效项时返回 NULL，避免把数据页当作页表访问。
 */
static uint64_t *sv39_walk(uintptr_t root, uintptr_t va, unsigned int *level)
{
    uint64_t *table = (uint64_t *)root;
    for (unsigned int current = 2; ; --current) {
        uint64_t *entry = &table[vpn_index(va, current)];
        *level = current;
        if (current == 0 || *entry == 0) {
            return entry;
        }
        if ((*entry & (PTE_VALID | PTE_LEAF)) != PTE_VALID) {
            return NULL;
        }
        /* 开启分页前直接使用物理地址，开启后由内核恒等映射保证同一地址仍可访问。 */
        table = (uint64_t *)pte_address(*entry);
    }
}

static bool valid_permissions(unsigned int flags)
{
    if (flags & ~(PTE_LEAF | PTE_USER)) {
        return false;
    }
    /* 可写页必须可读。 */
    if ((flags & PTE_WRITE) && !(flags & PTE_READ)) {
        return false;
    }
    /* 叶子项至少要有读或执行权限。 */
    return (flags & (PTE_READ | PTE_EXECUTE)) != 0;
}

bool sv39_translate(uintptr_t root, uintptr_t va, uintptr_t *physical_address, unsigned int *flags)
{
    /*
     * Sv39 要求位 63:39 都等于位 38（符号扩展），低、高地址区各占 256 GiB。
     * 低地址区止于 VA_HALF_SIZE - 1（0x0000_003f_ffff_ffff），
     * 将其按位取反即得高地址区起点 high_start（0xffff_ffc0_0000_0000）。
     * 页表索引只用位 38:12，查表前须排除非规范地址区间 [VA_HALF_SIZE, high_start)。
     */
    const uintptr_t high_start = ~(VA_HALF_SIZE - 1);
    /* 根页表必须是页对齐的物理页。 */
    if (root == 0 || root >= PA_LIMIT || !is_aligned(root, SV39_PAGE_SIZE) ||
        (va >= VA_HALF_SIZE && va < high_start) || physical_address == NULL || flags == NULL) {
        return false;
    }

    /* 只读查找不分配页表。停在上级、遇到大页或叶子无效时均拒绝转换。 */
    unsigned int level;
    uint64_t *entry = sv39_walk(root, va, &level);
    if (entry == NULL || level != 0 || !(*entry & PTE_VALID)) {
        return false;
    }

    /* 对外只暴露 R/W/X/U；W 必须搭配 R，叶子至少要有 R 或 X。 */
    unsigned int leaf_flags = *entry & (PTE_LEAF | PTE_USER);
    if (!valid_permissions(leaf_flags)) {
        return false;
    }

    /* 叶子的 PPN 给出物理页基址，拼上页内偏移；成功后才写两个输出。 */
    uintptr_t translated = pte_address(*entry) + (va & (SV39_PAGE_SIZE - 1));
    *physical_address = translated;
    *flags = leaf_flags;
    return true;
}

/* 先检查整段有无冲突，并统计缺少的页表。不修改页表，也不分配物理页。 */
static bool can_map_range(uintptr_t root, uintptr_t va, size_t size, size_t data_pages)
{
    size_t needed = data_pages;
    if (needed > page_pool_available()) {
        return false;
    }
    for (size_t offset = 0; offset < size; offset += SV39_PAGE_SIZE) {
        uintptr_t address = va + offset;
        unsigned int level;
        uint64_t *entry = sv39_walk(root, address, &level);
        if (entry == NULL || *entry != 0) {
            return false;
        }

        /*
         * 预检期间不写表，相邻虚拟页可能反复遇到同一个空项。
         * 首个地址即使在表的中间，也要计入它缺少的所有表。之后只有跨过
         * 1 GiB 或 2 MiB 边界时，才会分别进入新的 1 级表或 0 级表。
         *
         * 例如从空根表映射 0x1ff000 和 0x200000 两页，第一页需要两张表。
         * 第二页跨过 2 MiB 边界，仍共用原来的 1 级表，只需再加一张 0 级表。
         */
        if (level == 2 && (offset == 0 || is_aligned(address, ROOT_SPAN))) {
            ++needed;  /* 缺少 1 级页表。 */
        }
        if (level >= 1 && (offset == 0 || is_aligned(address, LEVEL0_SPAN))) {
            ++needed;  /* 缺少 0 级页表。 */
        }
    }
    return needed <= page_pool_available();
}

/*
 * root     根页表的物理地址，须按页对齐。
 * va       待映射的起始虚拟地址，须按页对齐。
 * pa       已有连续物理区间的起始地址，须按页对齐。allocate 为 true 时忽略此参数。
 * size     映射长度，单位为字节，须为页大小的正整数倍。
 * flags    叶子项权限，可组合 R/W/X/U。至少指定 R 或 X，指定 W 时必须同时指定 R。
 * allocate 为 false 时将 va + offset 映射到 pa + offset。
 *          为 true 时逐页分配清零的数据页，物理地址可以不连续，预检时计入页池预算。
 */
static bool map_pages(uintptr_t root, uintptr_t va, uintptr_t pa, size_t size,
                      unsigned int flags, bool allocate)
{
    size_t data_pages = allocate ? size / SV39_PAGE_SIZE : 0;
    if (!valid_range(root, va, size) || !valid_permissions(flags) ||
        !can_map_range(root, va, size, data_pages)) {
        return false;
    }

    /* 内核暂不跟踪首次访问和首次写入。预置访问位 A，可写页同时置脏位 D。 */
    flags |= PTE_VALID | PTE_ACCESSED;
    if (flags & PTE_WRITE) {
        flags |= PTE_DIRTY;
    }

    /*
     * 预检已排除冲突且确认页池容量足够。从预检开始到这里写完，调用方必须
     * 保证没有其他操作修改页表或消耗页池，否则 page_alloc() 可能中途失败。
     * 每次重新查找都能看到前一页刚建好的表，自然会复用同一条路径。
     */
    for (size_t offset = 0; offset < size; offset += SV39_PAGE_SIZE) {
        uintptr_t address = va + offset;
        unsigned int level;
        uint64_t *entry = sv39_walk(root, address, &level);
        /* page_alloc() 返回清零的页。父表项只置 V，下一次查找才能继续向下。 */
        while (level > 0) {
            uintptr_t page = page_alloc();
            *entry = make_pte(page, PTE_VALID);
            uint64_t *table = (uint64_t *)page;
            --level;
            entry = &table[vpn_index(address, level)];
        }
        uintptr_t physical = allocate ? page_alloc() : pa + offset;
        *entry = make_pte(physical, flags);
    }
    sv39_flush();
    return true;
}

bool sv39_map_range(uintptr_t root, uintptr_t va, uintptr_t pa, size_t size, unsigned int flags)
{
    if (!is_aligned(pa, SV39_PAGE_SIZE) || pa >= PA_LIMIT || size > PA_LIMIT - pa) {
        return false;
    }
    return map_pages(root, va, pa, size, flags, false);
}

bool sv39_map_zeroed(uintptr_t root, uintptr_t va, size_t size, unsigned int flags)
{
    return map_pages(root, va, 0, size, flags, true);
}

bool sv39_map(uintptr_t root, uintptr_t va, uintptr_t pa, unsigned int flags)
{
    return sv39_map_range(root, va, pa, SV39_PAGE_SIZE, flags);
}

/* 先确认整段都是有效的 4 KiB 叶子映射，避免遇到空洞或大页时只解除一部分。 */
static bool can_unmap_range(uintptr_t root, uintptr_t va, size_t size)
{
    for (size_t offset = 0; offset < size; offset += SV39_PAGE_SIZE) {
        unsigned int level;
        const uint64_t *entry = sv39_walk(root, va + offset, &level);
        if (entry == NULL || level != 0 || !(*entry & PTE_VALID) || !(*entry & PTE_LEAF)) {
            return false;
        }
    }
    return true;
}

static bool unmap_pages(uintptr_t root, uintptr_t va, size_t size, bool free_pages)
{
    if (!valid_range(root, va, size) || !can_unmap_range(root, va, size)) {
        return false;
    }

    /* 调用方保证预检后页表不被并发修改。只清除叶子项，保留上级页表供复用。 */
    for (size_t offset = 0; offset < size; offset += SV39_PAGE_SIZE) {
        unsigned int level;
        uint64_t *entry = sv39_walk(root, va + offset, &level);
        uint64_t leaf = *entry;
        *entry = 0;
        if (free_pages) {
            /* 物理页归还页池前，必须先让当前 hart 的旧地址转换失效。 */
            sv39_flush();
            page_free(pte_address(leaf));
        }
    }
    if (!free_pages) {
        sv39_flush();
    }
    return true;
}

bool sv39_unmap_range(uintptr_t root, uintptr_t va, size_t size)
{
    return unmap_pages(root, va, size, false);
}

bool sv39_unmap_free(uintptr_t root, uintptr_t va, size_t size)
{
    return unmap_pages(root, va, size, true);
}

bool sv39_unmap(uintptr_t root, uintptr_t va)
{
    return sv39_unmap_range(root, va, SV39_PAGE_SIZE);
}

uintptr_t sv39_init(void)
{
    const uintptr_t root = (uintptr_t)kernel_level2;
    const uintptr_t start = (uintptr_t)__kernel_start;
    const uintptr_t rw = (uintptr_t)__kernel_rw_start;
    const uintptr_t end = align_up((uintptr_t)__kernel_end, SV39_PAGE_SIZE);

    /* 第一个 GiB 留给任务私有映射。页池必须位于低半区。 */
    const struct memory_range pool = page_pool_range();
    if (pool.start < ROOT_SPAN || pool.start >= pool.end || pool.end > VA_HALF_SIZE) {
        return 0;
    }

    /*
     * 开启分页时，当前指令和栈的地址不能突然改变，因此以下三段都令 VA = PA。
     * 链接脚本以 rw 分隔代码及只读数据（RX）和可写数据及栈（RW）。
     * 页池连同尚未分配的页一起映射为 RW，之后 page_alloc() 返回的物理地址
     * 可以直接用作指针。建立这些映射只消耗页表页，不会把空闲页标为已分配。
     */
    if (!sv39_map_range(root, start, start, rw - start, PTE_READ | PTE_EXECUTE) ||
        !sv39_map_range(root, rw, rw, end - rw, PTE_READ | PTE_WRITE) ||
        !sv39_map_range(root, pool.start, pool.start, pool.end - pool.start, PTE_READ | PTE_WRITE)) {
        return 0;
    }
    return root;
}

/*
 * 根表第 0 项由任务独占。第 1 项起始的 2 MiB 留给设备，最多使用一张 0 级表。
 * 每个窗口从新的虚拟页开始，驱动看到的起址保留物理寄存器的页内偏移。
 */
bool sv39_map_mmio(const struct memory_map *devices, const struct memory_map *ram,
                   struct memory_map *mapped)
{
    if (devices == NULL || ram == NULL || mapped == NULL || mapped == devices || mapped == ram ||
        devices->count > MAX_MEMORY_RANGES || ram->count > MAX_MEMORY_RANGES) {
        return false;
    }
    const uintptr_t root = (uintptr_t)kernel_level2;
    const uintptr_t base = ROOT_SPAN;
    size_t total = 0;
    mapped->count = 0;
    for (size_t i = 0; i < devices->count; ++i) {
        struct memory_range device = devices->ranges[i];
        if (device.start >= device.end || device.end > PA_LIMIT) {
            return false;
        }
        /* PA_LIMIT 为 2^56，向上取整不会溢出。扩展到整页后再次排除 RAM。 */
        struct memory_range pages = {
            .start = align_down(device.start, SV39_PAGE_SIZE),
            .end = align_up(device.end, SV39_PAGE_SIZE),
        };
        size_t bytes = pages.end - pages.start;
        if (bytes > LEVEL0_SPAN - total || memory_map_overlaps(ram, pages)) {
            return false;
        }
        uintptr_t va = base + total + (device.start - pages.start);
        mapped->ranges[i] = (struct memory_range){va, va + (device.end - device.start)};
        total += bytes;
    }

    /* 启动 hart 独占页表和页池，先整段检查冲突和页表容量，再逐个映射已有物理页。 */
    if (!can_map_range(root, base, total, 0)) {
        return false;
    }
    for (size_t i = 0; i < devices->count; ++i) {
        uintptr_t pa = align_down(devices->ranges[i].start, SV39_PAGE_SIZE);
        uintptr_t va = align_down(mapped->ranges[i].start, SV39_PAGE_SIZE);
        size_t bytes = align_up(mapped->ranges[i].end, SV39_PAGE_SIZE) - va;
        if (!sv39_map_range(root, va, pa, bytes, PTE_READ | PTE_WRITE)) {
            return false;
        }
    }
    mapped->count = devices->count;
    return true;
}

size_t sv39_free_slot(void)
{
    for (size_t i = 0; i < USER_SPACE_SLOTS; ++i) {
        if (user_level2[i][0] == 0) {
            return i;
        }
    }
    return USER_SPACE_SLOTS;
}

uintptr_t sv39_init_user(size_t slot)
{
    if (slot >= USER_SPACE_SLOTS || user_level2[slot][0] != 0) {
        return 0;
    }
    /*
     * 只复制根表项，内核分支仍指向同一批下级页表。切入任务页表后，
     * 内核仍能访问 trap 入口和内核栈，而 U 态受内核叶子项的 U=0 限制。
     * 将第 0 项接到本任务的 1 级表，使不同任务能在相同 VA 使用各自的代码和栈。
     */
    memcpy(user_level2[slot], kernel_level2, sizeof(kernel_level2));
    user_level2[slot][0] = make_pte((uintptr_t)user_level1[slot], PTE_VALID);
    return (uintptr_t)user_level2[slot];
}

void sv39_unmap_user(size_t slot)
{
    if (slot >= USER_SPACE_SLOTS || user_level2[slot][0] == 0) {
        return;
    }

    /* 先断开整个私有分支，避免复用任务槽时继承旧映射。共享内核分支保持不变。 */
    user_level2[slot][0] = 0;
    sv39_flush();

    /*
     * 根表和 1 级表都是静态数组，不归还给页池。当前只建立 4 KiB 映射，
     * 因而 1 级表中的每个非零项都指向一张动态分配的 0 级表，可以整张释放。
     * 其中记录的代码页和栈页由调用方管理，这里不逐项释放它们。
     */
    for (size_t i = 0; i < TABLE_ENTRIES; ++i) {
        uint64_t entry = user_level1[slot][i];
        if (entry != 0) {
            user_level1[slot][i] = 0;
            page_free(pte_address(entry));
        }
    }
}
