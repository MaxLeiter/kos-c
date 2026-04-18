//===-- Z80InstrFormats.td - Z80 Instruction Formats -------*- tablegen -*-===//
//
// Part of kos-c. See docs/backend-design.md §2, §3.
//
// Z80 instruction-format base classes.
//
// Unlike AVR's fixed 16-bit words, Z80 instructions are variable length:
//   * 1 byte            — the bulk of legacy 8080-ish ops (LD r,r', ADD A,r…)
//   * 2 bytes           — imm8 forms, displacement jumps, some prefixes
//   * 3 bytes           — LD rp,nn, JP/CALL nn, LD A,(nn)
//   * 4 bytes           — IX/IY-displaced loads (DD/FD 36 d n, LD (IX+d),n)
//   * variable (CB/ED/DD/FD/DDCB/FDCB) — prefix-dispatched ops
//
// For v1 we do **not** fill in encoding bit fields — the MC layer is
// text-asm-only (B6) and the MCCodeEmitter is deferred (see design doc
// §6 "MC layer — text asm only for v1"). These format classes instead
// carry:
//   * `Size`       — byte count, used by branch-relaxation and
//                    MCInstrDesc size tracking.
//   * `Prefix`     — informational byte for the AsmPrinter (unused in
//                    v1, wired in B6 when object emission lands).
//   * Operand slots declared by the subclass (outs, ins).
//   * `AsmString`  — textual form, consumed by the TableGen-generated
//                    AsmWriter to produce `.s` output.
//
// Naming: we follow "F<shape>" for format classes, matching AVR's
// convention, except shapes are spelled in Z80 mnemonic terms
// (FRR = reg,reg; FRN = reg,imm8; FRHL = reg,(HL); etc.). The bit
// widths in class names describe the *operand*, not the encoding.
//
//===----------------------------------------------------------------------===//

//===----------------------------------------------------------------------===//
// Prefix byte enumeration.
//
// Informational for v1; the AsmWriter does not emit prefixes (they are
// part of the mnemonic). Wiring kicks in at B6 when an MCCodeEmitter
// appears.
//===----------------------------------------------------------------------===//

class Z80Prefix<bits<8> val> {
  bits<8> Value = val;
}

def NoPrefix : Z80Prefix<0x00>;
def PrefixCB : Z80Prefix<0xCB>;
def PrefixED : Z80Prefix<0xED>;
def PrefixDD : Z80Prefix<0xDD>;
def PrefixFD : Z80Prefix<0xFD>;

//===----------------------------------------------------------------------===//
// Root instruction class.
//
// Every Z80 instruction inherits this directly or via a format subclass.
//===----------------------------------------------------------------------===//

class Z80Inst<dag outs, dag ins, string asmstr, list<dag> pattern>
    : Instruction {
  let Namespace = "Z80";

  dag OutOperandList = outs;
  dag InOperandList = ins;
  let AsmString = asmstr;
  let Pattern = pattern;

  // Default — subclasses override.
  let Size = 1;

  // Prefix byte (informational; unused until B6/object emission).
  Z80Prefix Prefix = NoPrefix;

  // Defaults matching most ALU ops; format subclasses or individual
  // defs override where necessary (EX, LD, RET-cond, etc.).
  let hasSideEffects = 0;
  let mayLoad = 0;
  let mayStore = 0;
}

//===----------------------------------------------------------------------===//
// Pseudo instructions.
//
// Used for ops that can't be expressed directly in TableGen or that
// need C++ custom inserters. Lowered by Z80ExpandPseudoInsts (B3/B4)
// before AsmPrinter.
//===----------------------------------------------------------------------===//

class Z80Pseudo<dag outs, dag ins, string asmstr, list<dag> pattern>
    : Z80Inst<outs, ins, asmstr, pattern> {
  let isPseudo = 1;
  let isCodeGenOnly = 1;
  let Size = 0;
}

//===----------------------------------------------------------------------===//
// Size-annotated bases.
//
// These set Size only; operand/AsmString shape is defined by the
// format subclasses below.
//===----------------------------------------------------------------------===//

class Z80Inst1<dag outs, dag ins, string asmstr, list<dag> pattern>
    : Z80Inst<outs, ins, asmstr, pattern> {
  let Size = 1;
}

class Z80Inst2<dag outs, dag ins, string asmstr, list<dag> pattern>
    : Z80Inst<outs, ins, asmstr, pattern> {
  let Size = 2;
}

class Z80Inst3<dag outs, dag ins, string asmstr, list<dag> pattern>
    : Z80Inst<outs, ins, asmstr, pattern> {
  let Size = 3;
}

class Z80Inst4<dag outs, dag ins, string asmstr, list<dag> pattern>
    : Z80Inst<outs, ins, asmstr, pattern> {
  let Size = 4;
}

//===----------------------------------------------------------------------===//
// Operand-shape format classes.
//
// The "shape" refers to what the instruction's operands look like,
// not the exact byte encoding. Encoding bits are deferred to B6.
//===----------------------------------------------------------------------===//

