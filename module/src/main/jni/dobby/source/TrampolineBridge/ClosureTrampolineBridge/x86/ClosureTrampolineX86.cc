#include "platform_detect_macro.h"
#if defined(TARGET_ARCH_IA32)

#include "dobby/dobby_internal.h"

#include "core/assembler/assembler-ia32.h"

#include "TrampolineBridge/ClosureTrampolineBridge/ClosureTrampoline.h"
#include "TrampolineBridge/ClosureTrampolineBridge/common_bridge_handler.h"

using namespace zz;
using namespace zz::x86;

asm_func_t get_closure_bridge_addr();

ClosureTrampoline *GenerateClosureTrampoline(void *carry_data, void *carry_handler) {
  auto closure_tramp = new ClosureTrampoline(CLOSURE_TRAMPOLINE_IA32, CodeMemBlock{}, carry_data, carry_handler);

  auto tramp_block = gMemoryAllocator.allocExecBlock(32);
  if (tramp_block.addr() == 0) {
    delete closure_tramp;
    return nullptr;
  }
  void *tramp_mem = (void *)(uintptr_t)tramp_block.addr();

  int32_t offset = (int32_t)((uintptr_t)get_closure_bridge_addr() - ((uintptr_t)tramp_mem + 18));

#define _ turbo_assembler_.
  TurboAssembler turbo_assembler_(tramp_mem);

  _ sub(esp, Immediate(4, 32));
  _ mov(Address(esp, 4 * 0), Immediate((int32_t)(uintptr_t)carry_data, 32));
  _ jmp(Immediate(offset, 32));

  auto block = AssemblerCodeBuilder::FinalizeFromTurboAssembler(&turbo_assembler_);
  closure_tramp->buffer = block;

  DEBUG_LOG("[closure trampoline] code at %p", block.addr());
  return closure_tramp;
}

#endif
