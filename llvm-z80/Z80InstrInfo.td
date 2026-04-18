//===-- Z80InstrInfo.td - Z80 Instruction defs -------------*- tablegen -*-===//
//
// Part of kos-c. See docs/backend-design.md, docs/abi.md.
//
// Covers the M1-M3 Z80 instruction subset:
//   LD       reg↔reg, reg←imm, reg↔(HL), reg↔(IX+d), reg↔(nn)
//   Arith    ADD/ADC/SUB/SBC/AND/OR/XOR A,r/n; INC/DEC r/rp;
//            CP A,r/n; ADD HL,rp; ADC/SBC HL,rp (ED)
//   Control  JP/JP cc, JR/JR cc, CALL/CALL cc, RET/RET cc
//   Stack    PUSH/POP rp
//   EX       EX DE,HL   (critical for kos-fastcall — HL↔DE pivot)
//
// Instruction NAMES in this file are the contract between B2 (this
// task) and B4 (Z80FrameLowering.cpp, Z80RegisterInfo.cpp). Any
// rename requires a synchronous change on the C++ side. The shared
// vocabulary established at B1 hand-off:
//   PUSH16r, POP16r          — push/pop rp  (GPR16_ALL)
//   LD_rr_nn                 — ld rp,#imm16 (for frame sizing)
//   ADD_HL_rr, ADD_HL_SP     — add hl,rp / add hl,sp
//   LD_SP_HL, LD_SP_IX       — ld sp,hl / ld sp,ix
//   LD_IX_nn, ADD_IX_SP      — prologue helpers
//   RET                      — plain ret
//   ADJCALLSTACKDOWN / UP    — call-frame setup/destroy
//
// OUT OF SCOPE for this task (M4+): ED-prefix ops beyond ADC/SBC HL,rr,
// IX/IY variants beyond LD r,(IX+d), bit ops, rotates/shifts, DJNZ,
// I/O, interrupt ops, MULUW. See docs/phase-b-tasks.md.
//
// Encoding bit fields are intentionally NOT populated. v1 emits text
// asm only (design §6); MCCodeEmitter is deferred to post-M5. The
// AsmWriter generator uses each def's AsmString to emit text.
//
//===----------------------------------------------------------------------===//

//===----------------------------------------------------------------------===//
// SelectionDAG target-specific nodes.
//
// Declared here so C++ LowerCall / LowerReturn code (B3) can emit them.
//===----------------------------------------------------------------------===//

def SDT_Z80Call         : SDTypeProfile<0, -1, [SDTCisVT<0, i16>]>;
def SDT_Z80RetGlue      : SDTypeProfile<0, 0, []>;
def SDT_Z80CallSeqStart :
    SDCallSeqStart<[SDTCisVT<0, i16>, SDTCisVT<1, i16>]>;
def SDT_Z80CallSeqEnd   :
    SDCallSeqEnd<[SDTCisVT<0, i16>, SDTCisVT<1, i16>]>;
def SDT_Z80Wrapper      :
    SDTypeProfile<1, 1, [SDTCisSameAs<0, 1>, SDTCisPtrTy<0>]>;
def SDT_Z80Cmp          :
    SDTypeProfile<0, 2, [SDTCisSameAs<0, 1>]>;
def SDT_Z80BrCond       :
    SDTypeProfile<0, 2, [SDTCisVT<0, OtherVT>, SDTCisVT<1, i8>]>;
def SDT_Z80Push         :
    SDTypeProfile<0, 1, [SDTCisVT<0, i16>]>;
def SDT_Z80SelectCC :
    SDTypeProfile<1, 3, [SDTCisSameAs<0, 1>, SDTCisSameAs<1, 2>,
                         SDTCisVT<3, i8>]>;
def SDT_Z80Cmp16 :
    SDTypeProfile<0, 2, [SDTCisVT<0, i16>, SDTCisVT<1, i16>]>;
def SDT_Z80BinOp16Flag :
    SDTypeProfile<1, 2, [SDTCisVT<0, i16>, SDTCisSameAs<0, 1>,
                         SDTCisSameAs<0, 2>]>;

def Z80call : SDNode<"Z80ISD::CALL", SDT_Z80Call,
                     [SDNPHasChain, SDNPOutGlue, SDNPOptInGlue, SDNPVariadic]>;
def Z80retglue : SDNode<"Z80ISD::RET_GLUE", SDT_Z80RetGlue,
                        [SDNPHasChain, SDNPOptInGlue, SDNPVariadic]>;
def Z80callseq_start : SDNode<"ISD::CALLSEQ_START", SDT_Z80CallSeqStart,
                              [SDNPHasChain, SDNPOutGlue]>;
def Z80callseq_end   : SDNode<"ISD::CALLSEQ_END", SDT_Z80CallSeqEnd,
                              [SDNPHasChain, SDNPOptInGlue, SDNPOutGlue]>;

// Wraps TargetGlobalAddress / TargetExternalSymbol so absolute-address
// patterns match through it.
def Z80wrapper : SDNode<"Z80ISD::WRAPPER", SDT_Z80Wrapper>;

// Flag-producing compare (no result; glues into subsequent branch).
def Z80cmp : SDNode<"Z80ISD::CMP", SDT_Z80Cmp, [SDNPOutGlue]>;

// Conditional branch on F. Operand 0 is the target BB; operand 1 is
// an i8 cond-code immediate (Z80::CC_NZ / CC_Z / ...).
def Z80brcond : SDNode<"Z80ISD::BRCOND", SDT_Z80BrCond,
                       [SDNPHasChain, SDNPInGlue]>;

