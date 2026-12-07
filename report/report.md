# 操作系统实验报告

## 实验基本信息

| 项目 | 内容 |
|------|------|
| 实验名称 | Lab 5: 用户程序 |
| 小组成员 | 2311958-王健烨、2313107-程晓耘、2312681-仇晨宇 |
| 完成日期 | 2026-12-07 |

## 小组分工

| 成员 | 负责模块 | 具体工作 |
|------|----------|----------|
| 2311958-王健烨（A） | 功能模块二 | 创建并加载第一个用户进程；实现 ELF 装载、地址空间建立、用户栈初始化、首次进入用户态及等待子进程回收 |
| 2312681-仇晨宇（B） | 功能模块三、功能模块四 | 实现用户进程复制、虚拟内存与物理页复制，以及进程退出、主动让出 CPU 和终止进程 |
| 2313107-程晓耘（C） | 功能模块一、分支任务、实验报告及提交 | 实现用户态系统调用及异常返回；负责双重 GDB 调试，跟踪 `ecall` 和 `sret`；汇总实验报告并上传 GitHub |

---

## 一、实验目的

Lab 5 在 Lab 4 的内核线程机制基础上建立最小用户进程系统。实验围绕以下四条主线展开：

1. 用户态如何通过 `ecall` 获得内核服务，以及内核如何通过 `sret` 回到用户态。
2. 第一个用户进程如何装载 ELF、建立地址空间、初始化用户栈并首次进入 U 态。
3. `fork` 如何复制进程控制块、地址空间、VMA 和物理页。
4. 进程如何退出、让出 CPU、被终止，以及退出后的资源如何被父进程回收。

## 二、实验整体逻辑

整体执行链为：

```text
proc_init
-> idleproc / initproc
-> init_main
-> kernel_thread(user_main)
-> kernel_execve
-> do_execve
-> load_icode
-> forkrets
-> sret
-> 用户态执行
-> ecall
-> __alltraps
-> exception_handler
-> syscall
-> do_* 内核函数
-> RESTORE_ALL
-> sret
```

系统调用通道是地基，随后第一个用户进程完成装载，进一步实现 `fork`、退出和资源回收。

## 三、功能模块一：系统调用与异常返回（C）

### 3.1 用户态调用

用户库把系统调用号放入 `a0`，参数依次放入 `a1` 到 `a5`，执行 `ecall`。执行约定如下：

- `a0`：系统调用号，内核处理后保存返回值。
- `a1` 至 `a5`：最多五个系统调用参数。
- `ecall`：从 U 态进入 S 态异常处理。
- `sret`：从 S 态异常处理返回 U 态或原特权级。

### 3.2 trapframe 保存与恢复

`__alltraps` 的 `SAVE_ALL` 保存通用寄存器和 `sstatus`、`sepc`、`stval`、`scause`。`trap()` 接收指向 trapframe 的栈指针，完成异常分发。

系统调用处理时：

1. 从 trapframe 的 `a0` 取得系统调用号。
2. 从 `a1` 到 `a5` 取得参数。
3. 查找并调用 `syscalls[]` 中的处理函数。
4. 将返回值写回 `trapframe->gpr.a0`。
5. 将 `sepc` 加 4，跳过 `ecall` 指令。
6. `RESTORE_ALL` 恢复现场；返回 U 态时将 `sscratch` 设置为进程内核栈顶，返回 S 态时清零，然后执行 `sret`。

支持的系统调用包括 `exit`、`fork`、`wait`、`exec`、`yield`、`kill`、`getpid`、`putc`、`pgdir` 和 `write`。用户态格式化输出通过 `write` 分块提交，内核先验证并复制用户缓冲区，再在关闭本地中断的短临界区内输出每一块，避免多进程逐字符输出交错。

### 3.3 异常分发

`exception_handler()` 增加 `CAUSE_USER_ECALL` 分支。识别到用户态 `ecall` 后调用 `syscall()`，并修正 `sepc`。非法系统调用号返回 `-E_INVAL`。

## 四、功能模块二：创建并加载第一个用户进程（A）

### 4.1 PCB 与内核线程

`alloc_proc()` 分配并清零进程控制块，设置初始状态 `PROC_UNINIT`、PID 为 `-1`，初始化进程链表和哈希链表节点，并沿用内核页表。

`kernel_thread()` 构造内核线程的 trapframe：

- `s0` 保存线程函数。
- `s1` 保存参数。
- `epc` 指向 `kernel_thread_entry`。
- `status` 保持 S 态首次调度所需特权状态。
- 调用 `do_fork(CLONE_VM, 0, tf)` 创建内核线程。

### 4.2 用户进程装载

`init_main()` 创建 `user_main` 内核线程，并通过 `do_wait()` 等待和回收退出的用户进程。

