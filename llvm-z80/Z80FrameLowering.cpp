//===-- Z80FrameLowering.cpp - Z80 Frame Lowering -------------------------===//
//
// Part of kos-c. See docs/backend-design.md §4, docs/abi.md §"Stack frame".
//
// kos-fastcall prologue (matches KCC's "enter" idiom so peeph-z80 rules
// see the familiar shape — see project_kcc_gen_idioms memory):
//
//   PUSH IX          ; save caller's frame pointer
//   LD IX, #0
//   ADD IX, SP       ; IX = SP-at-entry (post-PUSH)
//   LD HL, #-size    ; allocate locals
//   ADD HL, SP
//   LD SP, HL
//
// Epilogue:
//
//   LD SP, IX
//   POP IX
//   RET              ; emitted by the return pattern, not here
//
// Stack grows down on z80 (PUSH pre-decrements SP). TargetFrameLowering
// is constructed with StackGrowsDown accordingly.
//
// Per-callee-saved-reg PUSH/POP is handled separately by
// spillCalleeSavedRegisters / restoreCalleeSavedRegisters and runs
// before / after the IX setup chunk here.
//
//===----------------------------------------------------------------------===//

#include "Z80FrameLowering.h"

#include "Z80.h"
#include "Z80InstrInfo.h"
#include "Z80MachineFunctionInfo.h"
#include "Z80RegisterInfo.h"
#include "Z80Subtarget.h"

#include "llvm/CodeGen/MachineFrameInfo.h"
#include "llvm/CodeGen/MachineFunction.h"
#include "llvm/CodeGen/MachineInstrBuilder.h"
#include "llvm/CodeGen/MachineRegisterInfo.h"

using namespace llvm;

// Stack direction: StackGrowsDown (SP decreases on PUSH). Stack align 1
// byte — z80 has no alignment requirement. LocalAreaOffset = 0; the
// prologue parks IX at the caller's SP-after-PUSH-IX boundary, and the
// first local sits at IX-1 (or IX+<neg> via eliminateFrameIndex).
Z80FrameLowering::Z80FrameLowering()
    : TargetFrameLowering(TargetFrameLowering::StackGrowsDown,
                          /*StackAlignment=*/Align(1),
                          /*LocalAreaOffset=*/0) {}

bool Z80FrameLowering::hasReservedCallFrame(const MachineFunction &MF) const {
  // Reserved whenever SP isn't under the function's dynamic control.
  // Without var-sized alloca, outgoing-arg space is a fixed slab PEI can
  // fold into the prologue — even for frameless leafs where there's no
  // IX — so eliminateCallFramePseudoInstr gets to strip the setup/destroy
  // pseudos cleanly. hasFP() is *not* required for this.
  return !MF.getFrameInfo().hasVarSizedObjects();
}

bool Z80FrameLowering::hasFPImpl(const MachineFunction &MF) const {
  const MachineFrameInfo &MFI = MF.getFrameInfo();
  // docs/abi.md §"Stack frame" §"Leaf-function frameless optimization":
  // KCC omits the IX frame when `!stackParm && !sym->stack`. We want the
  // same contract — IX is only installed when there is actual stack
  // state the function references via IX: locals, spills, stack-passed
  // arguments, or a variable-sized alloca. `hasCalls()` alone does NOT
  // force a frame — a non-leaf function with zero locals/spills/stack
  // args can still run with no prologue/epilogue beyond the CSR PUSH/POPs
  // that PEI inserts.
  return MFI.hasStackObjects() || MFI.hasVarSizedObjects() ||
         MFI.getStackSize() > 0;
}

void Z80FrameLowering::determineCalleeSaves(MachineFunction &MF,
                                            BitVector &SavedRegs,
                                            RegScavenger *RS) const {
  TargetFrameLowering::determineCalleeSaves(MF, SavedRegs, RS);

  // When we have a frame pointer, IX is saved/restored by the
  // prologue/epilogue pair below rather than by the generic CSR loop.
  // We still need to mark it saved so PEI reserves a slot and the
  // register allocator avoids it.
  if (hasFP(MF))
    SavedRegs.set(Z80::IX);
}

