# Lab4 实验提示词汇总（prompt.md）

本文件汇总本实验三个功能模块使用过的提示词，按“最终提示词 + 迭代补充提示词”的顺序整理。
三个模块均采用四段式结构：

- **ROLE**：限定技术语境，避免 AI 套用 x86/用户态经验；
- **TASK**：指明要改的真实文件、要实现的函数、必须保持的签名与禁止事项；
- **RELY**：只给源码事实（结构体布局、已有辅助函数语义、测试断言），刻意不给实现结论；
- **SPEC**：前置条件、必须满足的行为、可验收的保证、约束与边界。

---

## 一、功能模块一（A）：虚拟内存管理 `page_insert` / `page_remove`

### 1.1 最终提示词

```markdown
**ROLE**
你是 RISC-V64（Sv39）ucore 内核内存管理开发助手，熟悉三级页表结构、
PTE 位域（V/R/W/X/U/A/D、PPN 左移 10 位）、`sfence.vma` 与内核直接映射窗口
（PHYSICAL_MEMORY_OFFSET）。

**TASK**
在 kern/mm/pmm.c 的 `//LAB4 function1` 标记处实现 `page_remove()` 与
`page_insert()`，直接修改真实源码，保持 pmm.h 中的签名不变；不要改动
`check_pgdir()` / `check_boot_pgdir()` 的检查逻辑（兼容性必要的断言修正除外，
需在注释中说明）。完成后内核应能通过 `pmm_init()` 中的自检与官方
`test_lab4_pmm_basic()`。

**RELY（只给事实）**
1. `get_pte(pgdir, la, create)` 返回叶子 PTE 的内核虚拟地址；`create=1` 时缺表会
   `alloc_page()` 并清零，失败返回 NULL。三级索引宏为 PDX1/PDX0/PTX。
2. `pte_create(ppn, type)` = `(ppn << 10) | PTE_V | type`；`pte2page()` 反解物理页；
   `page2ppn(page)` 已包含 nbase。
3. `check_pgdir()` 的断言序列蕴含：`page_insert(p1,0,0)` 后 ref(p1)=1；
   `page_insert(p2,PGSIZE,U|W)` 后 ref(p2)=1；再 `page_insert(p1,PGSIZE,0)` 后
   ref(p1)=2 且 ref(p2)=0（旧页被释放）；`page_remove` 两次后 ref(p1)=0；
   清空页表后 `nr_free_pages()` 必须回到初值。
4. `test_lab4_pmm_basic()` 还把同一个 p3 连续两次映射到 2*PGSIZE，要求
   `page_ref(p3)==1 && nr_free_pages()` 不变。
5. 内核尚无缺页异常处理器，PTE 的 A/D 由硬件（Svadu）更新。

**SPEC**
- Precondition：`pmm_init()` 已完成 `page_init()`；`pgdir` 有效。
- Required：
  1. `page_insert` 先按需建表，失败返回 `-E_NO_MEM`；先 `page_ref_inc`，再处理旧
     映射：`old == page` 时 `page_ref_dec` 抵消，否则 `page_remove`；最后写
     `pte_create(page2ppn(page), PTE_V | perm)` 并 `tlb_invalidate(pgdir, la)`。
  2. `page_remove` 用 `create=0` 取 PTE；仅当 `PTE_V` 时 `page_ref_dec`，
     减到 0 才 `free_page`；随后 `*ptep = 0` 并 `tlb_invalidate`。
  3. 引用计数与 PTE 状态必须同步；不得对无效 PTE 解引用。
- Guarantee：`check_pgdir()`、`check_boot_pgdir()`、`test_lab4_pmm_basic()` 全部通过；
  页表页与数据页均无泄漏（`nr_free_pages()` 收支平衡）。
- Constraints：不改函数签名；不新增会破坏“引用计数=映射数”这一不变量的捷径；
  不改 `basic_check`/`best_fit_check`（框架测试）。
```

### 1.2 迭代补充提示词：lab2 物理内存与 lab3 陷入处理的迁移

```markdown
**ROLE**
你是 ucore 内核迁移助手。目标工程是 Lab4，源工程是同一套代码的 Lab2/Lab3。

