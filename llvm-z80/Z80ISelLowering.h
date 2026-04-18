//===-- Z80ISelLowering.h - Z80 DAG Lowering --------------------*- C++ -*-===//
//
// Part of kos-c. See docs/backend-design.md, docs/abi.md.
//
// B4 scope: calling convention only (LowerFormalArguments / LowerCall /
// LowerReturn). Operation legalization and custom node lowering are
// B3's responsibility and arrive via later patches to this file.
//
//===----------------------------------------------------------------------===//

#ifndef LLVM_LIB_TARGET_Z80_Z80ISELLOWERING_H
#define LLVM_LIB_TARGET_Z80_Z80ISELLOWERING_H

#include "llvm/CodeGen/CallingConvLower.h"
#include "llvm/CodeGen/TargetLowering.h"

namespace llvm {

class Z80Subtarget;
class Z80TargetMachine;

// Hardware condition-code encoding (NZ=0, Z=1, NC=2, C=3, PO=4, PE=5,
// P=6, M=7). Matches the `cc` operand printed by the AsmWriter.
namespace Z80CC {
enum CondCode : uint8_t {
  COND_NZ = 0,
  COND_Z  = 1,
  COND_NC = 2,
  COND_C  = 3,
  COND_PO = 4,
  COND_PE = 5,
  COND_P  = 6,
  COND_M  = 7,
  COND_INVALID = 255,
};
} // namespace Z80CC

namespace Z80ISD {
enum NodeType : unsigned {
  FIRST_NUMBER = ISD::BUILTIN_OP_END,

  // Direct / indirect call. Operand layout matches the generic chain/
  // glue convention; the callee is the first data operand.
  CALL,

  // Return from function, glued to register-copy chain. Selected by
  // the RET pseudo pattern.
  RET_GLUE,

  // Wraps a TargetGlobalAddress / TargetExternalSymbol so the pattern
  // (Z80wrapper tglobaladdr) can match a `LD rp, nn` materialization.
  // B3 will use this from LowerGlobalAddress; declared here so the
  // TableGen-generated SDNode table sees it in the enum.
  WRAPPER,

  // Flag-producing 8-bit compare (CP A, r). Operands are the two
  // values; no SDValue result — flag is glued into the subsequent
  // BRCOND. B3 emits this.
  CMP,

  // Conditional branch on F. Operand 0 is target BB; operand 1 is the
  // condition code (i8). B3 emits this.
  BRCOND,

  // Push a 16-bit value onto the hardware stack. Used by LowerCall's
  // stack-argument fast path so outgoing i16/i32 args can use native
  // PUSH sequences instead of SP-relative stores.
  PUSH,

  // Select one of two values based on flags set by a preceding Z80cmp.
  // Operands: TrueVal, FalseVal, CondCode (i8), glue. Expanded by
  // EmitInstrWithCustomInserter into a diamond-shaped control-flow
  // pattern with a PHI at the merge point. Used to satisfy LLVM's
  // legalization invariant that either SELECT or SELECT_CC be legal
  // when the other is Expand.
  SELECT_CC,

  // 16-bit unsigned compare — emits `or a ; sbc hl, rr` at select time.
  // Produces carry = (LHS < RHS) in F. Used by LowerSELECT_CC for i16
  // setult/setuge comparisons that arise from i32 add/sub expansion.
  CMP16_ULT,

  // 16-bit flag-producing add: ADD HL, rr. Operands: (LHS, RHS).
  // Result: (i16 sum, Glue with F.C = carry-out). Used as the low half
  // of the custom i32 ADD lowering chain.
  ADD16_FLAG,

  // 16-bit add-with-carry: ADC HL, rr. Operands: (LHS, RHS) + Glue in.
  // Result: (i16 sum, Glue out). Used as the high half of the chain.
  ADC16,

  // 16-bit flag-producing subtract: `OR A ; SBC HL, rr` (clears F.C
  // then subtracts, so the emerging carry reflects the subtract alone).
  // Operands: (LHS, RHS). Result: (i16 diff, Glue out).
  SUB16_FLAG,

