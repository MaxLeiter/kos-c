//===-- Z80ISelDAGToDAG.cpp - A DAG-to-DAG inst selector for Z80 ----------===//
//
// Part of kos-c. See docs/backend-design.md §5.
//
// B3: implements the SelectionDAG->DAG instruction selection pass.
// The bulk of pattern matching is handled by the tablegen-generated
// SelectCode() (included below); this file adds the C++ selectors that
// tablegen can't express:
//
//   * SelectAddrIdx — (IX+d) / (IY+d) addressing with 8-bit signed
//                     displacement folding for frame indices and the
//                     common `add FI, imm` shape.
//   * SelectAddrHL  — plain (HL) indirect: just pass through if the
//                     base is a pointer-typed register value.
//   * SelectAddrAbs — (nn) absolute addressing for global / external
//                     symbols (wrapped in Z80ISD::WRAPPER) and pure
//                     integer constants.
//   * Z80ISD::BRCOND selection into JPcc (flag-liveness fiddly enough
//                     that doing it in C++ is clearer than in td).
//   * Z80ISD::CALL   selection into CALL16, carrying the regmask and
//                     variadic physreg-copy operands through to the MI.
//   * FrameIndex     materialization via `LD HL,#0 ; ADD HL,IX` when
//                     the FI isn't already folded into a memory op.
//
// See project_kcc_gen_idioms memory for the emission shapes the downstream
// peephole pass expects — we lean toward those here.
//
//===----------------------------------------------------------------------===//

#include "Z80.h"
#include "MCTargetDesc/Z80MCTargetDesc.h"
#include "Z80ISelLowering.h"
#include "Z80TargetMachine.h"
#include "llvm/CodeGen/MachineFrameInfo.h"
#include "llvm/CodeGen/MachineFunction.h"
#include "llvm/CodeGen/MachineMemOperand.h"
#include "llvm/CodeGen/SelectionDAGISel.h"
#include "llvm/Support/Alignment.h"
#include "llvm/Support/Debug.h"
#include "llvm/Support/ErrorHandling.h"

using namespace llvm;

#define DEBUG_TYPE "z80-isel"
#define PASS_NAME "Z80 DAG->DAG Instruction Selection"

namespace llvm {
void initializeZ80DAGToDAGISelLegacyPass(PassRegistry &);
} // namespace llvm

namespace {

class Z80DAGToDAGISel : public SelectionDAGISel {
public:
  Z80DAGToDAGISel() = delete;
  explicit Z80DAGToDAGISel(TargetMachine &TM, CodeGenOptLevel OptLevel)
      : SelectionDAGISel(TM, OptLevel) {}

  bool SelectAddrIdx(SDValue N, SDValue &Base, SDValue &Disp);
  bool SelectAddrHL(SDValue N, SDValue &Base);
  bool SelectAddrAbs(SDValue N, SDValue &Addr);

// Pull in the tablegen-generated SelectCode() implementation.
#include "Z80GenDAGISel.inc"

private:
  void Select(SDNode *N) override;

  bool SelectBrCond(SDNode *N);
  bool SelectCall(SDNode *N);
  bool SelectPush(SDNode *N);
  bool SelectFrameIndex(SDNode *N);
  bool SelectLoad(SDNode *N);
  bool SelectStore(SDNode *N);
  bool SelectI16BinOp(SDNode *N);
  bool SelectI16Load(SDNode *N);
  bool SelectI16Store(SDNode *N);

  // Build a REG_SEQUENCE that stitches an i8 low and i8 high value into
  // a i16 GPR16 virtual register.
  SDValue BuildI16Pair(SDLoc DL, SDValue Lo, SDValue Hi);
  // Extract the low (sub_lo) or high (sub_hi) i8 half of an i16 SDValue.
  SDValue ExtractI8Half(SDLoc DL, SDValue V, bool Hi);

  // Returns true and fills (Base, Disp) if N is a frame-index-relative
  // address foldable into (IX+d). Used by SelectLoad / SelectStore to
  // emit LD8rIdx / LD8IdxR directly — tablegen can't express these
  // today because the td LD8rIdx / LD8IdxR defs carry no pattern.
  bool foldFrameIdxAddr(SDValue N, SDValue &Base, SDValue &Disp);
};

class Z80DAGToDAGISelLegacy : public SelectionDAGISelLegacy {
public:
  static char ID;
  Z80DAGToDAGISelLegacy(TargetMachine &TM, CodeGenOptLevel OptLevel)
      : SelectionDAGISelLegacy(
            ID, std::make_unique<Z80DAGToDAGISel>(TM, OptLevel)) {}
};

} // end anonymous namespace

char Z80DAGToDAGISelLegacy::ID = 0;

INITIALIZE_PASS(Z80DAGToDAGISelLegacy, DEBUG_TYPE, PASS_NAME, false, false)

//===----------------------------------------------------------------------===//
// Addressing-mode selectors.
//===----------------------------------------------------------------------===//

