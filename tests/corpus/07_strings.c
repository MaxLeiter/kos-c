/* String ops without libc: strlen, strcmp.
   The strcpy-into-local variant triggers a KCC symbol-emission bug
   ("ld hl,()") so we stage the destination in a static instead. */
#include "kos_test.h"

static unsigned int my_strlen(const char *s) {
    const char *p = s;
    while (*p) p++;
    return (unsigned int)(p - s);
}

static int my_strcmp(const char *a, const char *b) {
    while (*a && *a == *b) { a++; b++; }
    return (int)((unsigned char)*a - (unsigned char)*b);
}

static char staging[16];

static char *my_strcpy(char *dst, const char *src) {
    char *d = dst;
    while ((*d++ = *src++) != 0) { }
    return dst;
}

static unsigned int checksum(const char *s) {
    unsigned int h = 0;
    while (*s) {
        h = (h * 131u) + (unsigned int)(unsigned char)*s;
        s++;
    }
    return h;
}

int main(void) {
    long acc = 0;
    acc = (acc << 1) ^ (long)my_strlen("hello");        /* 5  */
    acc = (acc << 1) ^ (long)my_strlen("");             /* 0  */
    acc = (acc << 1) ^ (long)my_strcmp("abc", "abc");   /* 0  */
    acc = (acc << 1) ^ (long)my_strcmp("abc", "abd");   /* -1 */
    acc = (acc << 1) ^ (long)my_strcmp("abd", "abc");   /* 1  */

    my_strcpy(staging, "world");
    acc = (acc << 1) ^ (long)checksum(staging);

    KOS_REPORT_I32(acc);
    KOS_TEST_DONE();
    return 0;
}
