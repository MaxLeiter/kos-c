//===-- Z80SelectionDAGInfo.h - Z80 SDag Info -------------------*- C++ -*-===//
//
// Part of kos-c. See docs/backend-design.md §2 ("19→21 changes").
//
// Required in LLVM 21.x (AVRSelectionDAGInfo gained a real .cpp in 21).
// v1 body is empty — B3 may add memcpy/memset overrides later.
//
//===----------------------------------------------------------------------===//

#ifndef LLVM_LIB_TARGET_Z80_Z80SELECTIONDAGINFO_H
#define LLVM_LIB_TARGET_Z80_Z80SELECTIONDAGINFO_H

#include "llvm/CodeGen/SelectionDAGTargetInfo.h"

namespace llvm {

class Z80SelectionDAGInfo : public SelectionDAGTargetInfo {
public:
  ~Z80SelectionDAGInfo() override;
};

} // end namespace llvm

#endif // LLVM_LIB_TARGET_Z80_Z80SELECTIONDAGINFO_H