// (IX+d) / (IY+d). Disp must fit signed 8-bit. We accept:
//   * bare FrameIndex           -> Base=FI, Disp=0
//   * (add FrameIndex, imm8)    -> Base=FI, Disp=imm8
//   * (add IDX16reg, imm8)      -> Base=reg, Disp=imm8
// The FrameIndex wrinkle: at isel time the actual IX offset isn't
// known (eliminateFrameIndex runs post-RA). We emit the FI as the
// base; the register-info pass rewrites it to IX with the computed
// offset folded into the disp operand.
bool Z80DAGToDAGISel::SelectAddrIdx(SDValue N, SDValue &Base, SDValue &Disp) {
  SDLoc DL(N);
  EVT VT = N.getValueType();

  // Bare frame index.
  if (auto *FI = dyn_cast<FrameIndexSDNode>(N)) {
    Base = CurDAG->getTargetFrameIndex(FI->getIndex(), VT);
    Disp = CurDAG->getTargetConstant(0, DL, MVT::i8);
    return true;
  }

  // (add FI, imm) — only frame-index-based adds reach this selector. A
  // non-FI (add GPR16, imm) is NOT a valid IX+d / IY+d candidate here:
  // the LHS would be a general GPR16 vreg that can't be coerced into an
  // IDX16 physreg at RA time (IX/IY aren't in GPR16), and using that
  // shape leaks into SelectAddrHL as "general pointer+const" — let
  // SelectAddrHL handle it by materializing the computed address in HL.
  if (N.getOpcode() == ISD::ADD) {
    SDValue LHS = N.getOperand(0);
    SDValue RHS = N.getOperand(1);
    auto *C = dyn_cast<ConstantSDNode>(RHS);
    if (!C)
      return false;
    int64_t Off = C->getSExtValue();
    if (Off < -128 || Off > 127)
      return false;

    if (auto *FI = dyn_cast<FrameIndexSDNode>(LHS)) {
      Base = CurDAG->getTargetFrameIndex(FI->getIndex(), VT);
      Disp = CurDAG->getTargetConstant(Off, DL, MVT::i8);
      return true;
    }
    return false;
  }

  return false;
}

// Plain (HL). Accept any pointer-typed SDValue; the register coalescer
// constrains it into HL via the PtrHL class on the consuming instruction.
bool Z80DAGToDAGISel::SelectAddrHL(SDValue N, SDValue &Base) {
  // Reject frame indices — those belong to AddrIdx (IX+d form).
  // ADDs are accepted: SelectAddrIdx rejects non-FI (add GPR16, imm), so
  // by the time the tablegen matcher reaches addr_hl the add is known to
  // be a general pointer arithmetic result; passing it through as Base
  // forces the computed address into HL via the PtrHL class on LD8rHL /
  // LD8HLr, and the coalescer threads it up.
  if (isa<FrameIndexSDNode>(N))
    return false;

  Base = N;
  return true;
}

// (nn) absolute. The ComplexPattern is marked with [imm, globaladdr,
// externalsym] and we only see values wrapped by Z80ISD::WRAPPER at
// this point, since LowerGlobalAddress emits the wrapper.
bool Z80DAGToDAGISel::SelectAddrAbs(SDValue N, SDValue &Addr) {
  SDLoc DL(N);
  EVT VT = N.getValueType();

  if (auto *C = dyn_cast<ConstantSDNode>(N)) {
    Addr = CurDAG->getTargetConstant(C->getZExtValue(), DL, VT);
    return true;
  }

  if (N.getOpcode() == ISD::TargetGlobalAddress ||
      N.getOpcode() == ISD::TargetExternalSymbol) {
    Addr = N;
    return true;
  }

  // Unwrap Z80ISD::WRAPPER to get the target node.
  if (N.getOpcode() == Z80ISD::WRAPPER) {
    Addr = N.getOperand(0);
    return true;
  }

  return false;
}

//===----------------------------------------------------------------------===//
// Custom node selectors.
//===----------------------------------------------------------------------===//

// Z80ISD::BRCOND -> JPcc. Operands: chain, target-bb, cc-imm, glue.
// Selects straight into JPcc with the cc as a target-immediate and the
// glue transferred through.
bool Z80DAGToDAGISel::SelectBrCond(SDNode *N) {
  SDLoc DL(N);
  SDValue Chain  = N->getOperand(0);
  SDValue Target = N->getOperand(1);
  SDValue CC     = N->getOperand(2);
  SDValue Glue   = N->getOperand(3);

  auto *CCImm = cast<ConstantSDNode>(CC);
  SDValue CCTarget =
      CurDAG->getTargetConstant(CCImm->getZExtValue(), DL, MVT::i8);

  SDNode *JP = CurDAG->getMachineNode(Z80::JPcc, DL, MVT::Other, MVT::Glue,
                                      {CCTarget, Target, Chain, Glue});
  ReplaceNode(N, JP);
  return true;
}

// Z80ISD::CALL -> CALL16. Operand layout coming in:
//   0: chain
//   1: callee (TargetGlobalAddress / TargetExternalSymbol / reg)
//   2..N-2: outgoing physreg-use list (plus regmask)
//   N-1: glue (optional)
//
// CALL16 takes a single calltarget operand; physreg uses flow through
// the call-site via the regmask+implicit-use machinery that LowerCall
// already set up. We produce a CALL16 node and carry the chain+glue
// through, preserving the variadic use list via addOperand.
bool Z80DAGToDAGISel::SelectCall(SDNode *N) {
  SDLoc DL(N);
  SDValue Chain = N->getOperand(0);
  SDValue Callee = N->getOperand(1);

  // Gather the tail ops (regmask + implicit regs + optional glue).
  SmallVector<SDValue, 8> Ops;
  Ops.push_back(Callee);
  for (unsigned I = 2, E = N->getNumOperands(); I != E; ++I)
    Ops.push_back(N->getOperand(I));
  Ops.push_back(Chain);

  bool HasGlue = N->getGluedNode() != nullptr;
  if (HasGlue) {
    // Glue operand is already the last op we copied. Move it after the
    // chain (SelectionDAG convention: chain first, glue last).
    SDValue GlueOp = Ops[Ops.size() - 2];
    Ops[Ops.size() - 2] = Chain;
    Ops.back() = GlueOp;
  }

  SDVTList VTs = CurDAG->getVTList(MVT::Other, MVT::Glue);
  SDNode *Call = CurDAG->getMachineNode(Z80::CALL16, DL, VTs, Ops);
  ReplaceNode(N, Call);
  return true;
}

