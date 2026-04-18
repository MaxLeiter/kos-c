//===-- Z80MCAsmInfo.cpp - Z80 asm properties -----------------------------===//
//
// Part of kos-c. See docs/backend-design.md §6.
//
//===----------------------------------------------------------------------===//

#include "Z80MCAsmInfo.h"

#include "llvm/TargetParser/Triple.h"

using namespace llvm;

// sdasz80 dialect (ASxxxx-family) — matches what KCC emits. Reference:
//   KCC sample output in //probe4.asm (lines like `push\tix`,
//   `ld\tix,#0`, `.area _CODE`, `.globl _main`, `;`-style comments).
//
//   * CommentString          — sdasz80 uses `;` to end-of-line.
//   * CodePointerSize        — 16-bit flat address space.
//   * CalleeSaveStackSlotSize— 16-bit SP adjustment granularity
//                              (`PUSH IX` / `POP IX`).
//   * PrivateGlobalPrefix    — SDCC/KCC emits `00001$`-style local
//                              labels but for LLVM-generated temps we
//                              use `L` (no dot prefix — sdasz80 treats
//                              `.` as the location counter). Keeping
//                              it short also avoids collisions with
//                              KCC runtime symbols (which all start
//                              with `_`).
//   * PrivateLabelPrefix     — same as PrivateGlobalPrefix for
//                              consistency with the assembler's
//                              symbol rules.
//   * GlobalDirective        — `.globl` (matches KCC emission).
//   * SupportsDebugInformation = false (no DWARF through sdasz80).
//   * AlignmentIsInBytes     — sdasz80 `.ds`/`.blkb` are byte-sized.
//   * UsesELFSectionDirective… = false — no ELF.
//   * HasDotTypeDotSizeDirective = false — sdasz80 has no `.type` /
//     `.size`.
//   * WeakDirective / WeakRefDirective — sdasz80 has no weak symbols
//     for v1; leave defaults (null) so LLVM falls back cleanly.
//
// SYNTAX DECISION RECORD — sdasz80 dialect
//   Example of the emission shape this configures:
//     ; comment
//             .area _CODE
//             .globl _f
//     _f:
//             push    ix
//             ld      ix, #0
//             add     ix, sp
//             ld      l, (ix+4)
//             pop     ix
//             ret
//   This matches KCC gen.c output and is directly consumable by
//   sdasz80 → sdldz80 without any reformatter.
Z80MCAsmInfo::Z80MCAsmInfo(const Triple & /*TT*/,
                           const MCTargetOptions & /*Options*/) {
  CodePointerSize = 2;
  CalleeSaveStackSlotSize = 2;

  CommentString = ";";
  // ASxxxx convention: we keep the default SeparatorString ("$" — which
  // it also uses) so multi-statement lines work, though llc rarely
  // produces them.

  PrivateGlobalPrefix = "L";
  PrivateLabelPrefix = "L";

  GlobalDirective = "\t.globl\t";

  // sdasz80 has no `.zero`, `.type`, `.size`, `.weak`, `.ident`.
  HasDotTypeDotSizeDirective = false;
  HasSingleParameterDotFile = false;
  HasFunctionAlignment = false;
  HasIdentDirective = false;
  WeakDirective = nullptr;
  WeakRefDirective = nullptr;

  // Data directives — ASxxxx uses `.db` / `.dw` / `.ds`. LLVM's default
  // for `Data8bitsDirective` is `"\t.byte\t"`; override to match KCC.
  Data8bitsDirective = "\t.db\t";
  Data16bitsDirective = "\t.dw\t";
  // No 32/64-bit data directives in ASxxxx — LLVM will fall back to
  // emitting two `.dw` entries for wider data, which is what we want.
  Data32bitsDirective = nullptr;
  Data64bitsDirective = nullptr;

  // ASxxxx `.ds N` reserves N bytes of zeros in the current area.
  ZeroDirective = "\t.ds\t";
  AsciiDirective = "\t.ascii\t";
  AscizDirective = "\t.asciz\t";

  AlignmentIsInBytes = true;

  // No object / ELF / debug.
  SupportsDebugInformation = false;
  UsesELFSectionDirectiveForBSS = false;

  // ASxxxx accepts `#`-prefixed decimal and C-style hex; we emit C-style
  // (`#0x1234`) via the InstPrinter.
}

bool Z80MCAsmInfo::shouldOmitSectionDirective(StringRef Name) const {
  // The `.area _XXX` names installed by Z80TargetObjectFile encode the
  // directive keyword directly in the name. Returning true tells
  // MCSectionELF::printSwitchToSection to print the name verbatim
  // (`\t.area _CODE\n`) instead of wrapping it in `.section\t…`.
  if (Name.starts_with(".area "))
    return true;
  return MCAsmInfo::shouldOmitSectionDirective(Name);
}
