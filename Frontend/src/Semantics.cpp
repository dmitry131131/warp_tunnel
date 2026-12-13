#include "warp/Semantics.hpp"

#include <llvm/ADT/APInt.h>

#include <ostream>
#include <tuple>

namespace warp {
namespace {

/// Width of Warp scalars used for compile-time arithmetic.
constexpr unsigned bitWidth = 64;
/// Index of the root lexical scope in the symbol table.
constexpr ScopeId moduleScope = 0;

/// Combines lambdas into an overload set for visiting AST variants.
template <class... Visitors> struct Overload : Visitors... {
  using Visitors::operator()...;
};

template <class... Visitors> Overload(Visitors...) -> Overload<Visitors...>;

std::string valueTypeName(ValueType type) {
  if (!type.isArray())
    return "i64";
  return '[' + std::to_string(type.extent) + ']';
}

std::string parameterTypeName(ValueType type) {
  if (!type.isArray())
    return valueTypeName(type);
  return (type.writable ? "ref mut " : "ref ") + valueTypeName(type);
}

const char *kindName(SymbolKind kind) {
  switch (kind) {
  case SymbolKind::Builtin:
    return "builtin";
  case SymbolKind::Function:
    return "function";
  case SymbolKind::Constant:
    return "const";
  case SymbolKind::Parameter:
    return "parameter";
  case SymbolKind::Local:
    return "local";
  case SymbolKind::LoopIndex:
    return "loop index";
  }
  throw std::logic_error("unexpected symbol kind");
}

std::uint64_t evalBinary(BinaryOp op, std::uint64_t left, std::uint64_t right,
                         Location where) {
  const llvm::APInt a(bitWidth, left);
  const llvm::APInt b(bitWidth, right);
  switch (op) {
  case BinaryOp::Add:
    return (a + b).getZExtValue();
  case BinaryOp::Subtract:
    return (a - b).getZExtValue();
  case BinaryOp::Multiply:
    return (a * b).getZExtValue();
  case BinaryOp::BitOr:
    return (a | b).getZExtValue();
  case BinaryOp::Equal:
    return a == b;
  case BinaryOp::NotEqual:
    return a != b;
  case BinaryOp::Less:
    return a.slt(b);
  case BinaryOp::LessEqual:
    return a.sle(b);
  case BinaryOp::Greater:
    return a.sgt(b);
  case BinaryOp::GreaterEqual:
    return a.sge(b);
  case BinaryOp::LogicalAnd:
    return left != 0 && right != 0;
  case BinaryOp::LogicalOr:
    return left != 0 || right != 0;
  case BinaryOp::Divide:
  case BinaryOp::Remainder:
    if (b.isZero())
      throw SourceError(where, "division by zero in constant expression");
    if (a.isMinSignedValue() && b.isAllOnes()) {
      if (op == BinaryOp::Remainder)
        return 0;
      throw SourceError(where,
                        "signed division overflow in constant expression");
    }
    return (op == BinaryOp::Divide ? a.sdiv(b) : a.srem(b)).getZExtValue();
  case BinaryOp::ShiftLeft:
  case BinaryOp::ShiftRight:
    if (right >= bitWidth)
      throw SourceError(where, "shift count must be between 0 and 63");
    return (op == BinaryOp::ShiftLeft ? a.shl(right) : a.ashr(right))
        .getZExtValue();
  }
  throw std::logic_error("unexpected binary operator");
}

/// Resolves names and validates declaration and expression semantics.
class Analyzer {
public:
  Symbols run(Program &program) {
    symbols.scopes.push_back({std::nullopt, "module", {}, {}});
    builtin("simRand", {});
    builtin("simHasClick", {});
    builtin("simPutPixel", {{}, {}, {}});
    builtin("simFlush", {});
    for (auto &declaration : program) {
      std::visit([this](auto &node) { declareGlobal(node); }, declaration);
    }
    for (auto &declaration : program) {
      if (auto *function = std::get_if<Function>(&declaration))
        checkFunction(*function);
    }
    return std::move(symbols);
  }

private:
  /// Symbol table being populated for the current Warp module.
  Symbols symbols;

  ScopeId addScope(ScopeId parent, std::string label, Location where) {
    const auto id = symbols.scopes.size();
    symbols.scopes.push_back({parent, std::move(label), where, {}});
    return id;
  }

  SymbolId insert(ScopeId scope, Symbol symbol) {
    auto &names = symbols.scopes[scope].names;
    const auto id = symbols.entries.size();
    if (!names.emplace(symbol.name, id).second) {
      throw SourceError(symbol.location,
                        "duplicate declaration of '" + symbol.name + "'");
    }
    symbols.entries.push_back(std::move(symbol));
    return id;
  }

  void define(ScopeId scope, Name &name, SymbolKind kind, ValueType type,
              std::vector<ValueType> parameters = {},
              std::vector<std::uint64_t> values = {}) {
    name.symbol = insert(scope, {name.text, name.location, kind, type,
                                 std::move(parameters), std::move(values)});
  }

  void builtin(std::string name, std::vector<ValueType> parameters) {
    insert(
        moduleScope,
        {std::move(name), {}, SymbolKind::Builtin, {}, std::move(parameters)});
  }

