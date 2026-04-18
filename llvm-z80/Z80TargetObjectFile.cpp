//===-- Z80TargetObjectFile.cpp - Z80 Object File -------------------------===//
//
// Part of kos-c. See docs/backend-design.md §6.
//
//===----------------------------------------------------------------------===//

#include "Z80TargetObjectFile.h"

#include "llvm/BinaryFormat/ELF.h"
#include "llvm/IR/GlobalObject.h"
#include "llvm/IR/GlobalVariable.h"
#include "llvm/MC/MCContext.h"
#include "llvm/MC/MCSectionELF.h"
#include "llvm/MC/SectionKind.h"
#include "llvm/Target/TargetMachine.h"

using namespace llvm;

// The literal section names include the `.area ` prefix so that when
// Z80MCAsmInfo::shouldOmitSectionDirective returns true for them,
// MCSectionELF::printSwitchToSection emits
//     "\t<Name>\n"
// which becomes
//     "\t.area _CODE\n"
// — exactly what sdasz80 expects. A bit hacky, but it sidesteps the
// need for a custom MCSection subclass (MCContext doesn't expose a
// hook for one) and keeps the ELF TLOF's global-placement logic
// untouched.
void Z80TargetObjectFile::Initialize(MCContext &Ctx, const TargetMachine &TM) {
  TargetLoweringObjectFileELF::Initialize(Ctx, TM);

  TextSection = Ctx.getELFSection(".area _CODE", ELF::SHT_PROGBITS,
                                  ELF::SHF_ALLOC | ELF::SHF_EXECINSTR);
  DataSection = Ctx.getELFSection(".area _DATA", ELF::SHT_PROGBITS,
                                  ELF::SHF_ALLOC | ELF::SHF_WRITE);
  InitializedSection =
      Ctx.getELFSection(".area _INITIALIZED", ELF::SHT_PROGBITS,
                        ELF::SHF_ALLOC | ELF::SHF_WRITE);
  InitializerSection =
      Ctx.getELFSection(".area _INITIALIZER", ELF::SHT_PROGBITS,
                        ELF::SHF_ALLOC);
  BSSSection = Ctx.getELFSection(".area _BSS", ELF::SHT_NOBITS,
                                 ELF::SHF_ALLOC | ELF::SHF_WRITE);
  // Read-only / constant data goes to `_CODE` on KnightOS — the images
  // are flashed ROM, constants live next to code. Matches SDCC/KCC's
  // default when targeting ROM-based z80 systems.
  ReadOnlySection = TextSection;
}

MCSection *
Z80TargetObjectFile::SelectSectionForGlobal(const GlobalObject *GO,
                                            SectionKind Kind,
                                            const TargetMachine &TM) const {
  // Collapse most kinds to our SDCC-compatible areas. The writable
  // initialized-data split is completed by Z80AsmPrinter, which emits the
  // ROM image bytes into `_INITIALIZER` alongside the RAM slots here.
  if (Kind.isText())
    return TextSection;
  if (Kind.isBSS() || Kind.isCommon())
    return DataSection;
  if (Kind.isReadOnly())
    return ReadOnlySection;
  if (const auto *GV = dyn_cast<GlobalVariable>(GO); GV && GV->hasInitializer())
    return InitializedSection;
  return DataSection;
}
