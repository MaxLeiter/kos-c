/* Globals vs locals, initialized vs. BSS, static storage. */
#include "kos_test.h"

int g_init = 42;
int g_bss;
static int g_static = 7;
static int g_counter;

static int bump(void) {
    static int local_static = 1000;
    local_static += 5;
    g_counter++;
    return local_static;
}

int main(void) {
    long acc = 0;
    acc = (acc << 1) ^ (long)g_init;      /* 42   */
    acc = (acc << 1) ^ (long)g_bss;       /* 0    */
    acc = (acc << 1) ^ (long)g_static;    /* 7    */

    g_init = 99;
    g_bss = 123;
    acc = (acc << 1) ^ (long)g_init;      /* 99   */
    acc = (acc << 1) ^ (long)g_bss;       /* 123  */

    acc = (acc << 1) ^ (long)bump();      /* 1005 */
    acc = (acc << 1) ^ (long)bump();      /* 1010 */
    acc = (acc << 1) ^ (long)bump();      /* 1015 */
    acc = (acc << 1) ^ (long)g_counter;   /* 3    */

    KOS_REPORT_I32(acc);
    KOS_TEST_DONE();
    return 0;
}
