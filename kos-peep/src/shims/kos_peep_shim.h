/*
 * kos_peep_shim.h - SDCC shim for kos-peep
 *
 * Provides the tiny slice of SDCC's compiler surface that the vendored
 * peephole optimizer (SDCCpeeph.c, peep.c) needs to compile standalone.
 *
 * Part of kos-peep. Licensed GPL-2.0 (see LICENSE).
 */

#ifndef KOS_PEEP_SHIM_H
#define KOS_PEEP_SHIM_H

#include <assert.h>
#include <ctype.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#ifndef TRUE
#define TRUE true
#endif
#ifndef FALSE
#define FALSE false
#endif

#define STRCASECMP strcasecmp
#define STRNCASECMP strncasecmp
#define SNPRINTF snprintf
#define DIM(a) (sizeof(a) / sizeof((a)[0]))

#define SDCC_SYMNAME_MAX 64
#define SDCC_NAME_MAX (3 * SDCC_SYMNAME_MAX)

/* kos-peep: the peephole engine stores iCode/operand pointers on each
 * lineNode but only dereferences them inside `if (line->ic)` guards.
 * Since stdin asm carries no iCode metadata, every such pointer is
 * NULL at runtime and the dereferences are dead code. We still have
 * to satisfy the C type system, so give each of these structs a
 * concrete layout that matches the fields SDCCpeeph.c touches. The
 * actual memory is never allocated. */
typedef struct bitVect bitVect;
typedef struct dbuf_s dbuf_s;

typedef struct symbol {
  char *rname;
  unsigned int isspilt : 1;
} symbol;

typedef struct operand {
  unsigned int isvolatile : 1;
  /* Reserved for OP_SYMBOL(op) expansion (see macros below). */
  void *operand_payload;
} operand;

typedef struct sym_link sym_link;

typedef struct iCode {
  int op;
} iCode;

typedef struct asmLineNodeBase {
  int size;
  bitVect *regsRead;
  bitVect *regsWritten;
} asmLineNodeBase;

typedef struct lineNode_s {
  char *line;
  iCode *ic;
  unsigned int isInline : 1;
  unsigned int isComment : 1;
  unsigned int isDebug : 1;
  unsigned int isLabel : 1;
  unsigned int visited : 1;
  asmLineNodeBase *aln;
  struct lineNode_s *prev;
  struct lineNode_s *next;
} lineNode;

/* Minimal options struct; only the fields consulted by the peephole
 * engine are present. */
typedef struct {
  int nopeep;
  int noPeepComments;
  int peepReturn;
  char *peep_file;
  int xram_movc;
  int acall_ajmp;
} kp_options_t;

extern kp_options_t options;

/* Minimal port struct — only the peep substruct plus target name are
 * consulted. */
typedef struct {
  const char *target;
  struct {
    char *default_rules;
    int (*getSize)(lineNode *line);
    bitVect *(*getRegsRead)(lineNode *line);
    bitVect *(*getRegsWritten)(lineNode *line);
    bool (*deadMove)(const char *reg, lineNode *currPl, lineNode *head);
    bool (*notUsed)(const char *reg, lineNode *currPl, lineNode *head);
    bool (*canAssign)(const char *op1, const char *op2, const char *op3);
    bool (*notUsedFrom)(const char *reg, const char *label, lineNode *head);
  } peep;
} kp_port_t;

extern kp_port_t *port;

/* Z80 sub-target flags. kos-peep targets vanilla z80 only. */
typedef struct {
  int sub;
  int reserveIY;
  int calleeSavesBC;
  int noOmitFramePtr;
} kp_z80_opts_t;
extern kp_z80_opts_t z80_opts;

#define SUB_Z80 0
#define SUB_Z180 1
#define SUB_R2K 2
#define SUB_R3KA 3
#define SUB_GBZ80 4
#define SUB_TLCS90 5

#define IS_Z180 (z80_opts.sub == SUB_Z180)
#define IS_R2K (z80_opts.sub == SUB_R2K)
#define IS_R3KA (z80_opts.sub == SUB_R3KA)
#define IS_RAB (IS_R2K || IS_R3KA)
#define IS_GB (z80_opts.sub == SUB_GBZ80)
#define IS_TLCS90 (z80_opts.sub == SUB_TLCS90)
#define IY_RESERVED (z80_opts.reserveIY)

/* SDCC icode constants that SDCCpeeph.c tests against pl->ic->op.
 * Since we never have an iCode, these comparisons are always false —
 * any value not-equal to the reachable ->op values works. */
#define JUMPTABLE 1
#define FUNCTION 2
#define IFX 3

/* SDCC icode accessors. Guarded by `pl->ic &&` at every callsite, so
 * they expand to constant NULLs that the compiler can type-check but
 * that are never actually evaluated at runtime. */
#define IC_JTLABELS(ic) ((set *)NULL)
#define IC_COND(ic) ((operand *)NULL)
#define IC_JTCOND(ic) ((operand *)NULL)
#define IC_LEFT(ic) ((operand *)NULL)
#define IC_RIGHT(ic) ((operand *)NULL)
#define IC_RESULT(ic) ((operand *)NULL)
#define IS_SYMOP(op) (0)
#define OP_SYMBOL(op) ((symbol *)NULL)
#define SPIL_LOC(op) ((symbol *)NULL)

/* SDCC error shims — errors from the peephole engine are either
 * debug noise or truly internal. Print to stderr and continue. */
#define E_INTERNAL_ERROR 0
#define E_OUT_OF_MEM 0
#define W_UNRECOGNIZED_ASM 0
#define W_INTERNAL_ERROR 0

void kp_werror(int code, ...);
void kp_werrorfl(const char *file, int line, int code, ...);
#define werror kp_werror
#define werrorfl kp_werrorfl

/* strncatz — safe strncat that always NUL-terminates. */
char *strncatz(char *dest, const char *src, size_t n);

/* SDCC gen.c helpers the engine uses to splice in replacement lines
 * parsed from rule text. Provided by kos_peep_shim.c. */
lineNode *newLineNode(const char *line);
lineNode *connectLine(lineNode *pl1, lineNode *pl2);

/* SDCC asserts that abort on failure. */
#define wassertl(cond, msg)                                                    \
  do {                                                                         \
    if (!(cond)) {                                                             \
      fprintf(stderr, "kos-peep: assertion failed: %s\n", msg);                \
      abort();                                                                 \
    }                                                                          \
  } while (0)
#define wassert(cond) wassertl(cond, #cond)

/* The generic set, hashtable, and allocator types from SDCC live here
 * so the vendored sources can compile. */
#include "../vendor/SDCCset.h"
#include "../vendor/SDCChasht.h"
#include "../vendor/newalloc.h"

/* The peephole engine's public entry points. Declared here instead of
 * pulling in SDCCgen.h / SDCCpeeph.h from the vendor tree so callers
 * use kos-peep's ABI only. */
#include "../vendor/SDCCpeeph.h"
#include "../vendor/peep.h"

#endif /* KOS_PEEP_SHIM_H */
