#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace warp {

/// A point in a Warp source file.
struct Location {
  /// One-based source line.
  std::size_t line;
  /// One-based column within the line.
  std::size_t column;
};

/// A frontend error that carries the position of the offending construct.
class SourceError : public std::runtime_error {
public:
  SourceError(Location location, const std::string &message)
      : std::runtime_error(message), location(location) {}

  /// Source position used when reporting this error.
  Location location;
};

using SymbolId = std::size_t;

/// An identifier occurrence in a declaration or an expression.
struct Name {
  /// Original spelling in the source.
  std::string text;
  /// Position of the identifier token.
  Location location;
  /// Index in the symbol table, populated by semantic analysis.
  std::optional<SymbolId> symbol;
};

struct Expr;
using ExprPtr = std::shared_ptr<Expr>;

/// A reference to a named value or to an element of a named array.
struct Place {
  /// Name of the scalar or base array.
  Name name;
  /// Array subscript, null when the expression names the whole binding.
  ExprPtr index;
};

/// A call to a user-defined function or a simulator builtin.
struct Call {
  /// Identifier used to resolve the target function.
  Name callee;
  /// Argument expressions in left-to-right evaluation order.
  std::vector<ExprPtr> arguments;
};

enum class BinaryOp {
  Add,
  Subtract,
  Multiply,
  Divide,
  Remainder,
  ShiftLeft,
  ShiftRight,
  BitOr,
  Equal,
  NotEqual,
  Less,
  LessEqual,
  Greater,
  GreaterEqual,
  LogicalAnd,
  LogicalOr,
};

/// A numeric negation or a logical negation.
struct Unary {
  /// True for arithmetic minus and false for logical not.
  bool negate;
  /// Expression to negate.
  ExprPtr operand;
};

/// A binary expression with precedence and associativity already resolved.
struct Binary {
  /// Operator applied to the two operands.
  BinaryOp op;
  /// Operand evaluated first.
  ExprPtr left;
  /// Operand evaluated second when required by the operator.
  ExprPtr right;
};

/// A source-annotated expression in the Warp AST.
struct Expr {
  /// Source position of the expression or its operator.
  Location location;
  /// Literal bits or the operands of the selected expression kind.
  std::variant<std::uint64_t, Place, Call, Unary, Binary> node;
};

/// The declared extent of a fixed-size array.
struct ArraySize {
  /// Position of the size token inside the brackets.
  Location location;
  /// Literal element count or the name of a scalar constant.
  std::variant<std::uint64_t, Name> value;
};

struct Stmt;

/// A braced statement sequence that introduces a lexical scope.
struct Block {
  /// Position of the opening brace.
  Location location;
  /// Statements in source order.
  std::vector<Stmt> statements;
};

/// A local scalar declaration with a mandatory initializer.
struct ScalarBinding {
  /// Name introduced in the current scope.
  Name name;
  /// Whether the source declaration includes `mut`.
  bool writable;
  /// Expression evaluated before the name enters scope.
  ExprPtr initializer;
};

/// A local declaration of mutable array storage.
struct ArrayBinding {
  /// Name introduced for the array.
  Name name;
  /// Declared number of elements.
  ArraySize size;
};

/// A write to a mutable scalar or array element.
struct Assignment {
  /// Location to write, including the subscript for an array element.
  Place destination;
  /// Expression whose result is stored.
  ExprPtr value;
};

/// A conditional statement with an optional alternative branch.
struct If {
  /// Value tested for nonzero to select the first branch.
  ExprPtr condition;
  /// Block executed when the condition is nonzero.
  Block thenBlock;
  /// Block executed when the condition is zero, if present.
  std::optional<Block> elseBlock;
};

/// An ascending loop over an integer range.
struct For {
  /// Read-only loop variable introduced in the body scope.
  Name index;
  /// First value of the range.
  ExprPtr lower;
  /// Upper bound of the range.
  ExprPtr upper;
  /// Whether the upper bound is included.
  bool inclusive;
  /// Block executed for each value in the range.
  Block body;
};

/// An explicit return from the enclosing Warp function.
struct Return {
  /// Result expression, null for a bare return that yields zero.
  ExprPtr value;
};

/// A source-annotated statement in the Warp AST.
struct Stmt {
  /// Position of the first token of the statement.
  Location location;
  /// Data specific to the statement kind.
  std::variant<ScalarBinding, ArrayBinding, Assignment, Call, If, For, Return>
      node;
};

/// A module-level binding evaluated as a single constant.
struct ScalarConstant {
  /// Name introduced in the module scope.
  Name name;
  /// Initializer evaluated during semantic analysis.
  ExprPtr value;
};

/// A module-level array with immutable, constant elements.
struct ArrayConstant {
  /// Name introduced for the constant array.
  Name name;
  /// Declared extent checked against the number of initializers.
  ArraySize size;
  /// Constant initializer expressions in element order.
  std::vector<ExprPtr> values;
};

/// A by-value scalar or an array reference in a function signature.
struct Parameter {
  /// Name introduced in the function body.
  Name name;
  /// Required array extent, absent for scalar parameters.
  std::optional<ArraySize> size;
  /// Whether the reference grants write access to the caller's array.
  bool writable;
};

/// A Warp function definition with an implicit i64 result.
struct Function {
  /// Name introduced in the module scope.
  Name name;
  /// Formal parameters in declaration order.
  std::vector<Parameter> parameters;
  /// Function body whose scope also contains the parameters.
  Block body;
};

using Declaration = std::variant<ScalarConstant, ArrayConstant, Function>;
using Program = std::vector<Declaration>;

} // namespace warp
