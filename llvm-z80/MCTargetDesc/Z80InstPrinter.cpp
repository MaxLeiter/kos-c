//===-- Z80InstPrinter.cpp - Convert Z80 MCInst to assembly syntax --------===//
//
// Part of kos-c. See docs/backend-design.md §6.
//
// SYNTAX NOTES (sdasz80 / ASxxxx):
//   * Immediates on instructions (not directives) are `#`-prefixed and
//     hex uses C `0x` form: `ld a, #0x42`. Matches KCC `ld\tix,#0`.
//   * Memory forms used by Z80:
//       (HL)         — tablegen-embedded in the AsmString, operand is
//                      just `hl` which gets printed via the reg name.
//       (IX+d) / (IY+d) — the AsmString for LD8rIdx etc. is
//                      `"ld\t$dst, ($base + $disp)"`; operand 0 is the
//                      base reg (printed via printOperand) and operand
//                      1 the signed displacement via printS8Disp.
//       (nn)         — absolute; the addr is a 16-bit imm or symbol
//                      printed via printOperand (no `#` on absolute
//                      addresses — matches KCC's `ld a,(_global)`
//                      emission).
//   * Branch targets (`jp`, `jr`, `call`) are plain symbols, no `#`.
//   * Condition codes: lower-case two-letter (`nz`, `z`, `nc`, `c`,
//     `po`, `pe`, `p`, `m`) — the encoding used by both KCC and
//     sdasz80.
//
//===----------------------------------------------------------------------===//

#include "Z80InstPrinter.h"

#include "MCTargetDesc/Z80MCTargetDesc.h"

#include "llvm/MC/MCAsmInfo.h"
#include "llvm/MC/MCExpr.h"
#include "llvm/MC/MCInst.h"
#include "llvm/MC/MCInstrDesc.h"
#include "llvm/MC/MCInstrInfo.h"
#include "llvm/MC/MCRegisterInfo.h"
#include "llvm/Support/ErrorHandling.h"
#include "llvm/Support/Format.h"
#include "llvm/Support/raw_ostream.h"

#define DEBUG_TYPE "asm-printer"

