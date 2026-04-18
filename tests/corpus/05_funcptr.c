/* Function pointers via parameters and scalar locals (arrays of function
   pointers currently ICE KCC — see tests/harness/KCC.md). */
#include "kos_test.h"

static int add(int a, int b) { return a + b; }
static int sub(int a, int b) { return a - b; }
static int mul(int a, int b) { return a * b; }

typedef int (*binop)(int, int);

static int apply(binop f, int a, int b) {
    return f(a, b);
}

int main(void) {
    long acc = 0;
    acc = (acc << 1) ^ (long)apply(add, 4, 5);   /* 9  */
    acc = (acc << 1) ^ (long)apply(sub, 10, 3);  /* 7  */
    acc = (acc << 1) ^ (long)apply(mul, 6, 7);   /* 42 */

    binop f = sub;
    acc = (acc << 1) ^ (long)f(100, 58);         /* 42 */
    f = add;
    acc = (acc << 1) ^ (long)f(21, 21);          /* 42 */

    KOS_REPORT_I32(acc);
    KOS_TEST_DONE();
    return 0;
}
