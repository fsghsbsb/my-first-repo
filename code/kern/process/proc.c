#include <proc.h>
#include <kmalloc.h>
#include <string.h>
#include <sync.h>
#include <pmm.h>
#include <error.h>
#include <sched.h>
#include <elf.h>
#include <vmm.h>
#include <trap.h>
#include <stdio.h>
#include <stdlib.h>
#include <assert.h>
#include <unistd.h>

/* ------------- process/thread mechanism design&implementation -------------
(an simplified Linux process/thread mechanism )
introduction:
  ucore implements a simple process/thread mechanism. process contains the independent memory sapce, at least one threads
for execution, the kernel data(for management), processor state (for context switch), files(in lab6), etc. ucore needs to
manage all these details efficiently. In ucore, a thread is just a special kind of process(share process's memory).
------------------------------
process state       :     meaning               -- reason
    PROC_UNINIT     :   uninitialized           -- alloc_proc
    PROC_SLEEPING   :   sleeping                -- try_free_pages, do_wait, do_sleep
    PROC_RUNNABLE   :   runnable(maybe running) -- proc_init, wakeup_proc,
    PROC_ZOMBIE     :   almost dead             -- do_exit

-----------------------------
process state changing:

  alloc_proc                                 RUNNING
      +                                   +--<----<--+
      +                                   + proc_run +
      V                                   +-->---->--+
PROC_UNINIT -- proc_init/wakeup_proc --> PROC_RUNNABLE -- try_free_pages/do_wait/do_sleep --> PROC_SLEEPING --
                                           A      +                                                           +
                                           |      +--- do_exit --> PROC_ZOMBIE                                +
                                           +                                                                  +
                                           -----------------------wakeup_proc----------------------------------
-----------------------------
process relations
parent:           proc->parent  (proc is children)
children:         proc->cptr    (proc is parent)
older sibling:    proc->optr    (proc is younger sibling)
younger sibling:  proc->yptr    (proc is older sibling)
-----------------------------
related syscall for process:
SYS_exit        : process exit,                           -->do_exit
SYS_fork        : create child process, dup mm            -->do_fork-->wakeup_proc
SYS_wait        : wait process                            -->do_wait
SYS_exec        : after fork, process execute a program   -->load a program and refresh the mm
SYS_clone       : create child thread                     -->do_fork-->wakeup_proc
SYS_yield       : process flag itself need resecheduling, -- proc->need_sched=1, then scheduler will rescheule this process
SYS_sleep       : process sleep                           -->do_sleep
SYS_kill        : kill process                            -->do_kill-->proc->flags |= PF_EXITING
                                                                 -->wakeup_proc-->do_wait-->do_exit
SYS_getpid      : get the process's pid

*/

// the process set's list
list_entry_t proc_list;

#define HASH_SHIFT 10
#define HASH_LIST_SIZE (1 << HASH_SHIFT)
#define pid_hashfn(x) (hash32(x, HASH_SHIFT))

// has list for process set based on pid
static list_entry_t hash_list[HASH_LIST_SIZE];

// idle proc
struct proc_struct *idleproc = NULL;
// init proc
struct proc_struct *initproc = NULL;
// current proc
struct proc_struct *current = NULL;

static int nr_process = 0;

void kernel_thread_entry(void);
void forkrets(struct trapframe *tf);
void switch_to(struct context *from, struct context *to);
static int init_main(void *arg);

//lab4 请补充你在lab4中的代码

//lab5 function2 2311958 update alloc_proc
static struct proc_struct *
alloc_proc(void)
{
    struct proc_struct *proc = kmalloc(sizeof(*proc));
    if (proc != NULL)
    {
        memset(proc, 0, sizeof(*proc));
        proc->state = PROC_UNINIT;
        proc->pid = -1;
        proc->pgdir = boot_pgdir_pa;
        list_init(&proc->list_link);
        list_init(&proc->hash_link);
    }
    return proc;
}

// set_proc_name - set the name of proc
char *
set_proc_name(struct proc_struct *proc, const char *name)
{
    memset(proc->name, 0, sizeof(proc->name));
    return memcpy(proc->name, name, PROC_NAME_LEN);
}

// get_proc_name - get the name of proc
char *
get_proc_name(struct proc_struct *proc)
{
    static char name[PROC_NAME_LEN + 1];
    memset(name, 0, sizeof(name));
    return memcpy(name, proc->name, PROC_NAME_LEN);
}