  // 16-bit subtract-with-borrow: SBC HL, rr. Operands: (LHS, RHS) +
  // Glue in. Result: (i16 diff, Glue out).
  SBC16,

  // Sign-extension splat: takes an i16 in HL, returns 0x0000 if input
  // is non-negative or 0xFFFF otherwise. Selected to the inline 3-byte
  // sequence `add hl,hl ; sbc hl,hl`. Used by LowerShiftToLibCall to
  // intercept `sra i16, 15` (the shape the type legalizer emits when
  // sign-extending i16→i32) so we don't pay a __ashrhi3 libcall just
  // to splat a sign bit.
  SEXT16,

  // One-bit i16 shifts in HL. LowerShiftToLibCall rewrites fixed-count
  // i16 shifts into chains of these target nodes so common `>> 4`,
  // `>> 15`, and `<< n` cases stay inline instead of calling compiler-rt.
  SHL16_1,
  SRL16_1,
  SRA16_1,
};
} // namespace Z80ISD

class Z80TargetLowering : public TargetLowering {
public:
  explicit Z80TargetLowering(const Z80TargetMachine &TM,
                             const Z80Subtarget &STI);

  // Scalar shift-amount type. Z80 shifts 1 bit at a time, counts are i8.
  MVT getScalarShiftAmountTy(const DataLayout &, EVT) const override {
    return MVT::i8;
  }

  SDValue LowerOperation(SDValue Op, SelectionDAG &DAG) const override;

  // i32 ops that are type-legalized via result expansion need a custom
  // hook so we can emit a libcall before the generic legalizer runs
  // ExpandShiftByConstant (which would split an i32 shift into i16
  // sub-shifts that isel can't handle in v1).
  void ReplaceNodeResults(SDNode *N, SmallVectorImpl<SDValue> &Results,
                          SelectionDAG &DAG) const override;

  // i8 is the flag-register-result byte (single-flag-reg target).
  EVT getSetCCResultType(const DataLayout &DL, LLVMContext &Ctx,
                         EVT VT) const override {
    return MVT::i8;
  }

  // (IX+d) with d in [-128,127]; plain register (HL); absolute (nn).
  bool isLegalAddressingMode(const DataLayout &DL, const AddrMode &AM,
                             Type *Ty, unsigned AS,
                             Instruction *I = nullptr) const override;

  // Returns whether the function can produce its return value through
  // the standard CC machinery. v1 rejects large returns (sret not
  // implemented yet).
  bool CanLowerReturn(CallingConv::ID CallConv, MachineFunction &MF,
                      bool IsVarArg,
                      const SmallVectorImpl<ISD::OutputArg> &Outs,
                      LLVMContext &Context,
                      const Type *RetTy) const override;

  SDValue LowerReturn(SDValue Chain, CallingConv::ID CallConv, bool IsVarArg,
                      const SmallVectorImpl<ISD::OutputArg> &Outs,
                      const SmallVectorImpl<SDValue> &OutVals, const SDLoc &DL,
                      SelectionDAG &DAG) const override;

  SDValue LowerFormalArguments(SDValue Chain, CallingConv::ID CallConv,
                               bool IsVarArg,
                               const SmallVectorImpl<ISD::InputArg> &Ins,
                               const SDLoc &DL, SelectionDAG &DAG,
                               SmallVectorImpl<SDValue> &InVals) const override;

  SDValue LowerCall(TargetLowering::CallLoweringInfo &CLI,
                    SmallVectorImpl<SDValue> &InVals) const override;

  MachineBasicBlock *
  EmitInstrWithCustomInserter(MachineInstr &MI,
                              MachineBasicBlock *MBB) const override;

private:
  const Z80Subtarget &Subtarget;

  SDValue LowerCallResult(SDValue Chain, SDValue Glue, CallingConv::ID CallConv,
                          bool IsVarArg,
                          const SmallVectorImpl<ISD::InputArg> &Ins,
                          const SDLoc &DL, SelectionDAG &DAG,
                          SmallVectorImpl<SDValue> &InVals) const;
};

} // end namespace llvm

#endif // LLVM_LIB_TARGET_Z80_Z80ISELLOWERING_H
