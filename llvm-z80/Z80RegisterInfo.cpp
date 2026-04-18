//===-- Z80RegisterInfo.cpp - Z80 Register Info ---------------------------===//
//
// Part of kos-c. See docs/backend-design.md §3, docs/abi.md.
//
// Stack-frame eliminate-frame-index strategy on z80:
//   * Frame pointer = IX. Locals live at (IX+d).
//   * Short offsets — d in [-128,+127] — are representable directly in
//     LD r,(IX+d) / LD (IX+d),r (and i16 pair variants B2 adds).
//   * Long offsets are lowered by emitLongOffsetIXLowering: synthesize
//     HL = IX + disp around the load/store and rewrite the MI to the
//     (HL) form. The synthesis saves/restores AF/BC/HL via PUSH/POP so
//     it is correct regardless of post-regalloc liveness (the tradeoff
//     is 6 extra bytes per long-offset access — assumed rare; Fix 1's
//     leaf-frameless rule shrinks frame sizes and keeps most functions
//     below the 128-byte threshold entirely).
//
// Caller-pops-args ABI (see docs/abi.md §"Callee-saved / caller-saved").
// Caller-saved registers listed in Z80CallingConv.td's CSR_Z80 (IX only).
//
//===----------------------------------------------------------------------===//

#include "Z80RegisterInfo.h"

#include "Z80.h"
#include "Z80InstrInfo.h"
#include "Z80MachineFunctionInfo.h"
#include "Z80Subtarget.h"

#include "llvm/ADT/BitVector.h"
#include "llvm/CodeGen/MachineFrameInfo.h"
#include "llvm/CodeGen/MachineFunction.h"
#include "llvm/CodeGen/MachineInstrBuilder.h"
#include "llvm/CodeGen/TargetFrameLowering.h"
#include "llvm/Support/ErrorHandling.h"

#define GET_REGINFO_TARGET_DESC
#include "Z80GenRegisterInfo.inc"

using namespace llvm;

// The single arg to the Z80GenRegisterInfo ctor is the dwarf register of
// the return-address location. On z80 the return address is on the stack
// (no link register), so we pass 0 as a placeholder; dwarf unwinding is
// not a v1 concern.
Z80RegisterInfo::Z80RegisterInfo() : Z80GenRegisterInfo(/*RA=*/0) {}

const uint16_t *
Z80RegisterInfo::getCalleeSavedRegs(const MachineFunction * /*MF*/) const {
  // CSR_Z80_SaveList is generated from Z80CallingConv.td's CSR_Z80 def.
  return CSR_Z80_SaveList;
}

const uint32_t *
Z80RegisterInfo::getCallPreservedMask(const MachineFunction & /*MF*/,
                                      CallingConv::ID /*CC*/) const {
  return CSR_Z80_RegMask;
}

BitVector Z80RegisterInfo::getReservedRegs(const MachineFunction &MF) const {
  BitVector Reserved(getNumRegs());

  // SP and PC are never allocatable.
  Reserved.set(Z80::SP);
  Reserved.set(Z80::PC);

  // F is the flag register — clobbered by almost every ALU op. Allocator
  // never holds user values in F.
  Reserved.set(Z80::F);

  // IY is reserved by kos-fastcall for interrupt/thunks (see
  // docs/abi.md §"Callee-saved / caller-saved"). Mark it unavailable
  // so the allocator never picks it.
  Reserved.set(Z80::IY);

  // I and R (interrupt-vector, refresh) are declared-but-never-allocated.
  Reserved.set(Z80::I);
  Reserved.set(Z80::R);

  // Shadow bank — declared so future work can reference the names, but
  // never allocated in v1.
  Reserved.set(Z80::A_s);
  Reserved.set(Z80::F_s);
  Reserved.set(Z80::B_s);
  Reserved.set(Z80::C_s);
  Reserved.set(Z80::D_s);
  Reserved.set(Z80::E_s);
  Reserved.set(Z80::H_s);
  Reserved.set(Z80::L_s);

  // AF is reserved — only PUSH AF / POP AF touch it; not freely
  // allocatable. We also conservatively reserve its subregs (A, F)
  // individually when used as 16-bit; A itself is in GPR8 and stays
  // allocatable as an 8-bit reg.
  Reserved.set(Z80::AF);

  // IX is reserved whenever the function uses a frame pointer. We
  // mark it unconditionally here so codegen never holds a long-lived
  // value in IX; the prologue restores it anyway. This is conservative
  // but matches KCC's shape (IX is frame-pointer only). See
  // docs/abi.md §"Stack frame".
  const TargetFrameLowering *TFI = MF.getSubtarget().getFrameLowering();
  if (TFI->hasFP(MF))
    Reserved.set(Z80::IX);

  return Reserved;
}

