//===-- Z80MCAsmInfo.h - Z80 asm properties ---------------------*- C++ -*-===//
//
// Part of kos-c. See docs/backend-design.md §6.
//
// Z80 MC asm info tuned for the sdasz80 / SDCC ASxxxx dialect that the
// KnightOS toolchain (`sdasz80`, `sdldz80`) consumes. This is the same
// assembler KCC emits to, so the directive spellings, comment char,
// symbol-mangling prefix, and data-directive names here all mirror
// KCC's `.asm` output (verified against `probe4.asm` and KCC's
// gen.c emitter).
//
//===----------------------------------------------------------------------===//

#ifndef LLVM_LIB_TARGET_Z80_MCTARGETDESC_Z80MCASMINFO_H
#define LLVM_LIB_TARGET_Z80_MCTARGETDESC_Z80MCASMINFO_H

#include "llvm/MC/MCAsmInfo.h"

namespace llvm {

class Triple;
class MCTargetOptions;

/// Asm-info for the Z80 target, configured for sdasz80 / ASxxxx syntax.
class Z80MCAsmInfo : public MCAsmInfo {
public:
  explicit Z80MCAsmInfo(const Triple &TT, const MCTargetOptions &Options);

  // Our TLOF installs section names like `.area _CODE` (with the
  // directive keyword baked into the name). Returning true here makes
  // MCSectionELF::printSwitchToSection emit `\t<name>\n` verbatim —
  // i.e. `\t.area _CODE\n` — instead of the ELF-default
  // `\t.section\t<name>...` shape. See Z80TargetObjectFile.cpp.
  bool shouldOmitSectionDirective(StringRef SectionName) const override;
};

} // end namespace llvm

#endif // LLVM_LIB_TARGET_Z80_MCTARGETDESC_Z80MCASMINFO_H
