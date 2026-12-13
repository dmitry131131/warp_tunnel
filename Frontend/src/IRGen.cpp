#include "warp/IRGen.hpp"
#include "warp/Semantics.hpp"

#include <llvm/ADT/SmallVector.h>
#include <llvm/IR/CFG.h>
#include <llvm/IR/Constants.h>
#include <llvm/IR/IRBuilder.h>
#include <llvm/IR/Module.h>
#include <llvm/IR/Verifier.h>
#include <llvm/Support/raw_ostream.h>
#include <llvm/TargetParser/Host.h>

#include <limits>

namespace warp {
namespace {

/// The LLVM objects providing storage for an array binding.
struct ArrayStorage {
  /// Address of the first i64 element.
  llvm::Value *Data = nullptr;
  /// Address of the first byte flag indicating whether an element is
  /// initialized.
  llvm::Value *Initialized = nullptr;
};

/// Emits LLVM IR using symbol IDs resolved by the semantic analyzer.
class IRGenerator {
public:
  IRGenerator(const Symbols &Table, std::string_view SourceName,
              llvm::LLVMContext &Context)
      : Context(Context), Module(std::make_unique<llvm::Module>(
                              llvm::StringRef(SourceName), Context)),
        Builder(Context), Table(Table), Values(Table.entries.size()),
        Arrays(Table.entries.size()), Functions(Table.entries.size()) {
    Module->setTargetTriple(llvm::Triple(llvm::sys::getDefaultTargetTriple()));
  }

  std::unique_ptr<llvm::Module> run(const Program &Program) {
    for (SymbolId ID = 0; ID < Table.entries.size(); ++ID)
      declareSymbol(ID);

    for (const auto &Decl : Program)
      if (const auto *Fn = std::get_if<Function>(&Decl))
        emitFunction(*Fn);

    std::string Diagnostics;
    llvm::raw_string_ostream Errors(Diagnostics);
    if (llvm::verifyModule(*Module, &Errors))
      throw std::runtime_error("LLVM IR verification failed:\n" + Diagnostics);

    return std::move(Module);
  }

private:
  /// Context that owns the LLVM types and constants used by the module.
  llvm::LLVMContext &Context;
  /// Module that collects the lowered declarations.
  std::unique_ptr<llvm::Module> Module;
  /// Emits instructions at the current position in the function body.
  llvm::IRBuilder<> Builder;
  /// Provides the checked type and compile-time value of each symbol.
  const Symbols &Table;
  /// Scalar SSA values or addresses of mutable scalar locals, indexed by
  /// symbol.
  std::vector<llvm::Value *> Values;
  /// Data and initialization storage for array symbols.
  std::vector<ArrayStorage> Arrays;
  /// Function declarations indexed by their Warp symbol IDs.
  std::vector<llvm::Function *> Functions;
  /// Trap destination shared by runtime checks in the current function.
  llvm::BasicBlock *Trap = nullptr;

  llvm::IntegerType *scalarType() { return Builder.getInt64Ty(); }

  llvm::ConstantInt *scalar(std::uint64_t Bits) {
    return Builder.getInt64(Bits);
  }

  llvm::ArrayType *arrayType(ValueType Type) {
    return llvm::ArrayType::get(scalarType(), Type.extent);
  }

  llvm::Function *declareFunction(llvm::StringRef Name, llvm::Type *Result,
                                  llvm::ArrayRef<llvm::Type *> Parameters,
                                  llvm::GlobalValue::LinkageTypes Linkage) {
    auto *Type = llvm::FunctionType::get(Result, Parameters, false);
    return llvm::Function::Create(Type, Linkage, Name, *Module);
  }

  llvm::Function *declareBuiltin(const Symbol &Sym) {
    if (Sym.name == "simPutPixel") {
      auto *Int = Builder.getInt32Ty();
      return declareFunction(Sym.name, Builder.getVoidTy(), {Int, Int, Int},
                             llvm::GlobalValue::ExternalLinkage);
    }
    auto *Result = Sym.name == "simFlush"
                       ? Builder.getVoidTy()
                       : static_cast<llvm::Type *>(Builder.getInt32Ty());
    return declareFunction(Sym.name, Result, {},
                           llvm::GlobalValue::ExternalLinkage);
  }

