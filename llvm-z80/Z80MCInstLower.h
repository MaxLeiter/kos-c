//===-- Z80MCInstLower.h - Lower MachineInstr to MCInst ---------*- C++ -*-===//
//
// Part of kos-c. See docs/backend-design.md §6.
//
//===----------------------------------------------------------------------===//

#ifndef LLVM_LIB_TARGET_Z80_Z80MCINSTLOWER_H
#define LLVM_LIB_TARGET_Z80_Z80MCINSTLOWER_H

namespace llvm {

class AsmPrinter;
class MachineInstr;
class MachineOperand;
class MCContext;
class MCInst;
class MCOperand;
class MCSymbol;

/// Lowers `MachineInstr` objects into `MCInst` objects for Z80.
/// Mirrors AVR/MSP430's minimal form. All operand kinds used by the
/// Z80 backend (Register, Immediate, GlobalAddress, ExternalSymbol,
/// MachineBasicBlock, BlockAddress, JumpTableIndex, ConstantPoolIndex)
/// are handled as plain MCSymbolRefExprs — no target-specific
/// specifier expressions (no hi8/lo8 equivalents on z80).
class Z80MCInstLower {
public:
  Z80MCInstLower(MCContext &Ctx, AsmPrinter &Printer)
      : Ctx(Ctx), Printer(Printer) {}

  void lowerInstruction(const MachineInstr &MI, MCInst &OutMI) const;
  MCOperand lowerSymbolOperand(const MachineOperand &MO, MCSymbol *Sym) const;

private:
  MCContext &Ctx;
  AsmPrinter &Printer;
};

} // end namespace llvm

#endif // LLVM_LIB_TARGET_Z80_Z80MCINSTLOWER_H
