/*
 * main.c - kos-peep CLI driver.
 *
 * Reads z80 assembly from stdin, applies KCC's peephole rules, writes
 * the result to stdout. Part of kos-peep. Licensed GPL-2.0.
 */

#include "shims/kos_peep_shim.h"
#include "vendor/SDCCpeeph.h"
#include "vendor/newalloc.h"

#include <ctype.h>

/* Syntax-normalize IX/IY indexed operands.
 *
 * kos-cc (LLVM Z80 AsmPrinter) emits SDASZ80-style `N(ix)` / `N(iy)`.
 * KCC's peephole rules in rules/peeph-z80.def are written in SDCC's
 * `(ix + N)` / `(iy + N)` form; without a rewrite, ~53 IX/IY-bearing
 * rules never match kos-cc output. We rewrite the line in-place before
 * peepHole sees it, then reverse the rewrite before writing to stdout
 * (sdasz80 accepts only the `N(ix)` form).
 *
 * Rewrites are confined to tokens of the shape <num>(ix) / <num>(iy)
 * where <num> is an optional sign + optional `0x` + hex/decimal digits.
 * Anything else is left untouched.
 *
 * Returns a newly-allocated string; caller owns it.
 */
static char *rewrite_ix_to_sdcc(const char *in) {
  size_t len = strlen(in);
  /* Worst case: "<num>(ix)" => "(ix + <num>)" adds 4 chars per token
   * ("(" + "i[xy]" + " + " + <num> + ")" vs "<num>(i[xy])"). A simple
   * 3× cap is safe. */
  size_t cap = len * 3 + 16;
  char *out = Safe_malloc(cap);
  size_t o = 0;
  size_t i = 0;
  while (i < len) {
    /* Look for a number-prefix followed by "(ix)" or "(iy)". A number
     * here is: optional '-' or '+', optional "0x"/"0X", then hex digits. */
    size_t num_start = i;
    size_t p = i;
    if (p < len && (in[p] == '-' || in[p] == '+')) p++;
    int had_hex_prefix = 0;
    if (p + 1 < len && in[p] == '0' && (in[p+1] == 'x' || in[p+1] == 'X')) {
      p += 2;
      had_hex_prefix = 1;
    }
    size_t digits_start = p;
    while (p < len && isxdigit((unsigned char)in[p])) p++;
    int has_digits = p > digits_start;
    /* Plain decimal is fine too (isxdigit accepts 0-9); guard against
     * matching identifiers that happen to start with hex-letters: we
     * required either a sign, a hex prefix, or that the preceding char
     * isn't an identifier char. */
    if (has_digits && p + 3 < len && in[p] == '(' &&
        (in[p+1] == 'i') && (in[p+2] == 'x' || in[p+2] == 'y') &&
        in[p+3] == ')') {
      /* Guard: if the preceding char is an ident char and we had neither
       * sign nor 0x, skip (avoid rewriting something like "fooD(ix)"). */
      int preceded_by_ident = 0;
      if (num_start > 0) {
        char c = in[num_start - 1];
        if (isalnum((unsigned char)c) || c == '_' || c == '$')
          preceded_by_ident = 1;
      }
      int had_sign = (in[num_start] == '-' || in[num_start] == '+');
      if (!preceded_by_ident || had_sign || had_hex_prefix) {
        /* Emit "(ix + <num>)". */
        out[o++] = '(';
        out[o++] = 'i';
        out[o++] = in[p+2];
        out[o++] = ' ';
        out[o++] = '+';
        out[o++] = ' ';
        for (size_t k = num_start; k < p; k++) out[o++] = in[k];
        out[o++] = ')';
        i = p + 4;
        continue;
      }
    }
    out[o++] = in[i++];
  }
  out[o] = '\0';
  return out;
}

/* Reverse of rewrite_ix_to_sdcc: convert "(ix + N)" and "(ix - N)" back
 * to "N(ix)" / "-N(ix)" for sdasz80. Also handles plain "(ix)" by
 * preserving it (no displacement form). */
