/* Switch statement — exercises jump table vs. if-else chain. */
#include "kos_test.h"

static int classify(int c) {
    switch (c) {
        case 0:  return 100;
        case 1:  return 200;
        case 2:  return 300;
        case 3:  return 400;
        case 7:  return 700;          /* gap forces fallback */
        case 8:  return 800;
        case 9:  return 900;
        default: return -1;
    }
}

int main(void) {
    long acc = 0;
    int i;
    for (i = 0; i < 11; i++) {
        acc = (acc << 1) ^ (long)classify(i);
    }
    KOS_REPORT_I32(acc);
    KOS_TEST_DONE();
    return 0;
}