// Long-offset (HL) lowering: for an IX-relative load/store whose frame
// displacement does not fit the signed-8-bit (IX+d) immediate field,
// we materialize IX+disp in HL and rewrite the MI to the (HL) form.
//
// Sequence (conservative: preserves AF, HL, BC unconditionally):
//
//     PUSH AF                 ; 1 byte  — save A+flags (ADD HL,BC sets F)
//     PUSH BC                 ; 1 byte  — save BC (used as disp ferry)
//     PUSH HL                 ; 1 byte  — save HL (used as address reg)
//     PUSH IX                 ; 2 bytes
//     POP  HL                 ; 1 byte  — HL = IX
//     LD   BC, #disp          ; 3 bytes
//     ADD  HL, BC             ; 1 byte  — HL = IX + disp
//     <rewritten MI, with (HL) form>
//     POP  HL                 ; 1 byte  — restore HL
//     POP  BC                 ; 1 byte  — restore BC
//     POP  AF                 ; 1 byte  — restore A+flags
//
// For load-into-H / load-into-L and store-from-H / store-from-L the
// data would collide with the address register HL, so we funnel the
// byte through A (which is already preserved above):
//
//   * Load  dst ∈ {H, L}:  LD A, (HL)  then after the POP HL:  LD dst, A
//   * Store src ∈ {H, L}:  LD A, src   (emitted BEFORE HL is clobbered)
//                          then        LD (HL), A
//
// The value in A must outlive the HL construction in the store case,
// so for store-from-H/L we emit the LD A, src BEFORE the PUSH IX ...
// sequence (A is already preserved by the very first PUSH AF, so
// kill any other use).
static void emitLongOffsetIXLowering(MachineBasicBlock &MBB,
                                     MachineBasicBlock::iterator II,
                                     const Z80InstrInfo &TII,
                                     const TargetRegisterInfo &TRI,
                                     MachineInstr &MI, unsigned FIOperandNum,
                                     int Offset) {
  DebugLoc DL = MI.getDebugLoc();
  unsigned Opc = MI.getOpcode();

  bool IsLoad = (Opc == Z80::LD8rIdx);
  bool IsStoreReg = (Opc == Z80::LD8IdxR);
  bool IsStoreImm = (Opc == Z80::LD8IdxI);
  assert((IsLoad || IsStoreReg || IsStoreImm) &&
         "Z80: long-offset lowering only handles LD8{rIdx,IdxR,IdxI}");

  // Data register (for load dst / store src).
  Register DataReg;
  if (IsLoad)
    DataReg = MI.getOperand(0).getReg();       // outs GPR8:$dst
  else if (IsStoreReg)
    DataReg = MI.getOperand(FIOperandNum + 2).getReg(); // after base, disp
  bool DataIsHL = (DataReg == Z80::H || DataReg == Z80::L);

  auto After = II;
  if (After != MBB.end())
    ++After;

  auto IsLiveAfter = [&](Register Reg) {
    return MBB.computeRegisterLiveness(&TRI, Reg, After) !=
           MachineBasicBlock::LQR_Dead;
  };

  Register TempPair =
      (DataReg == Z80::B || DataReg == Z80::C) ? Register(Z80::DE)
                                               : Register(Z80::BC);
  Register TempByte = (TempPair == Z80::DE) ? Register(Z80::E)
                                            : Register(Z80::C);
  bool UseATemp = DataIsHL;
  bool NeedAResultShuttle = IsLoad && DataReg == Z80::A;

  bool NeedSaveAF = IsLiveAfter(Z80::F) ||
                    ((UseATemp || NeedAResultShuttle) && IsLiveAfter(Z80::A));
  bool NeedSaveHL = IsLiveAfter(Z80::HL);
  bool NeedSaveTempPair = IsLiveAfter(TempPair);

  // --- For store-from-H/L, funnel src through A BEFORE we clobber HL.
  // If A/F are live we save them first; otherwise we can use A as scratch.
  //
  // We insert the full sequence before II. Note: emitting is in-order,
  // so build the sequence top-to-bottom.
  if (NeedSaveAF)
    BuildMI(MBB, II, DL, TII.get(Z80::PUSH_AF));

  if (IsStoreReg && DataIsHL) {
    // LD A, <src>  — ferry the byte we want to store through A, before
    // we overwrite HL with the computed address.
    BuildMI(MBB, II, DL, TII.get(Z80::LD8rr), Z80::A)
        .addReg(DataReg);
  }

  if (NeedSaveTempPair) {
    BuildMI(MBB, II, DL, TII.get(Z80::PUSH16r))
        .addReg(TempPair, RegState::Kill);
  }
  if (NeedSaveHL) {
    BuildMI(MBB, II, DL, TII.get(Z80::PUSH16r))
        .addReg(Z80::HL, RegState::Kill);
  }

  // PUSH IX ; POP HL  —  HL = IX
  BuildMI(MBB, II, DL, TII.get(Z80::PUSH16r))
      .addReg(Z80::IX);
  BuildMI(MBB, II, DL, TII.get(Z80::POP16r), Z80::HL);

  // LD tempPair, #disp
  BuildMI(MBB, II, DL, TII.get(Z80::LD_rr_nn), TempPair)
      .addImm(Offset);

  // ADD HL, tempPair   (HL = IX + disp; F is clobbered — preserved above)
  // ADD_HL_rr uses HL implicitly — post-RA only the src2 operand is
  // explicit.
  BuildMI(MBB, II, DL, TII.get(Z80::ADD_HL_rr))
      .addReg(TempPair, RegState::Kill);

  // --- Emit the rewritten memory op in (HL) form.
  if (IsLoad) {
    Register Dst = UseATemp ? Register(Z80::A)
                            : (NeedAResultShuttle ? TempByte : DataReg);
    BuildMI(MBB, II, DL, TII.get(Z80::LD8rHL), Dst).addReg(Z80::HL);
  } else if (IsStoreReg) {
    Register Src = DataIsHL ? (Register)Z80::A : DataReg;
    BuildMI(MBB, II, DL, TII.get(Z80::LD8HLr))
        .addReg(Z80::HL)
        .addReg(Src);
  } else {
    // Store-immediate: LD (HL), #imm
    int64_t Imm = MI.getOperand(FIOperandNum + 2).getImm();
    BuildMI(MBB, II, DL, TII.get(Z80::LD8HLi))
        .addReg(Z80::HL)
        .addImm(Imm);
  }

  if (NeedSaveHL)
    BuildMI(MBB, II, DL, TII.get(Z80::POP16r), Z80::HL);

  // Load-to-A with saved AF needs one extra shuttle: restore AF/F first, then
  // copy the byte out of the temp pair before restoring that pair.
  if (IsLoad && NeedAResultShuttle && NeedSaveAF) {
    BuildMI(MBB, II, DL, TII.get(Z80::POP_AF));
    NeedSaveAF = false;
  }

  if (IsLoad && NeedAResultShuttle)
    BuildMI(MBB, II, DL, TII.get(Z80::LD8rr), Z80::A).addReg(TempByte);

  if (NeedSaveTempPair)
    BuildMI(MBB, II, DL, TII.get(Z80::POP16r), TempPair);

  // For load-to-H/L the payload landed in A; transfer it out after the old HL
  // value has been restored (if any).
  if (IsLoad && DataIsHL)
    BuildMI(MBB, II, DL, TII.get(Z80::LD8rr), DataReg).addReg(Z80::A);

  if (NeedSaveAF)
    BuildMI(MBB, II, DL, TII.get(Z80::POP_AF));

  // Erase the original frame-index instruction; we have replaced it
  // with the (HL) form above.
  MI.eraseFromParent();
}