**TASK**
把 Lab2 的物理内存管理与 Lab3 的陷入处理迁入 Lab4，必须直接改真实源码：
1. `kern/mm/pmm.c::page_init()`：完成 DRAM 探测、Page 描述符数组、空闲区登记；
2. `kern/mm/default_pmm.c`：实现 Best-Fit 分配器并注册为 `default_pmm_manager`；
3. `kern/trap/trapentry.S`：补 `RESTORE_ALL` 与 `__alltraps` 的衔接；
4. `kern/trap/trap.c`：迁入 `interrupt_handler`/`exception_handler`，并适配 Lab4 的时钟语义。

**RELY（源工程与目标工程的差异清单，只给事实）**
1. Lab4 的 `memlayout.h` **没有** `PHYSICAL_MEMORY_END`；上界需由 `KERNTOP - va_pa_offset` 推导。
2. Lab4 的 `struct Page` 新增 `pra_page_link`、`pra_vaddr` 两个字段，描述符初始化必须处理；
   数组大小按 `sizeof(struct Page)` 计算，不要沿用旧尺寸。
3. Lab4 工程内**没有** `best_fit_pmm.h`；`pmm.c::init_pmm_manager()` 使用
   `default_pmm_manager` 这个名字。
4. Lab4 的 `default_pmm.c` 自带的是 `best_fit_check()`（最小适配块语义）：
   若迁入 First-Fit，`free_pages(p0+1,2); free_pages(p0+4,1); alloc_pages(1)`
   会返回 `p0+1` 而不是 `p0+4`，断言必失败。
5. Lab4 的 `SAVE_ALL` 从 `x1` 开始保存、不写槽 0；槽位 2 是旧 `sp`，32–35 是
   `sstatus/sepc/badvaddr/scause` 快照。恢复清单不能照抄 Lab3 的“恢复 x0”。
6. `kmalloc.c` 中 `free_pages(kva2page(kva), ...)` 的 `kva` 是 `unsigned long`，
   GCC 14+ 会把 `-Wint-conversion` 升级为错误。

**SPEC**
- `page_init`：校验 DTB 范围（`DRAM_BASE`、非零、无回绕、不超直接映射窗口）；
  `nbase = DRAM_BASE/PGSIZE`；描述符数组紧接内核 BSS 且页对齐；空闲区 = 
  `max(内核结束, 描述符数组结束)` 到 `mem_end`；无完整空闲页则 panic。
- `default_pmm`：`alloc` 取满足 `property >= n` 且 `property` 最小者，剩余块插回原位；
  `free` 按物理地址升序插入并与前后块合并。
- `trapentry.S`：先恢复 `sstatus/sepc`，再恢复通用寄存器（跳过 x0），**最后**恢复 `sp`；
  `__alltraps` 用 `mv a0, sp` 传 trapframe，`call trap` 后 `j __trapret`。
- `trap.c`：时钟中断改为 `clock_set_next_event(); ticks++; if (ticks%TICK_NUM==0) print_ticks();
  if (current) current->need_resched = 1;`，删除 Lab3 的“打印后关机”。
```

### 1.3 迭代补充提示词：兼容性修复（引导页表与非叶子 PTE）

```markdown
**ROLE**
你是 RISC-V Sv39 与 QEMU 行为专家。

**TASK**
修复两个“编译通过但启动即挂”的问题，直接改真实源码，并在注释中写明规范依据。

**RELY（可复现的日志与规范事实）**
1. 现象：OpenSBI 之后内核无输出，`qemu -d int` 显示
   `cause=0xc, epc=0x80200038, tval=0x80200038, desc=exec_page_fault`。
   事实：根页表只有 index 511（`0xffffffffc0000000 → 0x80000000`）一个 1GB 页；
   `csrw satp` 会结束当前翻译块，紧随其后的取指仍使用物理地址。
2. 现象：取指正常、`check_pgdir()` 通过后内核“重启”，日志
   `store_page_fault epc=strcpy tval=0x100`。
   事实：`get_pte()` 给非叶子项写了 `PTE_U | PTE_V`；Sv39 规定非叶子项的 D/A/U 必须为 0；
   QEMU ≥ 7.1 在页表遍历中执行
   `if (pte & (PTE_D | PTE_A | PTE_U | PTE_ATTR)) return TRANSLATE_FAIL;`
