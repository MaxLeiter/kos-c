//===-- Z80DeadFrameStoreElim.cpp - Drop write-only IX-relative spills ---===//
//
// Part of kos-c.
//
// At -O0 the fast register allocator reflexively spills incoming arg
// registers (BC/DE) into newly-minted frame slots even when nothing in
// the function ever reads them back. The result, in a typical leaf
// like sum7(int a..g), is a 12-byte / 76-t-state dead-spill block at
// entry:
//
//     ld -4(ix), c        ; spill BC, never reloaded
//     ld -3(ix), b
//     ld -6(ix), e        ; spill DE, never reloaded
//     ld -5(ix), d
//
// Standard LLVM dead-store elimination (DSE / MachineCSE) runs only
// at opt > None. This pass is always-on and tiny.
//
// Scope (very conservative; adding aliasing reasoning is beyond v1):
//   * Leaf only — non-leaf functions have callees that could read
//     arbitrary memory, including stack we've handed out a pointer to.
//   * Skip if the function has any memory op that isn't an IX/IY-base
//     load/store or a stack-pointer push/pop. Direct (nn) loads or
//     pointer dereferences via HL/BC/DE could alias frame slots.
//   * Skip if any frame index has its address taken (MFI flag) — a
//     pointer to a local could have been stashed into a register and
//     then dereferenced later.
//
// When safe, collect the set of (Base, Disp) actually loaded; any
// IX/IY-relative store to a slot outside that set is removed.
//
//===----------------------------------------------------------------------===//

#include "Z80.h"
#include "Z80InstrInfo.h"
#include "Z80Subtarget.h"

#include "llvm/ADT/DenseSet.h"
#include "llvm/CodeGen/MachineFrameInfo.h"
#include "llvm/CodeGen/MachineFunction.h"
#include "llvm/CodeGen/MachineFunctionPass.h"
#include "llvm/CodeGen/MachineInstr.h"
#include "llvm/CodeGen/TargetRegisterInfo.h"
#include "llvm/Pass.h"

using namespace llvm;

#define DEBUG_TYPE "z80-dead-frame-store-elim"

namespace llvm {
FunctionPass *createZ80DeadFrameStoreElimPass();
}

namespace {

class Z80DeadFrameStoreElim final : public MachineFunctionPass {
public:
  static char ID;

  Z80DeadFrameStoreElim() : MachineFunctionPass(ID) {}

  StringRef getPassName() const override {
    return "Z80 Dead Frame Store Elimination";
  }

  bool runOnMachineFunction(MachineFunction &MF) override;
};

} // namespace

char Z80DeadFrameStoreElim::ID = 0;

static bool isIdxLoad(const MachineInstr &MI) {
  switch (MI.getOpcode()) {
  case Z80::LD8rIdx:
    return true;
  default:
    return false;
  }
}

static bool isIdxStore(const MachineInstr &MI) {
  switch (MI.getOpcode()) {
  case Z80::LD8IdxR:
  case Z80::LD8IdxI:
    return true;
  default:
    return false;
  }
}

// Returns true if the instruction is one we know reads/writes memory but
// definitely doesn't alias our IX-relative frame slots (push/pop touch
// memory below SP, not the IX-relative region between SP and IX), or
// doesn't touch memory at all.
static bool isMemSafeForFrameAnalysis(const MachineInstr &MI) {
  if (!MI.mayLoadOrStore())
    return true;
  if (isIdxLoad(MI) || isIdxStore(MI))
    return true;
  // Push/pop adjust SP and write/read below SP — outside the IX region.
  switch (MI.getOpcode()) {
  case Z80::PUSH16r:
  case Z80::POP16r:
    return true;
  default:
    return false;
  }
}

bool Z80DeadFrameStoreElim::runOnMachineFunction(MachineFunction &MF) {
  const MachineFrameInfo &MFI = MF.getFrameInfo();

  // Leaf-only. A non-leaf can hand off a pointer to one of its locals
  // (in an arg register) and the callee can read/write it.
  if (MFI.hasCalls())
    return false;

  // Address-taken locals could be reached through any pointer in the
  // function. We rely on the per-MI memory-op survey below to catch
  // any escape (a pointer to a local would only be useful via a
  // non-IX-base load/store, which the survey rejects).
  if (MFI.isFrameAddressTaken())
    return false;

  // Survey: must see only IX/IY-base loads/stores and push/pop. Any
  // other memory access (LD (nn), LD (HL), LDIR, etc.) could alias.
  for (const MachineBasicBlock &MBB : MF)
    for (const MachineInstr &MI : MBB)
      if (!isMemSafeForFrameAnalysis(MI))
        return false;

  // Pass 1: collect (Base, Disp) of every IX/IY-relative load.
  using SlotKey = std::pair<unsigned, int64_t>;
  DenseSet<SlotKey> LoadedSlots;
  for (const MachineBasicBlock &MBB : MF)
    for (const MachineInstr &MI : MBB)
      if (isIdxLoad(MI)) {
        Register Base = MI.getOperand(1).getReg();
        int64_t Disp = MI.getOperand(2).getImm();
        LoadedSlots.insert({Base.id(), Disp});
      }

  // Pass 2: drop stores whose slot is never read.
  bool Changed = false;
  bool AnyStoresRemain = false;
  for (MachineBasicBlock &MBB : MF) {
    for (auto MII = MBB.begin(), MIE = MBB.end(); MII != MIE; ) {
      MachineInstr &MI = *MII++;
      if (!isIdxStore(MI))
        continue;
      Register Base = MI.getOperand(0).getReg();
      int64_t Disp = MI.getOperand(1).getImm();
      if (LoadedSlots.count({Base.id(), Disp})) {
        AnyStoresRemain = true;
        continue;
      }
      MI.eraseFromParent();
      Changed = true;
    }
  }

  // Pass 3: if no IX/IY-relative load or store survived, the entire
  // IX prologue/epilogue is dead weight. Strip every instruction
  // tagged FrameSetup/FrameDestroy. This handles the small-leaf case
  // where regallocfast only touched the frame for spills we just
  // killed — a function that ends up with zero genuine frame use
  // shouldn't pay the 7-byte / 44-t-state IX-setup tax.
  if (!LoadedSlots.empty() || AnyStoresRemain)
    return Changed;

  for (MachineBasicBlock &MBB : MF) {
    for (auto MII = MBB.begin(), MIE = MBB.end(); MII != MIE; ) {
      MachineInstr &MI = *MII++;
      if (MI.getFlag(MachineInstr::FrameSetup) ||
          MI.getFlag(MachineInstr::FrameDestroy)) {
        MI.eraseFromParent();
        Changed = true;
      }
    }
  }

  return Changed;
}

namespace llvm {
FunctionPass *createZ80DeadFrameStoreElimPass() {
  return new Z80DeadFrameStoreElim();
}
} // namespace llvm