// Z80ISD::PUSH -> PUSH16r. Operands: value, chain, glue?.
bool Z80DAGToDAGISel::SelectPush(SDNode *N) {
  SDLoc DL(N);
  SmallVector<SDValue, 4> Ops;
  Ops.push_back(N->getOperand(0));
  for (unsigned I = 1, E = N->getNumOperands(); I != E; ++I)
    Ops.push_back(N->getOperand(I));

  SDVTList VTs = CurDAG->getVTList(MVT::Other, MVT::Glue);
  SDNode *Push = CurDAG->getMachineNode(Z80::PUSH16r, DL, VTs, Ops);
  ReplaceNode(N, Push);
  return true;
}

// Bare-use FrameIndex (one that wasn't folded into a memory op via
// addr_idx). Materialize it as:
//     LD HL, #0
//     ADD HL, IX        ; via ADD_HL_SP actually — FP is IX so we
// want the FI to resolve to (IX+offset). Since the offset isn't known
// at isel time, we leave it as a TargetFrameIndex of a LD_rr_nn, which
// gets rewritten by eliminateFrameIndex with the absolute IX offset.
//
// Simpler alternative: emit a MOV-to-HL via ADD HL,SP where SP is used
// as the base; but kos-fastcall uses IX. For v1 we emit the shape:
//   %vreg = LD_rr_nn <FI>
// and rely on eliminateFrameIndex to recognize the FI operand. That is
// NOT how the framework works though — LD_rr_nn takes an i16imm, not
// a FrameIndex operand. So we report_fatal_error on bare-FI reaching
// selection, forcing the addr_idx path to catch everything. The KOS
// corpus exercised in v1 only uses FIs through loads/stores, so this
// constraint holds.
bool Z80DAGToDAGISel::SelectFrameIndex(SDNode *N) {
  // A bare FrameIndex at select time is an escaping alloca pointer
  // (e.g. `&local` passed to a callee, or stored through). We emit
  // LEA_FI which expands post-RA (during eliminateFrameIndex) to a
  // push-ix/pop-hl + add-bc sequence that yields the effective
  // IX+offset in the destination GPR16.
  auto *FI = cast<FrameIndexSDNode>(N);
  SDLoc DL(N);
  SDValue TFI = CurDAG->getTargetFrameIndex(FI->getIndex(), MVT::i16);
  ReplaceNode(N, CurDAG->getMachineNode(Z80::LEA_FI, DL, MVT::i16, TFI));
  return true;
}

// Emit an EXTRACT_SUBREG that yields the low (sub_lo) or high (sub_hi)
// 8-bit half of a GPR16 value. Uses the target-opcode form so the
// result is a MachineSDNode — the generic legalizer never sees it.
SDValue Z80DAGToDAGISel::ExtractI8Half(SDLoc DL, SDValue V, bool Hi) {
  unsigned Sub = Hi ? Z80::sub_hi : Z80::sub_lo;
  SDValue Idx = CurDAG->getTargetConstant(Sub, DL, MVT::i32);
  SDNode *X = CurDAG->getMachineNode(
      TargetOpcode::EXTRACT_SUBREG, DL, MVT::i8, V, Idx);
  return SDValue(X, 0);
}

// Build a GPR16 i16 value from two i8 halves via REG_SEQUENCE.
SDValue Z80DAGToDAGISel::BuildI16Pair(SDLoc DL, SDValue Lo, SDValue Hi) {
  SDValue RCID = CurDAG->getTargetConstant(Z80::GPR16RegClassID, DL,
                                           MVT::i32);
  SDValue SubLo = CurDAG->getTargetConstant(Z80::sub_lo, DL, MVT::i32);
  SDValue SubHi = CurDAG->getTargetConstant(Z80::sub_hi, DL, MVT::i32);
  const SDValue Ops[] = {RCID, Lo, SubLo, Hi, SubHi};
  SDNode *Seq = CurDAG->getMachineNode(
      TargetOpcode::REG_SEQUENCE, DL, MVT::i16, Ops);
  return SDValue(Seq, 0);
}

