# RISC-V 的 `fence.i` 与 `sfence.vma`

在 UCore 中，[装载用户程序](08-user-app-elf-loading.md)时已经调用了 `sv39_flush()`，为什么还要调用 `riscv_fence_i()`？前者同步**虚拟地址到物理页的映射**，后者同步**写入的指令与后续取指**。

## 地址转换与指令读取

假设 CPU 要从用户虚拟地址 `0x10000` 取指。它需要先按当前页表找到物理页并检查执行权限，再从页中读取指令。修改页表和改写指令字节分别影响这两个步骤。

| 内核操作 | 同步指令 | 当前 hart 后续访问得到的保证 |
| --- | --- | --- |
| 修改 PTE 中的物理页号、权限或有效位 | [`sv39_flush()`](../../src/arch/riscv/sv39_mmu.c) 执行 `sfence.vma x0, x0` | 后续地址转换能看到页表更新，旧的转换结果失效 |
| 用 `memcpy()` 写入即将执行的代码 | [`riscv_fence_i()`](../../src/arch/riscv/fence.h) 执行 `fence.i` | 后续取指能看到此前已对当前 hart 可见的写入 |

**换物理页。** 假设 `0x10000` 原来映射到 `0x80400000`，现在改为映射到 `0x80500000`。即使内存中的 PTE 已经更新，处理器仍可能复用地址转换缓存（TLB）中的旧结果。`sfence.vma` 同步此前的页表写入和后续硬件查表。UCore 使用两个 `x0` 操作数，范围覆盖所有虚拟地址、所有 ASID 和全局映射。[RISC-V 主管级规范](https://docs.riscv.org/reference/isa/priv/supervisor.html)

**在原页上换代码。** 假设映射保持不变，内核把新程序写入原来的物理页。此时地址转换仍然正确，但取指可能看到旧指令。写完代码后执行 `fence.i`，才能保证当前 hart 后续取到新内容。具体实现可以采用不同的缓存同步方式，无需假定硬件一定清空整个指令缓存。[RISC-V Zifencei 规范](https://docs.riscv.org/reference/isa/unpriv/zifencei.html)

## 装载时的同步顺序

在 [`task_init_all()`](../../src/task.c) 中，代码页的映射先于代码内容写入。沿着一次成功的装载过程，可以看到两类同步操作。

```text
task_init_all()
├── user_app_parse()                  校验 ELF，取得段内容和入口地址
├── address_space_init()
│   ├── 按段逐页装载映像
│   │   ├── page_alloc()              分配已清零的映像页并记录归属
│   │   ├── sv39_map()                映射当前页，内部调用 sv39_flush()
│   │   └── memcpy()                  复制当前页中的文件内容（若有）
│   ├── page_alloc()                  分配已清零的用户栈页
│   └── sv39_map()                    映射栈页，内部也会调用 sv39_flush()
├── riscv_fence_i()                   同步刚写入的指令
└── 标记 TASK_READY                   允许调度器选择该任务
```

[建立映射](../../src/arch/riscv/sv39.c)时同步的是页表。每个代码页映射成功后，[`address_space_init()`](../../src/address_space.c) 才向该页复制指令。复制完成后，[`riscv_fence_i()`](../../src/arch/riscv/fence.h) 才让后续取指看到这些写入。

## 任务切换时需要再次同步吗？

任务被抢占后，如果仍在同一 hart 上恢复运行，且代码没有被改写，就无需再次执行 `fence.i`。当前 UCore 的任务共用 ASID 0，切换根页表时仍由 [`sv39_enable()`](../../src/arch/riscv/sv39_mmu.c) 执行 `sfence.vma`，避免沿用上一个任务的地址转换。

## 多个 hart 的同步范围

两条指令都只同步当前 hart（硬件线程）。若其他 hart 也会使用更新后的页表或执行新代码，内核还需要让写入对它们可见，并安排它们分别执行相应的同步操作。

相关章节见 [Sv39 如何建立和解除映射](04-sv39-memory-management.md#建立和解除映射) · [从 ELF 文件到用户映射](08-user-app-elf-loading.md#从-elf-文件到用户映射)
