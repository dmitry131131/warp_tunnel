#pragma once

#include "warp/Ast.hpp"

#include <iosfwd>
#include <map>

namespace warp {

/// The shape of a Warp value and its access permissions.
struct ValueType {
  /// Element count for an array, or zero for a scalar.
  std::uint64_t extent = 0;
  /// Whether the binding or its array elements may be assigned.
  bool writable = false;

  bool isArray() const { return extent != 0; }
};

enum class SymbolKind {
  Builtin,
  Function,
  Constant,
  Parameter,
  Local,
  LoopIndex
};

/// A declaration with its resolved type and any compile-time value.
struct Symbol {
  /// Spelling used to look up this declaration in its scope.
  std::string name;
  /// Declaration position, with a zero line for builtins.
  Location location;
  /// Role of the declaration in the language.
  SymbolKind kind;
  /// Shape and access permissions of the value, or scalar result for a
  /// function.
  ValueType type;
  /// Formal parameter types in call order, populated for callable symbols.
  std::vector<ValueType> parameters = {};
  /// Constant bits in element order, with one entry for a scalar constant.
  std::vector<std::uint64_t> constantValues = {};

  bool callable() const {
    return kind == SymbolKind::Builtin || kind == SymbolKind::Function;
  }
};

using ScopeId = std::size_t;

/// A lexical scope with a link to its enclosing scope.
struct Scope {
  /// Enclosing scope, absent at module scope.
  std::optional<ScopeId> parent;
  /// Description of the construct that introduced this scope.
  std::string label;
  /// Source position of the construct, with a zero line at module scope.
  Location location;
  /// Symbols declared directly in this scope, ordered by spelling for dumps.
  std::map<std::string, SymbolId> names;
};

/// The resolved symbol table and lexical scopes for a Warp module.
struct Symbols {
  /// Declarations indexed by the symbol IDs stored in the AST.
  std::vector<Symbol> entries;
  /// Scopes indexed by scope ID, with the module scope first.
  std::vector<Scope> scopes;

  void dump(std::ostream &out) const;
};

// Resolve declarations and references in the AST to stable indices in
// Symbols::entries.
Symbols analyze(Program &program);

} // namespace warp
