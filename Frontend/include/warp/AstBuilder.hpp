#pragma once

#include "warp/Ast.hpp"

#include <iosfwd>
#include <string_view>

namespace warp {

// Report lexer and parser errors before building the AST.
std::optional<Program> parseSource(std::istream &source,
                                   std::string_view filename,
                                   std::ostream &diagnostics);

} // namespace warp