`user_main()` 从内核镜像中取得用户程序符号，调用 `kernel_execve()`。`kernel_execve()` 保存异常现场并调用 `do_execve()`。

`do_execve()`：

1. 检查进程名、二进制地址和长度。
2. 保存或复制源映像，防止释放旧地址空间时破坏待装载内容。
3. 切回内核页表并释放旧地址空间。
4. 调用 `load_icode()` 装载新 ELF。
5. 更新进程名称。

### 4.3 ELF 与用户栈

`load_icode()`：

1. 检查 ELF 魔数、ELF 类型、程序头偏移和程序头数量。
2. 创建 `mm_struct` 和页目录。
3. 为 `PT_LOAD` 段建立 VMA。
4. 按段权限建立可读、可写、可执行页。
5. 从文件映像复制代码和数据，清零 BSS。
6. 建立用户栈 VMA，并预分配栈页。
7. 设置入口 `epc`、栈指针 `sp` 和不带 `SPP` 的 U 态返回状态。
8. 切换到用户页目录并执行异常返回。

`do_wait()` 支持等待指定子进程或任意子进程，检查退出码指针可写性，睡眠等待子进程变为 `PROC_ZOMBIE`，复制退出码并回收内核栈与 PCB。

## 五、功能模块三：用户进程复制（B）

### 5.1 地址空间复制

`copy_mm()` 分三种情况：

- 内核线程没有 `mm`，沿用内核页表。
- `CLONE_VM` 线程共享父进程的 `mm`，只增加引用计数。
- 普通 `fork` 创建新 `mm` 和独立页目录。

普通 `fork` 调用 `dup_mmap()`，先复制每个 VMA 的地址区间，再复制对应物理页内容。

### 5.2 页表与物理页复制

`dup_mmap()` 为子进程建立与父进程相同的 VMA，并对每个区间调用 `copy_range()`。

`copy_range()`：

1. 按页遍历地址区间。
2. 父页表项有效时，在子页表中分配新物理页。
3. 使用 `memcpy()` 复制整页内容。
4. 使用 `page_insert()` 建立映射并维护页引用计数与 TLB。

父进程和子进程在 `fork` 后拥有独立物理页，修改不会互相影响。

### 5.3 do_fork

`do_fork()` 的流程为：

```text
alloc_proc
-> setup_kstack
-> copy_mm
-> copy_thread
-> 分配 PID
-> 加入 hash list 和进程链表
-> 设置父子关系
-> wakeup_proc
```

子进程的 `a0` 被设置为 0，从而实现与父进程一致的 `fork` 返回语义。

## 六、功能模块四：进程退出、让出和终止（B）

### 6.1 do_exit

`do_exit()` 先切回内核页表，再减少地址空间引用计数。只有最后一个使用者才释放所有 VMA 映射、页目录、页表和物理页。

随后进程进入 `PROC_ZOMBIE`，保存退出码，唤醒正在等待子进程的父进程，并把尚存的子进程过继给 `initproc`。

内核栈和 PCB 不在 `do_exit()` 中释放，由父进程的 `do_wait()` 回收。

### 6.2 do_yield 与 do_kill

`do_yield()`只设置 `need_resched`，不直接调用调度器。

`do_kill()`只设置 `PF_EXITING`：

- 找不到进程或目标为 `idleproc`、`initproc` 时返回 `-E_INVAL`。
- 已经正在退出时返回 `-E_KILLED`。
- 如果目标正在等待子进程，则唤醒它。
- 真正的退出在从异常返回用户态时统一处理。

## 七、分支任务：双重 GDB 调试（C）

已在 WSL 中使用 QEMU 8.2.2 和 `gdb-multiarch` 15.1 实测。为确保 GDB 加载的 ELF 与 QEMU 启动的原始镜像一致，先构建 `hello`，再显式生成 `bin/ucore.img`：

```bash
export GCCPREFIX=riscv64-linux-gnu-
make build-hello
riscv64-linux-gnu-objcopy bin/kernel --strip-all -O binary bin/ucore.img
qemu-system-riscv64 -machine virt -display none -bios default \
  -kernel bin/ucore.img -serial file:/tmp/lab5-gdb-final.log \
  -monitor none -S -gdb tcp::1234
```

另开终端运行 `gdb-multiarch -q bin/kernel`，连接 QEMU 并依次在 `kern_init`、`exception_handler`、`syscall`、`__trapret` 设置断点：

```gdb
target remote :1234
b kern_init
b exception_handler
b syscall
b __trapret
continue
```

在每个断点处用 `continue` 前进到下一个断点；在 `exception_handler` 处检查 `tf->cause`、`tf->epc`、`tf->gpr.a0`、`tf->gpr.a1`，在 `__trapret` 处检查现场并单步执行 `sret`。关键观测值如下：

### 7.1 跟踪 ecall：用户态进入内核态