namespace llvm {

// Pulls in Z80InstPrinter::printInstruction / getMnemonic / getRegisterName.
#include "Z80GenAsmWriter.inc"

void Z80InstPrinter::printInst(const MCInst *MI, uint64_t Address,
                               StringRef Annot, const MCSubtargetInfo & /*STI*/,
                               raw_ostream &O) {
  printInstruction(MI, Address, O);
  printAnnotation(O, Annot);
}

void Z80InstPrinter::printOperand(const MCInst *MI, unsigned OpNo,
                                  raw_ostream &O) {
  const MCOperand &Op = MI->getOperand(OpNo);

  if (Op.isReg()) {
    O << getRegisterName(Op.getReg());
    return;
  }

  if (Op.isImm()) {
    // `#`-prefixed immediate. sdasz80 accepts decimal or `0x…` hex with
    // an optional leading `-`. We emit:
    //   * positives → `#0xNN` (hex, matches KCC's `immedword = 0x%04X`
    //     emission at mappings.i:280-283, keeps addresses readable).
    //   * negatives → `#-N` signed decimal (matches KCC's
    //     `emit2("ld hl,#%d", n)` at gen.c:2584; unambiguous to the
    //     assembler which then sign-extends to the operand width).
    // This path is also hit for addresses printed inside `(…)` by the
    // tablegen printer; sdasz80 accepts `#0xNN` there too — compare
    // KCC's occasional `ld a,(#_x)` emissions.
    int64_t V = Op.getImm();
    if (V < 0)
      O << '#' << V;
    else
      O << '#' << format_hex(static_cast<uint64_t>(V), 0, /*Upper=*/false);
    return;
  }

  if (Op.isExpr()) {
    // Symbol / expression operand: printed via the asm-info's expr printer
    // so PrivateGlobalPrefix etc. kick in. No `#` — sdasz80 wants
    // `call _foo`, not `call #_foo`. Immediate-value contexts
    // (`ld rr, #sym`) use a dedicated `printImm16` method (see below)
    // that prepends `#`.
    MAI.printExpr(O, *Op.getExpr());
    return;
  }

  llvm_unreachable("Unknown operand kind in printOperand");
}

// Immediate-value operand for `ld rr, #nn` / `ld r, #n` style instructions.
// sdasz80 requires the `#` prefix on the value-form immediate even when
// the immediate is a symbol expression (`ld de, #_sym+1`), unlike
// memory-form addresses (`ld hl, (_sym)`) which take a bare symbol.
// printOperand handles the memory-form case; this helper is selected via
// PrintMethod on the immediate-value operand classes below.
void Z80InstPrinter::printImm16(const MCInst *MI, unsigned OpNo,
                                raw_ostream &O) {
  const MCOperand &Op = MI->getOperand(OpNo);
  if (Op.isImm()) {
    int64_t V = Op.getImm();
    if (V < 0)
      O << '#' << V;
    else
      O << '#' << format_hex(static_cast<uint64_t>(V), 0, /*Upper=*/false);
    return;
  }
  if (Op.isExpr()) {
    O << '#';
    MAI.printExpr(O, *Op.getExpr());
    return;
  }
  llvm_unreachable("Unknown operand kind in printImm16");
}

void Z80InstPrinter::printImm8(const MCInst *MI, unsigned OpNo,
                               raw_ostream &O) {
  printImm16(MI, OpNo, O);
}

// Condition code immediate. Encoding per Z80InstrInfo.td comment:
//   NZ=0, Z=1, NC=2, C=3, PO=4, PE=5, P=6, M=7.
// Spelled lower-case to match KCC's output (e.g. `jp\tnz,_L1`).
void Z80InstPrinter::printCondCode(const MCInst *MI, unsigned OpNo,
                                   raw_ostream &O) {
  static const char *const CCNames[8] = {"nz", "z",  "nc", "c",
                                         "po", "pe", "p",  "m"};
  const MCOperand &Op = MI->getOperand(OpNo);
  assert(Op.isImm() && "Condition code must be an immediate");
  int64_t V = Op.getImm();
  assert(V >= 0 && V < 8 && "Invalid Z80 condition code");
  O << CCNames[V];
}

// Signed 8-bit displacement for (IX+d) / (IY+d). sdasz80 convention:
// the sign and `#`-prefixed hex are both accepted; KCC typically emits
// `(ix+4)` (bare decimal, no `#`). For consistency with KCC's output
// we emit a signed decimal with explicit `+` / `-`, no `#` — sdasz80
// treats that as a 2's-complement byte.
void Z80InstPrinter::printS8Disp(const MCInst *MI, unsigned OpNo,
                                 raw_ostream &O) {
  const MCOperand &Op = MI->getOperand(OpNo);
  if (Op.isImm()) {
    // The AsmString embeds this as `$disp($base)`, so positives print
    // bare (`4(ix)`) and negatives keep the `-` sign (`-4(ix)`). A
    // leading `+` is rejected by sdasz80 in this position.
    int8_t D = static_cast<int8_t>(Op.getImm() & 0xff);
    O << static_cast<int>(D);
    return;
  }
  if (Op.isExpr()) {
    MAI.printExpr(O, *Op.getExpr());
    return;
  }
  llvm_unreachable("Unknown operand kind in printS8Disp");
}

// JR / JR cc target — absolute in the MCInst (the BranchRelaxation pass,
// when it lands in M4, computes the PC-relative displacement). For v1
// isel never emits JR so this is rarely exercised; when it is, we print
// the symbol directly.
void Z80InstPrinter::printPCRelImm(const MCInst *MI, uint64_t /*Address*/,
                                   unsigned OpNo, raw_ostream &O) {
  const MCOperand &Op = MI->getOperand(OpNo);
  if (Op.isImm()) {
    O << '#';
    int64_t V = Op.getImm();
    if (V < 0)
      O << '-' << format_hex(static_cast<uint64_t>(-V), 0, false);
    else
      O << format_hex(static_cast<uint64_t>(V), 0, false);
    return;
  }
  if (Op.isExpr()) {
    MAI.printExpr(O, *Op.getExpr());
    return;
  }
  llvm_unreachable("Unknown operand kind in printPCRelImm");
}

} // end namespace llvm