static char *rewrite_ix_to_sdas(const char *in) {
  size_t len = strlen(in);
  size_t cap = len + 16;
  char *out = Safe_malloc(cap);
  size_t o = 0;
  size_t i = 0;
  while (i < len) {
    /* Look for "(ix" or "(iy" — then either "+ N)", "- N)", or ")". */
    if (i + 3 < len && in[i] == '(' && in[i+1] == 'i' &&
        (in[i+2] == 'x' || in[i+2] == 'y')) {
      char xy = in[i+2];
      size_t p = i + 3;
      /* Skip optional whitespace. */
      while (p < len && (in[p] == ' ' || in[p] == '\t')) p++;
      if (p < len && in[p] == ')') {
        /* Bare "(ix)"/"(iy)" — leave as-is. */
        out[o++] = '(';
        out[o++] = 'i';
        out[o++] = xy;
        out[o++] = ')';
        i = p + 1;
        continue;
      }
      if (p < len && (in[p] == '+' || in[p] == '-')) {
        char sign = in[p];
        p++;
        while (p < len && (in[p] == ' ' || in[p] == '\t')) p++;
        size_t num_start = p;
        /* Accept optional sign on the number itself (e.g., "+ -4"). */
        if (p < len && (in[p] == '-' || in[p] == '+')) p++;
        if (p + 1 < len && in[p] == '0' && (in[p+1] == 'x' || in[p+1] == 'X'))
          p += 2;
        size_t digits_start = p;
        while (p < len && isxdigit((unsigned char)in[p])) p++;
        if (p > digits_start && p < len && in[p] == ')') {
          /* Emit "<sign-adjusted-num>(ix)". We need to compose the
           * displacement: combine the outer sign with any inner sign
           * inside the bracket. */
          int neg = (sign == '-');
          size_t k = num_start;
          if (k < p && (in[k] == '-' || in[k] == '+')) {
            if (in[k] == '-') neg = !neg;
            k++;
          }
          if (neg) out[o++] = '-';
          for (; k < p; k++) out[o++] = in[k];
          out[o++] = '(';
          out[o++] = 'i';
          out[o++] = xy;
          out[o++] = ')';
          i = p + 1;
          continue;
        }
      }
    }
    out[o++] = in[i++];
  }
  out[o] = '\0';
  return out;
}

extern void kos_peep_set_rules(char *rules_text);

/* The baked-in peephole rules, produced at build time from
 * rules/peeph-z80.def + rules/peeph.def by the peeph.awk transformer. */
static char _kos_peep_rules[] = {
#include "peeph-z80.rul"
#include "peeph.rul"
};

/* Slurp stdin into a heap buffer. */
static char *read_all_stdin(size_t *out_len) {
  size_t cap = 4096, len = 0;
  char *buf = Safe_malloc(cap);
  for (;;) {
    if (len + 1 >= cap) {
      cap *= 2;
      buf = Safe_realloc(buf, cap);
    }
    size_t n = fread(buf + len, 1, cap - 1 - len, stdin);
    len += n;
    if (n == 0)
      break;
  }
  buf[len] = '\0';
  if (out_len)
    *out_len = len;
  return buf;
}

/* Build a doubly-linked lineNode list from a newline-separated asm
 * blob.
 *
 * KCC stores each lineNode's line text WITHOUT leading whitespace —
 * the tab is prepended at write time (see SDCCgen.c printLine). Many
 * of the engine's string-match predicates (ISINST, z80SurelyReturns,
 * rule matchLine) assume that invariant, so we strip leading tabs and
 * spaces here and reattach them in write_line_list. */
static lineNode *build_line_list(char *text) {
  lineNode *head = NULL, *tail = NULL;
  char *p = text;
  while (*p) {
    char *nl = strchr(p, '\n');
    size_t raw_len = nl ? (size_t)(nl - p) : strlen(p);

    char *raw = p;
    size_t len = raw_len;

    /* Trim a trailing \r if we're reading CRLF input. */
    if (len > 0 && raw[len - 1] == '\r')
      len--;

    /* Strip leading ws — but remember whether there was any, so blank
     * lines stay distinguishable. */
    size_t leading = 0;
    while (leading < len && (raw[leading] == ' ' || raw[leading] == '\t'))
      leading++;
    bool was_indented = leading > 0;

    size_t body_len = len - leading;
    char *raw_body = Safe_malloc(body_len + 1);
    memcpy(raw_body, raw + leading, body_len);
    raw_body[body_len] = '\0';

    /* Normalize IX/IY indexing from SDASZ80 `N(ix)` to SDCC-rule
     * `(ix + N)` so the baked-in peephole rules match. Reversed at
     * write time. */
    char *line = rewrite_ix_to_sdcc(raw_body);
    Safe_free(raw_body);

    lineNode *ln = Safe_alloc(sizeof(lineNode));
    ln->line = line;
    ln->ic = NULL;
    ln->aln = NULL;
    ln->prev = tail;
    ln->next = NULL;

    /* Classify. KCC marks directives & pragmas (unindented, not ending
     * in ':') as inline-assembler so the peephole engine skips them. */
    if (body_len == 0) {
      ln->isComment = 1;
    } else if (line[0] == ';') {
      ln->isComment = 1;
    } else {
      const char *lbl_start;
      int lbl_len;
      if (isLabelDefinition(line, &lbl_start, &lbl_len, FALSE)) {
        ln->isLabel = 1;
      } else if (!was_indented) {
        /* Unindented non-label lines are assembler directives
         * (.module, .area, .globl, etc). Peephole engine must not
         * rewrite or reason across them. */
        ln->isInline = 1;
      }
    }

    if (!head) {
      head = ln;
    } else {
      tail->next = ln;
    }
    tail = ln;

    if (!nl)
      break;
    p = nl + 1;
  }
  return head;
}

