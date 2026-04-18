/* 32-bit long arithmetic — exercises multi-precision helpers.
   Avoids `for (i = 0; i < N; i++) acc ^= arr[i]` because KCC's
   register allocator ICEs when a local index and an accumulator are
   both live across an array-indexing loop (emits blank "ld iy, #"
   references; see tests/harness/KCC.md). */
#include "kos_test.h"

int main(void) {
    long a = 100000L;
    long b = 37L;

    long acc = 0;
    acc = (acc << 1) ^ a;           /* 100000 */
    acc = (acc << 1) ^ (a + b);     /* 100037 */
    acc = (acc << 1) ^ (a - b);     /* 99963  */
    acc = (acc << 1) ^ (a * 3L);    /* 300000 */
    acc = (acc << 1) ^ (a / 7L);    /* 14285  */

    KOS_REPORT_I32(acc);
    KOS_TEST_DONE();
    return 0;
}
