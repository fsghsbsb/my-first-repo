#include <unistd.h>
#include <proc.h>
#include <syscall.h>
#include <trap.h>
#include <stdio.h>
#include <pmm.h>
#include <vmm.h>
#include <assert.h>
#include <error.h>
#include <sync.h>

static int sys_exit(uint64_t arg[]);
static int sys_fork(uint64_t arg[]);
static int sys_wait(uint64_t arg[]);
static int sys_exec(uint64_t arg[]);
static int sys_yield(uint64_t arg[]);
static int sys_kill(uint64_t arg[]);
static int sys_getpid(uint64_t arg[]);
static int sys_putc(uint64_t arg[]);
static int sys_pgdir(uint64_t arg[]);
static int sys_write(uint64_t arg[]);

static int (*syscalls[])(uint64_t arg[]) = {
    [SYS_exit]              sys_exit,
    [SYS_fork]              sys_fork,
    [SYS_wait]              sys_wait,
    [SYS_exec]              sys_exec,
    [SYS_yield]             sys_yield,
    [SYS_kill]              sys_kill,
    [SYS_getpid]            sys_getpid,
    [SYS_putc]              sys_putc,
    [SYS_pgdir]             sys_pgdir,
    [SYS_write]             sys_write,
};

#define NUM_SYSCALLS        ((sizeof(syscalls)) / (sizeof(syscalls[0])))

static int
sys_exit(uint64_t arg[])
{
    return do_exit((int)arg[0]);
}

static int
sys_fork(uint64_t arg[])
{
    struct trapframe *tf = current->tf;
    return do_fork(0, tf->gpr.sp, tf);
}

static int
sys_wait(uint64_t arg[])
{
    return do_wait((int)arg[0], (int *)arg[1]);
}

static int
sys_exec(uint64_t arg[])
{
    const char *name = (const char *)arg[0];
    size_t len = (size_t)arg[1];
    unsigned char *binary = (unsigned char *)arg[2];
    size_t size = (size_t)arg[3];
    return do_execve(name, len, binary, size);
}

static int
sys_yield(uint64_t arg[])
{
    return do_yield();
}

static int
sys_kill(uint64_t arg[])
{
    return do_kill((int)arg[0]);
}

static int
sys_getpid(uint64_t arg[])
{
    return current->pid;
}

static int
sys_putc(uint64_t arg[])
{
    cputchar((int)arg[0]);
    return 0;
}

static int
sys_pgdir(uint64_t arg[])
{
    cprintf("page dir: %p\n", (void *)current->pgdir);
    return 0;
}

static int
sys_write(uint64_t arg[])
{
    uintptr_t addr = (uintptr_t)arg[0];
    size_t len = (size_t)arg[1];
    const size_t total = len;
    char buffer[256];

    if (len > 0x7fffffffU || len > (uintptr_t)-1 - addr)
    {
        return -E_INVAL;
    }

    while (len != 0)
    {
        size_t count = len < sizeof(buffer) ? len : sizeof(buffer);
        if (!copy_from_user(current->mm, buffer, (const void *)addr, count, 0))
        {
            return -E_INVAL;
        }

        bool intr_flag;
        local_intr_save(intr_flag);
        for (size_t i = 0; i < count; i++)
        {
            cputchar(buffer[i]);
        }
        local_intr_restore(intr_flag);

        addr += count;
        len -= count;
    }
    return (int)total;
}

void
syscall(void)
{
    struct trapframe *tf = current->tf;
    uint64_t arg[5];
    int num = (int)tf->gpr.a0;

    arg[0] = tf->gpr.a1;
    arg[1] = tf->gpr.a2;
    arg[2] = tf->gpr.a3;
    arg[3] = tf->gpr.a4;
    arg[4] = tf->gpr.a5;

    if (num >= 0 && num < NUM_SYSCALLS && syscalls[num] != NULL)
    {
        tf->gpr.a0 = syscalls[num](arg);
    }
    else
    {
        tf->gpr.a0 = -E_INVAL;
    }
}