// Outgoing stack-argument push. LowerCall emits this for stack-passed
// i16 values so the caller can use native PUSH sequencing instead of
// reserving a byte range and storing through SP-relative temporaries.
def Z80push : SDNode<"Z80ISD::PUSH", SDT_Z80Push,
                     [SDNPHasChain, SDNPOptInGlue, SDNPOutGlue]>;

// Select-on-flag pseudo: produces one of two values based on the flag
// register set by an immediately-preceding Z80cmp. Expanded by
// EmitInstrWithCustomInserter into a diamond-shaped CFG with a PHI at
// the merge block. Operands: (trueval, falseval, cc-imm); takes glue.
def Z80selectcc : SDNode<"Z80ISD::SELECT_CC", SDT_Z80SelectCC,
                         [SDNPInGlue]>;

// 16-bit unsigned compare that produces flag state via the canonical
// `or a ; sbc hl, rr` z80 sequence. Produces carry = (LHS < RHS) in F.
// LHS must be materializable as HL at select time (PtrHL-constrained);
// RHS is any GPR16. Clobbers HL (the subtract result is discarded).
def Z80cmp16ult : SDNode<"Z80ISD::CMP16_ULT", SDT_Z80Cmp16, [SDNPOutGlue]>;

// 16-bit flag-producing add (ADD HL,rr): (lhs, rhs) -> (sum, F.C-out).
// Used as the low half of i32 add custom-lowering. LHS is HL-constrained
// because ADD HL,rr is two-address and pins the accumulator to HL.
def Z80add16flag : SDNode<"Z80ISD::ADD16_FLAG", SDT_Z80BinOp16Flag,
                          [SDNPOutGlue]>;

// 16-bit add-with-carry (ADC HL,rr): glue in = F.C from prior op.
def Z80adc16 : SDNode<"Z80ISD::ADC16", SDT_Z80BinOp16Flag,
                      [SDNPInGlue, SDNPOutGlue]>;

// 16-bit flag-producing subtract (OR A; SBC HL,rr): clears F.C then
// subtracts, producing a fresh borrow in F.C.
def Z80sub16flag : SDNode<"Z80ISD::SUB16_FLAG", SDT_Z80BinOp16Flag,
                          [SDNPOutGlue]>;

// 16-bit subtract-with-borrow (SBC HL,rr).
def Z80sbc16 : SDNode<"Z80ISD::SBC16", SDT_Z80BinOp16Flag,
                      [SDNPInGlue, SDNPOutGlue]>;

// Sign-extension splat: i16 in HL → 0x0000 / 0xFFFF in HL based on
// sign bit. Emitted by LowerShiftToLibCall in place of `__ashrhi3`
// for the SRA i16 by 15 shape that the type legalizer creates when
// widening i16→i32. Selected to a 3-byte inline pseudo (see
// SEXT16pseudo below).
def SDT_Z80SExt16 : SDTypeProfile<1, 1, [SDTCisVT<0, i16>, SDTCisSameAs<0, 1>]>;
def Z80sext16 : SDNode<"Z80ISD::SEXT16", SDT_Z80SExt16>;
def Z80shl16_1 : SDNode<"Z80ISD::SHL16_1", SDT_Z80SExt16>;
def Z80srl16_1 : SDNode<"Z80ISD::SRL16_1", SDT_Z80SExt16>;
def Z80sra16_1 : SDNode<"Z80ISD::SRA16_1", SDT_Z80SExt16>;

//===----------------------------------------------------------------------===//
// Operand types.
//
// **Design-decision flag — memory operand modelling**:
//   AVR uses a single `memri` composite for all reg+disp loads; we
//   can't do that cleanly on Z80 because the addressing modes take
//   different base-register classes and have very different sizes:
//     1. `(HL)`     — 1-byte op, HL only, no displacement.
//     2. `(IX+d)` / `(IY+d)` — 3-byte op, IDX16 + signed-8-bit disp.
//     3. `(nn)`     — 3-byte op, absolute i16, A-only for LD.
//   Each gets its own Operand / ComplexPattern so the selector can
//   price them independently. Accepted.
//
// **Design-decision flag — flag register F**:
//   F is NOT a SelectionDAG operand. It's modelled as implicit-def on
//   ALU ops and implicit-use on conditional branches — standard LLVM
//   idiom (X86, AArch64, MSP430, AVR). Glueing via ISD::CopyFromReg
//   was considered and rejected: single-flag-reg target, no payoff.
//
// **Design-decision flag — imm8 range**:
//   i8imm_z80 accepts the full 8-bit range and does NOT constrain
//   signed vs unsigned — individual ops interpret per mnemonic (ADD
//   wraps, CP compares signed-aware). Matches KCC emission idiom.
//===----------------------------------------------------------------------===//

// Immediate-value operands for `ld rr, #nn` / `ld r, #n` / `ld a, #n` —
// sdasz80 requires a `#` prefix on the value even when the value is a
// symbol expression (`ld de, #_sym+1`). The custom PrintMethod adds the
// `#` for expression operands; memory-form operands (inside `(...)`)
// keep using the default printOperand which prints exprs bare.
def i8imm_z80       : Operand<i8>  { let PrintMethod = "printImm8"; }
def i16imm_z80      : Operand<i16> { let PrintMethod = "printImm16"; }
def i16imm_brtarget : Operand<OtherVT>;

// Signed 8-bit displacement for (IX+d), (IY+d).
def s8disp : Operand<i8> {
  let PrintMethod = "printS8Disp";
}