  const Symbol &resolve(ScopeId scope, Name &name) {
    for (auto current = std::optional{scope}; current;
         current = symbols.scopes[*current].parent) {
      const auto &names = symbols.scopes[*current].names;
      const auto found = names.find(name.text);
      if (found != names.end()) {
        name.symbol = found->second;
        return symbols.entries[found->second];
      }
    }
    throw SourceError(name.location, "unknown name '" + name.text + "'");
  }

  static bool scalarConstant(const Symbol &symbol) {
    return symbol.kind == SymbolKind::Constant && !symbol.type.isArray();
  }

  std::uint64_t extent(ScopeId scope, ArraySize &size) {
    std::uint64_t value;
    if (auto *name = std::get_if<Name>(&size.value)) {
      const auto &symbol = resolve(scope, *name);
      const auto declaration =
          std::tie(symbol.location.line, symbol.location.column);
      const auto use = std::tie(size.location.line, size.location.column);
      if (!scalarConstant(symbol) || declaration >= use) {
        throw SourceError(size.location,
                          "array size requires an earlier scalar constant");
      }
      value = symbol.constantValues.front();
    } else {
      value = std::get<std::uint64_t>(size.value);
    }
    if (value == 0 || llvm::APInt(bitWidth, value).isNegative()) {
      throw SourceError(size.location, "array size must be positive");
    }
    return value;
  }

  std::uint64_t constant(Expr &expr, bool evaluate = true) {
    // Skipped operands still need valid names and constant-expression syntax.
    return std::visit(
        Overload{
            [](std::uint64_t value) { return value; },
            [&](Place &place) {
              const auto &symbol = resolve(moduleScope, place.name);
              if (place.index || !scalarConstant(symbol)) {
                throw SourceError(expr.location,
                                  "expected an earlier scalar constant");
              }
              return symbol.constantValues.front();
            },
            [&](Call &) -> std::uint64_t {
              throw SourceError(expr.location,
                                "function call in constant expression");
            },
            [&](Unary &unary) -> std::uint64_t {
              const auto value = constant(*unary.operand, evaluate);
              return unary.negate ? std::uint64_t{0} - value : value == 0;
            },
            [&](Binary &binary) -> std::uint64_t {
              const auto left = constant(*binary.left, evaluate);
              const bool shortCircuits =
                  (binary.op == BinaryOp::LogicalAnd && left == 0) ||
                  (binary.op == BinaryOp::LogicalOr && left != 0);
              const auto right =
                  constant(*binary.right, evaluate && !shortCircuits);
              if (!evaluate)
                return 0;
              if (shortCircuits)
                return left != 0;
              return evalBinary(binary.op, left, right, expr.location);
            },
        },
        expr.node);
  }

  void declareGlobal(ScalarConstant &node) {
    define(moduleScope, node.name, SymbolKind::Constant, {}, {},
           {constant(*node.value)});
  }

  void declareGlobal(ArrayConstant &node) {
    const auto count = extent(moduleScope, node.size);
    if (node.values.size() != count) {
      throw SourceError(node.name.location,
                        "array initializer has " +
                            std::to_string(node.values.size()) +
                            " elements, expected " + std::to_string(count));
    }
    std::vector<std::uint64_t> values;
    for (auto &value : node.values)
      values.push_back(constant(*value));
    define(moduleScope, node.name, SymbolKind::Constant, {count, false}, {},
           std::move(values));
  }

  void declareGlobal(Function &node) {
    std::vector<ValueType> parameters;
    for (auto &parameter : node.parameters) {
      parameters.push_back(
          {parameter.size ? extent(moduleScope, *parameter.size) : 0,
           parameter.writable});
    }
    define(moduleScope, node.name, SymbolKind::Function, {},
           std::move(parameters));
  }

  void checkFunction(Function &function) {
    const auto scope = addScope(moduleScope, "function " + function.name.text,
                                function.name.location);
    const auto functionId = *function.name.symbol;
    for (std::size_t i = 0; i < function.parameters.size(); ++i) {
      const auto type = symbols.entries[functionId].parameters[i];
      define(scope, function.parameters[i].name, SymbolKind::Parameter, type);
    }
    checkBlock(scope, function.body);
  }

  void checkBlock(ScopeId scope, Block &block) {
    for (auto &statement : block.statements) {
      std::visit([&](auto &node) { check(scope, node); }, statement.node);
    }
  }

  void check(ScopeId scope, ScalarBinding &node) {
    requireScalar(scope, *node.initializer);
    define(scope, node.name, SymbolKind::Local, {0, node.writable});
  }

  void check(ScopeId scope, ArrayBinding &node) {
    const auto size = extent(scope, node.size);
    define(scope, node.name, SymbolKind::Local, {size, true});
  }

  void check(ScopeId scope, Assignment &node) {
    const auto type = checkPlace(scope, node.destination);
    if (type.isArray()) {
      throw SourceError(node.destination.name.location,
                        "assignment requires a scalar or an array element");
    }
    if (!type.writable) {
      throw SourceError(node.destination.name.location,
                        "cannot assign to read-only '" +
                            node.destination.name.text + "'");
    }
    requireScalar(scope, *node.value);
  }

