//===-- Z80.td - Describe the Z80 Target Machine ----------*- tablegen -*-===//
//
// Part of kos-c. See docs/backend-design.md.
//
// Top-level Z80 target description. v1 covers vanilla Z80 only; Z180,
// Rabbit, GBZ80, and eZ80 are deferred to a post-M5 subtarget-feature
// expansion (see docs/backend-design.md §2).
//
//===----------------------------------------------------------------------===//

include "llvm/Target/Target.td"

//===----------------------------------------------------------------------===//
// Subtarget features.
//
// Empty in v1 — we have a single processor model with no optional
// features. Feature flags (FeatureEz80, FeatureZ80N, FeatureIxhIxl,
// etc.) land later.
//===----------------------------------------------------------------------===//

// (intentionally empty in v1)

//===----------------------------------------------------------------------===//
// Register file.
//===----------------------------------------------------------------------===//

include "Z80RegisterInfo.td"

//===----------------------------------------------------------------------===//
// Calling conventions.
//===----------------------------------------------------------------------===//

include "Z80CallingConv.td"

//===----------------------------------------------------------------------===//
// Instruction descriptions.
//
// B4 lands a minimum set of defs (PUSH/POP, LD rp,nn, ADD HL,rr,
// LD SP,HL/IX, RET, ADJCALLSTACKDOWN/UP, Z80ISD::CALL/RET_GLUE
// SDNodes). B2 (backend-isel) extends Z80InstrInfo.td with the full
// v1 instruction set and selection patterns.
//===----------------------------------------------------------------------===//

include "Z80InstrFormats.td"
include "Z80InstrInfo.td"

def Z80InstrInfo : InstrInfo;

//===----------------------------------------------------------------------===//
// Processor models.
//
// Single v1 model. Uses NoSchedModel — scheduling info is out of scope
// for the initial backend; the z80 doesn't have a meaningful OOO
// schedule and cycle-accurate modeling can be added later if measurements
// motivate it.
//===----------------------------------------------------------------------===//

def : ProcessorModel<"generic", NoSchedModel, []>;
def : ProcessorModel<"z80",     NoSchedModel, []>;

//===----------------------------------------------------------------------===//
// Target declaration.
//===----------------------------------------------------------------------===//

//===----------------------------------------------------------------------===//
// AsmWriter description.
//
// Generates Z80GenAsmWriter.inc via `-gen-asm-writer`. The .inc
// exposes an `Z80InstPrinter::printInstruction(MCInst*, raw_ostream&)`
// helper built from every def's AsmString. B6 provides the enclosing
// Z80InstPrinter class that wraps this helper. Declaring the writer
// here (rather than at B6) means the .inc is available immediately,
// so B2's tablegen wiring doesn't have to change when B6 lands.
//===----------------------------------------------------------------------===//

def Z80AsmWriter : AsmWriter {
  string AsmWriterClassName = "InstPrinter";
  int PassSubtarget = 0;
  int Variant = 0;
}

def Z80 : Target {
  let InstructionSet = Z80InstrInfo;
  let AssemblyWriters = [Z80AsmWriter];
}
