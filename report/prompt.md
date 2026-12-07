# Lab5 实验提示词汇总

本文件汇总 Lab5 三个功能模块及分支任务使用的提示词，供实验复现和报告说明使用。

## 一、功能模块一：系统调用与异常返回（C）

```markdown
完成 ucore RISC-V Lab5 的用户态系统调用与异常返回。
修改 kern/syscall/syscall.c、kern/trap/trap.c 和 kern/trap/trapentry.S。

RELY：
用户态用 a0 保存系统调用号，a1-a5 保存参数，执行 ecall。
trapframe 保存 gpr、status、epc、tval 和 cause。
syscalls[] 是系统调用号到处理函数的分发表。

SPEC：
1. 实现所有已注册系统调用的内核处理函数。
2. 未知系统调用返回 -E_INVAL。
3. CAUSE_USER_ECALL 调用 syscall() 并把 sepc 加 4。
4. SAVE_ALL 保存异常现场，RESTORE_ALL 恢复现场并执行 sret。
5. 保留非法指令和断点异常处理。
6. 不修改其他功能模块。
```

## 二、功能模块二：创建加载第一个用户进程（A）

```markdown
完成 ucore RISC-V Lab5 功能模块二。
修改 kern/process/proc.c 中标有 lab5 function2 的位置。
实现 alloc_proc、kernel_thread、init_main、user_main、kernel_execve、
do_execve、load_icode 和 do_wait。

RELY：
依赖 proc_struct、mm_struct、VMA、trapframe、ELF 头和程序头结构，
以及 do_fork、mm_create、setup_pgdir、mm_map、pgdir_alloc_page、
exit_mmap、put_pgdir、mm_destroy、schedule 和 forkrets。

SPEC：
1. 创建第一个用户进程并装载嵌入内核的 ELF。
2. 建立独立地址空间、页表、用户栈和用户态 trapframe。
3. 通过 forkrets 和 sret 首次进入 U 态。
4. do_wait 支持按 PID 或等待任意子进程，并回收退出码、内核栈和 PCB。
5. 装载失败时保守回收地址空间与物理页。
```

## 三、功能模块三：用户进程复制（B）

```markdown
完成 Lab5 用户进程复制。
修改 copy_mm、do_fork、dup_mmap 和 copy_range。

RELY：
mm_struct 包含 mmap_list、pgdir、map_count 和 mm_count。
setup_pgdir 会复制内核页表映射。
get_pte、page_insert、mm_map 等接口具有现有语义。

SPEC：
1. 内核线程沿用内核地址空间。
2. CLONE_VM 共享 mm 并增加引用计数。
3. 普通 fork 创建新 mm、复制 VMA 和逐页复制物理页。
4. copy_range 不直接写 PTE，使用 page_insert 建立映射。
5. do_fork 按 alloc、kstack、地址空间、现场、发布、唤醒的顺序实现。
6. 所有失败路径按逆序回收资源。
```

## 四、功能模块四：进程退出、让出和终止（B）

```markdown
完成 Lab5 进程退出、让出 CPU 和终止进程。
修改 proc.c 中的 do_exit、do_yield 和 do_kill。

SPEC：
1. do_exit 先切回内核页表，再回收最后使用者的地址空间。
2. 设置 PROC_ZOMBIE 和退出码，唤醒等待父进程，并过继子进程。
3. do_yield 只设置 need_resched。
4. do_kill 检查 PID 和特殊进程，只设置 PF_EXITING，不直接杀进程。
5. 实际退出在用户态 trap 返回前统一处理。
```

## 五、分支任务：GDB 调试（C）

```markdown
使用双重 GDB 跟踪系统调用和异常返回。

1. 在 __alltraps、trap、exception_handler、syscall 设置断点，观察 ecall。
2. 观察 sepc、scause、sstatus、sp 和 trapframe。
3. 在 __trapret 和 forkrets 设置断点，单步执行 RESTORE_ALL。
4. 观察 sstatus.SPP、sepc、a0 和用户栈恢复过程。
5. 执行 sret 后确认下一条执行地址和特权级切换。
```
