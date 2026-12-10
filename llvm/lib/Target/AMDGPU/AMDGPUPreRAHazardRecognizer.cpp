//===-- AMDGPUPreRAHazardRecognizer.cpp - Mitigate hazards pre-RA ---------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//

#include "AMDGPUPreRAHazardRecognizer.h"
#include "AMDGPU.h"
#include "GCNSubtarget.h"
#include "llvm/CodeGen/MachineFunctionPass.h"

#define DEBUG_TYPE "amdgpu-pre-ra-hazard-recognizer"

using namespace llvm;

namespace {

class AMDGPUPreRAHazardRecognizer {
  MachineRegisterInfo *MRI;
  const GCNSubtarget *ST;
  const SIInstrInfo *TII;

  bool handleAsyncLDSLoadStore(MachineInstr &MI) const;

public:
  AMDGPUPreRAHazardRecognizer() = default;
  bool run(MachineFunction &MF);
};

class AMDGPUPreRAHazardRecognizerLegacy : public MachineFunctionPass {

public:
  static char ID;

  AMDGPUPreRAHazardRecognizerLegacy() : MachineFunctionPass(ID) {}

  bool runOnMachineFunction(MachineFunction &MF) override;

  StringRef getPassName() const override {
    return "AMDGPU PreRA Hazard Recognizer";
  }

  void getAnalysisUsage(AnalysisUsage &AU) const override {
    MachineFunctionPass::getAnalysisUsage(AU);
    AU.addPreserved<MachineRegisterClassInfoWrapperPass>();
  }
};

} // End anonymous namespace.

INITIALIZE_PASS(AMDGPUPreRAHazardRecognizerLegacy, DEBUG_TYPE,
                "AMDGPU PreRA Hazard Recognizer", false, false)

char AMDGPUPreRAHazardRecognizerLegacy::ID = 0;

char &llvm::AMDGPUPreRAHazardRecognizerLegacyID =
    AMDGPUPreRAHazardRecognizerLegacy::ID;

FunctionPass *llvm::createAMDGPUPreRAHazardRecognizerLegacyPass() {
  return new AMDGPUPreRAHazardRecognizerLegacy();
}

static bool isAsyncLDSLoadStore(const MachineInstr &MI) {
  switch (MI.getOpcode()) {
  default:
    return false;
  case AMDGPU::TENSOR_STORE_FROM_LDS_d4:
  case AMDGPU::TENSOR_STORE_FROM_LDS_d2:
  case AMDGPU::TENSOR_LOAD_TO_LDS_d4:
  case AMDGPU::TENSOR_LOAD_TO_LDS_d2:
  case AMDGPU::GLOBAL_STORE_ASYNC_FROM_LDS_B8:
  case AMDGPU::GLOBAL_STORE_ASYNC_FROM_LDS_B32:
  case AMDGPU::GLOBAL_STORE_ASYNC_FROM_LDS_B64:
  case AMDGPU::GLOBAL_STORE_ASYNC_FROM_LDS_B128:
  case AMDGPU::GLOBAL_STORE_ASYNC_FROM_LDS_B8_SADDR:
  case AMDGPU::GLOBAL_STORE_ASYNC_FROM_LDS_B32_SADDR:
  case AMDGPU::GLOBAL_STORE_ASYNC_FROM_LDS_B64_SADDR:
  case AMDGPU::GLOBAL_STORE_ASYNC_FROM_LDS_B128_SADDR:
  case AMDGPU::GLOBAL_LOAD_ASYNC_TO_LDS_B8:
  case AMDGPU::GLOBAL_LOAD_ASYNC_TO_LDS_B32:
  case AMDGPU::GLOBAL_LOAD_ASYNC_TO_LDS_B64:
  case AMDGPU::GLOBAL_LOAD_ASYNC_TO_LDS_B128:
  case AMDGPU::GLOBAL_LOAD_ASYNC_TO_LDS_B8_SADDR:
  case AMDGPU::GLOBAL_LOAD_ASYNC_TO_LDS_B32_SADDR:
  case AMDGPU::GLOBAL_LOAD_ASYNC_TO_LDS_B64_SADDR:
  case AMDGPU::GLOBAL_LOAD_ASYNC_TO_LDS_B128_SADDR:
  case AMDGPU::CLUSTER_LOAD_ASYNC_TO_LDS_B8:
  case AMDGPU::CLUSTER_LOAD_ASYNC_TO_LDS_B32:
  case AMDGPU::CLUSTER_LOAD_ASYNC_TO_LDS_B64:
  case AMDGPU::CLUSTER_LOAD_ASYNC_TO_LDS_B128:
  case AMDGPU::CLUSTER_LOAD_ASYNC_TO_LDS_B8_SADDR:
  case AMDGPU::CLUSTER_LOAD_ASYNC_TO_LDS_B32_SADDR:
  case AMDGPU::CLUSTER_LOAD_ASYNC_TO_LDS_B64_SADDR:
  case AMDGPU::CLUSTER_LOAD_ASYNC_TO_LDS_B128_SADDR:
    return true;
  }
}