  void check(ScopeId scope, Call &node) { checkCall(scope, node); }

  void check(ScopeId scope, If &node) {
    requireScalar(scope, *node.condition);
    checkBlock(addScope(scope, "if", node.thenBlock.location), node.thenBlock);
    if (node.elseBlock) {
      checkBlock(addScope(scope, "else", node.elseBlock->location),
                 *node.elseBlock);
    }
  }

  void check(ScopeId scope, For &node) {
    requireScalar(scope, *node.lower);
    requireScalar(scope, *node.upper);
    const auto bodyScope =
        addScope(scope, "for " + node.index.text, node.index.location);
    define(bodyScope, node.index, SymbolKind::LoopIndex, {});
    checkBlock(bodyScope, node.body);
  }

  void check(ScopeId scope, Return &node) {
    if (node.value)
      requireScalar(scope, *node.value);
  }

  ValueType checkPlace(ScopeId scope, Place &place) {
    const auto &symbol = resolve(scope, place.name);
    if (symbol.callable()) {
      throw SourceError(place.name.location,
                        "function '" + place.name.text + "' requires a call");
    }
    if (!place.index)
      return symbol.type;
    if (!symbol.type.isArray()) {
      throw SourceError(place.name.location,
                        "cannot index scalar '" + place.name.text + "'");
    }
    requireScalar(scope, *place.index);
    return {0, symbol.type.writable};
  }

  void checkCall(ScopeId scope, Call &call) {
    const auto &function = resolve(scope, call.callee);
    if (!function.callable()) {
      throw SourceError(call.callee.location,
                        "'" + call.callee.text + "' is not a function");
    }
    if (call.arguments.size() != function.parameters.size()) {
      throw SourceError(call.callee.location,
                        "'" + call.callee.text + "' expects " +
                            std::to_string(function.parameters.size()) +
                            " arguments, got " +
                            std::to_string(call.arguments.size()));
    }
    for (std::size_t i = 0; i < call.arguments.size(); ++i) {
      auto &expression = *call.arguments[i];
      const auto actual = checkExpr(scope, expression);
      const auto expected = function.parameters[i];
      if (actual.extent != expected.extent ||
          (expected.writable && !actual.writable)) {
        throw SourceError(expression.location,
                          "argument " + std::to_string(i + 1) + " to '" +
                              call.callee.text + "' requires " +
                              parameterTypeName(expected));
      }
    }
  }

  ValueType checkExpr(ScopeId scope, Expr &expression) {
    return std::visit(
        Overload{
            [](std::uint64_t) -> ValueType { return {}; },
            [&](Place &place) { return checkPlace(scope, place); },
            [&](Call &call) -> ValueType {
              checkCall(scope, call);
              return {};
            },
            [&](Unary &unary) -> ValueType {
              requireScalar(scope, *unary.operand);
              return {};
            },
            [&](Binary &binary) -> ValueType {
              requireScalar(scope, *binary.left);
              requireScalar(scope, *binary.right);
              return {};
            },
        },
        expression.node);
  }

  void requireScalar(ScopeId scope, Expr &expression) {
    if (checkExpr(scope, expression).isArray()) {
      throw SourceError(expression.location,
                        "expected scalar i64, found an array");
    }
  }
};

} // namespace

Symbols analyze(Program &program) { return Analyzer{}.run(program); }

void Symbols::dump(std::ostream &out) const {
  for (ScopeId id = 0; id < scopes.size(); ++id) {
    const auto &scope = scopes[id];
    out << "scope #" << id << ' ' << scope.label;
    if (scope.parent) {
      out << " (parent #" << *scope.parent << ", " << scope.location.line << ':'
          << scope.location.column << ')';
    }
    out << '\n';
    for (const auto &[name, symbolId] : scope.names) {
      const auto &symbol = entries[symbolId];
      out << "  #" << symbolId << ' ' << kindName(symbol.kind) << ' ' << name;
      if (symbol.callable()) {
        out << '(';
        const char *separator = "";
        for (auto parameter : symbol.parameters) {
          out << separator << parameterTypeName(parameter);
          separator = ", ";
        }
        out << ") -> i64";
      } else {
        out << ": "
            << (symbol.kind == SymbolKind::Parameter
                    ? parameterTypeName(symbol.type)
                    : valueTypeName(symbol.type));
        if (symbol.kind == SymbolKind::Local && symbol.type.writable)
          out << " mut";
      }
      if (symbol.kind == SymbolKind::Constant) {
        out << " = ";
        if (symbol.type.isArray())
          out << '[';
        const char *separator = "";
        for (const auto bits : symbol.constantValues) {
          out << separator << llvm::APInt(bitWidth, bits).getSExtValue();
          separator = ", ";
        }
        if (symbol.type.isArray())
          out << ']';
      }
      if (symbol.location.line != 0) {
        out << " (" << symbol.location.line << ':' << symbol.location.column
            << ')';
      }
      out << '\n';
    }
  }
}

} // namespace warp
