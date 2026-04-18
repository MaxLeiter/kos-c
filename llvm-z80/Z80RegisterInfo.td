//===-- Z80RegisterInfo.td - Z80 Register defs -------------*- tablegen -*-===//
//
// Part of kos-c. See docs/backend-design.md §3, docs/abi.md.
//
// Vanilla Z80 register file for v1 (no ez80, no Z80N, no GB-Z80).
// Organization mirrors AVR/MSP430 conventions:
//   * 8-bit GPRs defined first.
//   * 16-bit pairs BC/DE/HL declared with sub_hi/sub_lo subregs over
//     their 8-bit halves.
//   * IX/IY modeled as atomic GPR16 (no 8-bit subreg decomposition on
//     vanilla z80 — the IXH/IXL halves are undocumented and not
//     exposed here).
//   * SP is reserved (managed by frame lowering).
//   * PC is non-allocatable.
//   * Shadow bank (AF'/BC'/DE'/HL') and I/R are declared-but-reserved
//     so later work can reference them without adding registers.
//
//===----------------------------------------------------------------------===//

class Z80Reg<bits<4> num, string n, list<string> alt = []> : Register<n> {
  field bits<4> Num = num;
  let Namespace = "Z80";
  let HWEncoding{3-0} = num;
  let AltNames = alt;
}

class Z80RegWithSubregs<bits<4> num, string n, list<Register> subregs,
                       list<string> alt = []>
    : RegisterWithSubRegs<n, subregs> {
  field bits<4> Num = num;
  let Namespace = "Z80";
  let HWEncoding{3-0} = num;
  let AltNames = alt;
}

//===----------------------------------------------------------------------===//
// Subregister indices
//===----------------------------------------------------------------------===//

let Namespace = "Z80" in {
  def sub_lo : SubRegIndex<8>;
  def sub_hi : SubRegIndex<8, 8>;
}

//===----------------------------------------------------------------------===//
// 8-bit registers
//
// HWEncoding values follow the canonical Z80 r-field encoding used in
// ld r,r' / arithmetic ops: B=0, C=1, D=2, E=3, H=4, L=5, (HL)=6, A=7.
// F has no hardware r-encoding; use 6 (which conflicts with (HL) but
// F is never operand-addressable and never emitted as "r").
//===----------------------------------------------------------------------===//

def A : Z80Reg<7, "a">, DwarfRegNum<[0]>;
def F : Z80Reg<6, "f">, DwarfRegNum<[1]>;
def B : Z80Reg<0, "b">, DwarfRegNum<[2]>;
def C : Z80Reg<1, "c">, DwarfRegNum<[3]>;
def D : Z80Reg<2, "d">, DwarfRegNum<[4]>;
def E : Z80Reg<3, "e">, DwarfRegNum<[5]>;
def H : Z80Reg<4, "h">, DwarfRegNum<[6]>;
def L : Z80Reg<5, "l">, DwarfRegNum<[7]>;

// Interrupt-vector and refresh registers. Declared but never allocated.
def I : Z80Reg<0, "i">, DwarfRegNum<[8]>;
def R : Z80Reg<0, "r">, DwarfRegNum<[9]>;

//===----------------------------------------------------------------------===//
// 16-bit register pairs with 8-bit subregs (BC/DE/HL, and AF for PUSH/POP)
//
// HWEncoding for the rp-field used by ld rp,nn / push rp / pop rp etc.:
//   BC=0, DE=1, HL=2, SP=3 (or AF=3 in the "push/pop" variant).
//===----------------------------------------------------------------------===//

let SubRegIndices = [sub_hi, sub_lo], CoveredBySubRegs = 1 in {
  def AF : Z80RegWithSubregs<3, "af", [A, F]>, DwarfRegNum<[10]>;
  def BC : Z80RegWithSubregs<0, "bc", [B, C]>, DwarfRegNum<[11]>;
  def DE : Z80RegWithSubregs<1, "de", [D, E]>, DwarfRegNum<[12]>;
  def HL : Z80RegWithSubregs<2, "hl", [H, L]>, DwarfRegNum<[13]>;
}

//===----------------------------------------------------------------------===//
// Index registers (atomic — no 8-bit subreg decomposition for vanilla z80)
//===----------------------------------------------------------------------===//

def IX : Z80Reg<2, "ix">, DwarfRegNum<[14]>;
def IY : Z80Reg<3, "iy">, DwarfRegNum<[15]>;

