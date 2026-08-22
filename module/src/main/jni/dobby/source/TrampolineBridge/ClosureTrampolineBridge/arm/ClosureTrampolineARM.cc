#include "platform_detect_macro.h"
#if defined(TARGET_ARCH_ARM)

#include "dobby/dobby_internal.h"

#include "core/assembler/assembler-arm.h"

#include "TrampolineBridge/ClosureTrampolineBridge/ClosureTrampoline.h"
using namespace zz;
using namespace zz::arm;

asm_func_t get_closure_bridge_addr();

ClosureTrampoline *GenerateClosureTrampoline(void *carry_data, void *carry_handler) {
  auto closure_tramp = new ClosureTrampoline(CLOSURE_TRAMPOLINE_ARM, CodeMemBlock{}, carry_data, carry_handler);

  TurboAssembler turbo_assembler_(0);
#define _ turbo_assembler_.

  PseudoLabel entry_label;
  PseudoLabel forward_bridge_label;

  _ Ldr(r12, &entry_label);
  _ Ldr(pc, &forward_bridge_label);
  _ bindLabel(&entry_label);
  _ EmitAddress((uint32_t)(uintptr_t)carry_data);
  _ bindLabel(&forward_bridge_label);
  _ EmitAddress((uint32_t)(uintptr_t)get_closure_bridge_addr());

  // bind all labels
  _ relocDataLabels();

  auto block = AssemblerCodeBuilder::FinalizeFromTurboAssembler(&turbo_assembler_);
  if (block.addr() == 0) {
    delete closure_tramp;
    return nullptr;
  }
  closure_tramp->buffer = block;

  DEBUG_LOG("[closure trampoline] code at %p", block.addr());
  return closure_tramp;
}

#endif
