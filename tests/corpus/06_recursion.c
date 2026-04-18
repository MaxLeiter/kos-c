/* Recursion: classic fib + tail-recursive factorial. */
#include "kos_test.h"

static int fib(int n) {
    if (n < 2) return n;
    return fib(n - 1) + fib(n - 2);
}

static int fact_tail(int n, int acc) {
    if (n <= 1) return acc;
    return fact_tail(n - 1, acc * n);
}

int main(void) {
    long acc = 0;
    acc = (acc << 1) ^ (long)fib(0);           /* 0    */
    acc = (acc << 1) ^ (long)fib(1);           /* 1    */
    acc = (acc << 1) ^ (long)fib(10);          /* 55   */
    acc = (acc << 1) ^ (long)fib(13);          /* 233  */
    acc = (acc << 1) ^ (long)fact_tail(7, 1);  /* 5040 */

    KOS_REPORT_I32(acc);
    KOS_TEST_DONE();
    return 0;
}