//===----------------------------------------------------------------------===//
// Stack pointer and program counter
//
// SP has hardware rp-encoding 3 in the non-push/pop context. Reserved
// (not allocatable) — FrameLowering owns SP.
//===----------------------------------------------------------------------===//

def SP : Z80Reg<3, "sp">, DwarfRegNum<[16]>;
def PC : Z80Reg<0, "pc">, DwarfRegNum<[17]>;

//===----------------------------------------------------------------------===//
// Shadow / alternate bank (declared, not allocated in v1)
//
// `EX AF,AF'` and `EXX` swap these with the main bank. Modeled so
// future interrupt-handler codegen can refer to them; currently no
// register class contains them.
//===----------------------------------------------------------------------===//

def A_s : Z80Reg<7, "a'">, DwarfRegNum<[18]>;
def F_s : Z80Reg<6, "f'">, DwarfRegNum<[19]>;
def B_s : Z80Reg<0, "b'">, DwarfRegNum<[20]>;
def C_s : Z80Reg<1, "c'">, DwarfRegNum<[21]>;
def D_s : Z80Reg<2, "d'">, DwarfRegNum<[22]>;
def E_s : Z80Reg<3, "e'">, DwarfRegNum<[23]>;
def H_s : Z80Reg<4, "h'">, DwarfRegNum<[24]>;
def L_s : Z80Reg<5, "l'">, DwarfRegNum<[25]>;

//===----------------------------------------------------------------------===//
// Register classes
//===----------------------------------------------------------------------===//

// GPR8 — the default 8-bit allocatable class. Ordered by kos-fastcall
// preferences: C,E first (low halves of arg pairs BC, DE), then the
// rest, with A last so the allocator reserves it for accumulator-only
// ops that tie to ACC8.
//
// Excludes F (not operand-addressable), I/R (not modelled as GPRs),
// and the shadow bank (not allocatable in v1).
def GPR8 : RegisterClass<"Z80", [i8], 8,
    (add C, E, B, D, L, H, A)>;

// ACC8 — operand class for instructions that require A (e.g. most
// 8-bit arith/logical ops: `ADD A,r`, `CP r`, etc.).
def ACC8 : RegisterClass<"Z80", [i8], 8, (add A)>;

// GPR8noA — operand class for instructions that disallow A in one
// operand (rare — kept for symmetry with the design doc's lattice).
def GPR8noA : RegisterClass<"Z80", [i8], 8, (add C, E, B, D, L, H)>;

// Flags — F only, reserved. Modeled for copy-cost and clobber tracking.
def CCR : RegisterClass<"Z80", [i8], 8, (add F)> {
  let CopyCost = -1;  // copies between F and anything else are illegal
  let isAllocatable = 0;
}

// GPR16 — the default 16-bit allocatable class.
// Order: BC first, DE second (matches kos-fastcall arg register
// preference — BC,DE for first two i16 args), HL last so the allocator
// naturally holds HL free for memory-op patterns. See docs/abi.md.
def GPR16 : RegisterClass<"Z80", [i16], 8, (add BC, DE, HL)>;

// PTR16 — registers usable for indirect memory access: HL for plain
// `(HL)`, plus IX/IY for `(IX+d)` / `(IY+d)`. IX is claimed by frame
// lowering so its free use here is conditional on frame decisions.
// This class exists so ISel patterns that accept *any* pointer base
// can pick one without forcing HL.
def PTR16 : RegisterClass<"Z80", [i16], 8, (add HL, IX, IY)>;

// IDX16 — index registers only. Used by `(IX+d)` / `(IY+d)` addressing.
def IDX16 : RegisterClass<"Z80", [i16], 8, (add IX, IY)>;

// PtrHL — single-register class for ops that demand HL (e.g. plain
// `LD A,(HL)`, `ADD HL,rr`).
def PtrHL : RegisterClass<"Z80", [i16], 8, (add HL)>;

// GPR16_ALL — superset including IX/IY, for copyPhysReg / inline asm
// situations that need a wider vocabulary.
def GPR16_ALL : RegisterClass<"Z80", [i16], 8, (add BC, DE, HL, IX, IY)>;

// Stack pointer class — SP only. Reserved, not allocatable.
def GPRSP : RegisterClass<"Z80", [i16], 8, (add SP)> {
  let isAllocatable = 0;
}

// Accumulator+flags pair — for PUSH AF / POP AF modeling.
def AFRC : RegisterClass<"Z80", [i16], 8, (add AF)> {
  let CopyCost = -1;
  let isAllocatable = 0;
}