// set_links - set the relation links of process
static void
set_links(struct proc_struct *proc)
{
    list_add(&proc_list, &(proc->list_link));
    proc->yptr = NULL;
    if ((proc->optr = proc->parent->cptr) != NULL)
    {
        proc->optr->yptr = proc;
    }
    proc->parent->cptr = proc;
    nr_process++;
}

// remove_links - clean the relation links of process
static void
remove_links(struct proc_struct *proc)
{
    list_del(&(proc->list_link));
    if (proc->optr != NULL)
    {
        proc->optr->yptr = proc->yptr;
    }
    if (proc->yptr != NULL)
    {
        proc->yptr->optr = proc->optr;
    }
    else
    {
        proc->parent->cptr = proc->optr;
    }
    nr_process--;
}

// get_pid - alloc a unique pid for process
static int
get_pid(void)
{
    static_assert(MAX_PID > MAX_PROCESS);
    struct proc_struct *proc;
    list_entry_t *list = &proc_list, *le;
    static int next_safe = MAX_PID, last_pid = MAX_PID;
    if (++last_pid >= MAX_PID)
    {
        last_pid = 1;
        goto inside;
    }
    if (last_pid >= next_safe)
    {
    inside:
        next_safe = MAX_PID;
    repeat:
        le = list;
        while ((le = list_next(le)) != list)
        {
            proc = le2proc(le, list_link);
            if (proc->pid == last_pid)
            {
                if (++last_pid >= next_safe)
                {
                    if (last_pid >= MAX_PID)
                    {
                        last_pid = 1;
                    }
                    next_safe = MAX_PID;
                    goto repeat;
                }
            }
            else if (proc->pid > last_pid && next_safe > proc->pid)
            {
                next_safe = proc->pid;
            }
        }
    }
    return last_pid;
}






// forkret -- the first kernel entry point of a new thread/process
// NOTE: the addr of forkret is setted in copy_thread function
//       after switch_to, the current proc will execute here.
static void
forkret(void)
{
    forkrets(current->tf);
}

// hash_proc - add proc into proc hash_list
static void
hash_proc(struct proc_struct *proc)
{
    list_add(hash_list + pid_hashfn(proc->pid), &(proc->hash_link));
}

// unhash_proc - delete proc from proc hash_list
static void
unhash_proc(struct proc_struct *proc)
{
    list_del(&(proc->hash_link));
}

// find_proc - find proc frome proc hash_list according to pid
struct proc_struct *
find_proc(int pid)
{
    if (0 < pid && pid < MAX_PID)
    {
        list_entry_t *list = hash_list + pid_hashfn(pid), *le = list;
        while ((le = list_next(le)) != list)
        {
            struct proc_struct *proc = le2proc(le, hash_link);
            if (proc->pid == pid)
            {
                return proc;
            }
        }
    }
    return NULL;
}

//lab5 function2 2311958 update kernel_thread
int
kernel_thread(int (*fn)(void *), void *arg, uint32_t clone_flags)
{
    struct trapframe tf;
    memset(&tf, 0, sizeof(tf));
    tf.gpr.s0 = (uintptr_t)fn;
    tf.gpr.s1 = (uintptr_t)arg;
    tf.epc = (uintptr_t)kernel_thread_entry;
    tf.status = (read_csr(sstatus) & ~SSTATUS_SIE) | SSTATUS_SPP | SSTATUS_SPIE;
    return do_fork(clone_flags | CLONE_VM, 0, &tf);
}

// setup_kstack - alloc pages with size KSTACKPAGE as process kernel stack
static int
setup_kstack(struct proc_struct *proc)
{
    struct Page *page = alloc_pages(KSTACKPAGE);
    if (page != NULL)
    {
        proc->kstack = (uintptr_t)page2kva(page);
        return 0;
    }
    return -E_NO_MEM;
}

// put_kstack - free the memory space of process kernel stack
static void
put_kstack(struct proc_struct *proc)
{
    free_pages(kva2page((void *)(proc->kstack)), KSTACKPAGE);
}

// setup_pgdir - alloc one page as PDT
static int
setup_pgdir(struct mm_struct *mm)
{
    struct Page *page;
    if ((page = alloc_page()) == NULL)
    {
        return -E_NO_MEM;
    }
    pde_t *pgdir = page2kva(page);
    memcpy(pgdir, boot_pgdir_va, PGSIZE);

    mm->pgdir = pgdir;
    return 0;
}

