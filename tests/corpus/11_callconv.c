/* Calling conventions — many args, mixed types, varied return types.
   Stresses the stack-passing ABI and caller/callee cleanup. */
#include "kos_test.h"

static int sum7(int a, int b, int c, int d, int e, int f, int g) {
    return a + b + c + d + e + f + g;
}

static unsigned int mixed(char c, int i, unsigned int u, long l) {
    /* Collapse the long into a 16-bit signature so the overall int32
       checksum can distinguish it. */
    unsigned int lo = (unsigned int)((unsigned long)l & 0xFFFFu);
    return (unsigned int)c + (unsigned int)i + u + lo;
}

static int squared_minus_one(int x) { return x * x - 1; }

int main(void) {
    long acc = 0;
    acc = (acc << 1) ^ (long)sum7(1, 2, 3, 4, 5, 6, 7);           /* 28   */
    acc = (acc << 1) ^ (long)sum7(-1, -2, -3, 100, -50, 2, -1);    /* 45   */
    acc = (acc << 1) ^ (long)(unsigned int)mixed('A', 10, 1000u, 200000L); /* 4467 */
    acc = (acc << 1) ^ (long)squared_minus_one(12);                /* 143  */
    acc = (acc << 1) ^ (long)squared_minus_one(-6);                /* 35   */

    KOS_REPORT_I32(acc);
    KOS_TEST_DONE();
    return 0;
}