// PC-relative branch displacement for JR / JR cc. Range -128..+127.
// Selected from 16-bit absolute targets by a post-isel relaxation pass
// (not yet implemented — JP is always emitted in v1).
def brtarget8 : Operand<OtherVT> {
  let PrintMethod = "printPCRelImm";
  let OperandType = "OPERAND_PCREL";
}

def brtarget16 : Operand<OtherVT>;
def calltarget : Operand<iPTR>;

// Condition-code immediate (NZ=0, Z=1, NC=2, C=3, PO=4, PE=5, P=6, M=7).
def CondCodeOperand : AsmOperandClass { let Name = "CondCode"; }
def cc : Operand<i8> {
  let PrintMethod = "printCondCode";
  let ParserMatchClass = CondCodeOperand;
}

//===----------------------------------------------------------------------===//
// ComplexPatterns.
//
// Implemented in Z80ISelDAGToDAG.cpp. The stub selectors introduced in
// this task return false; B3 populates them. Until then, memory patterns
// using these won't match — but the M1 goal (add two i16 regs) doesn't
// need any memory addressing, so this is fine for the gate.
//===----------------------------------------------------------------------===//

def addr_idx : ComplexPattern<iPTR, 2, "SelectAddrIdx", [frameindex, add]>;
def addr_hl  : ComplexPattern<iPTR, 1, "SelectAddrHL",  []>;
def addr_abs : ComplexPattern<iPTR, 1, "SelectAddrAbs",
                              [imm, globaladdr, externalsym]>;

//===----------------------------------------------------------------------===//
// Frame / call-frame pseudos.
//
// ADJCALLSTACKDOWN / ADJCALLSTACKUP are lowered by the PEI pass via
// TargetInstrInfo::get{CallFrameSetup,Destroy}Opcode (wired in
// Z80InstrInfo.cpp ctor — B3/B4).
//===----------------------------------------------------------------------===//

let Defs = [SP], Uses = [SP] in {
  def ADJCALLSTACKDOWN
      : Z80Pseudo<(outs),
                  (ins i16imm:$amt1, i16imm:$amt2),
                  "#ADJCALLSTACKDOWN $amt1 $amt2",
                  [(Z80callseq_start timm:$amt1, timm:$amt2)]>;

  def ADJCALLSTACKUP
      : Z80Pseudo<(outs),
                  (ins i16imm:$amt1, i16imm:$amt2),
                  "#ADJCALLSTACKUP $amt1 $amt2",
                  [(Z80callseq_end timm:$amt1, timm:$amt2)]>;
}

//===----------------------------------------------------------------------===//
// Stack ops.
//
// PUSH16r / POP16r accept GPR16_ALL so IX/IY can be operands. True
// encoding is 1 byte for BC/DE/HL/AF, 2 bytes for IX/IY (DD/FD E5 or
// DD/FD E1). Worst case (2) recorded here; AsmPrinter resolves.
//===----------------------------------------------------------------------===//

let mayStore = 1, Defs = [SP], Uses = [SP] in {
  def PUSH16r : FUnaryR16<(outs), (ins GPR16_ALL:$src),
                          "push\t$src", []> {
    let Size = 2;
  }
}

let mayLoad = 1, Defs = [SP], Uses = [SP] in {
  def POP16r : FUnaryR16<(outs GPR16_ALL:$dst), (ins),
                         "pop\t$dst", []> {
    let Size = 2;
  }
}

// PUSH AF / POP AF — 1 byte each. AF is not in GPR16_ALL (it's
// non-allocatable), so needs dedicated defs. Used by the long-offset
// (IX+d) lowering in Z80RegisterInfo::eliminateFrameIndex to save A
// and F across the synthesized `ADD HL,BC` (which clobbers F).
let mayStore = 1, Defs = [SP], Uses = [SP, AF] in {
  def PUSH_AF : Z80Inst1<(outs), (ins), "push\taf", []>;
}
let mayLoad = 1, Defs = [SP, AF], Uses = [SP] in {
  def POP_AF : Z80Inst1<(outs), (ins), "pop\taf", []>;
}

//===----------------------------------------------------------------------===//
// 8-bit LD.
//
// `LD r,r'` is the canonical copy; not selected via pattern — emitted
// via copyPhysReg (B3/B4). Still defined so the AsmWriter knows the
// mnemonic and the MI can round-trip.
//===----------------------------------------------------------------------===//

let isMoveReg = 1, isAsCheapAsAMove = 1 in
def LD8rr : FBinRR<(outs GPR8:$dst), (ins GPR8:$src),
                   "ld\t$dst, $src", []>;

// LD r,n — 8-bit immediate.
let isMoveImm = 1, isReMaterializable = 1, isAsCheapAsAMove = 1 in
def LD8ri : FBinRN<(outs GPR8:$dst), (ins i8imm_z80:$imm),
                   "ld\t$dst, $imm",
                   [(set GPR8:$dst, imm:$imm)]>;

// LD r,(HL) / LD (HL),r
def LD8rHL : FLdRHL<(outs GPR8:$dst), (ins PtrHL:$ptr),
                    "ld\t$dst, ($ptr)",
                    [(set GPR8:$dst, (load addr_hl:$ptr))]>;

def LD8HLr : FStHLR<(outs), (ins PtrHL:$ptr, GPR8:$src),
                    "ld\t($ptr), $src",
                    [(store GPR8:$src, addr_hl:$ptr)]>;

// LD (HL),n — 2 bytes.
let mayStore = 1 in
def LD8HLi : Z80Inst2<(outs), (ins PtrHL:$ptr, i8imm_z80:$imm),
                      "ld\t($ptr), $imm",
                      [(store (i8 imm:$imm), addr_hl:$ptr)]>;