static void emitShortOffsetI16Lowering(MachineBasicBlock &MBB,
                                       MachineBasicBlock::iterator II,
                                       const Z80InstrInfo &TII,
                                       const TargetRegisterInfo &TRI,
                                       MachineInstr &MI, unsigned FIOperandNum,
                                       Register BaseReg, int Offset) {
  DebugLoc DL = MI.getDebugLoc();
  bool IsLoad = (MI.getOpcode() == Z80::LD16rIdx);

  if (IsLoad) {
    Register DstReg = MI.getOperand(0).getReg();
    Register DstLo = TRI.getSubReg(DstReg, Z80::sub_lo);
    Register DstHi = TRI.getSubReg(DstReg, Z80::sub_hi);
    BuildMI(MBB, II, DL, TII.get(Z80::LD8rIdx), DstLo)
        .addReg(BaseReg)
        .addImm(Offset);
    BuildMI(MBB, II, DL, TII.get(Z80::LD8rIdx), DstHi)
        .addReg(BaseReg)
        .addImm(Offset + 1);
  } else {
    Register SrcReg = MI.getOperand(FIOperandNum + 2).getReg();
    Register SrcLo = TRI.getSubReg(SrcReg, Z80::sub_lo);
    Register SrcHi = TRI.getSubReg(SrcReg, Z80::sub_hi);
    BuildMI(MBB, II, DL, TII.get(Z80::LD8IdxR))
        .addReg(BaseReg)
        .addImm(Offset)
        .addReg(SrcLo);
    BuildMI(MBB, II, DL, TII.get(Z80::LD8IdxR))
        .addReg(BaseReg)
        .addImm(Offset + 1)
        .addReg(SrcHi);
  }

  MI.eraseFromParent();
}

