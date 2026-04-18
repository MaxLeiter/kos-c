//===-- Z80RedundantLoadElim.cpp - Drop dead reload-after-store ----------===//
//
// Part of kos-c.
//
// At -O0 the fast register allocator produces sequences shaped like:
//
//     ld -8(ix), e        ; LD8IdxR ix, -8, E
//     ld -7(ix), d        ; LD8IdxR ix, -7, D
//     ld -6(ix), c        ; LD8IdxR ix, -6, C
//     ld -5(ix), b        ; LD8IdxR ix, -5, B
//     ld e, -8(ix)        ; LD8rIdx E, ix, -8   ← redundant
//     ld d, -7(ix)        ; LD8rIdx D, ix, -7   ← redundant
//     ld c, -6(ix)        ; LD8rIdx C, ix, -6   ← redundant
//     ld b, -5(ix)        ; LD8rIdx B, ix, -5   ← redundant
//
// where the value loaded back is provably the same one that was just
// stored (no intervening write to either the slot or the register).
// We drop the reload. Each elimination saves 3 bytes / 19 t-states.
//
// The same allocator also emits a closely related pattern at every
// function entry: it spills the incoming arg regs (C/B for the i16
// in BC under kos-fastcall) and then reloads them into a *different*
// register pair (E/D) for the next use:
//
//     ld -6(ix), c        ; LD8IdxR ix, -6, C   ; spill BC arg
//     ld -5(ix), b
//     ld e, -6(ix)        ; LD8rIdx E, ix, -6   ; reload to DE
//     ld d, -5(ix)        ;
//
// The reload here can't be dropped (E/D didn't already hold the value)
// but it can be replaced by a 1-byte reg-to-reg copy `ld e, c` /
// `ld d, b` (4 t-states each vs. 19 for the IX-relative load). We keep
// the spill in place — a later use may legitimately need it from the
// slot, and proving otherwise costs more than the spill itself.
//
// Standard LLVM passes that catch this (PeepholeOptimizer, MachineCSE,
// DeadStoreElim) are all gated on opt-level > None and do not run at
// -O0. This pass is always-on and intentionally tiny.
//
// Scope: single basic block, post-RA, pre-emit. Linear scan; O(n) per
// MBB. Conservative invalidation on any write to the tracked register
// or slot, or on any call.
//
//===----------------------------------------------------------------------===//

#include "Z80.h"
#include "Z80InstrInfo.h"
#include "Z80Subtarget.h"

#include "llvm/ADT/SmallVector.h"
#include "llvm/CodeGen/MachineFunction.h"
#include "llvm/CodeGen/MachineFunctionPass.h"
#include "llvm/CodeGen/MachineInstr.h"
#include "llvm/CodeGen/MachineInstrBuilder.h"
#include "llvm/CodeGen/TargetRegisterInfo.h"
#include "llvm/Pass.h"

using namespace llvm;

#define DEBUG_TYPE "z80-redundant-load-elim"

namespace llvm {
FunctionPass *createZ80RedundantLoadElimPass();
}

namespace {

class Z80RedundantLoadElim final : public MachineFunctionPass {
public:
  static char ID;

  Z80RedundantLoadElim() : MachineFunctionPass(ID) {}

  StringRef getPassName() const override {
    return "Z80 Redundant Load Elimination";
  }

  bool runOnMachineFunction(MachineFunction &MF) override;

private:
  // Track the most recent (base, disp) → register store so an
  // immediately-following same-(base, disp) → same-register load can
  // be removed. We only ever track one slot at a time and clear on
  // any invalidating event — keeps the logic mechanical and safe.
  struct PendingStore {
    Register Base;
    int64_t Disp;
    Register Src;
    bool Valid = false;

    bool matches(Register B, int64_t D, Register S) const {
      return Valid && Base == B && Disp == D && Src == S;
    }
    bool matchesSlot(Register B, int64_t D) const {
      return Valid && Base == B && Disp == D;
    }
  };

  bool processMBB(MachineBasicBlock &MBB, const Z80InstrInfo &TII,
                  const TargetRegisterInfo &TRI);
};

} // namespace

char Z80RedundantLoadElim::ID = 0;

static bool isStoreToIdx(const MachineInstr &MI) {
  return MI.getOpcode() == Z80::LD8IdxR;
}

static bool isLoadFromIdx(const MachineInstr &MI) {
  return MI.getOpcode() == Z80::LD8rIdx;
}

