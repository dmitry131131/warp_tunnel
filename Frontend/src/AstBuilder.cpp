#include "warp/AstBuilder.hpp"

#include "WarpBaseVisitor.h"
#include "WarpLexer.h"

#include <any>
#include <charconv>
#include <istream>
#include <limits>
#include <ostream>

namespace warp {
namespace {

Location location(const antlr4::Token *token) {
  return {token->getLine(), token->getCharPositionInLine() + 1};
}

Name name(antlr4::tree::TerminalNode *token) {
  return {token->getText(), location(token->getSymbol()), std::nullopt};
}

std::uint64_t integer(std::string_view text, Location where) {
  const bool hexadecimal =
      text.substr(0, 2) == "0x" || text.substr(0, 2) == "0X";
  if (hexadecimal) {
    text.remove_prefix(2);
  }

  std::uint64_t value = 0;
  const auto result = std::from_chars(text.data(), text.data() + text.size(),
                                      value, hexadecimal ? 16 : 10);
  if (result.ec != std::errc{} || result.ptr != text.data() + text.size() ||
      (!hexadecimal && value > std::numeric_limits<std::int64_t>::max())) {
    throw SourceError(where, "integer literal out of range");
  }
  return value;
}

ArraySize arraySize(WarpParser::ArrayTypeContext *ctx) {
  if (auto *token = ctx->INTEGER()) {
    const auto where = location(token->getSymbol());
    return {where, integer(token->getText(), where)};
  }
  auto size = name(ctx->IDENT());
  return {size.location, std::move(size)};
}

BinaryOp binaryOp(std::string_view text) {
  constexpr std::pair<std::string_view, BinaryOp> operators[] = {
      {"+", BinaryOp::Add},           {"-", BinaryOp::Subtract},
      {"*", BinaryOp::Multiply},      {"/", BinaryOp::Divide},
      {"%", BinaryOp::Remainder},     {"<<", BinaryOp::ShiftLeft},
      {">>", BinaryOp::ShiftRight},   {"==", BinaryOp::Equal},
      {"!=", BinaryOp::NotEqual},     {"<", BinaryOp::Less},
      {"<=", BinaryOp::LessEqual},    {">", BinaryOp::Greater},
      {">=", BinaryOp::GreaterEqual},
  };
  for (const auto &[spelling, op] : operators) {
    if (spelling == text)
      return op;
  }
  throw std::logic_error("unexpected binary operator");
}

template <class Node> ExprPtr makeExpr(Location where, Node node) {
  return std::make_shared<Expr>(Expr{where, std::move(node)});
}

/// Collects lexer and parser diagnostics for a single source file.
class SyntaxErrors : public antlr4::BaseErrorListener {
public:
  SyntaxErrors(std::string_view filename, std::ostream &out)
      : filename(filename), out(out) {}

  void syntaxError(antlr4::Recognizer *, antlr4::Token *, std::size_t line,
                   std::size_t column, const std::string &message,
                   std::exception_ptr) override {
    failed = true;
    out << filename << ':' << line << ':' << column + 1
        << ": error: " << message << '\n';
  }

  /// Indicates that parsing produced at least one diagnostic.
  bool failed = false;

private:
  /// File name printed at the start of each diagnostic.
  std::string_view filename;
  /// Destination used for lexer and parser diagnostics.
  std::ostream &out;
};

/// Converts the ANTLR parse tree into the Warp AST.
class AstBuilder : public WarpBaseVisitor {
public:
  Program build(WarpParser::ProgramContext *ctx) {
    Program program;
    for (auto *declaration : ctx->declaration()) {
      program.push_back(std::any_cast<Declaration>(visit(declaration)));
    }
    return program;
  }

private:
  std::any
  visitScalarConstantDecl(WarpParser::ScalarConstantDeclContext *ctx) override {
    return Declaration{
        ScalarConstant{name(ctx->IDENT()), expr(ctx->expression())}};
  }

  std::any
  visitArrayConstantDecl(WarpParser::ArrayConstantDeclContext *ctx) override {
    return Declaration{ArrayConstant{name(ctx->IDENT()),
                                     arraySize(ctx->arrayType()),
                                     arguments(ctx->argumentList())}};
  }