3. 现象：用 `-device loader,file=bin/ucore.img,addr=0x80200000` 启动时，
   OpenSBI 日志 `Domain0 Next Address : 0x0`，内核拿不到控制权。
   事实：QEMU ≥ 7 下该写法不设置 next_addr；`-kernel bin/ucore.img` 会按 virt 约定装入 0x80200000。

**SPEC**
- 引导页表：额外建立 index 2 的恒等映射 `0x80000000 → 0x80000000`（1GB 页，
  `(0x80000 << 10) | 0xcf`），使开页表后的物理 PC 仍可执行；开页表前的两条存储
  改用 `lla`（PC 相对），避免 PIE 工具链经 GOT 取到虚拟地址。
- `get_pte()`：两层非叶子项只置 `PTE_V`；`check_pgdir()` 中固化旧布局的
  `assert(boot_pgdir_va[0] & PTE_U)` 改为 `assert(boot_pgdir_va[0] & PTE_V)` 并注释原因。
- 启动参数：Makefile 的 `qemu/debug` 与 grade.sh 的 `qemuopts` 改用 `-kernel`，
  不改任何内核语义。
```

---

## 二、功能模块二（B）：进程创建及初始化

### 2.1 最终提示词

```markdown
# 功能模块二：进程创建及初始化

### 一、任务说明

请完成 Lab4 进程创建及初始化模块，修改 `kern/process/proc.c`，实现以下六个函数：

1. `alloc_proc()`
2. `proc_init()`
3. `kernel_thread()`
4. `do_fork()`
5. `copy_thread()`
6. `copy_mm()`

要求直接修改项目中的真实源代码，在标记的待完成位置补全代码，不要只给出示例代码。保证能够正确创建和初始化 `idleproc`、`initproc` 两个内核线程。

### 二、上下文信息

请先阅读 `proc.c`、`proc.h`，以及相关的 `pmm.h`、`trap.h`、`list.h` 等文件，了解现有结构体、宏定义和辅助函数。

重点关注：
- `proc_struct`：进程控制块及其成员变量。
- `context`、`trapframe`：线程上下文和中断帧。
- `proc_list`、`hash_list`：进程管理链表。
- `idleproc`、`initproc`、`current`：进程管理全局变量。
- `kmalloc()`、`kfree()`、`alloc_pages()`、`free_pages()`、`get_pid()`、`wakeup_proc()` 等现有辅助接口。

本实验创建的是内核线程，所有线程共享内核地址空间，`copy_mm()` 暂不需要实现真正的用户地址空间复制。

### 三、接口保证

必须实现上述六个函数，严格保持原有函数签名、返回类型和参数不变，不得随意修改已有结构体、全局变量及其他模块的公开接口。

辅助函数可以直接调用，但不得随意重复定义或引入不必要的新接口。保留原有实验注释和代码结构。

### 四、行为规范

1. `alloc_proc()`：分配进程控制块，并将进程状态、PID、内核栈、父进程、内存管理信息、上下文及链表节点等字段初始化为正确的初始值。
2. `proc_init()`：初始化进程管理链表，创建并初始化 `idleproc`，设置当前进程，并通过 `kernel_thread()` 创建首个内核线程 `initproc`。
3. `kernel_thread()`：构造新线程的初始中断帧，设置线程入口函数、参数及必要的处理器状态，并调用 `do_fork()` 完成创建。
4. `do_fork()`：依次完成进程控制块分配、内核栈分配、内存管理信息处理、线程上下文复制、PID 分配、链表登记及就绪状态设置；出现错误时正确释放已分配资源。
5. `copy_thread()`：在新线程的内核栈中设置中断帧，初始化线程首次运行所需的寄存器上下文，确保后续能够通过 `forkret` 正确进入线程入口。
6. `copy_mm()`：按照本实验内核线程共享内核地址空间的特点，正确处理内存管理信息，不实现本阶段不需要的用户地址空间复制。

