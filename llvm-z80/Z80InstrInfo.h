//===-- Z80InstrInfo.h - Z80 Instruction Info -------------------*- C++ -*-===//
//
// Part of kos-c. See docs/backend-design.md.
//
// B4 brings up the minimum TargetInstrInfo subclass the frame lowering
// / RegisterInfo hand-off requires. B2/B3 extend this with copyPhysReg,
// storeRegToStackSlot, loadRegFromStackSlot, and branch analysis.
//
//===----------------------------------------------------------------------===//

#ifndef LLVM_LIB_TARGET_Z80_Z80INSTRINFO_H
#define LLVM_LIB_TARGET_Z80_Z80INSTRINFO_H

#include "MCTargetDesc/Z80MCTargetDesc.h"
#include "Z80RegisterInfo.h"
#include "llvm/CodeGen/TargetInstrInfo.h"

#define GET_INSTRINFO_HEADER
#include "Z80GenInstrInfo.inc"

namespace llvm {

class Z80Subtarget;

class Z80InstrInfo : public Z80GenInstrInfo {
public:
  explicit Z80InstrInfo(Z80Subtarget &STI);

  const Z80RegisterInfo &getRegisterInfo() const { return RI; }

  void copyPhysReg(MachineBasicBlock &MBB, MachineBasicBlock::iterator MI,
                   const DebugLoc &DL, Register DestReg, Register SrcReg,
                   bool KillSrc, bool RenamableDest = false,
                   bool RenamableSrc = false) const override;

  void storeRegToStackSlot(MachineBasicBlock &MBB,
                           MachineBasicBlock::iterator MI, Register SrcReg,
                           bool IsKill, int FrameIndex,
                           const TargetRegisterClass *RC,
                           const TargetRegisterInfo *TRI,
                           Register VReg,
                           MachineInstr::MIFlag Flags) const override;

  void loadRegFromStackSlot(MachineBasicBlock &MBB,
                            MachineBasicBlock::iterator MI, Register DestReg,
                            int FrameIndex, const TargetRegisterClass *RC,
                            const TargetRegisterInfo *TRI, Register VReg,
                            MachineInstr::MIFlag Flags) const override;

  unsigned getInstSizeInBytes(const MachineInstr &MI) const override;

private:
  const Z80RegisterInfo RI;

protected:
  const Z80Subtarget &STI;
};

} // end namespace llvm

#endif // LLVM_LIB_TARGET_Z80_Z80INSTRINFO_H