// put_pgdir - free the memory space of PDT
static void
put_pgdir(struct mm_struct *mm)
{
    free_page(kva2page(mm->pgdir));
}

static void
free_user_page_tables(struct mm_struct *mm)
{
    for (size_t i = PDX1(USERBASE); i <= PDX1(USERTOP - 1); i++)
    {
        if ((mm->pgdir[i] & PTE_V) == 0)
        {
            continue;
        }
        struct Page *directory = pde2page(mm->pgdir[i]);
        pde_t *tables = page2kva(directory);
        for (size_t j = 0; j < NPDEENTRY; j++)
        {
            if (tables[j] & PTE_V)
            {
                free_page(pde2page(tables[j]));
            }
        }
        free_page(directory);
    }
}

static void
copy_thread(struct proc_struct *proc, uintptr_t esp, struct trapframe *tf)
{
    proc->tf = (struct trapframe *)(proc->kstack + KSTACKSIZE
                                   - sizeof(struct trapframe));
    memcpy(proc->tf, tf, sizeof(struct trapframe));
    proc->tf->gpr.a0 = 0;
    proc->tf->gpr.sp = (esp != 0) ? esp : (uintptr_t)proc->tf;
    proc->context.ra = (uintptr_t)forkret;
    proc->context.sp = (uintptr_t)proc->tf;
}

//lab5 function3 2312681-仇晨宇 update copy_mm
static int
copy_mm(uint32_t clone_flags, struct proc_struct *proc)
{
    struct mm_struct *mm, *oldmm = current->mm;

    if (oldmm == NULL)
    {
        proc->mm = NULL;
        proc->pgdir = boot_pgdir_pa;
        return 0;
    }
    if (clone_flags & CLONE_VM)
    {
        mm = oldmm;
        goto good_mm;
    }

    int ret = -E_NO_MEM;
    if ((mm = mm_create()) == NULL)
    {
        goto bad_mm;
    }
    if (setup_pgdir(mm) != 0)
    {
        goto bad_pgdir_cleanup_mm;
    }

    lock_mm(oldmm);
    {
        ret = dup_mmap(mm, oldmm);
    }
    unlock_mm(oldmm);

    if (ret != 0)
    {
        goto bad_dup_cleanup_mmap;
    }

good_mm:
    mm_count_inc(mm);
    proc->mm = mm;
    proc->pgdir = PADDR(mm->pgdir);
    return 0;

bad_dup_cleanup_mmap:
    exit_mmap(mm);
    put_pgdir(mm);
bad_pgdir_cleanup_mm:
    mm_destroy(mm);
bad_mm:
    return ret;
}



//lab5 function2 2311958
static void
release_exec_mm(struct mm_struct *mm)
{
    assert(mm_count(mm) == 0);
    for (list_entry_t *le = list_next(&mm->mmap_list); le != &mm->mmap_list;
         le = list_next(le))
    {
        struct vma_struct *vma = le2vma(le, list_link);
        unmap_range(mm->pgdir, vma->vm_start, vma->vm_end);
    }

    // A directory can cover several VMAs or be left empty by a failed allocation.
    free_user_page_tables(mm);
    put_pgdir(mm);
    mm_destroy(mm);
}