- `exception_handler` 命中 `scause = 0x8`，表示来自 U 态的 `ecall`。
- trapframe 中 `sepc = 0x8000a0`、`a0 = 0x1e`（`SYS_putc`）、`a1 = 0x48`（字符 `H`）。
- trapframe 地址与 `current->tf` 均为 `0xffffffffc049dee0`，确认异常现场位于进程内核栈且系统调用读取的是当前现场。
- 系统调用分发结束后，返回现场中的 `a0` 为 `0`，`sepc` 前进到 `0x8000a4`。

### 7.2 跟踪 sret：内核态返回用户态

- `__trapret` 的 `sret` 位于 `0xffffffffc0200e56`。
- 返回现场的 `sstatus = 0x8000000200046020`，其中 `SPP` 位为 0，表示 `sret` 将返回 U 态；`sepc = 0x8000a4`。
- 在 `sret` 前对 `0x8000a4` 设置临时断点，单步执行 `sret` 后 GDB 停在 `pc = 0x8000a4`，确认回到触发 `ecall` 后的用户态下一条指令。

实测定位到三项集成问题并已修复：启动代码在启用 Sv39 前访问高虚拟地址且缺少过渡恒等映射；异常返回没有为 U 态恢复 `sscratch`，导致 trapframe 落在用户栈、`current->tf` 与实际现场不一致；进程退出时用户页表中间层未释放。修复后 GDB 观测到 `current->tf` 与现场地址一致，`do_exit()` 也会在解除映射后释放页表页。

## 八、测试与验证

### 8.1 编译及 QEMU 验证

在 WSL 中执行 `make build-hello` 并生成 `bin/ucore.img`。内核启动时以下检查均通过：

```text
check_alloc_page() succeeded!
check_pgdir() succeeded!
check_boot_pgdir() succeeded!
check_vma_struct() succeeded!
check_vmm() succeeded.
```

用户程序和退出回收的串口输出：

```text
kernel_execve: pid = 2, name = "hello".
Hello world!!.
I am process 2.
hello pass.
all user-mode processes have quit.
init check memory pass.
```

本轮确认 `hello` 能通过系统调用输出、正常退出并由父进程回收，空闲页及内核分配器的内存检查通过。`make grade GDB=gdb-multiarch` 运行完整评分套件；运行前需确保没有其他 QEMU 调试进程占用 1234 端口。评分脚本及 `make qemu`、`make debug` 通过 `-kernel` 启动镜像，避免 OpenSBI 的 `Next Address` 为 0。评分脚本在 `init check memory pass.` 出现后停止空闲 QEMU，同时保留 90 秒 CPU 时间上限作为异常退出保护。`divzero` 测试用 RISC-V `divw` 指令显式检查硬件除零结果，避免 C 语言除零未定义行为被编译器优化。

最终执行 `make grade GDB=gdb-multiarch`，13 项评分测试全部通过，结果为 `Total Score: 130/130`。其中 `badsegment`、`divzero`、`softint`、`faultread`、`faultreadkernel`、`hello`、`testbss`、`pgdir`、`yield`、`badarg`、`exit`、`spin` 和 `forktest` 均通过；测试用例报告的运行时间约为 2 秒。构建过程中仍有 `user/testbss.c` 对数组边界外地址写入的预期警告，该代码用于测试越界访问。

## 九、知识点总结

### 9.1 与 OS 原理对应的重要知识点

1. **特权级保护**：RISC-V S/U 模态限制用户态直接访问内核资源。
2. **系统调用机制**：`ecall`、系统调用号、参数寄存器、trapframe 和 `sret` 构成受控的用户内核接口。
3. **进程控制块**：保存进程状态、PID、页表、地址空间、上下文、退出码和进程关系。
4. **用户程序装载**：解析 ELF、建立 VMA、分配物理页、初始化栈和设置执行入口。
5. **地址空间隔离**：每个普通子进程建立独立页目录和物理页副本。
6. **进程生命周期**：`fork` 创建、`exit` 终止、`wait` 回收，形成完整闭环。
7. **调度与让出**：`need_resched` 与调度器配合实现主动让出和终止处理。
8. **上下文切换**：保存和恢复寄存器、栈指针、页表与异常返回地址。

### 9.2 本实验没有完全对应的知识点

- 写时复制及按需分配
- 进程间通信
- 信号机制
- 文件系统加载用户程序
- 完整进程优先级调度
- 请求分页和页面置换
- 高级同步与互斥机制

## 十、AI 协作经验

本次实验中，AI 最适合承担骨架阅读、提示词生成、失败原因定位和代码整合工作；不能直接替代对原理、接口约束和测试结果的核验。

有效提示词必须明确角色、任务、源码依赖和行为规格，并限制修改范围。开发完成后还需通过编译、评分脚本、QEMU 和 GDB 验证，不能仅依据代码“看起来正确”判断功能完成。
