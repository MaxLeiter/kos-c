/* Bitwise operations and shifts. Avoids combining a local with a loop-
   bitcount pattern that ICEs KCC's regalloc. */
#include "kos_test.h"

static int popcount(unsigned int x) {
    int count = 0;
    while (x) {
        count = count + (int)(x & 1u);
        x = x >> 1;
    }
    return count;
}

int main(void) {
    unsigned int a = 0xF0CA;
    unsigned int b = 0x0FA5;

    long acc = 0;
    acc = (acc << 1) ^ (long)(unsigned int)(a & b);
    acc = (acc << 1) ^ (long)(unsigned int)(a | b);
    acc = (acc << 1) ^ (long)(unsigned int)(a ^ b);
    acc = (acc << 1) ^ (long)(unsigned int)(~a);
    acc = (acc << 1) ^ (long)(unsigned int)(a << 4);
    acc = (acc << 1) ^ (long)(unsigned int)(a >> 4);
    acc = (acc << 1) ^ (long)(unsigned int)(1u << 10);
    acc = (acc << 1) ^ (long)popcount(0xACE1);

    KOS_REPORT_I32(acc);
    KOS_TEST_DONE();
    return 0;
}
