/* Integer arithmetic: add, sub, mul, div on signed 16-bit ints. */
#include "kos_test.h"

int main(void) {
    int a = 7, b = 3;
    /* Fold each subtest into a 32-bit accumulator so one result cell
       witnesses all of them. The shift makes order matter, so
       rearranging subtests would perturb the checksum. */
    long acc = 0;
    acc = (acc << 1) ^ (long)(int)(a + b);        /* 10 */
    acc = (acc << 1) ^ (long)(int)(a - b);        /* 4  */
    acc = (acc << 1) ^ (long)(int)(a * b);        /* 21 */
    acc = (acc << 1) ^ (long)(int)(a / b);        /* 2  */
    acc = (acc << 1) ^ (long)(int)(a % b);        /* 1  */
    acc = (acc << 1) ^ (long)(int)(-a);           /* -7 */
    acc = (acc << 1) ^ (long)(int)((a * b) - 10); /* 11 */

    KOS_REPORT_I32(acc);
    KOS_TEST_DONE();
    return 0;
}