// LD r,(IX+d) / LD (IX+d),r — 3 bytes each. sdasz80 accepts the
// asxxxx form `d(ix)` / `-d(ix)` but rejects `(ix+d)` / `(ix-d)`, so
// the AsmString puts the displacement first and wraps the base in
// parens; printS8Disp emits the signed numeric displacement with no
// extra operator.
def LD8rIdx : FLdRIdx<(outs GPR8:$dst), (ins IDX16:$base, s8disp:$disp),
                      "ld\t$dst, $disp($base)", []>;

def LD8IdxR : FStIdxR<(outs), (ins IDX16:$base, s8disp:$disp, GPR8:$src),
                      "ld\t$disp($base), $src", []>;

// LD (IX+d),n — 4 bytes (DD 36 d n).
let mayStore = 1 in
def LD8IdxI : Z80Inst4<(outs),
                       (ins IDX16:$base, s8disp:$disp, i8imm_z80:$imm),
                       "ld\t$disp($base), $imm", []>;

// LD A,(nn) / LD (nn),A — 3 bytes. A-only; BC/DE/SP forms are
// ED-prefixed 4-byte variants deferred to M4.
def LD8Ann : FLdANN<(outs ACC8:$dst), (ins i16imm:$addr),
                    "ld\t$dst, ($addr)", []>;

def LD8nnA : FStNNA<(outs), (ins i16imm:$addr, ACC8:$src),
                    "ld\t($addr), $src", []>;

//===----------------------------------------------------------------------===//
// 16-bit LD.
//===----------------------------------------------------------------------===//

// LD rp,nn — the workhorse for materializing constants and addresses.
// Named LD_rr_nn by contract with B4.
let isMoveImm = 1, isReMaterializable = 1, isAsCheapAsAMove = 1 in
def LD_rr_nn : FBinRPNN<(outs GPR16:$dst), (ins i16imm_z80:$imm),
                        "ld\t$dst, $imm",
                        [(set GPR16:$dst, imm:$imm)]>;

// LD IX,nn / LD IY,nn — 4 bytes (DD/FD 21 nn nn).
def LD_IX_nn : Z80Inst4<(outs), (ins i16imm_z80:$imm),
                        "ld\tix, $imm", []> {
  let Defs = [IX];
}

// LD HL,(nn) — 3 bytes. `addr_abs` matches globaladdr / externalsym /
// imm (unwrapped from Z80ISD::WRAPPER by SelectAddrAbs). The custom
// C++ SelectI16Load bails for these pointer shapes so this td pattern
// is the one that fires.
def LD16HLnn : FLdRPNN<(outs PtrHL:$dst), (ins i16imm:$addr),
                       "ld\t$dst, ($addr)",
                       [(set PtrHL:$dst, (load addr_abs:$addr))]>;

// LD (nn),HL — 3 bytes. Symmetric with LD16HLnn: SelectI16Store punts
// absolute-address pointers here instead of the INC-HL split-byte path.
def LD16nnHL : FStNNRP<(outs), (ins i16imm:$addr, PtrHL:$src),
                       "ld\t($addr), $src",
                       [(store PtrHL:$src, addr_abs:$addr)]>;

// 16-bit frame/indexed access pseudos. These are expanded during
// eliminateFrameIndex, which can then share one long-offset address
// materialization across both bytes instead of paying the 8-bit helper
// sequence twice.
let isPseudo = 1, isCodeGenOnly = 1 in {
  def LD16rIdx : Z80Pseudo<(outs GPR16:$dst), (ins IDX16:$base, s8disp:$disp),
                           "# LD16rIdx $dst, $disp($base)", []>;
  def LD16IdxR : Z80Pseudo<(outs), (ins IDX16:$base, s8disp:$disp, GPR16:$src),
                           "# LD16IdxR $disp($base), $src", []>;
}

// LEA_FI — load effective address of a frame-local slot into a GPR16.
// Emitted from SelectFrameIndex for bare (escaping) FrameIndex values,
// i.e. an `&local` that doesn't fold into a load/store's (IX+d) form.
// Expanded during eliminateFrameIndex (post-RA) to:
//   push ix          ; 2 bytes
//   pop  hl          ; 1 byte   — hl = ix
//   ld   bc, #off    ; 3 bytes
//   add  hl, bc      ; 1 byte   — hl = ix + off; clobbers F
//   push hl / pop $dst   ; 2 bytes; no-op when dst == hl
// Clobbers HL, BC, F regardless of $dst; the implicit defs below inform
// the allocator. Size=10 worst case (9 if dst is HL).
let isPseudo = 1, isCodeGenOnly = 1, Defs = [HL, BC, F] in
def LEA_FI : Z80Pseudo<(outs GPR16:$dst), (ins i32imm:$fi),
                       "# LEA_FI $dst, $fi", []> {
  let Size = 10;
}

// LD SP,HL — 1 byte (F9). LD SP,IX — 2 bytes (DD F9).
let Defs = [SP], Uses = [SP] in {
  def LD_SP_HL : Z80Inst1<(outs), (ins PtrHL:$src),
                          "ld\tsp, $src", []>;

  def LD_SP_IX : Z80Inst2<(outs), (ins), "ld\tsp, ix", []> {
    let Uses = [IX, SP];
  }
}

