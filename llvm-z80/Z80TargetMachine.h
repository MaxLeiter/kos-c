//===-- Z80TargetMachine.h - Z80 Target Machine -----------------*- C++ -*-===//
//
// Part of kos-c. See docs/backend-design.md.
//
//===----------------------------------------------------------------------===//

#ifndef LLVM_LIB_TARGET_Z80_Z80TARGETMACHINE_H
#define LLVM_LIB_TARGET_Z80_Z80TARGETMACHINE_H

#include "Z80Subtarget.h"

#include "llvm/CodeGen/CodeGenTargetMachineImpl.h"
#include "llvm/IR/DataLayout.h"

#include <optional>

namespace llvm {

class Z80TargetMachine : public CodeGenTargetMachineImpl {
public:
  Z80TargetMachine(const Target &T, const Triple &TT, StringRef CPU,
                   StringRef FS, const TargetOptions &Options,
                   std::optional<Reloc::Model> RM,
                   std::optional<CodeModel::Model> CM, CodeGenOptLevel OL,
                   bool JIT);

  const Z80Subtarget *getSubtargetImpl() const { return &SubTarget; }
  const Z80Subtarget *getSubtargetImpl(const Function &) const override {
    return &SubTarget;
  }

  TargetLoweringObjectFile *getObjFileLowering() const override {
    return TLOF.get();
  }

  TargetPassConfig *createPassConfig(PassManagerBase &PM) override;

  MachineFunctionInfo *
  createMachineFunctionInfo(BumpPtrAllocator &Allocator, const Function &F,
                            const TargetSubtargetInfo *STI) const override;

private:
  std::unique_ptr<TargetLoweringObjectFile> TLOF;
  Z80Subtarget SubTarget;
};

} // end namespace llvm

#endif // LLVM_LIB_TARGET_Z80_Z80TARGETMACHINE_H
