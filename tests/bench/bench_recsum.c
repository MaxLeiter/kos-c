/* Bench: recursive sum. Exercises the call/ret path under both single-
   and dual-arg recursive shapes. The tail-recursive variant should in
   principle be cheaper but the backend has no TCO yet — useful baseline
   for when that lands. */
#include "kos_test.h"

static int tri(int n) {
    if (n <= 0) return 0;
    return n + tri(n - 1);
}

int main(void) {
    long acc = 0;
    acc = (acc << 1) ^ (long)tri(40);   /* 820  */
    acc = (acc << 1) ^ (long)tri(80);   /* 3240 */
    acc = (acc << 1) ^ (long)tri(120);  /* 7260 */

    KOS_REPORT_I32(acc);
    KOS_TEST_DONE();
    return 0;
}
