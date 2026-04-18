//===-- Z80.h - Top-level interface for Z80 target --------------*- C++ -*-===//
//
// Part of kos-c. See docs/backend-design.md.
//
//===----------------------------------------------------------------------===//

#ifndef LLVM_LIB_TARGET_Z80_Z80_H
#define LLVM_LIB_TARGET_Z80_Z80_H

#include "llvm/PassRegistry.h"
#include "llvm/Support/CodeGen.h"

namespace llvm {

class FunctionPass;
class PassRegistry;
class Target;
class Z80TargetMachine;

Target &getTheZ80Target();

// Constructs the SelectionDAG->DAG instruction-selection pass. Wired
// into the pass pipeline from Z80TargetMachine::addInstSelector.
FunctionPass *createZ80ISelDag(Z80TargetMachine &TM, CodeGenOptLevel OptLevel);

} // namespace llvm

#endif // LLVM_LIB_TARGET_Z80_Z80_H