// Lower i16 AND / OR / XOR / SUB to a pair of i8 ops across sub-regs.
//
// For AND / OR / XOR the two halves are independent — no flag/carry
// dependency — so we emit two parallel 8-bit rr-form ops and stitch
// the result via REG_SEQUENCE.
//
// For SUB we must model the borrow (F.C) produced by the low-half
// subtract and consumed by the high-half subtract-with-borrow. The
// z80 ISA has no 16-bit SUB instruction: there is SBC HL,rr (ED
// prefix, uses F.C) but no plain SUB HL,rr, and SBC HL,rr still
// requires the carry to be cleared first. The canonical KCC shape
// for `a - b` on a register pair is:
//
//     LD A, a_lo
//     SUB A, b_lo       ; sets F.C = (a_lo < b_lo)
//     LD <lo>, A
//     LD A, a_hi
//     SBC A, b_hi       ; subtract-with-borrow: a_hi - b_hi - F.C
//     LD <hi>, A
//
// We mirror that here by emitting SUB8rr followed by SBC8rr with an
// MVT::Glue edge threading F between them. Both instructions are
// marked Defs = [F] and SBC8rr is Uses = [F] in the td, so the glue
// edge keeps the scheduler from reordering an F-clobber between the
// two or from dropping the F live-range entirely.
bool Z80DAGToDAGISel::SelectI16BinOp(SDNode *N) {
  unsigned Opc = N->getOpcode();
  if (N->getValueType(0) != MVT::i16)
    return false;
  if (Opc != ISD::AND && Opc != ISD::OR && Opc != ISD::XOR &&
      Opc != ISD::SUB)
    return false;

  SDLoc DL(N);
  SDValue A = N->getOperand(0);
  SDValue B = N->getOperand(1);

  SDValue ALo = ExtractI8Half(DL, A, /*Hi=*/false);
  SDValue AHi = ExtractI8Half(DL, A, /*Hi=*/true);
  SDValue BLo = ExtractI8Half(DL, B, /*Hi=*/false);
  SDValue BHi = ExtractI8Half(DL, B, /*Hi=*/true);

  if (Opc == ISD::SUB) {
    // Low half: SUB A, b_lo  ->  produces Lo + Glue (F).
    SDVTList SubVTs = CurDAG->getVTList(MVT::i8, MVT::Glue);
    SDNode *SubLo = CurDAG->getMachineNode(Z80::SUB8pseudo, DL, SubVTs,
                                           {ALo, BLo});
    SDValue Lo = SDValue(SubLo, 0);
    SDValue Glue = SDValue(SubLo, 1);

    // High half: SBC A, b_hi  ->  consumes F via glue, produces Hi
    // and a fresh F (which we discard — no further consumer).
    SDVTList SbcVTs = CurDAG->getVTList(MVT::i8, MVT::Glue);
    SDNode *SbcHi = CurDAG->getMachineNode(Z80::SBC8pseudo, DL, SbcVTs,
                                           {AHi, BHi, Glue});
    SDValue Hi = SDValue(SbcHi, 0);

    SDValue Pair = BuildI16Pair(DL, Lo, Hi);
    ReplaceUses(SDValue(N, 0), Pair);
    CurDAG->RemoveDeadNode(N);
    return true;
  }

  // AND / OR / XOR — independent halves, no flag dependency between them.
  // Emit the GPR8-operand pseudo form. The pseudo expands post-RA into
  // `ld a, src1 ; <op> a, src2 ; ld dst, a`, with redundant ld's removed
  // by the post-RA peephole (machine-cp / LD8rr elim).
  //
  // Using the pseudo (rather than XOR8rr with ACC8 operands directly)
  // keeps the accumulator value in the GPR8 class between chained bit-
  // ops — otherwise the tied ACC8 constraint pins each chain's
  // accumulator to A for its whole lifetime, and on i32 XOR/AND/OR the
  // two parallel byte-lane accumulators both need A simultaneously,
  // which is unsatisfiable (ACC8 = {A}).
  unsigned MachineOpc;
  switch (Opc) {
  case ISD::AND: MachineOpc = Z80::AND8pseudo; break;
  case ISD::OR:  MachineOpc = Z80::OR8pseudo;  break;
  case ISD::XOR: MachineOpc = Z80::XOR8pseudo; break;
  default: llvm_unreachable("unexpected opc");
  }

  SDValue Lo = SDValue(CurDAG->getMachineNode(MachineOpc, DL, MVT::i8,
                                              ALo, BLo),
                       0);
  SDValue Hi = SDValue(CurDAG->getMachineNode(MachineOpc, DL, MVT::i8,
                                              AHi, BHi),
                       0);

  SDValue Pair = BuildI16Pair(DL, Lo, Hi);
  ReplaceUses(SDValue(N, 0), Pair);
  CurDAG->RemoveDeadNode(N);
  return true;
}