//===----------------------------------------------------------------------===//
// 16-bit arithmetic.
//
// **Design-decision flag — i16 add lowering**:
//   ADD HL,rp is a two-address op: `HL = HL + rp`. We model with a tied
//   constraint $dst=$src1 where $src1 ∈ PtrHL (so allocator knows the
//   result MUST be in HL) and $src2 ∈ GPR16. The coalescer will insert
//   the copies needed to feed HL. This matches X86's two-address ALU
//   pattern.
//
//   KCC emits a slightly different shape (gen.c:4495+): it materializes
//   both pairs first via `fetchPair(HL, left)` then `add hl,<right>`.
//   Post-M1 we may want a pseudo `ADD16pseudo` that always lowers to
//   that exact sequence so peep rules pattern-match cleanly. FLAG for
//   review after M1 asm diff.
//===----------------------------------------------------------------------===//

// ADD HL,rp: `HL = HL + rp`, two-address. Tied via $dst = $src1.
//
// ADD HL,rr is physically two-address (HL both src and dst). Modelling
// that with a PtrHL $src1 / PtrHL $dst operand pair and a tied
// constraint puts surrounding vregs into the single-register PtrHL
// class, and `shouldCoalesce` can't stop physreg-driven coalescing from
// propagating the HL-only class through long live ranges — the fib
// recursive loop then has multiple PtrHL live ranges overlapping one
// hardware register and the allocator gives up.
//
// Instead we model HL as an implicit physreg use+def and do the
// CopyToReg/CopyFromReg threading in Z80ISelDAGToDAG.cpp. The
// surrounding vregs stay GPR16 and the $hl live range is short and
// confined to the ADD itself.
let Defs = [HL, F], Uses = [HL] in
def ADD_HL_rr : FAddHLRP<(outs), (ins GPR16:$src2),
                         "add\thl, $src2", []>;

// ADD HL,SP — separate def (SP is not in GPR16).
let Constraints = "$dst = $src1", Defs = [F], Uses = [SP] in {
  def ADD_HL_SP : FAddHLRP<(outs PtrHL:$dst),
                           (ins PtrHL:$src1),
                           "add\thl, sp", []>;
}

// ADD IX,SP — 2-byte prologue helper. IX in, IX out (tied).
let Defs = [F], Uses = [SP] in {
  def ADD_IX_SP : Z80Inst2<(outs), (ins), "add\tix, sp", []> {
    let Defs = [IX, F];
    let Uses = [IX, SP];
  }
}

// ADC HL,rp / SBC HL,rp — 2 bytes (ED prefix). Carries in from F,
// produces F. Like ADD_HL_rr these are physically two-address on HL;
// we model HL as an implicit physreg and do the CopyToReg/CopyFromReg
// threading in Z80ISelDAGToDAG.cpp. See the ADD_HL_rr comment above.
let Defs = [HL, F], Uses = [HL, F] in {
  def ADC_HL_rr : Z80Inst2<(outs), (ins GPR16:$src2),
                           "adc\thl, $src2", []> {
    let Prefix = PrefixED;
  }
  def SBC_HL_rr : Z80Inst2<(outs), (ins GPR16:$src2),
                           "sbc\thl, $src2", []> {
    let Prefix = PrefixED;
  }
}

// 16-bit flag-producing SUB pseudo: z80 has no bare SUB HL,rr, so we
// emit `or a ; sbc hl, rr` (3 bytes). The OR clears F.C; the subsequent
// SBC subtracts LHS - RHS - 0, leaving F.C = borrow. Same HL-implicit
// model as ADD_HL_rr / ADC_HL_rr / SBC_HL_rr.
let Defs = [HL, F, A], Uses = [HL], isCodeGenOnly = 1 in
def SUB16pseudo : Z80Pseudo<(outs), (ins GPR16:$src2),
                            "or\ta\n\tsbc\thl, $src2", []> {
  let Size = 3;
}

// Sign-extension splat pseudo: `add hl,hl ; sbc hl,hl` (3 bytes total —
// 1 byte for `add hl,hl`, 2 bytes for the ED-prefixed `sbc hl,hl`).
// HL in, HL out. Modelled with implicit $hl like the HL-accumulator
// family above.
let Defs = [HL, F], Uses = [HL], isCodeGenOnly = 1 in
def SEXT16pseudo : Z80Pseudo<(outs), (ins),
                             "add\thl, hl\n\tsbc\thl, hl", []> {
  let Size = 3;
}

let Defs = [HL, F], Uses = [HL], isCodeGenOnly = 1 in {
def SHL16_1pseudo : Z80Pseudo<(outs), (ins),
                              "add\thl, hl", []> {
  let Size = 1;
}

def SRL16_1pseudo : Z80Pseudo<(outs), (ins),
                              "srl\th\n\trr\tl", []> {
  let Size = 4;
}

def SRA16_1pseudo : Z80Pseudo<(outs), (ins),
                              "sra\th\n\trr\tl", []> {
  let Size = 4;
}
}

// `adc hl, hl` — i32 shift-by-1 of the high half (hi = hi + hi + C). This
// is the upper companion to SHL16_1pseudo: LowerI32AddSub produces
// ADD16_FLAG(lo,lo) + ADC16(hi,hi,carry), and when both operands are the
// same vreg the ADD_HL_rr / ADC_HL_rr forms collide with themselves at RA
// (explicit $src2:GPR16 + implicit $hl both want HL). This pseudo is
// operand-free: it reads/writes $hl implicitly and threads the carry via F.
let Defs = [HL, F], Uses = [HL, F], isCodeGenOnly = 1 in
def ADC16_HL_HL : Z80Pseudo<(outs), (ins), "adc\thl, hl", []> {
  let Prefix = PrefixED;
  let Size = 2;
}