void Z80FrameLowering::emitPrologue(MachineFunction &MF,
                                    MachineBasicBlock &MBB) const {
  MachineBasicBlock::iterator MBBI = MBB.begin();
  DebugLoc DL = (MBBI != MBB.end()) ? MBBI->getDebugLoc() : DebugLoc();
  const Z80Subtarget &STI = MF.getSubtarget<Z80Subtarget>();
  const Z80InstrInfo &TII = *STI.getInstrInfo();
  const MachineFrameInfo &MFI = MF.getFrameInfo();
  Z80MachineFunctionInfo *MFInfo = MF.getInfo<Z80MachineFunctionInfo>();

  if (!hasFP(MF))
    return;

  uint64_t FrameSize = MFI.getStackSize() - MFInfo->getCalleeSavedFrameSize();

  // Skip over any callee-save PUSHes the PEI inserted before us.
  while (MBBI != MBB.end() && MBBI->getFlag(MachineInstr::FrameSetup) &&
         MBBI->getOpcode() == Z80::PUSH16r) {
    ++MBBI;
  }

  //   PUSH IX
  BuildMI(MBB, MBBI, DL, TII.get(Z80::PUSH16r))
      .addReg(Z80::IX, RegState::Kill)
      .setMIFlag(MachineInstr::FrameSetup);

  //   LD IX, #0
  BuildMI(MBB, MBBI, DL, TII.get(Z80::LD_IX_nn))
      .addImm(0)
      .setMIFlag(MachineInstr::FrameSetup);

  //   ADD IX, SP
  BuildMI(MBB, MBBI, DL, TII.get(Z80::ADD_IX_SP))
      .setMIFlag(MachineInstr::FrameSetup);

  if (FrameSize == 0)
    return;

  // Small-frame fast path: for FrameSize <= 4, a run of `DEC SP` beats
  // the LD-HL / ADD-HL-SP / LD-SP-HL sequence (7 B / 28 T) on both axes:
  //   DEC SP  — 1 byte / 6 T-states each
  //   @ n=1:  1 B /  6 T   (vs 7 B / 28 T)
  //   @ n=4:  4 B / 24 T   (vs 7 B / 28 T)
  // KCC's adjustStack() (gen.c:2568) flips to inc/dec-sp runs once the
  // HL/IY path stops paying; we pick a conservative threshold of 4.
  //
  // Teardown stays on `LD SP, IX` (2 B) — already optimal; no symmetric
  // INC-SP loop needed in the epilogue.
  if (FrameSize <= 4) {
    for (uint64_t I = 0; I < FrameSize; ++I) {
      BuildMI(MBB, MBBI, DL, TII.get(Z80::DEC_SP))
          .setMIFlag(MachineInstr::FrameSetup);
    }
    return;
  }

  //   LD HL, #-framesize
  BuildMI(MBB, MBBI, DL, TII.get(Z80::LD_rr_nn), Z80::HL)
      .addImm(-static_cast<int64_t>(FrameSize))
      .setMIFlag(MachineInstr::FrameSetup);

  //   ADD HL, SP
  BuildMI(MBB, MBBI, DL, TII.get(Z80::ADD_HL_SP), Z80::HL)
      .addReg(Z80::HL)
      .setMIFlag(MachineInstr::FrameSetup);

  //   LD SP, HL
  BuildMI(MBB, MBBI, DL, TII.get(Z80::LD_SP_HL))
      .addReg(Z80::HL, RegState::Kill)
      .setMIFlag(MachineInstr::FrameSetup);
}

void Z80FrameLowering::emitEpilogue(MachineFunction &MF,
                                    MachineBasicBlock &MBB) const {
  if (!hasFP(MF))
    return;

  MachineBasicBlock::iterator MBBI = MBB.getLastNonDebugInstr();
  assert(MBBI != MBB.end() && MBBI->getDesc().isReturn() &&
         "Can only insert epilog into returning blocks");

  DebugLoc DL = MBBI->getDebugLoc();
  const Z80Subtarget &STI = MF.getSubtarget<Z80Subtarget>();
  const Z80InstrInfo &TII = *STI.getInstrInfo();

  //   LD SP, IX
  BuildMI(MBB, MBBI, DL, TII.get(Z80::LD_SP_IX))
      .setMIFlag(MachineInstr::FrameDestroy);

  //   POP IX
  BuildMI(MBB, MBBI, DL, TII.get(Z80::POP16r), Z80::IX)
      .setMIFlag(MachineInstr::FrameDestroy);

  // RET is left to the return instruction emitted from the pattern-matched
  // Z80retglue — we don't emit it here.
}

bool Z80FrameLowering::spillCalleeSavedRegisters(
    MachineBasicBlock &MBB, MachineBasicBlock::iterator MI,
    ArrayRef<CalleeSavedInfo> CSI, const TargetRegisterInfo *TRI) const {
  if (CSI.empty())
    return false;

  MachineFunction &MF = *MBB.getParent();
  const Z80Subtarget &STI = MF.getSubtarget<Z80Subtarget>();
  const Z80InstrInfo &TII = *STI.getInstrInfo();
  Z80MachineFunctionInfo *MFInfo = MF.getInfo<Z80MachineFunctionInfo>();
  DebugLoc DL = MBB.findDebugLoc(MI);

  unsigned FrameSize = 0;

  // Push callee-saves in the order listed. IX is handled by the
  // prologue proper so skip it here.
  for (const CalleeSavedInfo &I : CSI) {
    Register Reg = I.getReg();
    if (Reg == Z80::IX)
      continue;

    if (!MBB.isLiveIn(Reg))
      MBB.addLiveIn(Reg);

    // Assume all callee-saves are 16-bit pairs in kos-fastcall v1 — IX
    // is the only CSR and that's taken care of above. Remaining items
    // would come from allocator-chosen BC/DE spills over calls.
    BuildMI(MBB, MI, DL, TII.get(Z80::PUSH16r))
        .addReg(Reg, getKillRegState(true))
        .setMIFlag(MachineInstr::FrameSetup);
    FrameSize += 2;
  }

  MFInfo->setCalleeSavedFrameSize(FrameSize);
  return true;
}

