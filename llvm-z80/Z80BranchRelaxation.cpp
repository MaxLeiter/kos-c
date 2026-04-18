//===-- Z80BranchRelaxation.cpp - Shrink JP to JR where legal ------------===//
//
// Part of kos-c. See docs/backend-design.md §5.
//
// v1 selects all branches as absolute JP / JP cc. Right before emission
// we can cheaply shrink those to JR / JR cc when the final block layout
// puts the target in range, recovering the common short-branch form
// without complicating DAG isel.
//
//===----------------------------------------------------------------------===//

#include "Z80InstrInfo.h"
#include "Z80Subtarget.h"

#include "llvm/ADT/DenseMap.h"
#include "llvm/CodeGen/MachineFunction.h"
#include "llvm/CodeGen/MachineFunctionPass.h"
#include "llvm/Pass.h"

using namespace llvm;

namespace llvm {
FunctionPass *createZ80BranchRelaxationPass();
}

namespace {

class Z80BranchRelaxation final : public MachineFunctionPass {
public:
  static char ID;

  Z80BranchRelaxation() : MachineFunctionPass(ID) {}

  StringRef getPassName() const override { return "Z80 Branch Relaxation"; }

  bool runOnMachineFunction(MachineFunction &MF) override {
    const Z80InstrInfo &TII = *MF.getSubtarget<Z80Subtarget>().getInstrInfo();
    bool Changed = false;

    for (;;) {
      DenseMap<const MachineBasicBlock *, uint64_t> BlockOffsets;
      uint64_t Offset = 0;
      for (const MachineBasicBlock &MBB : MF) {
        BlockOffsets[&MBB] = Offset;
        for (const MachineInstr &MI : MBB) {
          if (MI.isDebugInstr())
            continue;
          Offset += TII.getInstSizeInBytes(MI);
        }
      }

      bool LocalChange = false;
      for (MachineBasicBlock &MBB : MF) {
        uint64_t InstOffset = BlockOffsets[&MBB];
        for (MachineInstr &MI : MBB) {
          if (MI.isDebugInstr())
            continue;

          unsigned NewOpc = 0;
          unsigned TargetOp = 0;
          switch (MI.getOpcode()) {
          case Z80::JP:
            NewOpc = Z80::JR;
            TargetOp = 0;
            break;
          case Z80::JPcc:
            NewOpc = Z80::JRcc;
            TargetOp = 1;
            break;
          default:
            InstOffset += TII.getInstSizeInBytes(MI);
            continue;
          }

          if (!MI.getOperand(TargetOp).isMBB()) {
            InstOffset += TII.getInstSizeInBytes(MI);
            continue;
          }

          const MachineBasicBlock *Target = MI.getOperand(TargetOp).getMBB();
          int64_t Disp = static_cast<int64_t>(BlockOffsets[Target]) -
                         static_cast<int64_t>(InstOffset + 2);
          if (Disp >= -128 && Disp <= 127) {
            MI.setDesc(TII.get(NewOpc));
            LocalChange = true;
            Changed = true;
          }

          InstOffset += TII.getInstSizeInBytes(MI);
        }
      }

      if (!LocalChange)
        break;
    }

    return Changed;
  }
};

} // namespace

char Z80BranchRelaxation::ID = 0;

namespace llvm {
FunctionPass *createZ80BranchRelaxationPass() {
  return new Z80BranchRelaxation();
}
} // namespace llvm