  std::any visitFunctionDecl(WarpParser::FunctionDeclContext *ctx) override {
    std::vector<Parameter> parameters;
    if (auto *list = ctx->parameterList()) {
      for (auto *parameter : list->parameter()) {
        std::optional<ArraySize> size;
        if (auto *array = parameter->arrayType())
          size = arraySize(array);
        parameters.push_back({name(parameter->IDENT()), std::move(size),
                              parameter->writable != nullptr});
      }
    }
    return Declaration{Function{name(ctx->IDENT()), std::move(parameters),
                                block(ctx->block())}};
  }

  std::any
  visitScalarBindingStmt(WarpParser::ScalarBindingStmtContext *ctx) override {
    return Stmt{location(ctx->getStart()),
                ScalarBinding{name(ctx->IDENT()), ctx->writable != nullptr,
                              expr(ctx->expression())}};
  }

  std::any
  visitArrayBindingStmt(WarpParser::ArrayBindingStmtContext *ctx) override {
    return Stmt{location(ctx->getStart()),
                ArrayBinding{name(ctx->IDENT()), arraySize(ctx->arrayType())}};
  }

  std::any visitAssignStmt(WarpParser::AssignStmtContext *ctx) override {
    return Stmt{location(ctx->getStart()),
                Assignment{place(ctx->place()), expr(ctx->expression())}};
  }

  std::any visitCallStmt(WarpParser::CallStmtContext *ctx) override {
    return Stmt{location(ctx->getStart()), call(ctx->call())};
  }

  std::any visitIfStmt(WarpParser::IfStmtContext *ctx) override {
    std::optional<Block> otherwise;
    if (auto *branch = ctx->block(1))
      otherwise = block(branch);
    return Stmt{location(ctx->getStart()),
                If{expr(ctx->expression()), block(ctx->block(0)),
                   std::move(otherwise)}};
  }

  std::any visitForStmt(WarpParser::ForStmtContext *ctx) override {
    return Stmt{
        location(ctx->getStart()),
        For{name(ctx->IDENT()), expr(ctx->lower), expr(ctx->upper),
            ctx->rangeOperator()->getText() == "..=", block(ctx->block())}};
  }

  std::any visitReturnStmt(WarpParser::ReturnStmtContext *ctx) override {
    return Stmt{location(ctx->getStart()), Return{expr(ctx->expression())}};
  }

  std::any visitExpression(WarpParser::ExpressionContext *ctx) override {
    return visit(ctx->logicalOrExpression());
  }

  std::any visitLogicalOrExpression(
      WarpParser::LogicalOrExpressionContext *ctx) override {
    if (auto *left = ctx->logicalOrExpression()) {
      return binary(location(ctx->getStart()), BinaryOp::LogicalOr, left,
                    ctx->logicalAndExpression());
    }
    return visit(ctx->logicalAndExpression());
  }

  std::any visitLogicalAndExpression(
      WarpParser::LogicalAndExpressionContext *ctx) override {
    if (auto *left = ctx->logicalAndExpression()) {
      return binary(location(ctx->getStart()), BinaryOp::LogicalAnd, left,
                    ctx->comparisonExpression());
    }
    return visit(ctx->comparisonExpression());
  }

  std::any visitComparisonExpression(
      WarpParser::ComparisonExpressionContext *ctx) override {
    if (ctx->op) {
      return binary(location(ctx->op), binaryOp(ctx->op->getText()),
                    ctx->bitwiseOrExpression(0), ctx->bitwiseOrExpression(1));
    }
    return visit(ctx->bitwiseOrExpression(0));
  }

  std::any visitBitwiseOrExpression(
      WarpParser::BitwiseOrExpressionContext *ctx) override {
    if (auto *left = ctx->bitwiseOrExpression()) {
      return binary(location(ctx->getStart()), BinaryOp::BitOr, left,
                    ctx->shiftExpression());
    }
    return visit(ctx->shiftExpression());
  }