static void write_line_list(lineNode *head, FILE *out) {
  for (lineNode *ln = head; ln; ln = ln->next) {
    /* Re-indent instructions; labels, comments, and directives stay
     * flush-left. Matches SDCCgen.c printLine. */
    if (!ln->isComment && !ln->isLabel && !ln->isInline && ln->line[0])
      fputc('\t', out);
    /* Reverse the SDCC-syntax normalization applied in build_line_list
     * so sdasz80 gets the `N(ix)` form it expects. */
    char *emit = rewrite_ix_to_sdas(ln->line);
    fputs(emit, out);
    Safe_free(emit);
    fputc('\n', out);
  }
}

int main(int argc, char **argv) {
  /* Flags: -v verbose werror routing, -h help. */
  for (int i = 1; i < argc; i++) {
    if (!strcmp(argv[i], "-v")) {
      /* handled by shim via env var; also set it here */
      setenv("KOS_PEEP_VERBOSE", "1", 0);
    } else if (!strcmp(argv[i], "-h") || !strcmp(argv[i], "--help")) {
      fprintf(stderr,
              "kos-peep: z80 peephole optimizer (extracted from KCC)\n"
              "usage: kos-peep [-v] < input.s > output.s\n"
              "env:   KOS_PEEP_VERBOSE=1  -- surface engine diagnostics\n");
      return 0;
    } else {
      fprintf(stderr, "kos-peep: unknown arg '%s' (see -h)\n", argv[i]);
      return 2;
    }
  }

  char *text = read_all_stdin(NULL);
  lineNode *head = build_line_list(text);

  /* Wire the baked-in rules into port.peep.default_rules, then load. */
  kos_peep_set_rules(_kos_peep_rules);
  initPeepHole();

  /* KCC runs peepHole once per function (backend/gen.c genZ80Code).
   * That matters because the engine's labelHash has list scope, so
   * duplicate per-function labels like `00101$:` would collide across
   * functions and block dead-label elimination. We mirror that by
   * chopping the line list at each `.function` directive, running the
   * engine on each chunk independently, then re-joining. */
  lineNode *result_head = NULL, *result_tail = NULL;
  lineNode *cur = head;
  while (cur) {
    /* Collect one segment up to and NOT including the next boundary. */
    lineNode *seg = cur;
    lineNode *seg_last = cur;
    while (seg_last->next &&
           !(seg_last->next->isInline && seg_last->next->line &&
             strncmp(seg_last->next->line, ".function", 9) == 0))
      seg_last = seg_last->next;
    lineNode *after = seg_last->next;

    /* Detach segment. */
    seg_last->next = NULL;
    seg->prev = NULL;

    peepHole(&seg);

    /* Append to result. Walk to the new tail. */
    lineNode *new_tail = seg;
    while (new_tail->next)
      new_tail = new_tail->next;

    if (!result_head) {
      result_head = seg;
      result_tail = new_tail;
    } else {
      result_tail->next = seg;
      seg->prev = result_tail;
      result_tail = new_tail;
    }

    /* If we stopped AT a .function directive, emit it verbatim and
     * skip it. We already detached after=seg_last->next but haven't
     * touched it yet. */
    if (after && after->isInline && after->line &&
        strncmp(after->line, ".function", 9) == 0) {
      after->prev = NULL;
      lineNode *next_after = after->next;
      after->next = NULL;
      result_tail->next = after;
      after->prev = result_tail;
      result_tail = after;
      cur = next_after;
    } else {
      cur = after;
    }
  }

  write_line_list(result_head, stdout);
  return 0;
}