bool Z80FrameLowering::restoreCalleeSavedRegisters(
    MachineBasicBlock &MBB, MachineBasicBlock::iterator MI,
    MutableArrayRef<CalleeSavedInfo> CSI,
    const TargetRegisterInfo *TRI) const {
  if (CSI.empty())
    return false;

  MachineFunction &MF = *MBB.getParent();
  const Z80Subtarget &STI = MF.getSubtarget<Z80Subtarget>();
  const Z80InstrInfo &TII = *STI.getInstrInfo();
  DebugLoc DL = MBB.findDebugLoc(MI);

  // Restore in reverse order; skip IX (epilogue handles).
  for (const CalleeSavedInfo &I : llvm::reverse(CSI)) {
    Register Reg = I.getReg();
    if (Reg == Z80::IX)
      continue;
    BuildMI(MBB, MI, DL, TII.get(Z80::POP16r), Reg)
        .setMIFlag(MachineInstr::FrameDestroy);
  }
  return true;
}

static void emitSPAdjust(MachineBasicBlock &MBB,
                         MachineBasicBlock::iterator MI, const DebugLoc &DL,
                         const Z80InstrInfo &TII, int64_t Amount,
                         MachineInstr::MIFlag Flag) {
  if (Amount == 0)
    return;

  unsigned StepOpc = Amount > 0 ? Z80::INC_SP : Z80::DEC_SP;
  uint64_t Abs = static_cast<uint64_t>(Amount > 0 ? Amount : -Amount);

  // FrameDestroy runs *after* a call whose return sits in $hl (the Z80
  // scalar-return register). The HL-clobbering `ld hl,imm; add hl,sp; ld
  // sp,hl` form would trash that return before the post-call COPY from
  // $hl picks it up. Use INC_SP/DEC_SP runs instead — 1 byte each, does
  // not touch HL. The size penalty is bounded (typical cleanup is <=10
  // bytes) and dominates the correctness win. FrameSetup runs before the
  // call, so HL is fair game — keep the compact HL-clobbering path there.
  bool AvoidHL = (Flag == MachineInstr::FrameDestroy);
  if (Abs <= 4 || AvoidHL) {
    for (uint64_t I = 0; I != Abs; ++I)
      BuildMI(MBB, MI, DL, TII.get(StepOpc)).setMIFlag(Flag);
    return;
  }

  BuildMI(MBB, MI, DL, TII.get(Z80::LD_rr_nn), Z80::HL)
      .addImm(Amount)
      .setMIFlag(Flag);
  BuildMI(MBB, MI, DL, TII.get(Z80::ADD_HL_SP), Z80::HL)
      .addReg(Z80::HL)
      .setMIFlag(Flag);
  BuildMI(MBB, MI, DL, TII.get(Z80::LD_SP_HL))
      .addReg(Z80::HL, RegState::Kill)
      .setMIFlag(Flag);
}

MachineBasicBlock::iterator Z80FrameLowering::eliminateCallFramePseudoInstr(
    MachineFunction &MF, MachineBasicBlock &MBB,
    MachineBasicBlock::iterator MI) const {
  const Z80Subtarget &STI = MF.getSubtarget<Z80Subtarget>();
  const Z80InstrInfo &TII = *STI.getInstrInfo();
  const MachineFrameInfo &MFI = MF.getFrameInfo();
  DebugLoc DL = MI->getDebugLoc();
  int64_t Amount = MI->getOperand(0).getImm();

  // Var-sized alloca support requires real dynamic SP tracking across
  // calls. Out of scope for v1 — flag it.
  if (MFI.hasVarSizedObjects())
    report_fatal_error("Z80: var-sized alloca not supported in v1");

  // Non-zero amount means stores placed outgoing args below SP and we
  // need to reserve/release the exact slab. hasReservedCallFrame() is
  // the usual green light for emitting that adjust, but when a function
  // has no frame pointer (e.g. the whole body folded to a constant store
  // at -O2) PEI calls us with Amount=0 anyway — in that case we just
  // erase the pseudo. Emitting SP adjustments only for the push-based
  // path would leave store-based args stranded, so keep the generic
  // behavior symmetric with the old code and gate only on Amount != 0.
  if (Amount != 0) {
    if (MI->getOpcode() == TII.getCallFrameSetupOpcode())
      emitSPAdjust(MBB, MI, DL, TII, -Amount, MachineInstr::FrameSetup);
    else
      emitSPAdjust(MBB, MI, DL, TII, Amount, MachineInstr::FrameDestroy);
  }
  return MBB.erase(MI);
}
