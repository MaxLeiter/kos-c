# Out-of-tree LLVM Z80 backend for kos-c.
#
# Lives at //llvm-z80/ in the kos-c repo; symlinked into the upstream
# LLVM submodule at llvm/lib/Target/Z80 at configure time. See
# docs/build-llvm.md §3 for the operational flow and
# docs/backend-design.md §7 for the rationale.
#
# Phase B B1: register file and calling convention land here. Instruction
# info / DAG-isel / subtarget-info tablegen invocations arrive in B2/B3.

add_llvm_component_group(Z80)

set(LLVM_TARGET_DEFINITIONS Z80.td)

# Tablegen outputs:
#   RegisterInfo — register definitions and classes (B1).
#   CallingConv  — CC_Z80, RetCC_Z80, CSR_Z80 (B1).
#   InstrInfo    — MCInstrDesc table, opcode enum (B2).
#   DAGISel      — SelectionDAG match table (B2).
#   AsmWriter    — text asm emitter helpers (B2 wires; B6 populates
#                  Z80InstPrinter).
# Deferred until later phases:
#   SubtargetInfo, SDNodeInfo, MCCodeEmitter (post-M5 / object mode).
tablegen(LLVM Z80GenRegisterInfo.inc  -gen-register-info)
tablegen(LLVM Z80GenCallingConv.inc   -gen-callingconv)
tablegen(LLVM Z80GenInstrInfo.inc     -gen-instr-info)
tablegen(LLVM Z80GenSubtargetInfo.inc -gen-subtarget)
tablegen(LLVM Z80GenDAGISel.inc       -gen-dag-isel)
tablegen(LLVM Z80GenAsmWriter.inc     -gen-asm-writer)

add_public_tablegen_target(Z80CommonTableGen)

add_llvm_target(Z80CodeGen
  Z80AsmPrinter.cpp
  Z80BranchRelaxation.cpp
  Z80DeadFrameStoreElim.cpp
  Z80FrameLowering.cpp
  Z80InstrInfo.cpp
  Z80ISelDAGToDAG.cpp
  Z80ISelLowering.cpp
  Z80MCInstLower.cpp
  Z80RedundantLoadElim.cpp
  Z80SmallConstAdd.cpp
  Z80RegisterInfo.cpp
  Z80SelectionDAGInfo.cpp
  Z80Subtarget.cpp
  Z80TargetMachine.cpp
  Z80TargetObjectFile.cpp

  DEPENDS
  Z80CommonTableGen

  LINK_COMPONENTS
  Analysis
  AsmPrinter
  CodeGen
  CodeGenTypes
  Core
  MC
  SelectionDAG
  Support
  Target
  Z80Desc
  Z80Info

  ADD_TO_COMPONENT
  Z80
)

add_subdirectory(MCTargetDesc)
add_subdirectory(TargetInfo)