  void declareSymbol(SymbolId ID) {
    const auto &Sym = Table.entries[ID];
    constexpr auto MaxExtent = std::numeric_limits<std::int64_t>::max() / 8;
    if (Sym.type.extent > MaxExtent)
      throw SourceError(Sym.location,
                        "array size exceeds LLVM addressable storage");

    switch (Sym.kind) {
    case SymbolKind::Builtin:
      Functions[ID] = declareBuiltin(Sym);
      break;
    case SymbolKind::Function: {
      if (Sym.name == "app" && !Sym.parameters.empty())
        throw SourceError(Sym.location,
                          "entry function 'app' must take no arguments");
      llvm::SmallVector<llvm::Type *, 8> Parameters;
      for (const auto &Param : Sym.parameters) {
        if (Param.isArray())
          Parameters.append(2, Builder.getPtrTy());
        else
          Parameters.push_back(scalarType());
      }
      const auto Linkage = Sym.name == "app"
                               ? llvm::GlobalValue::InternalLinkage
                               : llvm::GlobalValue::ExternalLinkage;
      Functions[ID] = declareFunction("warp." + Sym.name, scalarType(),
                                      Parameters, Linkage);
      break;
    }
    case SymbolKind::Constant:
      if (!Sym.type.isArray()) {
        Values[ID] = scalar(Sym.constantValues.front());
        break;
      }
      declareArrayConstant(ID, Sym);
      break;
    case SymbolKind::Parameter:
    case SymbolKind::Local:
    case SymbolKind::LoopIndex:
      break;
    }
  }

  void declareArrayConstant(SymbolId ID, const Symbol &Sym) {
    auto *Data = llvm::ConstantDataArray::get(Context, Sym.constantValues);
    auto *Storage = new llvm::GlobalVariable(*Module, Data->getType(),
                                             /*isConstant=*/true,
                                             llvm::GlobalValue::PrivateLinkage,
                                             Data, "warp.const." + Sym.name);
    std::vector<std::uint8_t> Bytes(Sym.type.extent, 1);
    auto *Flags = llvm::ConstantDataArray::get(Context, Bytes);
    auto *Initialized = new llvm::GlobalVariable(
        *Module, Flags->getType(),
        /*isConstant=*/true, llvm::GlobalValue::PrivateLinkage, Flags,
        "warp.init." + Sym.name);
    Arrays[ID] = {Storage, Initialized};
  }

  void emitFunction(const Function &Definition) {
    auto *Fn = Functions[*Definition.name.symbol];
    auto *Entry = llvm::BasicBlock::Create(Context, "entry", Fn);
    Builder.SetInsertPoint(Entry);
    Trap = nullptr;
    auto Arg = Fn->arg_begin();
    for (const auto &Parameter : Definition.parameters) {
      auto ID = *Parameter.name.symbol;
      Arg->setName(Parameter.name.text);
      if (Parameter.size) {
        auto *Data = &*Arg++;
        Arg->setName(Parameter.name.text + ".init");
        Arrays[ID] = {Data, &*Arg++};
      } else {
        Values[ID] = &*Arg++;
      }
    }

    emitBlock(Definition.body);
    if (Builder.GetInsertBlock())
      Builder.CreateRet(scalar(0));

    if (Definition.name.text == "app") {
      auto *Wrapper = declareFunction("app", Builder.getVoidTy(), {},
                                      llvm::GlobalValue::ExternalLinkage);
      Builder.SetInsertPoint(
          llvm::BasicBlock::Create(Context, "entry", Wrapper));
      Builder.CreateCall(Fn);
      Builder.CreateRetVoid();
    }
  }

  llvm::BasicBlock *newBlock(const llvm::Twine &Name) {
    return llvm::BasicBlock::Create(Context, Name,
                                    Builder.GetInsertBlock()->getParent());
  }

  llvm::AllocaInst *allocateInEntry(llvm::Type *Type, llvm::StringRef Name) {
    auto &Entry = Builder.GetInsertBlock()->getParent()->getEntryBlock();
    return llvm::IRBuilder<>(&Entry, Entry.begin())
        .CreateAlloca(Type, nullptr, Name);
  }

