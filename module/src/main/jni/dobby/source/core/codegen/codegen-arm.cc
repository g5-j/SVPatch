#include "platform_detect_macro.h"
#if defined(TARGET_ARCH_ARM)

#include "core/codegen/codegen-arm.h"

namespace zz {
namespace arm {

void CodeGen::LiteralLdrBranch(uint32_t address) {
  auto *assembler_ = static_cast<zz::arm::Assembler *>(this->assembler_);
  assembler_->ldr(pc, MemOperand(pc, -4));
  assembler_->code_buffer()->Emit<int32_t>((addr_t)address);
}

} // namespace arm
} // namespace zz

#endif