bool Z80RedundantLoadElim::processMBB(MachineBasicBlock &MBB,
                                      const Z80InstrInfo &TII,
                                      const TargetRegisterInfo &TRI) {
  // We maintain a small vector of recent stores rather than just one
  // because the pattern in question is N-store-then-N-load, and the
  // loads come back in *the same order* — but interleaving by other
  // unrelated insts shouldn't disqualify them. Cap the window to 8
  // entries; that covers the worst real case (a 4-byte spill block
  // bracketed by a few setup loads) without growing into a general
  // alias-analysis problem.
  constexpr unsigned MaxPending = 8;
  SmallVector<PendingStore, MaxPending> Pending;

  auto invalidateReg = [&](Register R) {
    for (auto &P : Pending) {
      if (!P.Valid)
        continue;
      if (TRI.regsOverlap(P.Src, R) || TRI.regsOverlap(P.Base, R))
        P.Valid = false;
    }
  };

  auto invalidateSlot = [&](Register Base, int64_t Disp) {
    for (auto &P : Pending)
      if (P.Valid && P.Base == Base && P.Disp == Disp)
        P.Valid = false;
  };

  auto invalidateAll = [&]() {
    Pending.clear();
  };

  bool Changed = false;

  for (auto MII = MBB.begin(), MIE = MBB.end(); MII != MIE; /* in body */) {
    MachineInstr &MI = *MII++;
    if (MI.isDebugInstr())
      continue;

    // Calls clobber registers and may write through memory. The frame
    // slots we care about are caller's locals, but a callee can spill
    // into them via SP-relative stores during its prologue, so be safe
    // and drop everything across calls.
    if (MI.isCall()) {
      invalidateAll();
      continue;
    }

    if (isStoreToIdx(MI)) {
      // Operand layout: (base, disp, src).
      Register Base = MI.getOperand(0).getReg();
      int64_t Disp = MI.getOperand(1).getImm();
      Register Src = MI.getOperand(2).getReg();

      // Storing to a slot invalidates any pending entry for that slot
      // (the value there has changed). Then record the new store.
      invalidateSlot(Base, Disp);

      if (Pending.size() < MaxPending) {
        PendingStore P;
        P.Base = Base;
        P.Disp = Disp;
        P.Src = Src;
        P.Valid = true;
        Pending.push_back(P);
      }
      continue;
    }

    if (isLoadFromIdx(MI)) {
      // Operand layout: (dst, base, disp).
      Register Dst = MI.getOperand(0).getReg();
      Register Base = MI.getOperand(1).getReg();
      int64_t Disp = MI.getOperand(2).getImm();

      bool Removed = false;
      for (auto &P : Pending) {
        if (P.matches(Base, Disp, Dst)) {
          // Same-register reload: the value is already in Dst.
          MI.eraseFromParent();
          Changed = true;
          Removed = true;
          break;
        }
      }
      if (Removed)
        continue;

      // Cross-register reload: the slot still holds the value of some
      // pending Src that's also still live in its original register.
      // Replace the IX-relative load with a 1-byte `ld dst, src` copy.
      // Dst and Src must both be 8-bit GPRs (LD8rIdx defines GPR8) —
      // LD8rr accepts the same class for both operands, so any pair
      // we'd see here is encodable.
      for (auto &P : Pending) {
        if (P.matchesSlot(Base, Disp)) {
          DebugLoc DL = MI.getDebugLoc();
          BuildMI(*MI.getParent(), MI, DL, TII.get(Z80::LD8rr), Dst)
              .addReg(P.Src);
          MI.eraseFromParent();
          Changed = true;
          Removed = true;
          // Dst is now defined by the new copy; invalidate any
          // pending entry whose Src was Dst.
          invalidateReg(Dst);
          break;
        }
      }
      if (Removed)
        continue;

      // A load that we couldn't drop still defines its destination
      // register, so any pending entry tracking that register as a
      // source is no longer valid. (The slot itself isn't touched.)
      invalidateReg(Dst);
      continue;
    }

    // Generic instruction: any def invalidates pending entries that
    // mention the defined register (either as Src or Base).
    for (const MachineOperand &MO : MI.operands()) {
      if (MO.isRegMask()) {
        // Conservative: drop everything. RegMask appears on calls
        // (already handled above) and on a few other constructs;
        // bail out to be safe.
        invalidateAll();
        break;
      }
      if (MO.isReg() && MO.isDef() && MO.getReg().isValid())
        invalidateReg(MO.getReg());
    }
  }

  return Changed;
}

bool Z80RedundantLoadElim::runOnMachineFunction(MachineFunction &MF) {
  const auto &ST = MF.getSubtarget<Z80Subtarget>();
  const Z80InstrInfo &TII = *ST.getInstrInfo();
  const TargetRegisterInfo &TRI = *ST.getRegisterInfo();

  bool Changed = false;
  for (MachineBasicBlock &MBB : MF)
    Changed |= processMBB(MBB, TII, TRI);
  return Changed;
}

namespace llvm {
FunctionPass *createZ80RedundantLoadElimPass() {
  return new Z80RedundantLoadElim();
}
} // namespace llvm
