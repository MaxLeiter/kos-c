/* Struct field access and pass-by-pointer (flat layout — nested structs
   currently ICE KCC, see tests/harness/KCC.md "Known bugs").
   Stages each subtest's value into a top-level local to break up live
   ranges; without this, KCC's regalloc emits blank "ld iy, #" refs
   when the long accumulator stays live across area() calls. */
#include "kos_test.h"

struct box { int x0; int y0; int x1; int y1; };

static int area(const struct box *b) {
    int w = b->x1 - b->x0;
    int h = b->y1 - b->y0;
    return w * h;
}

int main(void) {
    struct box b;
    int v1, v2, v3, v4;
    long acc;

    b.x0 = 2; b.y0 = 3;
    b.x1 = 10; b.y1 = 8;

    v1 = b.x0;
    v2 = b.y1;
    v3 = area(&b);
    b.x1 = 20;
    v4 = area(&b);

    acc = 0;
    acc = (acc << 1) ^ (long)v1;   /* 2  */
    acc = (acc << 1) ^ (long)v2;   /* 8  */
    acc = (acc << 1) ^ (long)v3;   /* 40 */
    acc = (acc << 1) ^ (long)v4;   /* 90 */

    KOS_REPORT_I32(acc);
    KOS_TEST_DONE();
    return 0;
}
