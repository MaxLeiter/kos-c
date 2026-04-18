//===-- Z80MachineFunctionInfo.h - Z80 per-function info --------*- C++ -*-===//
//
// Part of kos-c. See docs/backend-design.md, docs/abi.md.
//
// Per-MachineFunction scratch state for the Z80 backend. Currently only
// tracks frame-lowering bookkeeping; later milestones (interrupt
// handlers, varargs) hang additional fields here.
//
//===----------------------------------------------------------------------===//

#ifndef LLVM_LIB_TARGET_Z80_Z80MACHINEFUNCTIONINFO_H
#define LLVM_LIB_TARGET_Z80_Z80MACHINEFUNCTIONINFO_H

#include "llvm/CodeGen/MachineFunction.h"

namespace llvm {

class Z80MachineFunctionInfo : public MachineFunctionInfo {
  /// Whether the register allocator spilled at least one vreg in this
  /// function. Set by Z80FrameLowering::determineCalleeSaves.
  bool HasSpills = false;

  /// Whether the function contains fixed-size allocas (sets HasFP).
  bool HasAllocas = false;

  /// Whether any argument landed on the stack.
  bool HasStackArgs = false;

  /// Size in bytes of the prologue PUSHes issued for callee-saved
  /// registers. Prologue frame-size math subtracts this from the raw
  /// MFI stack size so `ADD HL, #-localsize` covers only locals.
  unsigned CalleeSavedFrameSize = 0;

  /// Frame index of the start of varargs (reserved for future use —
  /// varargs are off in v1, kept so the struct layout stays stable).
  int VarArgsFrameIndex = 0;

public:
  Z80MachineFunctionInfo() = default;

  Z80MachineFunctionInfo(const Function &F, const TargetSubtargetInfo *STI) {}

  MachineFunctionInfo *
  clone(BumpPtrAllocator &Allocator, MachineFunction &DestMF,
        const DenseMap<MachineBasicBlock *, MachineBasicBlock *> &Src2DstMBB)
      const override {
    return DestMF.cloneInfo<Z80MachineFunctionInfo>(*this);
  }

  bool getHasSpills() const { return HasSpills; }
  void setHasSpills(bool B) { HasSpills = B; }

  bool getHasAllocas() const { return HasAllocas; }
  void setHasAllocas(bool B) { HasAllocas = B; }

  bool getHasStackArgs() const { return HasStackArgs; }
  void setHasStackArgs(bool B) { HasStackArgs = B; }

  unsigned getCalleeSavedFrameSize() const { return CalleeSavedFrameSize; }
  void setCalleeSavedFrameSize(unsigned Sz) { CalleeSavedFrameSize = Sz; }

  int getVarArgsFrameIndex() const { return VarArgsFrameIndex; }
  void setVarArgsFrameIndex(int Idx) { VarArgsFrameIndex = Idx; }
};

} // end namespace llvm

#endif // LLVM_LIB_TARGET_Z80_Z80MACHINEFUNCTIONINFO_H