// Zero-operand, 1-byte opcode. E.g. RET, EXX, EX DE,HL (the fixed form),
// SCF, CCF, HALT, NOP.
class FZero<string asmstr, list<dag> pattern>
    : Z80Inst1<(outs), (ins), asmstr, pattern>;

// Unary 8-bit register op, 1 byte. E.g. INC r, DEC r.
class FUnaryR8<dag outs, dag ins, string asmstr, list<dag> pattern>
    : Z80Inst1<outs, ins, asmstr, pattern>;

// Unary 16-bit register pair op, 1 byte. E.g. INC rp, DEC rp, PUSH rp,
// POP rp.
class FUnaryR16<dag outs, dag ins, string asmstr, list<dag> pattern>
    : Z80Inst1<outs, ins, asmstr, pattern>;

// Binary 8-bit register-register op, 1 byte. E.g. LD r,r' (except
// LD r,(HL) which is FLdRHL), ADD A,r, AND r.
class FBinRR<dag outs, dag ins, string asmstr, list<dag> pattern>
    : Z80Inst1<outs, ins, asmstr, pattern>;

// 8-bit register ← imm8, 2 bytes. E.g. LD r,n; ADD A,n; AND n.
class FBinRN<dag outs, dag ins, string asmstr, list<dag> pattern>
    : Z80Inst2<outs, ins, asmstr, pattern>;

// 16-bit register pair ← imm16, 3 bytes. E.g. LD rp,nn.
class FBinRPNN<dag outs, dag ins, string asmstr, list<dag> pattern>
    : Z80Inst3<outs, ins, asmstr, pattern>;

// 8-bit register ← (HL), 1 byte. E.g. LD r,(HL); ADD A,(HL).
class FLdRHL<dag outs, dag ins, string asmstr, list<dag> pattern>
    : Z80Inst1<outs, ins, asmstr, pattern> {
  let mayLoad = 1;
}

// (HL) ← 8-bit register, 1 byte. E.g. LD (HL),r.
class FStHLR<dag outs, dag ins, string asmstr, list<dag> pattern>
    : Z80Inst1<outs, ins, asmstr, pattern> {
  let mayStore = 1;
}

// 8-bit register ← (IX+d) / (IY+d), 3 bytes (DD/FD + op + d).
class FLdRIdx<dag outs, dag ins, string asmstr, list<dag> pattern>
    : Z80Inst3<outs, ins, asmstr, pattern> {
  let mayLoad = 1;
}

// (IX+d) / (IY+d) ← 8-bit register, 3 bytes.
class FStIdxR<dag outs, dag ins, string asmstr, list<dag> pattern>
    : Z80Inst3<outs, ins, asmstr, pattern> {
  let mayStore = 1;
}

// 16-bit load from absolute address. LD HL,(nn) = 3 bytes; LD rp,(nn)
// for BC/DE/SP is ED-prefixed = 4 bytes. We size-annotate at the def
// level when needed; the class is 3-byte default for HL.
class FLdRPNN<dag outs, dag ins, string asmstr, list<dag> pattern>
    : Z80Inst3<outs, ins, asmstr, pattern> {
  let mayLoad = 1;
}

// (nn) ← 16-bit register pair. Same size caveat as FLdRPNN.
class FStNNRP<dag outs, dag ins, string asmstr, list<dag> pattern>
    : Z80Inst3<outs, ins, asmstr, pattern> {
  let mayStore = 1;
}

// LD A,(nn) / LD (nn),A — 3 bytes.
class FLdANN<dag outs, dag ins, string asmstr, list<dag> pattern>
    : Z80Inst3<outs, ins, asmstr, pattern> {
  let mayLoad = 1;
}
class FStNNA<dag outs, dag ins, string asmstr, list<dag> pattern>
    : Z80Inst3<outs, ins, asmstr, pattern> {
  let mayStore = 1;
}

// ADD HL,rp — 1 byte. Uses HL implicitly as both src+dst (tied in the
// def itself).
class FAddHLRP<dag outs, dag ins, string asmstr, list<dag> pattern>
    : Z80Inst1<outs, ins, asmstr, pattern>;

// 16-bit absolute control flow: JP nn, CALL nn, JP cc,nn, CALL cc,nn.
// 3 bytes.
class FCtrlAbs<dag outs, dag ins, string asmstr, list<dag> pattern>
    : Z80Inst3<outs, ins, asmstr, pattern>;

// 8-bit relative branch: JR e, JR cc,e. 2 bytes.
class FCtrlRel<dag outs, dag ins, string asmstr, list<dag> pattern>
    : Z80Inst2<outs, ins, asmstr, pattern>;

// RET / RET cc — 1 byte.
class FRet<dag outs, dag ins, string asmstr, list<dag> pattern>
    : Z80Inst1<outs, ins, asmstr, pattern>;
