//===-- Z80Subtarget.cpp - Z80 Subtarget ----------------------------------===//
//
// Part of kos-c. See docs/backend-design.md.
//
//===----------------------------------------------------------------------===//

#include "Z80Subtarget.h"

#include "Z80.h"
#include "Z80TargetMachine.h"

#include "llvm/Support/Debug.h"

#define DEBUG_TYPE "z80-subtarget"

#define GET_SUBTARGETINFO_TARGET_DESC
#define GET_SUBTARGETINFO_CTOR
#include "Z80GenSubtargetInfo.inc"

using namespace llvm;

Z80Subtarget::Z80Subtarget(const Triple &TT, const std::string &CPU,
                           const std::string &FS, const Z80TargetMachine &TM)
    : Z80GenSubtargetInfo(TT, CPU, /*TuneCPU=*/CPU, FS),
      InstrInfo(*this),
      FrameLowering(),
      TLInfo(TM, *this),
      TSInfo() {}
