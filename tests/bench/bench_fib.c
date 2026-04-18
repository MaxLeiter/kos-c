/* Bench: deep recursive fib. Exercises call overhead heavily — fib(18)
   makes ~8.4k recursive calls, dwarfing the 06_recursion fib(13) of ~700.
   Used by the cycle-capture harness to amplify any per-call regression. */
#include "kos_test.h"

static int fib(int n) {
    if (n < 2) return n;
    return fib(n - 1) + fib(n - 2);
}

int main(void) {
    long acc = 0;
    acc = (acc << 1) ^ (long)fib(15);  /* 610   */
    acc = (acc << 1) ^ (long)fib(18);  /* 2584  */

    KOS_REPORT_I32(acc);
    KOS_TEST_DONE();
    return 0;
}
