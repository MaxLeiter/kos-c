//===-- Z80SmallConstAdd.cpp - Tiny add-const → INC/DEC peephole ---------===//
//
// Part of kos-c.
//
// At -O0 the type legalizer turns `n - 1` (i16) into `add i16, -1`, but
// the constant gets materialized into a register before the add fires
// because regallocfast can't fold immediates. The result is:
//
//     ld   bc, #-1        ; LD_rr_nn BC, -1   (3 bytes / 10 t-states)
//     add  hl, bc         ; ADD_HL_rr BC      (1 byte  / 11 t-states)
//
// when a single `dec hl` (1 byte / 6 t-states) would do. Same story for
// -2, -3, +1, +2, +3 (covering off-by-one fixups, decrement-by-N, and
// indexing). Each replacement saves 3 bytes / 15 t-states.
//
// Standard LLVM passes that catch this pattern (PeepholeOptimizer,
// MachineCombiner, InstrInfo::foldImmediate) are gated on opt-level >
// None and don't run at -O0. This pass is always-on and intentionally
// tiny.
//
// Scope: single basic block, post-RA, pre-emit. We only fire when the
// scratch register loaded with the immediate is dead after the ADD and
// when F (the only register ADD_HL_rr clobbers besides HL) is dead too.
// Without those two preconditions a DEC sequence isn't a true drop-in
// replacement.
//
//===----------------------------------------------------------------------===//

#include "Z80.h"
#include "Z80InstrInfo.h"
#include "Z80Subtarget.h"

#include "llvm/CodeGen/LivePhysRegs.h"
#include "llvm/CodeGen/MachineFunction.h"
#include "llvm/CodeGen/MachineFunctionPass.h"
#include "llvm/CodeGen/MachineInstr.h"
#include "llvm/CodeGen/MachineInstrBuilder.h"
#include "llvm/CodeGen/TargetRegisterInfo.h"
#include "llvm/Pass.h"

using namespace llvm;

#define DEBUG_TYPE "z80-small-const-add"

namespace llvm {
FunctionPass *createZ80SmallConstAddPass();
}

namespace {

class Z80SmallConstAdd final : public MachineFunctionPass {
public:
  static char ID;

  Z80SmallConstAdd() : MachineFunctionPass(ID) {}

  StringRef getPassName() const override {
    return "Z80 Small Const Add (INC/DEC peephole)";
  }

  bool runOnMachineFunction(MachineFunction &MF) override;

private:
  bool processMBB(MachineBasicBlock &MBB, const Z80InstrInfo &TII,
                  const TargetRegisterInfo &TRI);
};

} // namespace

char Z80SmallConstAdd::ID = 0;

// Maximum |delta| we'll inline as a chain of INC/DEC. Each INC/DEC is
// 1 byte / 6 t-states; the displaced LD_rr_nn + ADD_HL_rr is 4 bytes /
// 21 t-states. Break-even by bytes is N=4, by cycles is N=3, so we cap
// at 3 to always win on cycles (and tie or win on bytes).
static constexpr int64_t MaxStep = 3;

bool Z80SmallConstAdd::processMBB(MachineBasicBlock &MBB,
                                  const Z80InstrInfo &TII,
                                  const TargetRegisterInfo &TRI) {
  bool Changed = false;

  // Walk back-to-front. At each step the LivePhysRegs object describes
  // the registers live *after* the instruction we're about to inspect.
  // When we find an ADD_HL_rr, the LiveAfter snapshot at that point is
  // exactly what we need to decide whether F and the scratch reg are
  // dead after the ADD; the LD_rr_nn we want to fold lives one
  // instruction earlier (which we reach by peeking, not by stepping).
  LivePhysRegs LiveAfter(TRI);
  LiveAfter.addLiveOuts(MBB);

  for (auto MII = MBB.rbegin(), MIE = MBB.rend(); MII != MIE; ) {
    MachineInstr &MI = *MII;
    auto NextMII = std::next(MII);

    if (MI.getOpcode() != Z80::ADD_HL_rr || NextMII == MIE) {
      LiveAfter.stepBackward(MI);
      ++MII;
      continue;
    }

    MachineInstr &Prev = *NextMII;
    if (Prev.getOpcode() != Z80::LD_rr_nn) {
      LiveAfter.stepBackward(MI);
      ++MII;
      continue;
    }

    Register LDDst = Prev.getOperand(0).getReg();
    Register ADDSrc = MI.getOperand(0).getReg();
    if (LDDst != ADDSrc) {
      LiveAfter.stepBackward(MI);
      ++MII;
      continue;
    }

    const MachineOperand &Imm = Prev.getOperand(1);
    if (!Imm.isImm()) {
      LiveAfter.stepBackward(MI);
      ++MII;
      continue;
    }
    int64_t Delta = Imm.getImm();
    if (Delta == 0 || Delta > MaxStep || Delta < -MaxStep) {
      LiveAfter.stepBackward(MI);
      ++MII;
      continue;
    }

    // F must be dead after the ADD (DEC/INC don't update F.C/Z), and
    // the scratch register holding the constant must be dead too —
    // otherwise something downstream reads them and the rewrite isn't
    // a drop-in replacement.
    if (LiveAfter.contains(Z80::F) || LiveAfter.contains(ADDSrc)) {
      LiveAfter.stepBackward(MI);
      ++MII;
      continue;
    }

    unsigned Step = (Delta > 0) ? Z80::INC16r : Z80::DEC16r;
    int64_t Count = (Delta > 0) ? Delta : -Delta;
    DebugLoc DL = MI.getDebugLoc();

    // Insert before the ADD (which we then erase).
    for (int64_t k = 0; k < Count; ++k)
      BuildMI(MBB, MI, DL, TII.get(Step), Z80::HL).addReg(Z80::HL);

    // Restart the scan after a rewrite: liveness sets are stale and the
    // simplest correct move is a fresh pass over the block. Replacements
    // are rare enough that the cost is negligible.
    MI.eraseFromParent();
    Prev.eraseFromParent();
    return processMBB(MBB, TII, TRI) || true;
  }

  return Changed;
}

bool Z80SmallConstAdd::runOnMachineFunction(MachineFunction &MF) {
  const auto &ST = MF.getSubtarget<Z80Subtarget>();
  const Z80InstrInfo &TII = *ST.getInstrInfo();
  const TargetRegisterInfo &TRI = *ST.getRegisterInfo();

  bool Changed = false;
  for (MachineBasicBlock &MBB : MF)
    Changed |= processMBB(MBB, TII, TRI);
  return Changed;
}

namespace llvm {
FunctionPass *createZ80SmallConstAddPass() {
  return new Z80SmallConstAdd();
}
} // namespace llvm
