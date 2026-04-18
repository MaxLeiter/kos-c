//===-- Z80TargetMachine.cpp - Z80 Target Machine -------------------------===//
//
// Part of kos-c. See docs/backend-design.md, docs/abi.md.
//
// Wires FrameLowering, RegisterInfo, InstrInfo, and TargetLowering into
// LLVM's codegen pipeline. Registers the target machine with
// LLVMInitializeZ80Target().
//
//===----------------------------------------------------------------------===//

#include "Z80TargetMachine.h"

#include "Z80.h"
#include "Z80MachineFunctionInfo.h"
#include "Z80Subtarget.h"
#include "Z80TargetObjectFile.h"

#include "llvm/CodeGen/Passes.h"
#include "llvm/CodeGen/TargetLoweringObjectFileImpl.h"
#include "llvm/CodeGen/TargetPassConfig.h"
#include "llvm/MC/TargetRegistry.h"
#include "llvm/Pass.h"
#include "llvm/Support/CodeGen.h"
#include "llvm/Support/Compiler.h"

#include <optional>

using namespace llvm;

namespace llvm {
FunctionPass *createZ80BranchRelaxationPass();
FunctionPass *createZ80DeadFrameStoreElimPass();
FunctionPass *createZ80RedundantLoadElimPass();
FunctionPass *createZ80SmallConstAddPass();
}

// docs/abi.md §"Triple and data layout". 16-bit pointers, 1-byte
// alignment everywhere, little-endian. Matches the string declared in
// the spec; `n8:16` tells the legalizer both 8 and 16 are native.
// m:o = Mach-O-style mangling, which gives us a leading `_` on public
// symbols (`_main`) and an `L`-prefixed private-label prefix. That's
// what sdasz80 / sdldz80 and the SDCC/KCC ecosystem expect: the
// harness's filter_kcc_asm assumes the same, kos_halt.s defines
// `_kos_halt:`, and crt0 calls `_main`. Despite the name we are not
// emitting Mach-O objects — the DataLayout mangling flag only controls
// how LLVM decorates symbols in asm output.
static const char *Z80DataLayout =
    "e-m:o-p:16:8-i8:8-i16:8-i32:8-i64:8-f32:8-f64:8-a:8-n8:16-S8";

static Reloc::Model getEffectiveRelocModel(std::optional<Reloc::Model> RM) {
  return RM.value_or(Reloc::Static);
}

Z80TargetMachine::Z80TargetMachine(const Target &T, const Triple &TT,
                                   StringRef CPU, StringRef FS,
                                   const TargetOptions &Options,
                                   std::optional<Reloc::Model> RM,
                                   std::optional<CodeModel::Model> CM,
                                   CodeGenOptLevel OL, bool /*JIT*/)
    : CodeGenTargetMachineImpl(T, Z80DataLayout, TT,
                               CPU.empty() ? "generic" : CPU, FS, Options,
                               getEffectiveRelocModel(RM),
                               getEffectiveCodeModel(CM, CodeModel::Small), OL),
      TLOF(std::make_unique<Z80TargetObjectFile>()),
      SubTarget(TT, std::string(CPU.empty() ? "generic" : CPU),
                std::string(FS), *this) {
  initAsmInfo();
}

MachineFunctionInfo *Z80TargetMachine::createMachineFunctionInfo(
    BumpPtrAllocator &Allocator, const Function &F,
    const TargetSubtargetInfo *STI) const {
  return Z80MachineFunctionInfo::create<Z80MachineFunctionInfo>(Allocator, F,
                                                                STI);
}

namespace {
class Z80PassConfig : public TargetPassConfig {
public:
  Z80PassConfig(Z80TargetMachine &TM, PassManagerBase &PM)
      : TargetPassConfig(TM, PM) {}

  Z80TargetMachine &getZ80TargetMachine() const {
    return getTM<Z80TargetMachine>();
  }

  bool addInstSelector() override {
    addPass(createZ80ISelDag(getZ80TargetMachine(), getOptLevel()));
    return false;
  }

  void addPreEmitPass() override {
    // Order matters: both peepholes shrink instructions, and branch
    // relaxation measures sizes to decide JR vs JP. Run the size-
    // shrinkers first so distances measured by relaxation are final.
    // Within the shrinkers, SmallConstAdd runs first because it can
    // create new dead reloads (a `dec hl` that supersedes a frame
    // touch) that RedundantLoadElim then cleans up.
    addPass(createZ80SmallConstAddPass());
    addPass(createZ80RedundantLoadElimPass());
    // DeadFrameStoreElim runs after RedundantLoadElim so that any
    // store newly orphaned by load removals (the cross-reg reload
    // rewrite leaves the spill behind in case some later use needs it)
    // is reconsidered against the final load set.
    addPass(createZ80DeadFrameStoreElimPass());
    addPass(createZ80BranchRelaxationPass());
  }
};
} // namespace

TargetPassConfig *Z80TargetMachine::createPassConfig(PassManagerBase &PM) {
  return new Z80PassConfig(*this, PM);
}

extern "C" LLVM_EXTERNAL_VISIBILITY void LLVMInitializeZ80Target() {
  RegisterTargetMachine<Z80TargetMachine> X(getTheZ80Target());
}