// INC rp / DEC rp — 1 byte each. Flag-preserving (unique among 16-bit
// ops — critical for peep rules that chain INC HL with no flag clobber).
let Constraints = "$dst = $src" in {
  def INC16r : FUnaryR16<(outs GPR16:$dst), (ins GPR16:$src),
                         "inc\t$dst",
                         [(set GPR16:$dst, (add GPR16:$src, 1))]>;

  def DEC16r : FUnaryR16<(outs GPR16:$dst), (ins GPR16:$src),
                         "dec\t$dst",
                         [(set GPR16:$dst, (add GPR16:$src, -1))]>;
}

// INC SP / DEC SP — 1 byte, flag-preserving. Used by the small-frame
// prologue fast path (see Z80FrameLowering::emitPrologue).
let Defs = [SP], Uses = [SP] in {
  def INC_SP : Z80Inst1<(outs), (ins), "inc\tsp", []>;
  def DEC_SP : Z80Inst1<(outs), (ins), "dec\tsp", []>;
}

//===----------------------------------------------------------------------===//
// 8-bit arithmetic / logical (A-tied).
//
// Z80 A-register is the destination for most 8-bit ALU ops. All of
// these tie A as both source and dest; the other operand is r / n /
// (HL). Flag F is an implicit def.
//===----------------------------------------------------------------------===//

multiclass BinALU8<string mnemonic, SDNode op> {
  let Defs = [F], Constraints = "$dst = $src1", isCommutable = 0 in
  def 8rr : FBinRR<(outs ACC8:$dst), (ins ACC8:$src1, GPR8:$src2),
                   mnemonic # "\ta, $src2",
                   [(set ACC8:$dst, (op ACC8:$src1, GPR8:$src2))]>;

  let Defs = [F], Constraints = "$dst = $src1" in
  def 8ri : FBinRN<(outs ACC8:$dst), (ins ACC8:$src1, i8imm_z80:$imm),
                   mnemonic # "\ta, $imm",
                   [(set ACC8:$dst, (op ACC8:$src1, imm:$imm))]>;

  let Defs = [F], Constraints = "$dst = $src1", mayLoad = 1 in
  def 8rHL : FLdRHL<(outs ACC8:$dst),
                    (ins ACC8:$src1, PtrHL:$ptr),
                    mnemonic # "\ta, ($ptr)",
                    [(set ACC8:$dst,
                          (op ACC8:$src1, (load addr_hl:$ptr)))]>;
}

defm ADD : BinALU8<"add", add>;
defm SUB : BinALU8<"sub", sub>;
defm AND : BinALU8<"and", and>;
defm OR  : BinALU8<"or",  or>;
defm XOR : BinALU8<"xor", xor>;

// GPR8-operand pseudo forms for AND / OR / XOR. The hardware
// AND8rr/OR8rr/XOR8rr are tied to ACC8 — both source-1 and dest must be
// A. When the selector expands an i16 AND/OR/XOR to two 8-bit ops across
// sub_hi / sub_lo halves, using the ACC8 form directly pins each byte-
// lane accumulator to A for its whole lifetime. Chained i32 bitops then
// keep two parallel ACC8 vregs live simultaneously, which is
// unsatisfiable (ACC8 = {A}, one register).
//
// These pseudos take GPR8 operands with no tied constraint, so the
// allocator is free to place $src1, $src2, and $dst in any 8-bit
// register. They expand after regalloc to the hardware form with
// explicit `ld a, src1 ; <op> a, src2 ; ld dst, a` bracketing; post-RA
// machine-cp and LD8rr elimination drop the redundant LD's whenever any
// of src1 / dst already landed in A.
// $src2 is constrained to GPR8noA: if it were allowed in A, the leading
// `ld a, $src1` would overwrite the value we're about to read as the
// op's second operand. $src1 and $dst can freely land in any GPR8; if
// they happen to land in A, the resulting `ld a, a` is a harmless 1-byte
// self-move that kos-peep's self-move rule strips (see
// kos-peep/rules/peeph-z80.def).
let isPseudo = 1, isCodeGenOnly = 1, Defs = [A, F] in {
  def AND8pseudo : Z80Pseudo<(outs GPR8:$dst),
                             (ins GPR8:$src1, GPR8noA:$src2),
                             "ld\ta, $src1\n\tand\ta, $src2\n\tld\t$dst, a",
                             [(set GPR8:$dst,
                                   (and GPR8:$src1, GPR8noA:$src2))]> {
    let Size = 3;
  }
  def OR8pseudo  : Z80Pseudo<(outs GPR8:$dst),
                             (ins GPR8:$src1, GPR8noA:$src2),
                             "ld\ta, $src1\n\tor\ta, $src2\n\tld\t$dst, a",
                             [(set GPR8:$dst,
                                   (or GPR8:$src1, GPR8noA:$src2))]> {
    let Size = 3;
  }
  def XOR8pseudo : Z80Pseudo<(outs GPR8:$dst),
                             (ins GPR8:$src1, GPR8noA:$src2),
                             "ld\ta, $src1\n\txor\ta, $src2\n\tld\t$dst, a",
                             [(set GPR8:$dst,
                                   (xor GPR8:$src1, GPR8noA:$src2))]> {
    let Size = 3;
  }
  // No DAG pattern: used only by SelectI16BinOp(SUB) to break the ACC8
  // chain across i16/i32 SUB lowering. `ld a, src1` / `ld dst, a` don't
  // touch F, so F.C from a preceding SUB/SBC threads through intact.
  def SUB8pseudo : Z80Pseudo<(outs GPR8:$dst),
                             (ins GPR8:$src1, GPR8noA:$src2),
                             "ld\ta, $src1\n\tsub\ta, $src2\n\tld\t$dst, a",
                             []> {
    let Size = 3;
  }
}
// SBC8pseudo additionally reads F (carry-in), so it needs Uses = [F]
// on top of the Defs = [A, F] from above.
let isPseudo = 1, isCodeGenOnly = 1, Defs = [A, F], Uses = [F] in {
  def SBC8pseudo : Z80Pseudo<(outs GPR8:$dst),
                             (ins GPR8:$src1, GPR8noA:$src2),
                             "ld\ta, $src1\n\tsbc\ta, $src2\n\tld\t$dst, a",
                             []> {
    let Size = 3;
  }
}

