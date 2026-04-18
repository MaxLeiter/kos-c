/* Bench: long add chain. Sums a sequence of small unsigned long
   constants — exercises the 32-bit add path repeatedly without using
   loops (loop codegen still rough in kos-cc) and without XOR/shift
   cascades that tickle KCC long-handling bugs. The result fits in
   16 bits so signed/unsigned interpretation can't diverge. */
#include "kos_test.h"

int main(void) {
    unsigned long acc = 0UL;

    acc = acc + 100UL;
    acc = acc + 200UL;
    acc = acc + 300UL;
    acc = acc + 400UL;
    acc = acc + 500UL;
    acc = acc + 600UL;
    acc = acc + 700UL;
    acc = acc + 800UL;
    acc = acc + 900UL;
    acc = acc + 1000UL;
    acc = acc + 1100UL;
    acc = acc + 1200UL;

    KOS_REPORT_I32((long)acc);  /* 7800 */
    KOS_TEST_DONE();
    return 0;
}
