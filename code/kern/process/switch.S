# void switch_to(struct context *from, struct context *to)
# 语义：把当前 CPU 的现场（ra/sp/s0-s11）保存到 from 指向的 context，
#       再从 to 指向的 context 恢复现场，最后通过 ret 跳到 to->ra。
# 偏移必须与 kern/process/proc.h 中的 struct context 严格一致：
#   ra=0, sp=8, s0=16, s1=24, s2=32, s3=40, s4=48, s5=56,
#   s6=64, s7=72, s8=80, s9=88, s10=96, s11=104（共 14 个 8 字节槽位）
# LAB4 function3 2312681-仇晨宇
    .text
    .globl switch_to
switch_to:
    # ---- 保存 from 的现场 ----
    sd ra,   0(a0)
    sd sp,   8(a0)
    sd s0,  16(a0)
    sd s1,  24(a0)
    sd s2,  32(a0)
    sd s3,  40(a0)
    sd s4,  48(a0)
    sd s5,  56(a0)
    sd s6,  64(a0)
    sd s7,  72(a0)
    sd s8,  80(a0)
    sd s9,  88(a0)
    sd s10, 96(a0)
    sd s11,104(a0)

    # ---- 恢复 to 的现场 ----
    ld ra,   0(a1)
    ld sp,   8(a1)
    ld s0,  16(a1)
    ld s1,  24(a1)
    ld s2,  32(a1)
    ld s3,  40(a1)
    ld s4,  48(a1)
    ld s5,  56(a1)
    ld s6,  64(a1)
    ld s7,  72(a1)
    ld s8,  80(a1)
    ld s9,  88(a1)
    ld s10, 96(a1)
    ld s11,104(a1)

    # 此时 ra 已是 to->ra：首次运行指向 forkret，再次运行指向上次 switch_to 的返回点
    ret
