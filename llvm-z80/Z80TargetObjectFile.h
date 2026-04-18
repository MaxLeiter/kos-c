//===-- Z80TargetObjectFile.h - Z80 Object File ------------------*- C++ -*-===//
//
// Part of kos-c. See docs/backend-design.md §6.
//
// Custom TargetLoweringObjectFile that emits sdasz80-style `.area`
// directives instead of ELF `.text` / `.data` / `.bss`. Done by
// installing TextSection/DataSection/BSSSection with literal names
// `".area _CODE"` etc. and letting Z80MCAsmInfo's
// `shouldOmitSectionDirective` return true for those — the ELF section
// printer then emits `\t<name>\n` directly, producing `\t.area _CODE\n`.
//
//===----------------------------------------------------------------------===//

#ifndef LLVM_LIB_TARGET_Z80_Z80TARGETOBJECTFILE_H
#define LLVM_LIB_TARGET_Z80_Z80TARGETOBJECTFILE_H

#include "llvm/CodeGen/TargetLoweringObjectFileImpl.h"

namespace llvm {

class Z80TargetObjectFile : public TargetLoweringObjectFileELF {
  MCSection *InitializedSection = nullptr;
  MCSection *InitializerSection = nullptr;

public:
  void Initialize(MCContext &Ctx, const TargetMachine &TM) override;

  // v1 has no per-global placement logic — everything that would normally
  // go to `.rodata` lands in `_CODE` (ROM on KnightOS images) and writable
  // data is split like SDCC/KCC expect:
  //   * zero-init -> `_DATA`
  //   * nonzero-init RAM slots -> `_INITIALIZED`
  //   * ROM init bytes are emitted explicitly by Z80AsmPrinter into
  //     `_INITIALIZER`
  // Overriding these keeps SDCC/KCC's area partitioning convention in
  // effect rather than ELF's. `_BSS` is kept available for future use,
  // but the harness crt0 follows SDCC/KCC and zeroes `_DATA`, not `_BSS`.
  MCSection *SelectSectionForGlobal(const GlobalObject *GO, SectionKind Kind,
                                    const TargetMachine &TM) const override;

  MCSection *getInitializedSection() const { return InitializedSection; }
  MCSection *getInitializerSection() const { return InitializerSection; }
};

} // end namespace llvm

#endif // LLVM_LIB_TARGET_Z80_Z80TARGETOBJECTFILE_H
