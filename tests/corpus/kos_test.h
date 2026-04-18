#ifndef KOS_TEST_H
#define KOS_TEST_H

/*
 * Halt-with-result protocol for the kos-c differential harness.
 *
 * Corpus programs report their answer to a small fixed-address region
 * in RAM and execute `halt`. The harness runner (tests/harness/runner)
 * polls cpu->halted, then dumps RESULT_ADDR..STATUS_ADDR from memory.
 *
 * The result cells are *absolute* addresses (not linker-assigned
 * symbols) so KCC and kos-cc don't have to agree on a _DATA/_BSS
 * layout — they only have to agree on where the trap writes.
 *
 * Memory map (mirrors crt0.s):
 *   0x0100       — code load base
 *   0xFCFE       — stack top (grows down)
 *   0xFD00..03   — kos_test_result  (int32, little-endian)
 *   0xFD04       — kos_test_status  (0 pending / 1 ok / 2 fail)
 *   0xFD05..0F   — reserved for multi-value reporting
 *
 * Type notes: we use `long` / `unsigned char` / `int` rather than
 * <stdint.h> fixed-width types because KCC's built-in preprocessor
 * chokes on the SDCC-shipped stdint.h ("error table entry for 190
 * inconsistent"). On both z80 toolchains here, `long` is 32 bits and
 * `int` is 16 bits, which is exactly what the protocol needs.
 */

#define KOS_TEST_RESULT_ADDR ((volatile long *)0xFD00)
#define KOS_TEST_STATUS_ADDR ((volatile unsigned char *)0xFD04)
#define KOS_TEST_SLOT1_ADDR  ((volatile long *)0xFD08)

#define KOS_TEST_STATUS_PENDING 0
#define KOS_TEST_STATUS_OK      1
#define KOS_TEST_STATUS_FAIL    2

/* Signed 16-bit report, sign-extended into the 32-bit cell. */
#define KOS_REPORT_I16(v) do {                                              \
        *KOS_TEST_RESULT_ADDR = (long)(int)(v);                             \
        *KOS_TEST_STATUS_ADDR = KOS_TEST_STATUS_OK;                         \
    } while (0)

/* Unsigned 16-bit report, zero-extended. */
#define KOS_REPORT_U16(v) do {                                              \
        *KOS_TEST_RESULT_ADDR = (long)(unsigned int)(v);                    \
    *KOS_TEST_STATUS_ADDR = KOS_TEST_STATUS_OK;                             \
    } while (0)

/* Full-width 32-bit report. */
#define KOS_REPORT_I32(v) do {                                              \
        *KOS_TEST_RESULT_ADDR = (long)(v);                                  \
        *KOS_TEST_STATUS_ADDR = KOS_TEST_STATUS_OK;                         \
    } while (0)

#define KOS_REPORT_FAIL() do {                                              \
        *KOS_TEST_STATUS_ADDR = KOS_TEST_STATUS_FAIL;                       \
    } while (0)

/*
 * Secondary cell. Tests that need more than one result value write to
 * slot 1 (0xFD08). Prefer XOR-combining into the main cell when
 * possible so `result=` alone witnesses every subtest.
 */
#define KOS_REPORT_SLOT1_I32(v) do {                                        \
        *KOS_TEST_SLOT1_ADDR = (long)(v);                                   \
    } while (0)

/*
 * Halt the CPU. The runner breaks its execute loop when cpu->halted
 * goes true.
 *
 * SDCC and KCC both recognise `__asm ... __endasm` natively, and KCC
 * defines `__clang__`, so we cannot key the inline-asm choice on
 * `__clang__` alone.
 *
 * kos-cc currently has no inline-asm lowering path for Z80, so the
 * Clang-on-LLVM-z80 branch calls a tiny linked assembly stub instead.
 * That keeps the halt-with-result protocol the same without making the
 * backend implement inline asm for M1.
 */
#if defined(__clang__) && !defined(__SDCC)
/* kos-cc path: the Z80 backend has no MCAsmParser, so inline asm can't
 * be lowered. Call an externally-linked stub (tests/harness/runtime/
 * kos_halt.s) that emits `halt; ret`. The harness links kos_halt.rel
 * into every kos-cc build alongside crt0. */
extern void kos_halt(void);
#define KOS_TEST_DONE() do { kos_halt(); } while (0)
#else
#define KOS_TEST_DONE() do { __asm halt __endasm; } while (0)
#endif

#endif /* KOS_TEST_H */