bool AMDGPUPreRAHazardRecognizer::handleAsyncLDSLoadStore(
    MachineInstr &MI) const {
  if (!ST->hasNeedsLDSFlushForAsyncLDSAccess() || !isAsyncLDSLoadStore(MI))
    return false;

  assert(ST->isWave32());

  MachineBasicBlock *MBB = MI.getParent();
  MachineFunction *MF = MBB->getParent();
  Register SavedExec = MRI->createVirtualRegister(&AMDGPU::SReg_32RegClass);
  BuildMI(*MBB, &MI, {}, TII->get(AMDGPU::S_MOV_B32), SavedExec)
      .addReg(AMDGPU::EXEC_LO);
  MachineInstr &InitExec =
      *BuildMI(*MBB, &MI, {}, TII->get(AMDGPU::S_MOV_B32_term), AMDGPU::EXEC_LO)
           .addImm(63);

  MachineBasicBlock *OrB = MBB->splitAt(InitExec);
  Register Zero = MRI->createVirtualRegister(&AMDGPU::VGPR_32RegClass);
  BuildMI(*OrB, &MI, {}, TII->get(AMDGPU::V_MOV_B32_e32), Zero).addImm(0);

  LLVMContext &Ctx = MF->getFunction().getContext();
  Type *PtrTy = PointerType::get(Ctx, AMDGPUAS::LOCAL_ADDRESS);
  MachineMemOperand *MMO = MF->getMachineMemOperand(
      MachinePointerInfo(ConstantPointerNull::get(PtrTy), 0),
      MachineMemOperand::MOLoad | MachineMemOperand::MOStore, 4, Align(4),
      MMOMetadata(), SyncScope::SingleThread, AtomicOrdering::Monotonic);
  MachineInstr &DsOr = *BuildMI(*OrB, &MI, {}, TII->get(AMDGPU::DS_OR_B32_gfx9))
                            .addReg(Zero)
                            .addReg(Zero)
                            .addImm(0)
                            .addImm(0)
                            .addMemOperand(MMO);

  MachineBasicBlock *RestoreB = OrB->splitAt(DsOr);
  MachineInstr &RestoreExec =
      *BuildMI(*RestoreB, &MI, {}, TII->get(AMDGPU::S_MOV_B32), AMDGPU::EXEC_LO)
           .addReg(SavedExec);

  MachineBasicBlock *WaitB = RestoreB->splitAt(RestoreExec);
  BuildMI(*WaitB, &MI, {}, TII->get(AMDGPU::S_WAIT_DSCNT)).addImm(0);

  return true;
}

bool AMDGPUPreRAHazardRecognizer::run(MachineFunction &MF) {
  ST = &MF.getSubtarget<GCNSubtarget>();

  // At the moment below w/a is the only one handled by the pass.
  if (!ST->hasNeedsLDSFlushForAsyncLDSAccess())
    return false;

  MRI = &MF.getRegInfo();
  TII = ST->getInstrInfo();

  bool TgSplit =
      ST->hasTgSplitSupport() && AMDGPU::isTgSplitEnabled(MF.getFunction());
  bool Changed = false;

  for (MachineFunction::iterator BI = MF.begin(), BE = MF.end(); BI != BE;
       ++BI) {
    MachineBasicBlock *MBB = &*BI;
    bool DirtyLDS = true; // It is dirty if we had DS store or do not know.
    for (MachineBasicBlock::iterator I = MBB->begin(), E = MBB->end(); I != E;
         ++I) {
      if (DirtyLDS && handleAsyncLDSLoadStore(*I)) {
        Changed = true;
        DirtyLDS = false;
        // We have split the current block, I points to the old instruction in
        // the new block. Fix the iterators.
        MBB = I->getParent();
        E = MBB->end();
        BI = MBB->getIterator();
        continue;
      }
      if (!DirtyLDS && I->mayStore())
        DirtyLDS = TII->isDS(*I) || (TII->isFLAT(*I) &&
                                     TII->mayAccessLDSThroughFlat(*I, TgSplit));
    }
  }

  return Changed;
}

bool AMDGPUPreRAHazardRecognizerLegacy::runOnMachineFunction(
    MachineFunction &MF) {
  return AMDGPUPreRAHazardRecognizer().run(MF);
}

PreservedAnalyses
AMDGPUPreRAHazardRecognizerPass::run(MachineFunction &MF,
                                     MachineFunctionAnalysisManager &) {
  if (!AMDGPUPreRAHazardRecognizer().run(MF))
    return PreservedAnalyses::all();

  auto PA = getMachineFunctionPassPreservedAnalyses();
  PA.preserve<MachineRegisterClassAnalysis>();
  return PA;
}
