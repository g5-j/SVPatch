#include "platform_detect_macro.h"

#if defined(TARGET_ARCH_ARM)

#include "dobby/dobby_internal.h"

#include "core/assembler/assembler-arm.h"
#include "core/codegen/codegen-arm.h"

#include "InstructionRelocation/arm/InstructionRelocationARM.h"
#include "MemoryAllocator/NearMemoryAllocator.h"
#include "InterceptRouting/RoutingPlugin.h"

using namespace zz::arm;

static Trampoline *generate_arm_trampoline(addr32_t from, addr32_t to) {
  TurboAssembler turbo_assembler_((void *)from);
#define _ turbo_assembler_.

  CodeGen codegen(&turbo_assembler_);
  codegen.LiteralLdrBranch(to);

  // bind all labels
  _ relocDataLabels();

  auto tramp_buffer = turbo_assembler_.code_buffer();
  auto tramp_block = tramp_buffer->dup();
  return new Trampoline(TRAMPOLINE_ARM_LDR_BR, tramp_block);
}

static Trampoline *generate_thumb_trampoline(addr32_t from, addr32_t to) {
  ThumbTurboAssembler thumb_turbo_assembler_((void *)from);
#undef _
#define _ thumb_turbo_assembler_.

  _ AlignThumbNop();
  _ t2_ldr(pc, MemOperand(pc, 0));
  _ EmitAddress(to);

  // bind all labels
  _ relocDataLabels();

  auto tramp_buffer = thumb_turbo_assembler_.code_buffer();
  auto tramp_block = tramp_buffer->dup();
  return new Trampoline(TRAMPOLINE_THUMB_LDR_BR, tramp_block);
}

Trampoline *GenerateNormalTrampolineBuffer(addr_t from, addr_t to) {
  // set instruction running state
  if ((addr_t)from % 2 == 0) {
    return generate_arm_trampoline(from, to);
  } else {
    // Check if needed pc align, (relative pc instructions needed 4 align)
    from = from - THUMB_ADDRESS_FLAG;
    return generate_thumb_trampoline(from, to);
  }
}

Trampoline *GenerateNearTrampolineBuffer(InterceptRouting *routing, addr_t src, addr_t dst) {
  return NULL;
}

#endif