static int
load_icode(unsigned char *binary, size_t size)
{
    assert(current->mm == NULL && current->tf != NULL);

    struct elfhdr elf;
    if (size < sizeof(elf))
    {
        return -E_INVAL_ELF;
    }
    memcpy(&elf, binary, sizeof(elf));
    // e_elf starts at EI_CLASS, followed by EI_DATA.
    if (elf.e_magic != ELF_MAGIC || elf.e_elf[0] != 2 || elf.e_elf[1] != 1 ||
        elf.e_phnum == 0 ||
        elf.e_phentsize != sizeof(struct proghdr) || elf.e_phoff < sizeof(elf) ||
        elf.e_phoff > size ||
        elf.e_phnum > (size - elf.e_phoff) / sizeof(struct proghdr))
    {
        return -E_INVAL_ELF;
    }

    struct mm_struct *mm = mm_create();
    if (mm == NULL)
    {
        return -E_NO_MEM;
    }
    int ret = setup_pgdir(mm);
    if (ret != 0)
    {
        goto destroy_mm;
    }

    const uintptr_t stack_bottom = USTACKTOP - USTACKSIZE;
    bool entry_mapped = 0;
    for (size_t i = 0; i < elf.e_phnum; i++)
    {
        struct proghdr ph;
        memcpy(&ph, binary + elf.e_phoff + i * sizeof(ph), sizeof(ph));
        if (ph.p_type != ELF_PT_LOAD)
        {
            continue;
        }
        const uint32_t flags = ph.p_flags & (ELF_PF_R | ELF_PF_W | ELF_PF_X);
        if (ph.p_filesz > ph.p_memsz || ph.p_offset > size ||
            ph.p_filesz > size - ph.p_offset)
        {
            goto invalid_elf;
        }
        if (ph.p_memsz == 0)
        {
            continue;
        }
        if (ph.p_va < USERBASE || ph.p_va >= stack_bottom ||
            ph.p_memsz > stack_bottom - ph.p_va || flags == 0)
        {
            goto invalid_elf;
        }

        const uintptr_t end = ph.p_va + ph.p_memsz;
        const uintptr_t file_end = ph.p_va + ph.p_filesz;
        uint32_t vm_flags = 0, perm = PTE_U;
        if (flags & ELF_PF_R)
        {
            vm_flags |= VM_READ;
            perm |= PTE_R;
        }
        if (flags & ELF_PF_W)
        {
            vm_flags |= VM_WRITE;
            perm |= PTE_R | PTE_W;  // Sv39 reserves write-only leaf entries.
        }
        if (flags & ELF_PF_X)
        {
            vm_flags |= VM_EXEC;
            perm |= PTE_X;
            if (ph.p_va <= elf.e_entry && elf.e_entry < end)
            {
                entry_mapped = 1;
            }
        }

        const uintptr_t first_page = ROUNDDOWN(ph.p_va, PGSIZE);
        const uintptr_t page_end = ROUNDUP(end, PGSIZE);
        for (list_entry_t *le = list_next(&mm->mmap_list); le != &mm->mmap_list;
             le = list_next(le))
        {
            struct vma_struct *vma = le2vma(le, list_link);
            if (first_page < vma->vm_end && vma->vm_start < page_end)
            {
                goto invalid_elf;
            }
        }
        ret = mm_map(mm, ph.p_va, ph.p_memsz, vm_flags, NULL);
        if (ret == -E_INVAL)
        {
            goto invalid_elf;
        }
        if (ret != 0)
        {
            goto release_image;
        }
        for (uintptr_t va = first_page; va < end; va += PGSIZE)
        {
            struct Page *page = pgdir_alloc_page(mm->pgdir, va, perm);
            if (page == NULL)
            {
                goto out_of_memory;
            }
            unsigned char *dst = page2kva(page);
            memset(dst, 0, PGSIZE);
            const uintptr_t start = va < ph.p_va ? ph.p_va : va;
            if (start < file_end)
            {
                const uintptr_t stop = va + PGSIZE < file_end ? va + PGSIZE : file_end;
                memcpy(dst + (start - va), binary + (ph.p_offset + (start - ph.p_va)),
                       stop - start);
            }
        }
    }
    if (!entry_mapped)
    {
        goto invalid_elf;
    }

    ret = mm_map(mm, stack_bottom, USTACKSIZE, VM_READ | VM_WRITE | VM_STACK, NULL);
    if (ret != 0)
    {
        goto release_image;
    }
    for (uintptr_t va = USTACKTOP - 4 * PGSIZE; va < USTACKTOP; va += PGSIZE)
    {
        struct Page *page = pgdir_alloc_page(mm->pgdir, va, PTE_U | PTE_R | PTE_W);
        if (page == NULL)
        {
            goto out_of_memory;
        }
        memset(page2kva(page), 0, PGSIZE);
    }

    // get_pte sets PTE_U on new tables, but Sv39 reserves it on non-leaf entries.
    for (size_t i = PDX1(USERBASE); i <= PDX1(USERTOP - 1); i++)
    {
        if ((mm->pgdir[i] & PTE_V) == 0)
        {
            continue;
        }
        pde_t *tables = page2kva(pde2page(mm->pgdir[i]));
        mm->pgdir[i] &= ~PTE_U;
        for (size_t j = 0; j < NPDEENTRY; j++)
        {
            tables[j] &= ~PTE_U;
        }
    }

    const uintptr_t status = current->tf->status;
    memset(current->tf, 0, sizeof(*current->tf));
    current->tf->gpr.sp = USTACKTOP;
    current->tf->epc = elf.e_entry;
    current->tf->status = (status & ~(SSTATUS_SPP | SSTATUS_SIE)) | SSTATUS_SPIE;

    mm_count_inc(mm);
    current->mm = mm;
    current->pgdir = PADDR(mm->pgdir);
    lsatp(current->pgdir);
    asm volatile("sfence.vma\n\tfence.i" ::: "memory");
    return 0;

invalid_elf:
    ret = -E_INVAL_ELF;
    goto release_image;
out_of_memory:
    ret = -E_NO_MEM;
release_image:
    release_exec_mm(mm);
    return ret;
destroy_mm:
    mm_destroy(mm);
    return ret;
}