// Custom-select a 16-bit load: emit two 8-bit loads, addressing
// (HL) + (HL+1) via the td's LD8rHL. The 'HL+1' side uses INC16r
// directly as a machine node so we don't re-enter the selector.
//
// For v1 we only support plain-(HL) indirect loads (no addr_idx fold
// yet — the addr_idx ComplexPattern fires on the frame-local 8-bit
// paths through SelectLoad/SelectStore). If a 16-bit load targets
// a frame index we fall back to the HL form via a scratch pointer
// materialized by the frame-lowering pass.
bool Z80DAGToDAGISel::SelectI16Load(SDNode *N) {
  auto *LD = cast<LoadSDNode>(N);
  if (LD->getExtensionType() != ISD::NON_EXTLOAD)
    return false;
  if (LD->getMemoryVT() != MVT::i16)
    return false;

  SDLoc DL(N);
  SDValue Chain = LD->getChain();
  SDValue Ptr = LD->getBasePtr();

  // Frame-index-relative i16 load: keep it as one pseudo until
  // eliminateFrameIndex so short offsets can expand to two LD8rIdx
  // ops and long offsets can share one IX+disp materialization across
  // both bytes.
  SDValue FIBase, FIDisp;
  if (foldFrameIdxAddr(Ptr, FIBase, FIDisp)) {
    MachineSDNode *Ld = CurDAG->getMachineNode(
        Z80::LD16rIdx, DL, MVT::i16, MVT::Other, {FIBase, FIDisp, Chain});
    ReplaceUses(SDValue(N, 0), SDValue(Ld, 0));
    ReplaceUses(SDValue(N, 1), SDValue(Ld, 1));
    CurDAG->RemoveDeadNode(N);
    return true;
  }

  // Absolute-address i16 load: bail to TableGen so the
  // `(load addr_abs:$addr)` pattern on LD16HLnn (ld hl,(nn), 3 bytes)
  // fires. Covers globals, external symbols, and integer-constant
  // pointers. All other pointer shapes (reg-held / computed) stay on
  // the INC-HL split-byte path below.
  if (Ptr.getOpcode() == Z80ISD::WRAPPER ||
      Ptr.getOpcode() == ISD::TargetGlobalAddress ||
      Ptr.getOpcode() == ISD::TargetExternalSymbol ||
      isa<ConstantSDNode>(Ptr))
    return false;

  // Lo byte: LD r,(HL) at base.
  MachineSDNode *LdLo = CurDAG->getMachineNode(
      Z80::LD8rHL, DL, MVT::i8, MVT::Other, {Ptr, Chain});
  MachineMemOperand *MMOLo =
      CurDAG->getMachineFunction().getMachineMemOperand(
          LD->getPointerInfo(), MachineMemOperand::MOLoad, 1, Align(1));
  CurDAG->setNodeMemRefs(LdLo, {MMOLo});

  // INC HL for +1, then LD r,(HL) again.
  MachineSDNode *IncHL = CurDAG->getMachineNode(
      Z80::INC16r, DL, MVT::i16, Ptr);
  MachineSDNode *LdHi = CurDAG->getMachineNode(
      Z80::LD8rHL, DL, MVT::i8, MVT::Other,
      {SDValue(IncHL, 0), SDValue(LdLo, 1)});
  MachineMemOperand *MMOHi =
      CurDAG->getMachineFunction().getMachineMemOperand(
          LD->getPointerInfo().getWithOffset(1),
          MachineMemOperand::MOLoad, 1, Align(1));
  CurDAG->setNodeMemRefs(LdHi, {MMOHi});

  SDValue Pair = BuildI16Pair(DL, SDValue(LdLo, 0), SDValue(LdHi, 0));
  ReplaceUses(SDValue(N, 0), Pair);
  ReplaceUses(SDValue(N, 1), SDValue(LdHi, 1));
  CurDAG->RemoveDeadNode(N);
  return true;
}

bool Z80DAGToDAGISel::SelectI16Store(SDNode *N) {
  auto *ST = cast<StoreSDNode>(N);
  if (ST->isTruncatingStore())
    return false;
  if (ST->getMemoryVT() != MVT::i16)
    return false;

  SDLoc DL(N);
  SDValue Chain = ST->getChain();
  SDValue Val = ST->getValue();
  SDValue Ptr = ST->getBasePtr();

  // Frame-index-relative i16 store: keep it as one pseudo until
  // eliminateFrameIndex so a long offset can be lowered once for the
  // whole pair instead of twice for the byte stores.
  SDValue FIBase, FIDisp;
  if (foldFrameIdxAddr(Ptr, FIBase, FIDisp)) {
    MachineSDNode *St = CurDAG->getMachineNode(
        Z80::LD16IdxR, DL, MVT::Other, {FIBase, FIDisp, Val, Chain});
    ReplaceUses(SDValue(N, 0), SDValue(St, 0));
    CurDAG->RemoveDeadNode(N);
    return true;
  }

  // Absolute-address i16 store: bail to TableGen so the
  // `(store GPR16, addr_abs:$addr)` pattern on LD16nnHL (ld (nn),hl,
  // 3 bytes) fires. Covers globals, external symbols, and
  // integer-constant pointers.
  if (Ptr.getOpcode() == Z80ISD::WRAPPER ||
      Ptr.getOpcode() == ISD::TargetGlobalAddress ||
      Ptr.getOpcode() == ISD::TargetExternalSymbol ||
      isa<ConstantSDNode>(Ptr))
    return false;

  SDValue Lo = ExtractI8Half(DL, Val, /*Hi=*/false);
  SDValue Hi = ExtractI8Half(DL, Val, /*Hi=*/true);

  MachineSDNode *StLo = CurDAG->getMachineNode(
      Z80::LD8HLr, DL, MVT::Other, {Ptr, Lo, Chain});
  MachineMemOperand *MMOLo =
      CurDAG->getMachineFunction().getMachineMemOperand(
          ST->getPointerInfo(), MachineMemOperand::MOStore, 1, Align(1));
  CurDAG->setNodeMemRefs(StLo, {MMOLo});

  MachineSDNode *IncHL = CurDAG->getMachineNode(
      Z80::INC16r, DL, MVT::i16, Ptr);
  MachineSDNode *StHi = CurDAG->getMachineNode(
      Z80::LD8HLr, DL, MVT::Other,
      {SDValue(IncHL, 0), Hi, SDValue(StLo, 0)});
  MachineMemOperand *MMOHi =
      CurDAG->getMachineFunction().getMachineMemOperand(
          ST->getPointerInfo().getWithOffset(1),
          MachineMemOperand::MOStore, 1, Align(1));
  CurDAG->setNodeMemRefs(StHi, {MMOHi});

  ReplaceUses(SDValue(N, 0), SDValue(StHi, 0));
  CurDAG->RemoveDeadNode(N);
  return true;
}