请结合实际源码中的结构体定义、函数实现和调用关系确定具体代码，不要臆造接口或寄存器字段。完成后检查函数之间的调用关系、资源分配与释放逻辑，确保代码能够编译并支持后续线程调度。
```

### 2.2 补充约束（针对资源回收与发布顺序）

```markdown
在上述实现基础上补充三条硬约束：
1. `alloc_proc()` 必须先把整块 PCB 清零再设置关键字段，禁止依赖 `kmalloc` 返回的内存内容；
2. `do_fork()` 的“分配 pid + 入 hash_list + 入 proc_list + nr_process++ + wakeup_proc”
   必须放在同一个 `local_intr_save/restore` 临界区内整体完成，禁止出现“已入链表但未就绪”的中间态；
3. 任一步失败必须按逆序回收：`setup_kstack` 失败回收 PCB，`copy_mm` 失败回收内核栈，
   `alloc_proc` 失败直接返回 `-E_NO_MEM`；`nr_process >= MAX_PROCESS` 返回 `-E_NO_FREE_PROC`。
```

---

## 三、功能模块三（C）：进程调度与上下文切换

### 3.1 最终提示词

```markdown
**ROLE**
你是 RISC-V64（Sv39）ucore 内核的进程调度开发助手，熟悉 `proc_struct`/`context`/`trapframe`
的布局、`switch_to` 的 callee-saved 约定、`satp` 与 Sv39 页表的启用方式，以及
`local_intr_save/local_intr_restore` 的临界区语义。

**TASK**
在真实源码中完成 Lab4 功能模块三，保持所有函数签名不变：
1. `kern/schedule/sched.c`：实现 `schedule()`；
2. `kern/process/proc.c` 的 `//LAB4 function3` 处：实现 `proc_run()` 与 `cpu_idle()`；
3. `kern/process/switch.S`：实现 `switch_to(struct context *from, struct context *to)`。
不要复制一份示例实现到新文件，不要修改 `tools/test_lab4.c` 的断言，也不要改
`kernel_thread`/`do_fork`/`copy_thread` 的既有语义（它们由模块二负责）。

**RELY（只给事实，不给结论）**
1. `struct context` 的字段顺序为 `ra, sp, s0, s1, ..., s11`，每个字段 8 字节，
   总大小 112 字节；`switch_to` 按 psABI 接收 `a0=from`、`a1=to`。
2. `copy_thread()` 已把新线程的 `context.ra` 设为 `forkret`、`context.sp` 设为
   内核栈顶的 trapframe；`forkret` 调用 `forkrets(current->tf)`，后者
   `move sp, a0; j __trapret`，最终 `sret` 进入 `kernel_thread_entry`
   （`move a0, s1; jalr s0`）。
3. `proc_list` 是双向循环链表，`do_fork` 用 `list_add(&proc_list, &proc->list_link)`
   头插；`idleproc` 常驻 `PROC_RUNNABLE`，`pid=0`，`kstack=bootstack`。
4. 所有内核线程的 `pgdir` 都是 `boot_pgdir_pa`；`pmm.c::enable_paging()` 的写法是
   `write_csr(satp, 0x8000000000000000 | (boot_pgdir_pa >> RISCV_PGSHIFT))`。
5. `trap.c` 的时钟中断已经 `ticks++`、每 `TICK_NUM` 打印，并置
   `current->need_resched = 1`；`sync.h` 提供 `local_intr_save/restore`。
6. 评分用 `test_lab4_schedule()` 会创建两个线程，各执行 3 次
   `need_resched=1; schedule()`，随后无限循环让出 CPU；测试方在 `init_main` 入口
   连续调用 8 次 `schedule()`，要求两个线程都运行过，并且 `initproc` 能打印
   `this initproc, pid = 1` 与两行 `To U: ...`。

**SPEC**
- Precondition：`proc_init()` 已完成，`current != NULL`，`proc_list` 已初始化。
- Required：
  1. `schedule()` 在关中断临界区内清除 `current->need_resched`，从当前线程的
     后继开始环形扫描 `proc_list`，选第一个 `PROC_RUNNABLE` 的线程；
     扫描失败退回 `idleproc`；被选中线程 `runs++`；仅当与 `current` 不同才调用
     `proc_run()`。
  2. `proc_run()` 在关中断临界区内更新 `current`；仅当 `next->pgdir != prev->pgdir`
     时写 `satp`；然后 `switch_to(&prev->context, &next->context)`。
  3. `switch_to()` 保存/恢复 `ra, sp, s0-s11` 共 14 个槽位，`ret` 返回。
  4. `cpu_idle()` 无限循环，`current->need_resched` 为真时调用 `schedule()`。
