//===-- Z80MCTargetDesc.cpp - Z80 Target Descriptions ---------------------===//
//
// Part of kos-c. See docs/backend-design.md §6.
//
// Holds the MC-layer descriptor table definitions that the tablegen
// backends emit under GET_*_MC_DESC guards, plus the factory
// registrations the TargetMachine relies on (MCAsmInfo, MCInstrInfo,
// MCRegInfo, MCSubtargetInfo, MCInstPrinter).
//
// v1 emits text asm only. No MCCodeEmitter, no MCAsmBackend, no
// ELF/COFF streamer — LLVM's default asm-text path driven by
// Z80InstPrinter covers the AsmPrinter's needs.
//
//===----------------------------------------------------------------------===//

#include "Z80MCTargetDesc.h"
#include "Z80.h"
#include "Z80InstPrinter.h"
#include "Z80MCAsmInfo.h"

#include "llvm/MC/MCInstrInfo.h"
#include "llvm/MC/MCRegisterInfo.h"
#include "llvm/MC/MCSubtargetInfo.h"
#include "llvm/MC/TargetRegistry.h"
#include "llvm/Support/Compiler.h"

#define GET_INSTRINFO_MC_DESC
#define ENABLE_INSTR_PREDICATE_VERIFIER
#include "Z80GenInstrInfo.inc"

#define GET_REGINFO_MC_DESC
#include "Z80GenRegisterInfo.inc"

#define GET_SUBTARGETINFO_MC_DESC
#include "Z80GenSubtargetInfo.inc"

using namespace llvm;

static MCInstrInfo *createZ80MCInstrInfo() {
  auto *X = new MCInstrInfo();
  InitZ80MCInstrInfo(X);
  return X;
}

static MCRegisterInfo *createZ80MCRegisterInfo(const Triple & /*TT*/) {
  auto *X = new MCRegisterInfo();
  InitZ80MCRegisterInfo(X, /*RA=*/0);
  return X;
}

static MCSubtargetInfo *createZ80MCSubtargetInfo(const Triple &TT,
                                                 StringRef CPU, StringRef FS) {
  StringRef C = CPU.empty() ? StringRef("generic") : CPU;
  return createZ80MCSubtargetInfoImpl(TT, C, /*TuneCPU=*/C, FS);
}

static MCInstPrinter *createZ80MCInstPrinter(const Triple & /*T*/,
                                             unsigned SyntaxVariant,
                                             const MCAsmInfo &MAI,
                                             const MCInstrInfo &MII,
                                             const MCRegisterInfo &MRI) {
  if (SyntaxVariant == 0)
    return new Z80InstPrinter(MAI, MII, MRI);
  return nullptr;
}

extern "C" LLVM_EXTERNAL_VISIBILITY void LLVMInitializeZ80TargetMC() {
  Target &T = getTheZ80Target();
  RegisterMCAsmInfo<Z80MCAsmInfo> X(T);
  TargetRegistry::RegisterMCInstrInfo(T, createZ80MCInstrInfo);
  TargetRegistry::RegisterMCRegInfo(T, createZ80MCRegisterInfo);
  TargetRegistry::RegisterMCSubtargetInfo(T, createZ80MCSubtargetInfo);
  TargetRegistry::RegisterMCInstPrinter(T, createZ80MCInstPrinter);
  // No MCCodeEmitter / MCAsmBackend / object streamer — v1 is text-only.
}
