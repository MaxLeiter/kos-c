//===-- Z80InstPrinter.h - Convert Z80 MCInst to assembly syntax -*- C++ -*-=//
//
// Part of kos-c. See docs/backend-design.md §6.
//
// Prints a Z80 MCInst to text in the sdasz80 / ASxxxx dialect consumed
// by the KnightOS toolchain. The heavy lifting (mnemonic + operand
// dispatch) comes from the tablegen-generated `Z80GenAsmWriter.inc`
// (`printInstruction`, `getMnemonic`, `getRegisterName`); this class
// supplies the operand-helper methods (`printOperand`, `printCondCode`,
// `printS8Disp`, `printPCRelImm`) that the generator references.
//
//===----------------------------------------------------------------------===//

#ifndef LLVM_LIB_TARGET_Z80_MCTARGETDESC_Z80INSTPRINTER_H
#define LLVM_LIB_TARGET_Z80_MCTARGETDESC_Z80INSTPRINTER_H

#include "llvm/MC/MCInstPrinter.h"

namespace llvm {

class Z80InstPrinter : public MCInstPrinter {
public:
  Z80InstPrinter(const MCAsmInfo &MAI, const MCInstrInfo &MII,
                 const MCRegisterInfo &MRI)
      : MCInstPrinter(MAI, MII, MRI) {}

  void printInst(const MCInst *MI, uint64_t Address, StringRef Annot,
                 const MCSubtargetInfo &STI, raw_ostream &O) override;

  // Operand helpers referenced by the tablegen-generated printInstruction.
  void printOperand(const MCInst *MI, unsigned OpNo, raw_ostream &O);
  void printCondCode(const MCInst *MI, unsigned OpNo, raw_ostream &O);
  void printS8Disp(const MCInst *MI, unsigned OpNo, raw_ostream &O);
  void printPCRelImm(const MCInst *MI, uint64_t Address, unsigned OpNo,
                     raw_ostream &O);
  void printImm16(const MCInst *MI, unsigned OpNo, raw_ostream &O);
  void printImm8(const MCInst *MI, unsigned OpNo, raw_ostream &O);

  // Tablegen-generated.
  static const char *getRegisterName(MCRegister Reg);
  void printInstruction(const MCInst *MI, uint64_t Address, raw_ostream &O);
  std::pair<const char *, uint64_t> getMnemonic(const MCInst &MI) const override;
};

} // end namespace llvm

#endif // LLVM_LIB_TARGET_Z80_MCTARGETDESC_Z80INSTPRINTER_H
