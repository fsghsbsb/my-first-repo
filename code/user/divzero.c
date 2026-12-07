#include <stdio.h>
#include <ulib.h>

volatile int zero;

int
main(void) {
    int value;
    asm volatile("divw %0, %1, %2" : "=r"(value) : "r"(1), "r"(zero));
    cprintf("value is %d.\n", value);
    panic("FAIL: T.T\n");
}

