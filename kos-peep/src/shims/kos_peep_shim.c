/*
 * kos_peep_shim.c - stubs for SDCC globals pulled in by the vendored
 * peephole engine.
 *
 * Part of kos-peep. Licensed GPL-2.0.
 */

#include "kos_peep_shim.h"
#include "../vendor/peep.h"

/* Forward decls from the vendored peep.c; we wire them into the
 * port->peep substruct below so the engine can dispatch to them. */
extern int z80instructionSize(lineNode *pl);
extern bool z80notUsed(const char *what, lineNode *endPl, lineNode *head);
extern bool z80canAssign(const char *op1, const char *op2, const char *op3);
extern bool z80notUsedFrom(const char *what, const char *label, lineNode *head);

kp_options_t options = {
    .nopeep = 0,
    /* KCC's SDCCmain.c finalizeOptions flips this to 1 unless
     * --verbose-asm is set, matching our desired default. */
    .noPeepComments = 1,
    .peepReturn = -1, /* matches KCC default: return-peephole off */
    .peep_file = NULL,
    .xram_movc = 0,
    .acall_ajmp = 0,
};

kp_z80_opts_t z80_opts = {
    .sub = SUB_Z80,
    .reserveIY = 0,
    .calleeSavesBC = 0,
    .noOmitFramePtr = 0,
};

static kp_port_t z80_port = {
    .target = "z80",
    .peep =
        {
            .default_rules = NULL, /* filled in by kos_peep_init */
            .getSize = z80instructionSize,
            .getRegsRead = NULL,
            .getRegsWritten = NULL,
            .deadMove = NULL,
            .notUsed = z80notUsed,
            .canAssign = z80canAssign,
            .notUsedFrom = z80notUsedFrom,
        },
};

kp_port_t *port = &z80_port;

void kp_werror(int code, ...) {
  (void)code;
  /* Real SDCC emits numbered diagnostics. In kos-peep the engine only
   * triggers these in truly unexpected paths, so silence them unless
   * the user sets KOS_PEEP_VERBOSE. */
  static int checked;
  static int verbose;
  if (!checked) {
    verbose = getenv("KOS_PEEP_VERBOSE") != NULL;
    checked = 1;
  }
  if (verbose) {
    va_list ap;
    va_start(ap, code);
    fprintf(stderr, "kos-peep: werror(%d)\n", code);
    va_end(ap);
  }
}

void kp_werrorfl(const char *file, int line, int code, ...) {
  (void)file;
  (void)line;
  (void)code;
  static int checked;
  static int verbose;
  if (!checked) {
    verbose = getenv("KOS_PEEP_VERBOSE") != NULL;
    checked = 1;
  }
  if (verbose)
    fprintf(stderr, "kos-peep: werrorfl at %s:%d (%d)\n",
            file ? file : "<null>", line, code);
}

lineNode *newLineNode(const char *line) {
  lineNode *ln = calloc(1, sizeof(lineNode));
  if (!ln) {
    fprintf(stderr, "kos-peep: out of memory\n");
    exit(1);
  }
  ln->line = line ? strdup(line) : NULL;
  return ln;
}

lineNode *connectLine(lineNode *pl1, lineNode *pl2) {
  pl1->next = pl2;
  pl2->prev = pl1;
  return pl2;
}

char *strncatz(char *dest, const char *src, size_t n) {
  size_t dlen = strlen(dest);
  if (dlen + 1 >= n)
    return dest;
  size_t room = n - dlen - 1;
  size_t slen = strlen(src);
  if (slen > room)
    slen = room;
  memcpy(dest + dlen, src, slen);
  dest[dlen + slen] = '\0';
  return dest;
}

/* The engine's initPeepHole() reads port->peep.default_rules. Caller
 * sets this before calling initPeepHole(). */
void kos_peep_set_rules(char *rules_text) {
  port->peep.default_rules = rules_text;
}