static void emitLongOffsetI16Lowering(MachineBasicBlock &MBB,
                                      MachineBasicBlock::iterator II,
                                      const Z80InstrInfo &TII,
                                      const TargetRegisterInfo & /*TRI*/,
                                      MachineInstr &MI, unsigned FIOperandNum,
                                      Register BaseReg, int Offset) {
  DebugLoc DL = MI.getDebugLoc();
  bool IsLoad = (MI.getOpcode() == Z80::LD16rIdx);
  assert(BaseReg == Z80::IX &&
         "Z80: paired long-offset lowering currently expects an IX frame");

  Register DataReg =
      IsLoad ? MI.getOperand(0).getReg() : MI.getOperand(FIOperandNum + 2).getReg();
  assert((DataReg == Z80::BC || DataReg == Z80::DE || DataReg == Z80::HL) &&
         "Z80: paired long-offset lowering expects a plain GPR16");

  if (IsLoad) {
    switch (DataReg) {
    case Z80::BC:
      BuildMI(MBB, II, DL, TII.get(Z80::PUSH_AF));
      BuildMI(MBB, II, DL, TII.get(Z80::PUSH16r)).addReg(Z80::DE, RegState::Kill);
      BuildMI(MBB, II, DL, TII.get(Z80::PUSH16r)).addReg(Z80::HL, RegState::Kill);
      BuildMI(MBB, II, DL, TII.get(Z80::PUSH16r)).addReg(Z80::IX);
      BuildMI(MBB, II, DL, TII.get(Z80::POP16r), Z80::HL);
      BuildMI(MBB, II, DL, TII.get(Z80::LD_rr_nn), Z80::DE).addImm(Offset);
      BuildMI(MBB, II, DL, TII.get(Z80::ADD_HL_rr))
          .addReg(Z80::DE, RegState::Kill);
      BuildMI(MBB, II, DL, TII.get(Z80::LD8rHL), Z80::C).addReg(Z80::HL);
      BuildMI(MBB, II, DL, TII.get(Z80::INC16r), Z80::HL).addReg(Z80::HL);
      BuildMI(MBB, II, DL, TII.get(Z80::LD8rHL), Z80::B).addReg(Z80::HL);
      BuildMI(MBB, II, DL, TII.get(Z80::POP16r), Z80::HL);
      BuildMI(MBB, II, DL, TII.get(Z80::POP16r), Z80::DE);
      BuildMI(MBB, II, DL, TII.get(Z80::POP_AF));
      break;
    case Z80::DE:
      BuildMI(MBB, II, DL, TII.get(Z80::PUSH_AF));
      BuildMI(MBB, II, DL, TII.get(Z80::PUSH16r)).addReg(Z80::BC, RegState::Kill);
      BuildMI(MBB, II, DL, TII.get(Z80::PUSH16r)).addReg(Z80::HL, RegState::Kill);
      BuildMI(MBB, II, DL, TII.get(Z80::PUSH16r)).addReg(Z80::IX);
      BuildMI(MBB, II, DL, TII.get(Z80::POP16r), Z80::HL);
      BuildMI(MBB, II, DL, TII.get(Z80::LD_rr_nn), Z80::BC).addImm(Offset);
      BuildMI(MBB, II, DL, TII.get(Z80::ADD_HL_rr))
          .addReg(Z80::BC, RegState::Kill);
      BuildMI(MBB, II, DL, TII.get(Z80::LD8rHL), Z80::E).addReg(Z80::HL);
      BuildMI(MBB, II, DL, TII.get(Z80::INC16r), Z80::HL).addReg(Z80::HL);
      BuildMI(MBB, II, DL, TII.get(Z80::LD8rHL), Z80::D).addReg(Z80::HL);
      BuildMI(MBB, II, DL, TII.get(Z80::POP16r), Z80::HL);
      BuildMI(MBB, II, DL, TII.get(Z80::POP16r), Z80::BC);
      BuildMI(MBB, II, DL, TII.get(Z80::POP_AF));
      break;
    case Z80::HL:
      BuildMI(MBB, II, DL, TII.get(Z80::PUSH_AF));
      BuildMI(MBB, II, DL, TII.get(Z80::PUSH16r)).addReg(Z80::BC, RegState::Kill);
      BuildMI(MBB, II, DL, TII.get(Z80::PUSH16r)).addReg(Z80::DE, RegState::Kill);
      BuildMI(MBB, II, DL, TII.get(Z80::PUSH16r)).addReg(Z80::HL, RegState::Kill);
      BuildMI(MBB, II, DL, TII.get(Z80::PUSH16r)).addReg(Z80::IX);
      BuildMI(MBB, II, DL, TII.get(Z80::POP16r), Z80::HL);
      BuildMI(MBB, II, DL, TII.get(Z80::LD_rr_nn), Z80::BC).addImm(Offset);
      BuildMI(MBB, II, DL, TII.get(Z80::ADD_HL_rr))
          .addReg(Z80::BC, RegState::Kill);
      BuildMI(MBB, II, DL, TII.get(Z80::LD8rHL), Z80::A).addReg(Z80::HL);
      BuildMI(MBB, II, DL, TII.get(Z80::INC16r), Z80::HL).addReg(Z80::HL);
      BuildMI(MBB, II, DL, TII.get(Z80::LD8rHL), Z80::E).addReg(Z80::HL);
      BuildMI(MBB, II, DL, TII.get(Z80::POP16r), Z80::HL);
      BuildMI(MBB, II, DL, TII.get(Z80::LD8rr), Z80::L).addReg(Z80::A);
      BuildMI(MBB, II, DL, TII.get(Z80::LD8rr), Z80::H).addReg(Z80::E);
      BuildMI(MBB, II, DL, TII.get(Z80::POP16r), Z80::DE);
      BuildMI(MBB, II, DL, TII.get(Z80::POP16r), Z80::BC);
      BuildMI(MBB, II, DL, TII.get(Z80::POP_AF));
      break;
    default:
      llvm_unreachable("unexpected load pair register");
    }
  } else {
    switch (DataReg) {
    case Z80::BC:
      BuildMI(MBB, II, DL, TII.get(Z80::PUSH_AF));
      BuildMI(MBB, II, DL, TII.get(Z80::PUSH16r)).addReg(Z80::DE, RegState::Kill);
      BuildMI(MBB, II, DL, TII.get(Z80::PUSH16r)).addReg(Z80::HL, RegState::Kill);
      BuildMI(MBB, II, DL, TII.get(Z80::PUSH16r)).addReg(Z80::IX);
      BuildMI(MBB, II, DL, TII.get(Z80::POP16r), Z80::HL);
      BuildMI(MBB, II, DL, TII.get(Z80::LD_rr_nn), Z80::DE).addImm(Offset);
      BuildMI(MBB, II, DL, TII.get(Z80::ADD_HL_rr))
          .addReg(Z80::DE, RegState::Kill);
      BuildMI(MBB, II, DL, TII.get(Z80::LD8HLr)).addReg(Z80::HL).addReg(Z80::C);
      BuildMI(MBB, II, DL, TII.get(Z80::INC16r), Z80::HL).addReg(Z80::HL);
      BuildMI(MBB, II, DL, TII.get(Z80::LD8HLr)).addReg(Z80::HL).addReg(Z80::B);
      BuildMI(MBB, II, DL, TII.get(Z80::POP16r), Z80::HL);
      BuildMI(MBB, II, DL, TII.get(Z80::POP16r), Z80::DE);
      BuildMI(MBB, II, DL, TII.get(Z80::POP_AF));
      break;
    case Z80::DE:
      BuildMI(MBB, II, DL, TII.get(Z80::PUSH_AF));
      BuildMI(MBB, II, DL, TII.get(Z80::PUSH16r)).addReg(Z80::BC, RegState::Kill);
      BuildMI(MBB, II, DL, TII.get(Z80::PUSH16r)).addReg(Z80::HL, RegState::Kill);
      BuildMI(MBB, II, DL, TII.get(Z80::PUSH16r)).addReg(Z80::IX);
      BuildMI(MBB, II, DL, TII.get(Z80::POP16r), Z80::HL);
      BuildMI(MBB, II, DL, TII.get(Z80::LD_rr_nn), Z80::BC).addImm(Offset);
      BuildMI(MBB, II, DL, TII.get(Z80::ADD_HL_rr))
          .addReg(Z80::BC, RegState::Kill);
      BuildMI(MBB, II, DL, TII.get(Z80::LD8HLr)).addReg(Z80::HL).addReg(Z80::E);
      BuildMI(MBB, II, DL, TII.get(Z80::INC16r), Z80::HL).addReg(Z80::HL);
      BuildMI(MBB, II, DL, TII.get(Z80::LD8HLr)).addReg(Z80::HL).addReg(Z80::D);
      BuildMI(MBB, II, DL, TII.get(Z80::POP16r), Z80::HL);
      BuildMI(MBB, II, DL, TII.get(Z80::POP16r), Z80::BC);
      BuildMI(MBB, II, DL, TII.get(Z80::POP_AF));
      break;
    case Z80::HL:
      BuildMI(MBB, II, DL, TII.get(Z80::PUSH_AF));
      BuildMI(MBB, II, DL, TII.get(Z80::LD8rr), Z80::A).addReg(Z80::L);
      BuildMI(MBB, II, DL, TII.get(Z80::PUSH16r)).addReg(Z80::DE, RegState::Kill);
      BuildMI(MBB, II, DL, TII.get(Z80::LD8rr), Z80::E).addReg(Z80::H);
      BuildMI(MBB, II, DL, TII.get(Z80::PUSH16r)).addReg(Z80::BC, RegState::Kill);
      BuildMI(MBB, II, DL, TII.get(Z80::PUSH16r)).addReg(Z80::HL, RegState::Kill);
      BuildMI(MBB, II, DL, TII.get(Z80::PUSH16r)).addReg(Z80::IX);
      BuildMI(MBB, II, DL, TII.get(Z80::POP16r), Z80::HL);
      BuildMI(MBB, II, DL, TII.get(Z80::LD_rr_nn), Z80::BC).addImm(Offset);
      BuildMI(MBB, II, DL, TII.get(Z80::ADD_HL_rr))
          .addReg(Z80::BC, RegState::Kill);
      BuildMI(MBB, II, DL, TII.get(Z80::LD8HLr)).addReg(Z80::HL).addReg(Z80::A);
      BuildMI(MBB, II, DL, TII.get(Z80::INC16r), Z80::HL).addReg(Z80::HL);
      BuildMI(MBB, II, DL, TII.get(Z80::LD8HLr)).addReg(Z80::HL).addReg(Z80::E);
      BuildMI(MBB, II, DL, TII.get(Z80::POP16r), Z80::HL);
      BuildMI(MBB, II, DL, TII.get(Z80::POP16r), Z80::BC);
      BuildMI(MBB, II, DL, TII.get(Z80::POP16r), Z80::DE);
      BuildMI(MBB, II, DL, TII.get(Z80::POP_AF));
      break;
    default:
      llvm_unreachable("unexpected store pair register");
    }
  }

  MI.eraseFromParent();
}

