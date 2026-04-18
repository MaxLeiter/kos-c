/* Loops: for, while, do-while, nested. Locals are kept in distinct
   scopes to dodge a KCC register-allocation bug where reusing a
   local across successive loops emits a blank symbol reference
   ("ld iy, #"). See tests/harness/KCC.md. */
#include "kos_test.h"

static int sum_1_to_10(void) {
    int s = 0;
    int i;
    for (i = 1; i <= 10; i++) s += i;
    return s;
}

static int fact5(void) {
    int n = 5;
    int f = 1;
    while (n > 0) { f = f * n; n = n - 1; }
    return f;
}

static int count_do(void) {
    int j = 0, c = 0;
    do { c = c + 1; j = j + 3; } while (j < 20);
    return c;
}

static int nested_grid(void) {
    int i, j, g = 0;
    for (i = 0; i < 4; i++) {
        for (j = 0; j < 3; j++) {
            if (i == 2 && j == 2) return g;
            g = g + 1;
        }
    }
    return g;
}

int main(void) {
    long acc = 0;
    acc = (acc << 1) ^ (long)sum_1_to_10();  /* 55  */
    acc = (acc << 1) ^ (long)fact5();        /* 120 */
    acc = (acc << 1) ^ (long)count_do();     /* 7   */
    acc = (acc << 1) ^ (long)nested_grid();  /* 8   */

    KOS_REPORT_I32(acc);
    KOS_TEST_DONE();
    return 0;
}
