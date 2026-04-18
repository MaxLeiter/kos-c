/* Bench: stack-arg-heavy call chain. sum7 takes 7 ints — past the 2 the
   kos-fastcall ABI passes in BC/DE — so each call exercises the spill /
   stack-arg path. Recursing through it amplifies that cost. */
#include "kos_test.h"

static int sum7(int a, int b, int c, int d, int e, int f, int g) {
    return a + b + c + d + e + f + g;
}

static int chain(int n) {
    if (n <= 0) return 0;
    /* Each recursive level pushes 7 stack args before recursing. */
    return sum7(n, n - 1, n - 2, n - 3, n - 4, n - 5, n - 6) + chain(n - 1);
}

int main(void) {
    long acc = 0;
    acc = (acc << 1) ^ (long)chain(20);
    acc = (acc << 1) ^ (long)chain(40);

    KOS_REPORT_I32(acc);
    KOS_TEST_DONE();
    return 0;
}