bool Z80DAGToDAGISel::foldFrameIdxAddr(SDValue N, SDValue &Base,
                                       SDValue &Disp) {
  SDLoc DL(N);
  EVT VT = N.getValueType();

  if (auto *FI = dyn_cast<FrameIndexSDNode>(N)) {
    Base = CurDAG->getTargetFrameIndex(FI->getIndex(), VT);
    Disp = CurDAG->getTargetConstant(0, DL, MVT::i8);
    return true;
  }
  if (N.getOpcode() == ISD::ADD) {
    auto *FI = dyn_cast<FrameIndexSDNode>(N.getOperand(0));
    auto *C = dyn_cast<ConstantSDNode>(N.getOperand(1));
    if (FI && C) {
      int64_t Off = C->getSExtValue();
      if (Off >= -128 && Off <= 127) {
        Base = CurDAG->getTargetFrameIndex(FI->getIndex(), VT);
        Disp = CurDAG->getTargetConstant(Off, DL, MVT::i8);
        return true;
      }
    }
  }
  return false;
}

// Custom-select 8-bit load whose address is a FrameIndex. Emits
// LD8rIdx (LD r,(IX+d)). No tablegen pattern covers this yet because
// LD8rIdx was defined with `pattern = []` in the instr td to keep the
// addr_idx ComplexPattern from firing on arbitrary pointer values —
// we fold FI-relative loads here in C++.
bool Z80DAGToDAGISel::SelectLoad(SDNode *N) {
  auto *LD = cast<LoadSDNode>(N);
  if (LD->getExtensionType() != ISD::NON_EXTLOAD)
    return false;
  if (LD->getMemoryVT() != MVT::i8)
    return false;

  SDValue Base, Disp;
  if (!foldFrameIdxAddr(LD->getBasePtr(), Base, Disp))
    return false;

  SDLoc DL(N);
  SDValue Chain = LD->getChain();
  SDNode *Ld = CurDAG->getMachineNode(Z80::LD8rIdx, DL, MVT::i8, MVT::Other,
                                      {Base, Disp, Chain});
  ReplaceUses(SDValue(N, 0), SDValue(Ld, 0));
  ReplaceUses(SDValue(N, 1), SDValue(Ld, 1));
  CurDAG->RemoveDeadNode(N);
  return true;
}

bool Z80DAGToDAGISel::SelectStore(SDNode *N) {
  auto *ST = cast<StoreSDNode>(N);
  if (ST->isTruncatingStore())
    return false;
  if (ST->getMemoryVT() != MVT::i8)
    return false;

  SDValue Base, Disp;
  if (!foldFrameIdxAddr(ST->getBasePtr(), Base, Disp))
    return false;

  SDLoc DL(N);
  SDValue Chain = ST->getChain();
  SDValue Val = ST->getValue();
  SDNode *St = CurDAG->getMachineNode(Z80::LD8IdxR, DL, MVT::Other,
                                      {Base, Disp, Val, Chain});
  ReplaceUses(SDValue(N, 0), SDValue(St, 0));
  CurDAG->RemoveDeadNode(N);
  return true;
}

//===----------------------------------------------------------------------===//
// Select dispatch.
//===----------------------------------------------------------------------===//