// ADC / SBC A,r — need F as input (carry-in). No direct DAG pattern;
// used by i16 custom lowering and by post-subc glue.
let Defs = [F], Uses = [F], Constraints = "$dst = $src1" in {
  def ADC8rr : FBinRR<(outs ACC8:$dst), (ins ACC8:$src1, GPR8:$src2),
                      "adc\ta, $src2", []>;
  def SBC8rr : FBinRR<(outs ACC8:$dst), (ins ACC8:$src1, GPR8:$src2),
                      "sbc\ta, $src2", []>;
  def ADC8ri : FBinRN<(outs ACC8:$dst), (ins ACC8:$src1, i8imm_z80:$imm),
                      "adc\ta, $imm", []>;
  def SBC8ri : FBinRN<(outs ACC8:$dst), (ins ACC8:$src1, i8imm_z80:$imm),
                      "sbc\ta, $imm", []>;
}

// CP A,r / CP A,n / CP A,(HL) — flag-producing compare; A is preserved.
let Defs = [F] in {
  def CP8rr : FBinRR<(outs), (ins ACC8:$a, GPR8:$r),
                     "cp\t$a, $r",
                     [(Z80cmp ACC8:$a, GPR8:$r)]>;
  def CP8ri : FBinRN<(outs), (ins ACC8:$a, i8imm_z80:$imm),
                     "cp\t$a, $imm",
                     [(Z80cmp ACC8:$a, (i8 imm:$imm))]>;
  def CP8rHL : FLdRHL<(outs), (ins ACC8:$a, PtrHL:$ptr),
                      "cp\t$a, ($ptr)",
                      [(Z80cmp ACC8:$a, (load addr_hl:$ptr))]>;
}

// INC r / DEC r — 1 byte, flag-setting. Distinct from INC rp.
let Defs = [F], Constraints = "$dst = $src" in {
  def INC8r : FUnaryR8<(outs GPR8:$dst), (ins GPR8:$src),
                       "inc\t$dst",
                       [(set GPR8:$dst, (add GPR8:$src, 1))]>;
  def DEC8r : FUnaryR8<(outs GPR8:$dst), (ins GPR8:$src),
                       "dec\t$dst",
                       [(set GPR8:$dst, (add GPR8:$src, -1))]>;
}

//===----------------------------------------------------------------------===//
// EX DE,HL — the only cheap way to swap the "return reg" (HL) with the
// "2nd arg reg" (DE). 1 byte. Flags untouched.
//===----------------------------------------------------------------------===//

let Defs = [DE, HL], Uses = [DE, HL], isMoveReg = 1 in
def EX_DE_HL : FZero<"ex\tde, hl", []>;

//===----------------------------------------------------------------------===//
// Control flow.
//
// **Design-decision flag — JR vs JP**:
//   ISel still emits JP/JP cc uniformly; a late Z80BranchRelaxation
//   machine pass shrinks them to JR/JR cc where the final block layout
//   fits the relative range. JR defs live here as the relaxation target;
//   isel itself never picks them directly.
//
// **Design-decision flag — CALL / RET pseudos**:
//   Two forms per control flow op:
//     * Real instruction (CALL16 / RET) — concrete size, AsmString.
//     * Pseudo (CALLpseudo / RETpseudo) — variadic wrapper that isel
//       generates from Z80ISD::{CALL,RET_GLUE}, lowered to the real
//       form by Z80ExpandPseudoInsts (B3). Pseudos carry the regmask
//       operand + variadic outgoing regs; the real forms don't.
//   Accepted.
//===----------------------------------------------------------------------===//

let isBranch = 1, isTerminator = 1, isBarrier = 1 in
def JP : FCtrlAbs<(outs), (ins i16imm_brtarget:$target),
                  "jp\t$target",
                  [(br bb:$target)]>;

let isBranch = 1, isTerminator = 1, Uses = [F] in
def JPcc : FCtrlAbs<(outs), (ins cc:$cc, i16imm_brtarget:$target),
                    "jp\t$cc, $target", []>;

let isBranch = 1, isTerminator = 1, isBarrier = 1 in
def JR : FCtrlRel<(outs), (ins brtarget8:$target),
                  "jr\t$target", []>;

let isBranch = 1, isTerminator = 1, Uses = [F] in
def JRcc : FCtrlRel<(outs), (ins cc:$cc, brtarget8:$target),
                    "jr\t$cc, $target", []>;

let isCall = 1, Defs = [SP], Uses = [SP] in {
  def CALL16 : FCtrlAbs<(outs), (ins calltarget:$target),
                        "call\t$target", []>;
  def CALL16cc : FCtrlAbs<(outs), (ins cc:$cc, calltarget:$target),
                          "call\t$cc, $target", []> {
    let Uses = [SP, F];
  }
}

// CALLpseudo — variadic wrapper selected from Z80ISD::CALL. Expanded
// by Z80ExpandPseudoInsts to CALL16.
let isCall = 1, Defs = [SP], Uses = [SP] in
def CALLpseudo : Z80Pseudo<(outs),
                           (ins calltarget:$target, variable_ops),
                           "# CALLpseudo $target",
                           [(Z80call tglobaladdr:$target)]>;