int
do_execve(const char *name, size_t len, unsigned char *binary, size_t size)
{
    struct mm_struct *old_mm = current->mm;
    char proc_name[PROC_NAME_LEN + 1] = {0};
    if (name == NULL || len == 0 || binary == NULL || size == 0 || current->tf == NULL)
    {
        return -E_INVAL;
    }
    if (len > PROC_NAME_LEN)
    {
        len = PROC_NAME_LEN;
    }
    if (!user_mem_check(old_mm, (uintptr_t)name, len, 0) ||
        !user_mem_check(old_mm, (uintptr_t)binary, size, 0))
    {
        return -E_INVAL;
    }
    if (size < sizeof(struct elfhdr))
    {
        return -E_INVAL_ELF;
    }

    struct Page *image_copy = NULL;
    size_t image_pages = 0;
    if (old_mm != NULL)
    {
        const uintptr_t starts[] = {(uintptr_t)name, (uintptr_t)binary};
        const size_t lengths[] = {len, size};
        for (size_t i = 0; i < sizeof(starts) / sizeof(starts[0]); i++)
        {
            for (uintptr_t va = ROUNDDOWN(starts[i], PGSIZE);
                 va < starts[i] + lengths[i]; va += PGSIZE)
            {
                pte_t *pte = get_pte(old_mm->pgdir, va, 0);
                const uint32_t readable = PTE_V | PTE_U | PTE_R;
                if (pte == NULL || (*pte & readable) != readable)
                {
                    return -E_INVAL;
                }
            }
        }
        // The source image can reside in a page that exec is about to free.
        image_pages = ROUNDUP(size, PGSIZE) / PGSIZE;
        image_copy = alloc_pages(image_pages);
        if (image_copy == NULL)
        {
            return -E_NO_MEM;
        }
        unsigned char *copy = page2kva(image_copy);
        memcpy(copy, binary, size);
        binary = copy;
    }
    memcpy(proc_name, name, len);

    if (old_mm != NULL)
    {
        current->pgdir = boot_pgdir_pa;
        lsatp(boot_pgdir_pa);
        asm volatile("sfence.vma" ::: "memory");
        current->mm = NULL;
        if (mm_count_dec(old_mm) == 0)
        {
            release_exec_mm(old_mm);
        }
    }

    int ret = load_icode(binary, size);
    if (image_copy != NULL)
    {
        free_pages(image_copy, image_pages);
    }
    if (ret == 0)
    {
        set_proc_name(current, proc_name);
    }
    else if (old_mm != NULL)
    {
        do_exit(ret);
    }
    return ret;
}

static int
kernel_execve(const char *name, unsigned char *binary, size_t size)
{
    struct trapframe tf;
    memset(&tf, 0, sizeof(tf));
    tf.status = read_csr(sstatus);
    struct trapframe *old_tf = current->tf;
    current->tf = &tf;
    int ret = do_execve(name, strlen(name), binary, size);
    if (ret != 0)
    {
        current->tf = old_tf;
        return ret;
    }

    // Live kernel call frames can overlap the slot at the top of the stack.
    intr_disable();
    current->tf = (struct trapframe *)(current->kstack + KSTACKSIZE) - 1;
    memmove(current->tf, &tf, sizeof(tf));
    forkrets(current->tf);
    __builtin_unreachable();
}