bool Z80RegisterInfo::eliminateFrameIndex(MachineBasicBlock::iterator II,
                                          int SPAdj, unsigned FIOperandNum,
                                          RegScavenger * /*RS*/) const {
  assert(SPAdj == 0 && "Unexpected SPAdj on Z80");

  MachineInstr &MI = *II;
  MachineBasicBlock &MBB = *MI.getParent();
  const MachineFunction &MF = *MBB.getParent();
  const MachineFrameInfo &MFI = MF.getFrameInfo();
  const TargetFrameLowering *TFI = MF.getSubtarget().getFrameLowering();
  const Z80InstrInfo &TII =
      *MF.getSubtarget<Z80Subtarget>().getInstrInfo();
  const TargetRegisterInfo &TRI = *MF.getSubtarget().getRegisterInfo();

  int FrameIndex = MI.getOperand(FIOperandNum).getIndex();
  int Offset = MFI.getObjectOffset(FrameIndex);

  // Fold any immediate offset the instruction already carries.
  if (MI.getNumOperands() > FIOperandNum + 1 &&
      MI.getOperand(FIOperandNum + 1).isImm()) {
    Offset += MI.getOperand(FIOperandNum + 1).getImm();
  }

  // Adjust for the offset of the local area from the frame pointer.
  // With hasFP=true, our frame pointer IX points at the saved IX slot,
  // so locals live at negative offsets from IX; MFI returns offsets in
  // the usual convention and we just add the fixed adjustment.
  Offset += TFI->getOffsetOfLocalArea();

  // Caller-pushed stack arguments are MFI "fixed objects" at LocMemOffset
  // 0, 2, 4…  Those offsets are measured from SP-at-entry (= the CALL's
  // return address). Our FP prologue parks IX two bytes *below* SP-at-entry
  // (the saved IX slot), so from IX:
  //     IX+0 = saved IX
  //     IX+2 = return address   (= SP-at-entry)
  //     IX+4 = first caller-pushed arg  (LocMemOffset 0)
  //     IX+6 = second caller-pushed arg (LocMemOffset 2)
  // Without this bump we would read args starting at IX+0 and collide with
  // the saved IX / return address words. For frameless functions (!hasFP)
  // SP itself is still SP-at-entry at the point of access, so fixed objects
  // land correctly without any adjustment — skip the bump there.
  if (TFI->hasFP(MF) && MFI.isFixedObjectIndex(FrameIndex))
    Offset += 4;

  // Escaping-alloca address: expand to `push ix; pop hl; ld bc,#off;
  // add hl, bc; push hl; pop $dst`. Clobbers HL, BC, F (declared on the
  // pseudo). `push hl; pop hl` when dst==HL is a two-byte no-op — still
  // correct; the peepholer / later cleanup can elide it.
  if (MI.getOpcode() == Z80::LEA_FI) {
    DebugLoc DL = MI.getDebugLoc();
    Register Dst = MI.getOperand(0).getReg();
    BuildMI(MBB, II, DL, TII.get(Z80::PUSH16r)).addReg(Z80::IX);
    BuildMI(MBB, II, DL, TII.get(Z80::POP16r), Z80::HL);
    BuildMI(MBB, II, DL, TII.get(Z80::LD_rr_nn), Z80::BC)
        .addImm(Offset);
    BuildMI(MBB, II, DL, TII.get(Z80::ADD_HL_rr)).addReg(Z80::BC);
    if (Dst != Z80::HL) {
      BuildMI(MBB, II, DL, TII.get(Z80::PUSH16r)).addReg(Z80::HL);
      BuildMI(MBB, II, DL, TII.get(Z80::POP16r), Dst);
    }
    MI.eraseFromParent();
    return true;
  }

  // Paired i16 access pseudo: expand it here so short displacements
  // become two direct `(IX+d)` byte accesses and long displacements
  // can share one synthesized `IX + disp` address.
  if (MI.getOpcode() == Z80::LD16rIdx || MI.getOpcode() == Z80::LD16IdxR) {
    Register FrameReg = getFrameRegister(MF);
    if (Offset >= -128 && Offset <= 126) {
      emitShortOffsetI16Lowering(MBB, II, TII, TRI, MI, FIOperandNum, FrameReg,
                                 Offset);
    } else {
      emitLongOffsetI16Lowering(MBB, II, TII, TRI, MI, FIOperandNum, FrameReg,
                                Offset);
    }
    return true;
  }

  // Short-offset fast path: disp fits the signed-8-bit (IX+d) field.
  // Just rewrite the FI operand in place.
  if (Offset >= -128 && Offset <= 127) {
    MI.getOperand(FIOperandNum).ChangeToRegister(getFrameRegister(MF),
                                                 /*isDef=*/false);
    if (MI.getNumOperands() > FIOperandNum + 1 &&
        MI.getOperand(FIOperandNum + 1).isImm()) {
      MI.getOperand(FIOperandNum + 1).ChangeToImmediate(Offset);
    }
    return false;
  }

  // Long-offset (out-of-range) path: synthesize HL = IX + disp and
  // rewrite the instruction to (HL). See emitLongOffsetIXLowering.
  // This only fires for functions with frame > 128 bytes — Fix 1
  // (leaf-frameless) eliminates most of these; the remainder are
  // handled correctly here instead of crashing PEI.
  emitLongOffsetIXLowering(MBB, II, TII, TRI, MI, FIOperandNum, Offset);
  return true;
}