  void guard(llvm::Value *Valid) {
    if (auto *Constant = llvm::dyn_cast<llvm::ConstantInt>(Valid))
      if (Constant->isOne())
        return;

    if (!Trap) {
      Trap = newBlock("trap");
      llvm::IRBuilder<> TrapBuilder(Trap);
      TrapBuilder.CreateIntrinsic(llvm::Intrinsic::trap, {});
      TrapBuilder.CreateUnreachable();
    }
    auto *Continue = newBlock("checked");
    Builder.CreateCondBr(Valid, Continue, Trap);
    Builder.SetInsertPoint(Continue);
  }

  llvm::Value *truth(llvm::Value *Value) {
    return Builder.CreateICmpNE(Value, scalar(0), "truth");
  }

  llvm::Value *materialize(llvm::Value *Predicate) {
    return Builder.CreateZExt(Predicate, scalarType(), "bool");
  }

  llvm::Value *checkedIndex(const Place &Place) {
    auto *Index = emitExpr(*Place.index);
    const auto Extent = Table.entries[*Place.name.symbol].type.extent;
    // The unsigned comparison also rejects negative indices.
    guard(Builder.CreateICmpULT(Index, scalar(Extent), "in.bounds"));
    return Index;
  }

  llvm::Value *arrayElement(llvm::Value *Data, llvm::Value *Index) {
    return Builder.CreateInBoundsGEP(scalarType(), Data, Index, "element");
  }

  llvm::Value *initializedFlag(const ArrayStorage &Storage,
                               llvm::Value *Index) {
    return Builder.CreateInBoundsGEP(Builder.getInt8Ty(), Storage.Initialized,
                                     Index, "initialized");
  }

  llvm::Value *emitExpr(const Expr &Expr) {
    return std::visit([this](const auto &Node) { return emitValue(Node); },
                      Expr.node);
  }

  llvm::Value *emitValue(std::uint64_t Bits) { return scalar(Bits); }

  llvm::Value *emitValue(const Place &Place) {
    const auto ID = *Place.name.symbol;
    const auto &Sym = Table.entries[ID];
    if (Place.index) {
      auto *Index = checkedIndex(Place);
      const auto &Storage = Arrays[ID];
      if (Sym.kind != SymbolKind::Constant) {
        auto *Flag = Builder.CreateLoad(Builder.getInt8Ty(),
                                        initializedFlag(Storage, Index));
        guard(Builder.CreateICmpNE(Flag, Builder.getInt8(0)));
      }
      return Builder.CreateLoad(scalarType(), arrayElement(Storage.Data, Index),
                                Sym.name);
    }
    if (Sym.type.writable)
      return Builder.CreateLoad(scalarType(), Values[ID], Sym.name);
    return Values[ID];
  }

  llvm::Value *emitValue(const Call &Call) {
    const auto ID = *Call.callee.symbol;
    const auto &Sym = Table.entries[ID];
    auto *Fn = Functions[ID];
    llvm::SmallVector<llvm::Value *, 8> Arguments;
    for (std::size_t Index = 0; Index < Call.arguments.size(); ++Index) {
      const auto &Argument = *Call.arguments[Index];
      if (Sym.parameters[Index].isArray()) {
        const auto &Place = std::get<warp::Place>(Argument.node);
        const auto &Storage = Arrays[*Place.name.symbol];
        Arguments.push_back(Storage.Data);
        Arguments.push_back(Storage.Initialized);
      } else {
        auto *Value = emitExpr(Argument);
        if (Sym.kind == SymbolKind::Builtin)
          Value = Builder.CreateTrunc(Value, Builder.getInt32Ty());
        Arguments.push_back(Value);
      }
    }
    auto *Result = Builder.CreateCall(Fn, Arguments);
    if (Fn->getReturnType()->isVoidTy())
      return scalar(0);
    if (Sym.kind == SymbolKind::Builtin)
      return Builder.CreateSExt(Result, scalarType());
    return Result;
  }

  llvm::Value *emitValue(const Unary &Unary) {
    auto *Value = emitExpr(*Unary.operand);
    if (Unary.negate)
      return Builder.CreateNeg(Value);
    return materialize(Builder.CreateICmpEQ(Value, scalar(0)));
  }