int
do_wait(int pid, int *code_store)
{
    if (code_store != NULL)
    {
        struct mm_struct *mm = current->mm;
        const uintptr_t addr = (uintptr_t)code_store;
        if (!user_mem_check(mm, addr, sizeof(*code_store), 1))
        {
            return -E_INVAL;
        }
        if (mm != NULL)
        {
            const uint32_t writable = PTE_V | PTE_U | PTE_W;
            for (uintptr_t va = ROUNDDOWN(addr, PGSIZE); va < addr + sizeof(*code_store);
                 va += PGSIZE)
            {
                pte_t *pte = get_pte(mm->pgdir, va, 0);
                if (pte == NULL || (*pte & writable) != writable)
                {
                    return -E_INVAL;
                }
            }
        }
    }

    for (;;)
    {
        bool intr_flag;
        local_intr_save(intr_flag);
        struct proc_struct *child = pid == 0 ? current->cptr : find_proc(pid);
        if (child == NULL || child->parent != current)
        {
            local_intr_restore(intr_flag);
            return -E_BAD_PROC;
        }
        while (child != NULL && child->state != PROC_ZOMBIE)
        {
            child = pid == 0 ? child->optr : NULL;
        }
        if (child != NULL)
        {
            assert(child != idleproc && child != initproc);
            if (code_store != NULL)
            {
                int exit_code = child->exit_code;
                memcpy(code_store, &exit_code, sizeof(exit_code));
            }
            unhash_proc(child);
            remove_links(child);
            local_intr_restore(intr_flag);
            put_kstack(child);
            kfree(child);
            return 0;
        }

        current->state = PROC_SLEEPING;
        current->wait_state = WT_CHILD;
        schedule();
        local_intr_restore(intr_flag);
        if (current->flags & PF_EXITING)
        {
            do_exit(-E_KILLED);
        }
    }
}


//lab5 function3 2312681-仇晨宇
int
do_fork(uint32_t clone_flags, uintptr_t stack, struct trapframe *tf)
{
    int ret = -E_NO_FREE_PROC;
    struct proc_struct *proc;

    if (nr_process >= MAX_PROCESS)
    {
        goto fork_out;
    }

    ret = -E_NO_MEM;
    if ((proc = alloc_proc()) == NULL)
    {
        goto fork_out;
    }
    proc->parent = current;

    if (setup_kstack(proc) != 0)
    {
        goto bad_fork_cleanup_proc;
    }
    if (copy_mm(clone_flags, proc) != 0)
    {
        goto bad_fork_cleanup_kstack;
    }
    copy_thread(proc, stack, tf);

    bool intr_flag;
    local_intr_save(intr_flag);
    {
        proc->pid = get_pid();
        hash_proc(proc);
        set_links(proc);
    }
    local_intr_restore(intr_flag);

    wakeup_proc(proc);
    ret = proc->pid;

fork_out:
    return ret;

bad_fork_cleanup_kstack:
    put_kstack(proc);
bad_fork_cleanup_proc:
    kfree(proc);
    goto fork_out;
}


//lab5 function4 2312681-仇晨宇
int
do_exit(int error_code)
{
    if (current == idleproc)
    {
        panic("idleproc exit.\n");
    }
    if (current == initproc)
    {
        panic("initproc exit.\n");
    }

    struct mm_struct *mm = current->mm;
    if (mm != NULL)
    {
        current->mm = NULL;
        current->pgdir = boot_pgdir_pa;
        write_csr(satp, ((uintptr_t)SATP_MODE_SV39 << 60) |
                         (boot_pgdir_pa >> RISCV_PGSHIFT));
        flush_tlb();

        if (mm_count_dec(mm) == 0)
        {
            exit_mmap(mm);
            free_user_page_tables(mm);
            put_pgdir(mm);
            mm_destroy(mm);
        }
    }

    current->state = PROC_ZOMBIE;
    current->exit_code = error_code;

    bool intr_flag;
    struct proc_struct *proc;
    local_intr_save(intr_flag);
    {
        proc = current->parent;
        if (proc != NULL && proc->wait_state == WT_CHILD)
        {
            wakeup_proc(proc);
        }

        while (current->cptr != NULL)
        {
            proc = current->cptr;
            current->cptr = proc->optr;

            proc->yptr = NULL;
            if ((proc->optr = initproc->cptr) != NULL)
            {
                initproc->cptr->yptr = proc;
            }
            proc->parent = initproc;
            initproc->cptr = proc;

            if (proc->state == PROC_ZOMBIE && initproc->wait_state == WT_CHILD)
            {
                wakeup_proc(initproc);
            }
        }
    }
    local_intr_restore(intr_flag);

    schedule();
    panic("do_exit will not return!! %d.\n", current->pid);
}

int
do_yield(void)
{
    current->need_resched = 1;
    return 0;
}