  std::any
  visitShiftExpression(WarpParser::ShiftExpressionContext *ctx) override {
    if (ctx->op) {
      return binary(location(ctx->op), binaryOp(ctx->op->getText()),
                    ctx->shiftExpression(), ctx->additiveExpression());
    }
    return visit(ctx->additiveExpression());
  }

  std::any
  visitAdditiveExpression(WarpParser::AdditiveExpressionContext *ctx) override {
    if (ctx->op) {
      return binary(location(ctx->op), binaryOp(ctx->op->getText()),
                    ctx->additiveExpression(), ctx->multiplicativeExpression());
    }
    return visit(ctx->multiplicativeExpression());
  }

  std::any visitMultiplicativeExpression(
      WarpParser::MultiplicativeExpressionContext *ctx) override {
    if (ctx->op) {
      return binary(location(ctx->op), binaryOp(ctx->op->getText()),
                    ctx->multiplicativeExpression(), ctx->unaryExpression());
    }
    return visit(ctx->unaryExpression());
  }

  std::any
  visitUnaryExpression(WarpParser::UnaryExpressionContext *ctx) override {
    if (ctx->op) {
      return makeExpr(location(ctx->op), Unary{ctx->op->getText() == "-",
                                               expr(ctx->unaryExpression())});
    }
    return visit(ctx->primaryExpression());
  }

  std::any
  visitIntegerLiteral(WarpParser::IntegerLiteralContext *ctx) override {
    const auto where = location(ctx->getStart());
    return makeExpr(where, integer(ctx->getText(), where));
  }

  std::any
  visitBooleanLiteral(WarpParser::BooleanLiteralContext *ctx) override {
    return makeExpr(location(ctx->getStart()),
                    std::uint64_t(ctx->getText() == "true"));
  }

  std::any visitPlaceExpr(WarpParser::PlaceExprContext *ctx) override {
    return makeExpr(location(ctx->getStart()), place(ctx->place()));
  }

  std::any visitCallExpr(WarpParser::CallExprContext *ctx) override {
    return makeExpr(location(ctx->getStart()), call(ctx->call()));
  }

  std::any
  visitParenthesizedExpr(WarpParser::ParenthesizedExprContext *ctx) override {
    return visit(ctx->expression());
  }

  Block block(WarpParser::BlockContext *ctx) {
    Block result{location(ctx->getStart()), {}};
    for (auto *statement : ctx->statement()) {
      result.statements.push_back(std::any_cast<Stmt>(visit(statement)));
    }
    return result;
  }

  ExprPtr expr(antlr4::tree::ParseTree *ctx) {
    return ctx ? std::any_cast<ExprPtr>(visit(ctx)) : nullptr;
  }

  ExprPtr binary(Location where, BinaryOp op, antlr4::tree::ParseTree *left,
                 antlr4::tree::ParseTree *right) {
    return makeExpr(where, Binary{op, expr(left), expr(right)});
  }

  Place place(WarpParser::PlaceContext *ctx) {
    return {name(ctx->IDENT()), expr(ctx->expression())};
  }

  Call call(WarpParser::CallContext *ctx) {
    return {name(ctx->IDENT()), arguments(ctx->argumentList())};
  }

  std::vector<ExprPtr> arguments(WarpParser::ArgumentListContext *ctx) {
    std::vector<ExprPtr> result;
    if (ctx) {
      for (auto *argument : ctx->expression())
        result.push_back(expr(argument));
    }
    return result;
  }
};

} // namespace

std::optional<Program> parseSource(std::istream &source,
                                   std::string_view filename,
                                   std::ostream &diagnostics) {
  SyntaxErrors errors(filename, diagnostics);
  antlr4::ANTLRInputStream input(source);
  if (source.bad()) {
    diagnostics << filename << ": error: unable to read source\n";
    return std::nullopt;
  }

  WarpLexer lexer(&input);
  antlr4::CommonTokenStream tokens(&lexer);
  WarpParser parser(&tokens);

  lexer.removeErrorListeners();
  lexer.addErrorListener(&errors);
  parser.removeErrorListeners();
  parser.addErrorListener(&errors);
  auto *tree = parser.program();

  if (errors.failed)
    return std::nullopt;

  return AstBuilder{}.build(tree);
}

} // namespace warp