  llvm::Value *emitLogical(const Binary &Binary, llvm::Value *Left) {
    auto *Predicate = truth(Left);
    auto *LeftEnd = Builder.GetInsertBlock();
    auto *RightBlock = newBlock("logic.rhs");
    auto *Merge = newBlock("logic.end");
    const bool IsAnd = Binary.op == BinaryOp::LogicalAnd;
    Builder.CreateCondBr(Predicate, IsAnd ? RightBlock : Merge,
                         IsAnd ? Merge : RightBlock);

    Builder.SetInsertPoint(RightBlock);
    auto *Right = materialize(truth(emitExpr(*Binary.right)));
    auto *RightEnd = Builder.GetInsertBlock();
    Builder.CreateBr(Merge);

    Builder.SetInsertPoint(Merge);
    auto *Result = Builder.CreatePHI(scalarType(), 2, "logic");
    Result->addIncoming(scalar(!IsAnd), LeftEnd);
    Result->addIncoming(Right, RightEnd);
    return Result;
  }

  llvm::Value *emitDivision(llvm::Value *Left, llvm::Value *Right,
                            bool Remainder) {
    guard(Builder.CreateICmpNE(Right, scalar(0), "nonzero.divisor"));
    auto *Overflow = Builder.CreateAnd(
        Builder.CreateICmpEQ(Left, scalar(std::uint64_t{1} << 63)),
        Builder.CreateICmpEQ(Right,
                             scalar(std::numeric_limits<std::uint64_t>::max())),
        "division.overflow");
    if (Remainder) {
      // The language defines INT64_MIN % -1 as zero. A divisor of 1 produces
      // it.
      auto *Divisor = Builder.CreateSelect(Overflow, scalar(1), Right);
      return Builder.CreateSRem(Left, Divisor);
    }
    guard(Builder.CreateNot(Overflow));
    return Builder.CreateSDiv(Left, Right);
  }

  llvm::Value *emitValue(const Binary &Binary) {
    auto *Left = emitExpr(*Binary.left);
    if (Binary.op == BinaryOp::LogicalAnd || Binary.op == BinaryOp::LogicalOr)
      return emitLogical(Binary, Left);
    auto *Right = emitExpr(*Binary.right);

    switch (Binary.op) {
    case BinaryOp::Add:
      return Builder.CreateAdd(Left, Right);
    case BinaryOp::Subtract:
      return Builder.CreateSub(Left, Right);
    case BinaryOp::Multiply:
      return Builder.CreateMul(Left, Right);
    case BinaryOp::Divide:
    case BinaryOp::Remainder:
      return emitDivision(Left, Right, Binary.op == BinaryOp::Remainder);
    case BinaryOp::ShiftLeft:
    case BinaryOp::ShiftRight:
      guard(Builder.CreateICmpULT(Right, scalar(64), "valid.shift"));
      return Binary.op == BinaryOp::ShiftLeft ? Builder.CreateShl(Left, Right)
                                              : Builder.CreateAShr(Left, Right);
    case BinaryOp::BitOr:
      return Builder.CreateOr(Left, Right);
    case BinaryOp::Equal:
      return materialize(Builder.CreateICmpEQ(Left, Right));
    case BinaryOp::NotEqual:
      return materialize(Builder.CreateICmpNE(Left, Right));
    case BinaryOp::Less:
      return materialize(Builder.CreateICmpSLT(Left, Right));
    case BinaryOp::LessEqual:
      return materialize(Builder.CreateICmpSLE(Left, Right));
    case BinaryOp::Greater:
      return materialize(Builder.CreateICmpSGT(Left, Right));
    case BinaryOp::GreaterEqual:
      return materialize(Builder.CreateICmpSGE(Left, Right));
    case BinaryOp::LogicalAnd:
    case BinaryOp::LogicalOr:
      break;
    }
    throw std::logic_error("unexpected Warp binary operator");
  }

  void emitBlock(const Block &Block) {
    for (const auto &Stmt : Block.statements) {
      if (!Builder.GetInsertBlock())
        break;
      std::visit([this](const auto &Node) { emitStatement(Node); }, Stmt.node);
    }
  }

  void emitStatement(const ScalarBinding &Binding) {
    const auto ID = *Binding.name.symbol;
    auto *Initializer = emitExpr(*Binding.initializer);
    if (Binding.writable) {
      auto *Address = allocateInEntry(scalarType(), Binding.name.text);
      Builder.CreateStore(Initializer, Address);
      Values[ID] = Address;
    } else {
      Values[ID] = Initializer;
    }
  }