int
do_kill(int pid)
{
    struct proc_struct *proc = find_proc(pid);
    if (proc == NULL || proc == idleproc || proc == initproc)
    {
        return -E_INVAL;
    }
    if (proc->flags & PF_EXITING)
    {
        return -E_KILLED;
    }
    proc->flags |= PF_EXITING;
    if (proc->wait_state & WT_INTERRUPTED)
    {
        wakeup_proc(proc);
    }
    return 0;
}


#define __KERNEL_EXECVE(name, binary, size) ({           \
    cprintf("kernel_execve: pid = %d, name = \"%s\".\n", \
            current->pid, name);                         \
    kernel_execve(name, binary, (size_t)(size));         \
})

#define KERNEL_EXECVE(x) ({                                    \
    extern unsigned char _binary_obj___user_##x##_out_start[], \
        _binary_obj___user_##x##_out_size[];                   \
    __KERNEL_EXECVE(#x, _binary_obj___user_##x##_out_start,    \
                    _binary_obj___user_##x##_out_size);        \
})

#define __KERNEL_EXECVE2(x, xstart, xsize) ({   \
    extern unsigned char xstart[], xsize[];     \
    __KERNEL_EXECVE(#x, xstart, (size_t)xsize); \
})

#define KERNEL_EXECVE2(x, xstart, xsize) __KERNEL_EXECVE2(x, xstart, xsize)


//lab5 function2 2311958
static int
user_main(void *arg)
{
#if defined(TEST) && defined(TESTSTART) && defined(TESTSIZE)
    return KERNEL_EXECVE2(TEST, TESTSTART, TESTSIZE);
#else
    return KERNEL_EXECVE(exit);
#endif
}

static int
init_main(void *arg)
{
    const size_t free_pages_before = nr_free_pages();
    const size_t allocated_before = kallocated();
    int pid = kernel_thread(user_main, NULL, 0);
    if (pid < 0)
    {
        panic("init: cannot start the first user process: %e", pid);
    }

    int ret;
    while ((ret = do_wait(0, NULL)) == 0)
    {
        // do_wait blocks until a child can be collected.
    }
    assert(ret == -E_BAD_PROC);
    assert(current == initproc && initproc->cptr == NULL);
    assert(nr_process == 2 && initproc->parent == idleproc && idleproc->cptr == initproc);
    assert(list_next(&proc_list) == &initproc->list_link &&
           list_next(&initproc->list_link) == &proc_list);
    cprintf("all user-mode processes have quit.\n");
    assert(nr_free_pages() == free_pages_before);
    assert(kallocated() == allocated_before);
    cprintf("init check memory pass.\n");

    for (;;)
    {
        bool intr_flag;
        local_intr_save(intr_flag);
        current->state = PROC_SLEEPING;
        schedule();
        local_intr_restore(intr_flag);
    }
}

void
proc_run(struct proc_struct *proc)
{
    if (proc != current)
    {
        bool intr_flag;
        struct proc_struct *prev = current, *next = proc;
        local_intr_save(intr_flag);
        {
            current = proc;
            if (next->pgdir != prev->pgdir)
            {
                write_csr(satp, ((uintptr_t)SATP_MODE_SV39 << 60) |
                                (next->pgdir >> RISCV_PGSHIFT));
                flush_tlb();
            }
            switch_to(&(prev->context), &(next->context));
        }
        local_intr_restore(intr_flag);
    }
}

void
proc_init(void)
{
    list_init(&proc_list);
    for (int i = 0; i < HASH_LIST_SIZE; i++)
    {
        list_init(hash_list + i);
    }

    if ((idleproc = alloc_proc()) == NULL)
    {
        panic("cannot allocate idleproc.\n");
    }
    idleproc->pid = 0;
    idleproc->state = PROC_RUNNABLE;
    idleproc->kstack = (uintptr_t)bootstack;
    idleproc->need_resched = 1;
    set_proc_name(idleproc, "idle");
    nr_process = 1;
    current = idleproc;

    int pid = kernel_thread(init_main, NULL, 0);
    if (pid <= 0)
    {
        panic("cannot create initproc: %d.\n", pid);
    }
    initproc = find_proc(pid);
    assert(initproc != NULL && initproc->pid == 1);
    set_proc_name(initproc, "init");
}

void
cpu_idle(void)
{
    while (1)
    {
        if (current->need_resched)
        {
            schedule();
        }
    }
}