void Z80DAGToDAGISel::Select(SDNode *N) {
  if (N->isMachineOpcode()) {
    N->setNodeId(-1);
    return;
  }

  switch (N->getOpcode()) {
  case Z80ISD::BRCOND:
    if (SelectBrCond(N))
      return;
    break;
  case Z80ISD::CALL:
    if (SelectCall(N))
      return;
    break;
  case Z80ISD::PUSH:
    if (SelectPush(N))
      return;
    break;
  case ISD::ADD: {
    // i16 ADD -> ADD HL, rr with $hl physreg threading.
    // See the CMP16_ULT case below for the rationale: by modeling HL as
    // an implicit physreg on ADD_HL_rr and emitting CopyToReg/CopyFromReg
    // at select time, we keep surrounding vregs in GPR16 and bound the
    // $hl live range to the add itself. Pre-existing td patterns over
    // (add GPR16, GPR16) routed through PtrHL vregs and blew up the
    // allocator on the fib recursive loop.
    if (N->getValueType(0) != MVT::i16)
      break;
    SDLoc DL(N);
    SDValue LHS = N->getOperand(0);
    SDValue RHS = N->getOperand(1);

    SDValue InChain =
        CurDAG->getCopyToReg(CurDAG->getEntryNode(), DL, Z80::HL, LHS,
                             SDValue());
    SDValue InGlue = InChain.getValue(1);

    // x + x shape: see ADD16_FLAG / ADC16 case below for the operand-
    // aliasing-with-implicit-HL rationale. SHL16_1pseudo = `add hl, hl`.
    unsigned AddOpc = (LHS == RHS) ? Z80::SHL16_1pseudo : Z80::ADD_HL_rr;
    SmallVector<SDValue, 2> AddOps;
    if (AddOpc == Z80::ADD_HL_rr)
      AddOps.push_back(RHS);
    AddOps.push_back(InGlue);

    SDNode *Add = CurDAG->getMachineNode(
        AddOpc, DL, MVT::Glue, AddOps);
    SDValue AddGlue = SDValue(Add, 0);

    SDValue Out = CurDAG->getCopyFromReg(InChain, DL, Z80::HL, MVT::i16,
                                         AddGlue);
    ReplaceUses(SDValue(N, 0), Out);
    CurDAG->RemoveDeadNode(N);
    return;
  }
  case Z80ISD::ADD16_FLAG:
  case Z80ISD::SUB16_FLAG:
  case Z80ISD::ADC16:
  case Z80ISD::SBC16: {
    // Same HL-threading pattern as ISD::ADD. These nodes are the low-
    // and high-halves of the i32 add/sub chain, so they also need to
    // produce a glue output for the next hop. ADC16 / SBC16 additionally
    // consume a glue input (F.C from the preceding op).
    unsigned Opc = N->getOpcode();
    bool HasGlueIn = (Opc == Z80ISD::ADC16 || Opc == Z80ISD::SBC16);

    SDLoc DL(N);
    SDValue LHS = N->getOperand(0);
    SDValue RHS = N->getOperand(1);
    SDValue GlueIn =
        HasGlueIn ? N->getOperand(N->getNumOperands() - 1) : SDValue();

    // hl = hl + hl / hl = hl + hl + C shape: when LHS and RHS are the same
    // SDValue, a GPR16:$src2 operand on ADD_HL_rr / ADC_HL_rr would pin
    // that vreg to HL (the only class that overlaps the implicit $hl), and
    // the RA sees two HL-constrained operands colliding on one register.
    // Emit the operand-free `add hl, hl` / `adc hl, hl` pseudo instead —
    // HL is read and written purely through the implicit physreg path.
    // SUB16/SBC16 are never emitted with LHS == RHS (they'd constant-fold
    // to 0 / -C earlier), so this shortcut is only for the ADD family.
    if (LHS == RHS &&
        (Opc == Z80ISD::ADD16_FLAG || Opc == Z80ISD::ADC16)) {
      SDValue InChain =
          CurDAG->getCopyToReg(CurDAG->getEntryNode(), DL, Z80::HL, LHS,
                               GlueIn);
      SDValue CopyGlue = InChain.getValue(1);

      unsigned PseudoOpc =
          Opc == Z80ISD::ADD16_FLAG ? Z80::SHL16_1pseudo : Z80::ADC16_HL_HL;
      SDNode *Op = CurDAG->getMachineNode(
          PseudoOpc, DL, MVT::Glue, ArrayRef<SDValue>{CopyGlue});
      SDValue OpGlue = SDValue(Op, 0);

      SDValue Out = CurDAG->getCopyFromReg(InChain, DL, Z80::HL, MVT::i16,
                                           OpGlue);
      ReplaceUses(SDValue(N, 0), Out);
      ReplaceUses(SDValue(N, 1), Out.getValue(2));
      CurDAG->RemoveDeadNode(N);
      return;
    }

    unsigned MIOpc = Opc == Z80ISD::ADD16_FLAG ? Z80::ADD_HL_rr
                   : Opc == Z80ISD::SUB16_FLAG ? Z80::SUB16pseudo
                   : Opc == Z80ISD::ADC16      ? Z80::ADC_HL_rr
                                               : Z80::SBC_HL_rr;

    SDValue InChain =
        CurDAG->getCopyToReg(CurDAG->getEntryNode(), DL, Z80::HL, LHS, GlueIn);
    SDValue CopyGlue = InChain.getValue(1);

    SDNode *Op = CurDAG->getMachineNode(
        MIOpc, DL, MVT::Glue, ArrayRef<SDValue>{RHS, CopyGlue});
    SDValue OpGlue = SDValue(Op, 0);

    SDValue Out = CurDAG->getCopyFromReg(InChain, DL, Z80::HL, MVT::i16,
                                         OpGlue);
    ReplaceUses(SDValue(N, 0), Out);
    ReplaceUses(SDValue(N, 1), Out.getValue(2));
    CurDAG->RemoveDeadNode(N);
    return;
  }
  case Z80ISD::SEXT16: {
    // HL in, HL out. No glue. Emits `add hl,hl ; sbc hl,hl`.
    SDLoc DL(N);
    SDValue Src = N->getOperand(0);

    SDValue InChain =
        CurDAG->getCopyToReg(CurDAG->getEntryNode(), DL, Z80::HL, Src,
                             SDValue());
    SDValue InGlue = InChain.getValue(1);

    SDNode *Sext = CurDAG->getMachineNode(
        Z80::SEXT16pseudo, DL, MVT::Glue, InGlue);
    SDValue SextGlue = SDValue(Sext, 0);

    SDValue Out = CurDAG->getCopyFromReg(InChain, DL, Z80::HL, MVT::i16,
                                         SextGlue);
    ReplaceUses(SDValue(N, 0), Out);
    CurDAG->RemoveDeadNode(N);
    return;
  }
  case Z80ISD::SHL16_1:
  case Z80ISD::SRL16_1:
  case Z80ISD::SRA16_1: {
    SDLoc DL(N);
    SDValue Src = N->getOperand(0);

    SDValue InChain =
        CurDAG->getCopyToReg(CurDAG->getEntryNode(), DL, Z80::HL, Src,
                             SDValue());
    SDValue InGlue = InChain.getValue(1);

    unsigned PseudoOpc = 0;
    switch (N->getOpcode()) {
    case Z80ISD::SHL16_1: PseudoOpc = Z80::SHL16_1pseudo; break;
    case Z80ISD::SRL16_1: PseudoOpc = Z80::SRL16_1pseudo; break;
    case Z80ISD::SRA16_1: PseudoOpc = Z80::SRA16_1pseudo; break;
    default: llvm_unreachable("unexpected one-bit i16 shift opcode");
    }

    SDNode *Shift = CurDAG->getMachineNode(PseudoOpc, DL, MVT::Glue, InGlue);
    SDValue ShiftGlue = SDValue(Shift, 0);

    SDValue Out = CurDAG->getCopyFromReg(InChain, DL, Z80::HL, MVT::i16,
                                         ShiftGlue);
    ReplaceUses(SDValue(N, 0), Out);
    CurDAG->RemoveDeadNode(N);
    return;
  }
  case Z80ISD::CMP16_ULT: {
    // CMP16ult's lhs must be in HL at execution time (the pseudo emits
    // `or a ; sbc hl, rr`). We model that by passing the lhs through a
    // CopyToReg to the $hl physreg and gluing the resulting CopyToReg
    // into the CMP16ult machine node. Downstream BRCOND / SELECT_CC
    // consumers pick up the new glue via ReplaceUses.
    //
    // Why not a td pattern? A PtrHL-typed $lhs operand forces the
    // coalescer to propagate a single-HL register class through the
    // live range of the lhs value, pinning surrounding vregs to HL and
    // making fib-style recursive loops unallocatable.
    SDLoc DL(N);
    SDValue LHS = N->getOperand(0);
    SDValue RHS = N->getOperand(1);

    SDValue CopyChain = CurDAG->getCopyToReg(
        CurDAG->getEntryNode(), DL, Z80::HL, LHS, SDValue());
    SDValue CopyGlue = CopyChain.getValue(1);

    SDNode *Cmp = CurDAG->getMachineNode(
        Z80::CMP16ult, DL, MVT::Glue,
        ArrayRef<SDValue>{RHS, CopyGlue});

    ReplaceUses(SDValue(N, 0), SDValue(Cmp, 0));
    CurDAG->RemoveDeadNode(N);
    return;
  }
  case ISD::AND:
  case ISD::OR:
  case ISD::XOR:
  case ISD::SUB:
    if (SelectI16BinOp(N))
      return;
    break;
  case ISD::LOAD:
    if (SelectI16Load(N))
      return;
    if (SelectLoad(N))
      return;
    break;
  case ISD::STORE:
    if (SelectI16Store(N))
      return;
    if (SelectStore(N))
      return;
    break;
  case ISD::FrameIndex:
    // Only bare FIs hit this; folded ones go through addr_idx.
    SelectFrameIndex(N);
    return;
  case ISD::ZERO_EXTEND: {
    // i8 -> i16 zero extend: build a GPR16 with the i8 low half and a
    // materialized zero in the high half. This fires from i32 add/sub
    // expansion where setult produces an i8 carry that gets widened
    // back to i16 for the hi-half add.
    if (N->getValueType(0) != MVT::i16 ||
        N->getOperand(0).getValueType() != MVT::i8)
      break;
    SDLoc DL(N);
    SDValue Src = N->getOperand(0);
    SDValue Zero = SDValue(
        CurDAG->getMachineNode(Z80::LD8ri, DL, MVT::i8,
                               CurDAG->getTargetConstant(0, DL, MVT::i8)), 0);
    SDValue Seq = BuildI16Pair(DL, Src, Zero);
    ReplaceUses(SDValue(N, 0), Seq);
    CurDAG->RemoveDeadNode(N);
    return;
  }
  case ISD::SIGN_EXTEND: {
    // i8 -> i16 sign extend: low half is the source byte; high half is
    // 0x00 or 0xFF depending on the source's sign bit. The SignByteA
    // pseudo emits `add a, a; sbc a, a` — a 2-byte sequence that costs
    // one A register and F, and produces the sign byte in A.
    if (N->getValueType(0) != MVT::i16 ||
        N->getOperand(0).getValueType() != MVT::i8)
      break;
    SDLoc DL(N);
    SDValue Src = N->getOperand(0);
    SDValue SignByte = SDValue(
        CurDAG->getMachineNode(Z80::SignByteA, DL, MVT::i8, Src), 0);
    SDValue Seq = BuildI16Pair(DL, Src, SignByte);
    ReplaceUses(SDValue(N, 0), Seq);
    CurDAG->RemoveDeadNode(N);
    return;
  }
  case ISD::ANY_EXTEND: {
    // Treat ANY_EXTEND i8 -> i16 the same as ZERO_EXTEND for our
    // purposes — the hi half is don't-care, but we still need a
    // well-formed GPR16 vreg. Use an undef hi half so RA can pick any
    // reg.
    if (N->getValueType(0) != MVT::i16 ||
        N->getOperand(0).getValueType() != MVT::i8)
      break;
    SDLoc DL(N);
    SDValue Src = N->getOperand(0);
    SDValue Undef = SDValue(
        CurDAG->getMachineNode(TargetOpcode::IMPLICIT_DEF, DL, MVT::i8), 0);
    SDValue Seq = BuildI16Pair(DL, Src, Undef);
    ReplaceUses(SDValue(N, 0), Seq);
    CurDAG->RemoveDeadNode(N);
    return;
  }
  case ISD::TRUNCATE: {
    // i16 -> i8 truncate: extract the low half via EXTRACT_SUBREG.
    if (N->getValueType(0) != MVT::i8 ||
        N->getOperand(0).getValueType() != MVT::i16)
      break;
    SDLoc DL(N);
    SDValue Lo = ExtractI8Half(DL, N->getOperand(0), /*Hi=*/false);
    ReplaceUses(SDValue(N, 0), Lo);
    CurDAG->RemoveDeadNode(N);
    return;
  }
  default:
    break;
  }

  // Fall through to tablegen-generated matcher for everything else.
  SelectCode(N);
}

//===----------------------------------------------------------------------===//
// Pass factory.
//===----------------------------------------------------------------------===//

FunctionPass *llvm::createZ80ISelDag(Z80TargetMachine &TM,
                                     CodeGenOptLevel OptLevel) {
  return new Z80DAGToDAGISelLegacy(TM, OptLevel);
}