Register Z80RegisterInfo::getFrameRegister(const MachineFunction &MF) const {
  const TargetFrameLowering *TFI = MF.getSubtarget().getFrameLowering();
  return TFI->hasFP(MF) ? Z80::IX : Z80::SP;
}

const TargetRegisterClass *
Z80RegisterInfo::getPointerRegClass(const MachineFunction & /*MF*/,
                                    unsigned /*Kind*/) const {
  return &Z80::PTR16RegClass;
}

// Refuse coalescing that would narrow a GPR16 vreg into the single-
// register PtrHL class.
//
// ISel wraps ADD_HL_rr / CMP16ult / SBC_HL_rr inputs and outputs with
// COPY_TO_REGCLASS nodes so the surrounding vregs stay in GPR16 (HL,
// BC, DE), and only a short-lived PtrHL vreg feeds the HL-constrained
// instruction. If the register coalescer merges across those COPYs, the
// merged class collapses to the intersection PtrHL ∩ GPR16 = PtrHL,
// which pins every downstream value to HL and reproduces the original
// spill catastrophe (two values live across a call would both want HL —
// unsatisfiable, since PtrHL has exactly one physical register).
//
// Returning false here keeps the COPY in the MI stream, letting the
// allocator realize it as an actual `ld hl, bc` / `ld bc, hl` when the
// values on either side land in different GPR16s.
bool Z80RegisterInfo::shouldCoalesce(MachineInstr * /*MI*/,
                                     const TargetRegisterClass *SrcRC,
                                     unsigned /*SrcSubReg*/,
                                     const TargetRegisterClass *DstRC,
                                     unsigned /*DstSubReg*/,
                                     const TargetRegisterClass *NewRC,
                                     LiveIntervals & /*LIS*/) const {
  // Refuse to narrow a wider (multi-register) vreg into PtrHL. If either
  // side of the proposed merge is not already a PtrHL-subclass, coalescing
  // would collapse the merged class to PtrHL and pin the merged value to
  // HL everywhere — the exact pathology that forces fib-style recursive
  // loops to spill.
  if (NewRC == &Z80::PtrHLRegClass &&
      (SrcRC != &Z80::PtrHLRegClass || DstRC != &Z80::PtrHLRegClass))
    return false;
  return true;
}