- Guarantee：`make` 无错误；`make qemu` 能打印 `this initproc, pid = 1` 及两行
  `To U: ...`；`make grade` 的 `check Schedule` 为 OK。
- Constraints：不改函数签名；不引入会破坏 `proc_list` 的额外全局链表；临界区中
  不得睡眠/阻塞；不得用“每次从链表头扫描”的简化实现（会饿死 `initproc`）；
  `switch_to` 的偏移必须与 `struct context` 逐字段核对。
```

### 3.2 第一次迭代补充：把“轮转公平”写成可检查的约束

```markdown
上一版实现每次都从 `proc_list` 头部开始找可运行线程，在本实验的链表插入顺序
（`list_add` 头插）下，链表头恰是最新创建的线程，`initproc` 会被长期饿死，
导致 `check Schedule` 要求的三行 `initproc` 输出不出现。

请在 SPEC 中明确：
1. 扫描起点必须是 `current` 自己的 `list_link` 的后继（`current == idleproc` 时从
   `&proc_list` 开始），环形扫描一圈后若无可运行线程才退回 `idleproc`；
2. 扫描过程中必须跳过 `PROC_SLEEPING`、`PROC_ZOMBIE`、`PROC_UNINIT`；
3. `next->runs++` 统计选中次数，`runs` 只在调度器里改；
4. 若 `next == current`（只剩自己在跑），也必须把 `need_resched` 清零后返回，
   避免 `cpu_idle` 反复空转调用 `schedule()`。
```

### 3.3 第二次迭代补充：`satp` 与 `switch_to` 的精确约束

```markdown
请在实现中落实两条精确约束：
1. `proc_run()` 不要无条件写 `satp`：本实验所有内核线程 `pgdir == boot_pgdir_pa`，
   无条件写会刷 TLB；仅当 `next->pgdir != prev->pgdir` 时写，格式为
   `0x8000000000000000 | (pgdir >> 12)`（Sv39，MODE=8），与 `pmm.c::enable_paging()` 一致；
   同时说明“该分支在 lab4 恒不执行，待 lab5 用户进程才生效”。
2. `switch_to` 必须与 `struct context` 逐字段对齐：`ra@0, sp@8, s0@16, s1@24, s2@32,
   s3@40, s4@48, s5@56, s6@64, s7@72, s8@80, s9@88, s10@96, s11@104`；
   只保存 callee-saved 寄存器（`t0-t6/a0-a7` 由调用者保存），最后 `ret`；
   在注释里写清 `ra` 的双重语义：首次运行指向 `forkret`，再次运行指向上次
   `switch_to` 的返回点。
```

### 3.4 第三次迭代补充：环境适配（与业务代码解耦）

```markdown
以下问题均属构建/评分环境差异，禁止通过修改内核语义或测试断言来“绕过”，
只能在 Makefile 与 grade.sh 中做兼容：
1. `riscv64-linux-gnu-gcc` 默认 `-mabi=lp64d`，内核未开 FPU，`memset` 中的
   `fld/fsd` 会触发 illegal instruction → 检测到 linux-gnu 工具链时追加
   `-march=rv64imac_zicsr_zifencei -mabi=lp64`；
2. GCC 14+ 把 `-Wincompatible-pointer-types` 升级为错误，而官方测试用
   `void(*)(void*)` 调用 `kernel_thread(int(*)(void*))` → 加
   `-Wno-error=incompatible-pointer-types`（仅降级为告警，不改测试、不改签名）；
3. QEMU ≥ 7 下 `-device loader,file=...,addr=...` 不设置 OpenSBI 的 next_addr
   → `qemu/debug` 与 `qemuopts` 改用 `-kernel bin/ucore.img`；
4. 评分脚本依赖 RISC-V 版 gdb 在 `readline` 设断点停机，本机无该 gdb
   → 检测不到时改为“正常运行 4 秒后终止 QEMU”，所有断言保持不变。
```
