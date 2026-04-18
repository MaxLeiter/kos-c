//===-- Z80TargetInfo.cpp - Z80 Target Implementation ---------------------===//
//
// Part of kos-c. See docs/backend-design.md.
//
// Registers the Z80 target with LLVM's TargetRegistry. Runs via the
// LLVMInitializeZ80TargetInfo entry point, invoked by clients that pull
// in `llvm/Config/Targets.def` (e.g. `llc`, `llvm-mc`).
//
//===----------------------------------------------------------------------===//

#include "Z80.h"
#include "llvm/MC/TargetRegistry.h"
#include "llvm/TargetParser/Triple.h"

using namespace llvm;

Target &llvm::getTheZ80Target() {
  static Target TheZ80Target;
  return TheZ80Target;
}

extern "C" LLVM_EXTERNAL_VISIBILITY void LLVMInitializeZ80TargetInfo() {
  RegisterTarget<Triple::z80, /*HasJIT=*/false> X(
      getTheZ80Target(), "z80", "Zilog Z80 [8-bit]", "Z80");
}
