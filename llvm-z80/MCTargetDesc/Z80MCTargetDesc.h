//===-- Z80MCTargetDesc.h - Z80 Target Descriptions -------------*- C++ -*-===//
//
// Part of kos-c. See docs/backend-design.md.
//
// Pulls in the TableGen-generated register, instruction, and subtarget
// enum headers so every .cpp under llvm-z80/ sees the common `Z80::`
// opcode / register / subreg index enums through a single include.
//
//===----------------------------------------------------------------------===//

#ifndef LLVM_LIB_TARGET_Z80_MCTARGETDESC_Z80MCTARGETDESC_H
#define LLVM_LIB_TARGET_Z80_MCTARGETDESC_Z80MCTARGETDESC_H

#include "llvm/Support/DataTypes.h"

namespace llvm {
// Forward decls. B6 populates creator functions here.
class MCInstrInfo;
class MCRegisterInfo;
class MCSubtargetInfo;
class Target;
} // namespace llvm

#define GET_REGINFO_ENUM
#include "Z80GenRegisterInfo.inc"

#define GET_INSTRINFO_ENUM
#define GET_INSTRINFO_MC_HELPER_DECLS
#include "Z80GenInstrInfo.inc"

#define GET_SUBTARGETINFO_ENUM
#include "Z80GenSubtargetInfo.inc"

#endif // LLVM_LIB_TARGET_Z80_MCTARGETDESC_Z80MCTARGETDESC_H
