#include "warp/Jit.hpp"

#include <llvm/ExecutionEngine/ExecutionEngine.h>
#include <llvm/ExecutionEngine/MCJIT.h>
#include <llvm/IR/Module.h>
#include <llvm/Support/TargetSelect.h>

#include <stdexcept>
#include <string>
#include <utility>

extern "C" {
#include "sim.h"
}

namespace warp {

void runApp(std::unique_ptr<llvm::Module> Module) {
  const auto *App = Module->getFunction("app");
  if (!App || App->isDeclaration() || App->isVarArg() || !App->arg_empty() ||
      !App->getReturnType()->isVoidTy())
    throw std::runtime_error("--run requires an entry point 'fn app()'");

  if (llvm::InitializeNativeTarget() ||
      llvm::InitializeNativeTargetAsmPrinter())
    throw std::runtime_error("cannot initialize the LLVM native target");

  auto *Program = Module.get();
  std::string Error;
  std::unique_ptr<llvm::ExecutionEngine> Engine(
      llvm::EngineBuilder(std::move(Module))
          .setEngineKind(llvm::EngineKind::JIT)
          .setErrorStr(&Error)
          .create());
  if (!Engine)
    throw std::runtime_error("cannot create LLVM ExecutionEngine: " + Error);

  const auto Map = [&](const char *Name, auto Address) {
    if (auto *Function = Program->getFunction(Name))
      Engine->addGlobalMapping(Function, reinterpret_cast<void *>(Address));
  };
  Map("simFlush", &simFlush);
  Map("simPutPixel", &simPutPixel);
  Map("simRand", &simRand);
  Map("simHasClick", &simHasClick);

  Engine->finalizeObject();
  const auto Entry = Engine->getFunctionAddress("app");
  if (Engine->hasError())
    throw std::runtime_error("LLVM JIT failed: " + Engine->getErrorMessage());
  if (!Entry)
    throw std::runtime_error("LLVM JIT could not resolve 'app'");

  simInit();
  reinterpret_cast<void (*)()>(Entry)();
  simExit();
}

} // namespace warp
