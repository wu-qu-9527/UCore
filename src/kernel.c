#include "arch/riscv/fdt.h"
#include "arch/riscv/sbi.h"
#include "arch/riscv/sv39.h"
#include "arch/riscv/trap.h"
#include "boot_memory.h"
#include "kprintf.h"
#include "page_pool.h"
#include "task.h"
#include "virtio_mmio.h"
#include "virtio_net.h"
#include "net/net.h"
#include "ucfs.h"
#include "user_apps.h"
#include "file_io.h"
#include "fd.h"

enum riscv_privilege_mode {
    RISCV_PRIVILEGE_U = 0,
    RISCV_PRIVILEGE_S = 1,
    RISCV_PRIVILEGE_M = 3,
};

static void print_privilege_mode(enum riscv_privilege_mode mode)
{
    const char *name;

    switch (mode) {
    case RISCV_PRIVILEGE_M:
        name = "M-mode";
        break;
    case RISCV_PRIVILEGE_S:
        name = "S-mode";
        break;
    case RISCV_PRIVILEGE_U:
        name = "U-mode";
        break;
    default:
        name = "unknown";
        break;
    }

    kprintf("Privilege mode: %s\n", name);
}

static _Noreturn void panic(const char *message)
{
    kprintf("Kernel panic: %s\n", message);
    sbi_shutdown();

    /* 固件拒绝关机时，不能继续使用初始化不完整的内核。 */
    for (;;) {
        asm volatile("wfi");
    }
}

static void init_memory(const struct fdt_info *info)
{
    static struct memory_map usable;
    if (!boot_memory_build(&info->ram, &info->reserved, &usable)) {
        panic("Failed to discover usable RAM from the device tree");
    }
    kprintf("VirtIO MMIO windows=%lu\n", (unsigned long)info->virtio_mmio.count);

    if (!page_pool_init(&usable)) {
        panic("Failed to initialize the physical page pool");
    }
    kprintf("Physical page pool initialized pages=%lu\n", (unsigned long)page_pool_available());
}

/* 启用分页前建立共享映射，返回任务调度器切回内核时使用的根页表物理地址。 */
static uintptr_t init_paging(const struct fdt_info *info, struct memory_map *mmio)
{
    uintptr_t root = sv39_init();
    if (root == 0) {
        panic("Failed to map the kernel and physical page pool");
    }
    if (!sv39_map_mmio(&info->virtio_mmio, &info->ram, mmio)) {
        panic("Failed to map VirtIO MMIO windows");
    }
    kprintf("Sv39 initialized root=0x%lx\n", (unsigned long)root);

    uint64_t satp = sv39_enable(root);
    if (satp == 0) {
        panic("Failed to enable Sv39");
    }
    kprintf("Sv39 enabled satp=0x%lx\n", (unsigned long)satp);
    return root;
}

static void format_mac(const uint8_t mac[NET_MAC_LEN], char out[18])
{
    static const char hex[] = "0123456789abcdef";
    for (size_t i = 0; i < NET_MAC_LEN; ++i) {
        out[i * 3] = hex[mac[i] >> 4];
        out[i * 3 + 1] = hex[mac[i] & 0x0f];
        out[i * 3 + 2] = i + 1 < NET_MAC_LEN ? ':' : '\0';
    }
}

static void init_net(const struct fdt_info *info, const struct memory_map *mmio)
{
    size_t net = virtio_mmio_find_net(mmio);
    if (net == mmio->count) {
        kprintf("VirtIO net device absent\n");
        return;
    }
    struct memory_range window = mmio->ranges[net];
    kprintf("VirtIO net device pa=0x%lx va=0x%lx\n",
            (unsigned long)info->virtio_mmio.ranges[net].start,
            (unsigned long)window.start);
    struct virtio_net_info net_info;
    if (!virtio_net_negotiate(window, &net_info)) {
        kprintf("VirtIO net initialization failed\n");
        return;
    }
    char mac_text[18];
    format_mac(net_info.mac, mac_text);
    kprintf("VirtIO net mac=%s link=%u\n", mac_text, (unsigned int)net_info.link_up);
    if (!virtio_net_start(window)) {
        kprintf("VirtIO net queue initialization failed\n");
        return;
    }
    kprintf("VirtIO net queues ready\n");
#ifdef NET_RAW_TEST
    extern bool net_raw_probe(struct net_device nic);
    if (!net_raw_probe(virtio_net_device())) {
        panic("Net raw probe failed");
    }
    kprintf("Net raw probe passed\n");
#else
    net_init(virtio_net_device());
#endif
}

static void init_devices(const struct fdt_info *info, const struct memory_map *mmio)
{
    size_t disk = virtio_mmio_find_block(mmio);
    if (disk == mmio->count) {
        kprintf("VirtIO block device absent\n");
        init_net(info, mmio);
        return;
    }

    struct memory_range window = mmio->ranges[disk];
    kprintf("VirtIO block device pa=0x%lx va=0x%lx\n",
            (unsigned long)info->virtio_mmio.ranges[disk].start, (unsigned long)window.start);
    struct virtio_block_info block;
    if (!virtio_mmio_negotiate_block(window, &block)) {
        kprintf("VirtIO block initialization failed\n");
        init_net(info, mmio);
        return;
    }
    kprintf("VirtIO block sectors=%lu read_only=%u flush_offered=%u\n",
            (unsigned long)block.sectors, (unsigned int)block.read_only,
            (unsigned int)block.flush_offered);
    if (!virtio_mmio_start_block(window)) {
        kprintf("VirtIO block queue initialization failed\n");
        init_net(info, mmio);
        return;
    }
    kprintf("VirtIO block queue ready\n");
    if (user_apps[0].name && !ucfs_mount(root_fs(), virtio_block_device())) {
        kprintf("UCFS unavailable\n");
    }
#ifdef STORAGE_TEST
    extern bool storage_probe(struct block_device disk);
    if (!storage_probe(virtio_block_device())) {
        panic("Storage probe failed");
    }
    kprintf("Storage probe passed\n");
#endif
    init_net(info, mmio);
}

void kernel_main(unsigned long hart_id, const void *dtb)
{
    (void)hart_id;
    print_privilege_mode(RISCV_PRIVILEGE_S);

    /* 启动栈只有 4 KiB，设备树解析结果和区间表放在 .bss 中。 */
    static struct fdt_info info;
    static struct memory_map mmio;
    if (!fdt_parse(dtb, &info)) {
        panic("Failed to parse the device tree");
    }

    init_memory(&info);
    trap_init();
    uintptr_t root = init_paging(&info, &mmio);
    size_t free_before_devices = page_pool_available();
    init_devices(&info, &mmio);
#ifdef INPUT_TEST
    extern bool input_probe(void);
    if (!input_probe()) {
        panic("DBCN input failed");
    }
#endif
    task_manager_run(root);
    if (!fd_pool_empty()) {
        panic("User task resources still allocated");
    }
    root_fs()->mounted = false;
    net_shutdown();
    if (!virtio_net_stop()) {
        kprintf("VirtIO net reset timed out, queue pages retained\n");
    } else if (!virtio_mmio_stop_block()) {
        kprintf("VirtIO block reset timed out, queue pages retained\n");
    } else if (free_before_devices != page_pool_available()) {
        panic("Physical pages still allocated after shutdown cleanup");
    }

    kprintf("Shutdown.\n");
    sbi_shutdown();
}