// Explicit register-target variant for indirect calls (future; not
// selected from any pattern in v1).
let isCall = 1, Defs = [SP], Uses = [SP] in
def CALLr : Z80Inst1<(outs), (ins PtrHL:$target),
                     "call\t($target)", []>;

// RET / RET cc — 1 byte each.
let isTerminator = 1, isReturn = 1, isBarrier = 1 in {
  def RET : FRet<(outs), (ins), "ret", [(Z80retglue)]>;

  def RETcc : FRet<(outs), (ins cc:$cc), "ret\t$cc", []> {
    let Uses = [F];
  }
}

//===----------------------------------------------------------------------===//
// Cross-class 16-bit copy pseudo.
//
// `copyPhysReg` (Z80InstrInfo.cpp, B3) expands into two LD r,r ops;
// there is no direct rp-to-rp move on z80. Modelling as a pseudo keeps
// MI well-formed between select and expand-pseudo.
//
// **Design-decision flag**: chose LD/LD pair over PUSH/POP (same size;
// PUSH/POP clobbers flags + touches SP — bad).
//===----------------------------------------------------------------------===//

let isPseudo = 1, isCodeGenOnly = 1, isMoveReg = 1 in
def COPY16 : Z80Pseudo<(outs GPR16_ALL:$dst), (ins GPR16_ALL:$src),
                       "# COPY16 $dst, $src", []>;

//===----------------------------------------------------------------------===//
// SELECT_CC pseudos.
//
// Emitted from Z80ISelLowering's LowerSELECT_CC via Z80ISD::SELECT_CC.
// Each is expanded by Z80TargetLowering::EmitInstrWithCustomInserter
// into a diamond CFG (cmp → jp cc → PHI). The preceding Z80cmp still
// sits in the same MBB and the glue keeps them adjacent through isel.
//===----------------------------------------------------------------------===//
// CMP16ult — 16-bit unsigned compare pseudo, emits as:
//   or    a        ; clear F.C
//   sbc   hl, rr   ; HL = HL - rr; F.C set iff HL < rr (unsigned)
// The subtract result in HL is discarded — only flags matter. Encoded
// as a single AsmString with an embedded newline; sdasz80 accepts that.
// Size = 1 (or a) + 2 (ED 42/52/62/72 — sbc hl,rr) = 3 bytes.
// SBC HL,rr clobbers HL (subtract result is discarded), but the explicit
// PtrHL:$lhs operand — marked killed at use sites — already conveys that
// HL becomes free after this instruction. Redundantly listing HL in both
// `Uses` and `Defs` alongside the explicit operand trips the fast-RA
// "register already used in instr" path; keep only the A/F flags as
// implicit clobbers.
// CMP16ult's lhs must be in HL at execution time. We model this with an
// implicit Uses = [HL] and an explicit GPR16 rhs — the lhs is passed as
// an implicit physreg use, materialized via a COPY to $hl emitted by the
// selection pattern. Keeping the lhs as a virtual PtrHL operand forced a
// single-register (HL-only) class to propagate through the register
// coalescer and pinned surrounding live values to HL, which made
// fib-style recursive loops (two i16 values live across a recursive
// call) unallocatable.
let Defs = [F, A], Uses = [HL], isCompare = 1 in
def CMP16ult : Z80Pseudo<(outs),
                         (ins GPR16:$rhs),
                         "or\ta\n\tsbc\thl, $rhs",
                         []> {
  let Size = 3;
}

// SignByteA — given an i8 in A, compute the sign-extension byte (0xFF if
// $src bit 7 was set, else 0x00) and leave it in A. Used to synthesize
// SIGN_EXTEND i8 -> i16. Sequence:
//   add  a, a    ; shift src bit 7 into F.C (destroys A)
//   sbc  a, a    ; A := 0 - 0 - F.C = 0xFF when F.C==1, else 0x00
// Size = 2 bytes. Clobbers F; $src and $dst tied on A.
let Defs = [F], Constraints = "$src = $dst" in
def SignByteA : Z80Pseudo<(outs ACC8:$dst), (ins ACC8:$src),
                          "add\ta, a\n\tsbc\ta, a", []> {
  let Size = 2;
}

let usesCustomInserter = 1, Uses = [F] in {
  def PseudoSELECT8
      : Z80Pseudo<(outs GPR8:$dst),
                  (ins GPR8:$true, GPR8:$false, cc:$cc),
                  "# PseudoSELECT8 $dst = $cc ? $true : $false",
                  [(set GPR8:$dst,
                        (Z80selectcc GPR8:$true, GPR8:$false, imm:$cc))]>;

  def PseudoSELECT16
      : Z80Pseudo<(outs GPR16:$dst),
                  (ins GPR16:$true, GPR16:$false, cc:$cc),
                  "# PseudoSELECT16 $dst = $cc ? $true : $false",
                  [(set GPR16:$dst,
                        (Z80selectcc GPR16:$true, GPR16:$false, imm:$cc))]>;
}

//===----------------------------------------------------------------------===//
// Top-level isel patterns.
//===----------------------------------------------------------------------===//

// Wrap a global / external symbol into a 16-bit constant-load.
def : Pat<(i16 (Z80wrapper tglobaladdr:$addr)),
          (LD_rr_nn tglobaladdr:$addr)>;
def : Pat<(i16 (Z80wrapper texternalsym:$addr)),
          (LD_rr_nn texternalsym:$addr)>;
