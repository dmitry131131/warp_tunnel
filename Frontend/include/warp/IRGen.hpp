#pragma once

#include "warp/Ast.hpp"

#include <memory>
#include <string_view>

namespace llvm {
class LLVMContext;
class Module;
} // namespace llvm

namespace warp {

struct Symbols;

/// Generate a verified LLVM module from the checked program and its symbols.
std::unique_ptr<llvm::Module> generateIR(const Program &Program,
                                         const Symbols &Symbols,
                                         std::string_view SourceName,
                                         llvm::LLVMContext &Context);

} // namespace warp
