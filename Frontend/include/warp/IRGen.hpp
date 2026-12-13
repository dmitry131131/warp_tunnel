#pragma once

#include "warp/Ast.hpp"

#include <string>
#include <string_view>

namespace warp {

struct Symbols;

/// Generate a verified LLVM module from the checked program and its symbols.
std::string generateIR(const Program &Program, const Symbols &Symbols,
                       std::string_view SourceName);

} // namespace warp
