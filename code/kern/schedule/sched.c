#include <list.h>
#include <sync.h>
#include <proc.h>
#include <sched.h>
#include <assert.h>

void
wakeup_proc(struct proc_struct *proc) {
    assert(proc->state != PROC_ZOMBIE && proc->state != PROC_RUNNABLE);
    proc->state = PROC_RUNNABLE;
}

//LAB4 function3 2312681-仇晨宇
// schedule - 在 proc_list 上做一次轮转（round-robin）挑选下一个可运行线程
//   1. 进入临界区（关中断），保证“挑选 + 切换”期间进程链表不被时钟中断改写；
//   2. 清除当前进程的 need_resched，表示本次调度请求已被处理；
//   3. 从 current 的下一个链表项开始向后找 PROC_RUNNABLE 的线程（环形扫描一圈）；
//   4. 一个都没找到（例如全部睡眠）时退回 idleproc，保证 CPU 永远有线程在跑；
//   5. 只有选出的线程不是自己时才真正做上下文切换。
void
schedule(void) {
    bool intr_flag;
    list_entry_t *le, *last;
    struct proc_struct *next = NULL;
    local_intr_save(intr_flag);
    {
        current->need_resched = 0;
        // idleproc 只是“兜底线程”，不参与轮转起点，始终从链表头开始扫描
        last = (current == idleproc) ? &proc_list : &(current->list_link);
        le = last;
        do {
            if ((le = list_next(le)) != &proc_list) {
                next = le2proc(le, list_link);
                if (next->state == PROC_RUNNABLE) {
                    break;
                }
            }
        } while (le != last);
        if (next == NULL || next->state != PROC_RUNNABLE) {
            next = idleproc;
        }
        next->runs++;
        if (next != current) {
            proc_run(next);
        }
    }
    local_intr_restore(intr_flag);
}
