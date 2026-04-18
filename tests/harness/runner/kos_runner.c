/*
 * kos_runner — differential-harness program runner for kos-c.
 *
 * Links against libz80e (same way zex does) and exposes a halt-with-
 * result protocol instead of zex's CP/M BDOS pipe:
 *
 *   1. Load a flat binary at 0x0100.
 *   2. Point PC at 0x0100. Stack top at 0xFE00 (crt0 resets SP).
 *   3. Run cpu_execute in cycle chunks until cpu->halted, a timeout
 *      fires, or argv-specified --max-cycles is reached.
 *   4. Read 0xFD00..0xFD04 from RAM (KOS_TEST_RESULT + KOS_TEST_STATUS,
 *      see tests/corpus/kos_test.h) and print a single parseable line:
 *          status=<0|1|2> result=<int32> cycles=<n> halted=<0|1>
 *      Exit 0 if the program halted and status=OK; non-zero otherwise.
 *
 * The shell harness compares the "result=..." field between kcc and
 * kos-cc builds. Anything about how the result is computed or printed
 * stays inside the compiler-under-test; the runner never interprets.
 */

#include <z80e/core/cpu.h>
#include <z80e/log/log.h>
#include <z80e/ti/asic.h>

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LOAD_ADDR       0x0100
#define RESULT_ADDR     0xFD00
#define STATUS_ADDR     0xFD04
#define RESULT_END      0xFD10  /* reserved slot bytes, see kos_test.h */
#define MAX_LOAD_BYTES  (RESULT_ADDR - LOAD_ADDR)  /* 0xFC00 = 64512 */
#define DEFAULT_CYCLES  30000000  /* ~8 MHz-seconds — covers bench programs (deep
                                    recursion, long-arith chains) without
                                    needing per-test --max-cycles flags. */

static void silent_log(void *data, loglevel_t level, const char *part,
                       const char *message, va_list args) {
    (void)data; (void)level; (void)part; (void)message; (void)args;
}

static int load_flat_binary(asic_t *device, const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) {
        fprintf(stderr, "kos_runner: %s: %s\n", path, strerror(errno));
        return -1;
    }
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (size < 0) {
        fprintf(stderr, "kos_runner: %s: bad size %ld\n", path, size);
        fclose(f);
        return -1;
    }
    /* makebin emits a full 64K image padded with 0xFF; anything past
     * MAX_LOAD_BYTES would stomp the result cells or the stack top. We
     * silently truncate instead of failing so `.bin`s produced by the
     * standard sdld+makebin pipeline load cleanly. */
    size_t load = (size_t)size;
    if (load > MAX_LOAD_BYTES) load = MAX_LOAD_BYTES;
    size_t got = fread(device->mmu->ram + LOAD_ADDR, 1, load, f);
    fclose(f);
    if (got != load) {
        fprintf(stderr, "kos_runner: short read on %s\n", path);
        return -1;
    }
    return 0;
}

static void configure_flat_memory(asic_t *device) {
    /* Mirror zex.c: four all-RAM banks so the full 64K is writable.
     * Pages 0..3 of ram are directly used; flash is untouched. */
    for (int i = 0; i < 4; ++i) {
        device->mmu->banks[i].page  = i;
        device->mmu->banks[i].flash = 0;
    }
    device->cpu->registers.PC = LOAD_ADDR;
}

int main(int argc, char **argv) {
    long max_cycles = DEFAULT_CYCLES;
    const char *bin_path = NULL;

    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--max-cycles") == 0 && i + 1 < argc) {
            max_cycles = strtol(argv[++i], NULL, 0);
            if (max_cycles <= 0) max_cycles = DEFAULT_CYCLES;
        } else if (argv[i][0] == '-') {
            fprintf(stderr, "kos_runner: unknown flag %s\n", argv[i]);
            return 2;
        } else if (!bin_path) {
            bin_path = argv[i];
        } else {
            fprintf(stderr, "kos_runner: extra arg %s\n", argv[i]);
            return 2;
        }
    }
    if (!bin_path) {
        fprintf(stderr, "usage: kos_runner [--max-cycles N] <flat.bin>\n");
        return 2;
    }

    log_t *log = init_log_z80e(silent_log, NULL, L_ERROR);
    asic_t *device = asic_init(TI84p, log);
    if (!device) {
        fprintf(stderr, "kos_runner: asic_init failed\n");
        return 2;
    }

    configure_flat_memory(device);
    if (load_flat_binary(device, bin_path) != 0) {
        asic_free(device);
        return 2;
    }

    /* Pre-zero the full result region so a program that halts without
     * calling KOS_REPORT_* reports status=0 unambiguously. (This also
     * undoes any 0xFF bytes that makebin's 64K padding dumped into the
     * cells before we truncated the load.) */
    for (uint16_t a = RESULT_ADDR; a < RESULT_END; ++a) {
        cpu_write_byte(device->cpu, a, 0);
    }

    /* Chunk size controls cycle-count precision. cpu_execute returns
     * leftover cycles, but once the program halts it spins consuming
     * the rest of its chunk on 4-t-state HALT no-ops, so any halt
     * within a chunk inflates cycles_done by up to (chunk - 1). 100
     * gives ±100 t-state precision on a 30M budget — fine for bench
     * deltas while keeping outer-loop overhead minimal. */
    long cycles_done = 0;
    const int chunk = 100;
    while (cycles_done < max_cycles) {
        cpu_execute(device->cpu, chunk);
        cycles_done += chunk;
        if (device->cpu->halted) break;
    }

    int halted = device->cpu->halted ? 1 : 0;

    uint8_t b0 = cpu_read_byte(device->cpu, RESULT_ADDR + 0);
    uint8_t b1 = cpu_read_byte(device->cpu, RESULT_ADDR + 1);
    uint8_t b2 = cpu_read_byte(device->cpu, RESULT_ADDR + 2);
    uint8_t b3 = cpu_read_byte(device->cpu, RESULT_ADDR + 3);
    uint8_t status = cpu_read_byte(device->cpu, STATUS_ADDR);

    int32_t result = (int32_t)((uint32_t)b0
                            | ((uint32_t)b1 << 8)
                            | ((uint32_t)b2 << 16)
                            | ((uint32_t)b3 << 24));

    printf("status=%u result=%d cycles=%ld halted=%d\n",
           (unsigned)status, (int)result, cycles_done, halted);

    asic_free(device);

    if (!halted) return 3;
    if (status != 1) return 4;
    return 0;
}