  void emitStatement(const ArrayBinding &Binding) {
    const auto ID = *Binding.name.symbol;
    const auto Type = Table.entries[ID].type;
    auto *Address = allocateInEntry(arrayType(Type), Binding.name.text);
    auto *Flags =
        allocateInEntry(llvm::ArrayType::get(Builder.getInt8Ty(), Type.extent),
                        Binding.name.text + ".init");
    // A block entered again starts with uninitialized elements.
    Builder.CreateMemSet(Flags, Builder.getInt8(0), Type.extent,
                         llvm::MaybeAlign(1));
    Arrays[ID] = {Address, Flags};
  }

  void emitStatement(const Assignment &Assignment) {
    const auto &Place = Assignment.destination;
    const auto ID = *Place.name.symbol;
    if (Place.index) {
      auto *Index = checkedIndex(Place);
      auto *Value = emitExpr(*Assignment.value);
      const auto &Storage = Arrays[ID];
      Builder.CreateStore(Value, arrayElement(Storage.Data, Index));
      Builder.CreateStore(Builder.getInt8(1), initializedFlag(Storage, Index));
    } else {
      Builder.CreateStore(emitExpr(*Assignment.value), Values[ID]);
    }
  }

  void emitStatement(const Call &Call) { emitValue(Call); }

  void emitStatement(const If &If) {
    auto *Condition = truth(emitExpr(*If.condition));
    auto *Then = newBlock("if.then");
    auto *Merge = newBlock("if.end");
    auto *Else = If.elseBlock ? newBlock("if.else") : Merge;
    Builder.CreateCondBr(Condition, Then, Else);
    Builder.SetInsertPoint(Then);
    emitBlock(If.thenBlock);
    if (Builder.GetInsertBlock())
      Builder.CreateBr(Merge);
    if (If.elseBlock) {
      Builder.SetInsertPoint(Else);
      emitBlock(*If.elseBlock);
      if (Builder.GetInsertBlock())
        Builder.CreateBr(Merge);
    }

    if (llvm::pred_empty(Merge)) {
      Merge->eraseFromParent();
      Builder.ClearInsertionPoint();
    } else {
      Builder.SetInsertPoint(Merge);
    }
  }

  void emitStatement(const For &For) {
    auto *Lower = emitExpr(*For.lower);
    auto *Upper = emitExpr(*For.upper);
    auto *Preheader = Builder.GetInsertBlock();
    auto *Header = newBlock("for.cond");
    auto *Body = newBlock("for.body");
    auto *Exit = newBlock("for.end");
    Builder.CreateBr(Header);

    Builder.SetInsertPoint(Header);
    auto *Index = Builder.CreatePHI(scalarType(), 2, For.index.text);
    Index->addIncoming(Lower, Preheader);
    Values[*For.index.symbol] = Index;
    auto *Condition = For.inclusive ? Builder.CreateICmpSLE(Index, Upper)
                                    : Builder.CreateICmpSLT(Index, Upper);
    Builder.CreateCondBr(Condition, Body, Exit);

    Builder.SetInsertPoint(Body);
    emitBlock(For.body);
    if (Builder.GetInsertBlock()) {
      if (For.inclusive) {
        // Stop at the upper bound before incrementing, including INT64_MAX.
        auto *Increment = newBlock("for.inc");
        Builder.CreateCondBr(Builder.CreateICmpEQ(Index, Upper), Exit,
                             Increment);
        Builder.SetInsertPoint(Increment);
      }
      auto *Next = Builder.CreateAdd(Index, scalar(1), "for.next");
      Index->addIncoming(Next, Builder.GetInsertBlock());
      Builder.CreateBr(Header);
    }
    Builder.SetInsertPoint(Exit);
  }

  void emitStatement(const Return &Return) {
    auto *Value = Return.value ? emitExpr(*Return.value) : scalar(0);
    Builder.CreateRet(Value);
    Builder.ClearInsertionPoint();
  }
};

} // namespace

std::unique_ptr<llvm::Module> generateIR(const Program &Program,
                                         const Symbols &Symbols,
                                         std::string_view SourceName,
                                         llvm::LLVMContext &Context) {
  return IRGenerator(Symbols, SourceName, Context).run(Program);
}

} // namespace warp
