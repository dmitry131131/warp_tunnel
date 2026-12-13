#include "warp/AstBuilder.hpp"
#include "warp/IRGen.hpp"
#include "warp/Jit.hpp"
#include "warp/Semantics.hpp"

#include <CLI/CLI.hpp>
#include <llvm/IR/LLVMContext.h>
#include <llvm/IR/Module.h>
#include <llvm/Support/Error.h>
#include <llvm/Support/FileSystem.h>
#include <llvm/Support/raw_os_ostream.h>
#include <llvm/Support/raw_ostream.h>

#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <string>

namespace {

/// Publish the verified module atomically when writing to a file.
void writeIR(const llvm::Module &Module, const std::string &Path) {
  if (Path == "-") {
    llvm::raw_os_ostream Output(std::cout);
    Module.print(Output, nullptr);
    Output.flush();
    std::cout.flush();
    if (!std::cout)
      throw std::runtime_error("unable to write LLVM IR to standard output");
    return;
  }

  auto File = llvm::sys::fs::TempFile::create(Path + ".%%%%%%");
  if (!File)
    throw std::runtime_error(Path + ": " + llvm::toString(File.takeError()));

  std::error_code Error;
  {
    llvm::raw_fd_ostream Output(File->FD, /*shouldClose=*/false);
    Module.print(Output, nullptr);
    Output.flush();
    Error = Output.error();
    Output.clear_error();
  }
  if (Error) {
    auto Cleanup = File->discard();
    throw std::runtime_error(
        Path + ": " +
        llvm::toString(llvm::joinErrors(llvm::errorCodeToError(Error),
                                        std::move(Cleanup))));
  }
  if (auto KeepError = File->keep(Path))
    throw std::runtime_error(Path + ": " +
                             llvm::toString(std::move(KeepError)));
}

} // namespace

int main(int argc, char **argv) {
  CLI::App app{"Check, compile, or execute a Warp source file", "warpc"};
  std::string filename;
  std::string outputPath;
  bool dumpSymbols = false;
  bool run = false;

  app.add_option("input", filename, "Warp source file")->required();
  auto *output = app.add_option("-o,--output", outputPath,
                                "Write LLVM IR to a file or '-' for stdout");
  app.add_flag("--dump-symbols", dumpSymbols, "Print the symbol table");
  app.add_flag("--run", run, "Execute app() with the LLVM JIT");

  try {
    app.parse(argc, argv);
  } catch (const CLI::ParseError &error) {
    return app.exit(error) == 0 ? 0 : 2;
  }

  std::ifstream source(filename);
  if (!source) {
    std::cerr << filename << ": error: unable to open source\n";
    return 1;
  }

  try {
    auto program = warp::parseSource(source, filename, std::cerr);
    if (!program)
      return 1;
    const auto symbols = warp::analyze(*program);
    if (output->count()) {
      std::error_code error;
      if (outputPath != "-" &&
          std::filesystem::equivalent(filename, outputPath, error))
        throw std::runtime_error("the output file would overwrite the input");
    }
    llvm::LLVMContext context;
    std::unique_ptr<llvm::Module> module;
    if (output->count() || run)
      module = warp::generateIR(*program, symbols, filename, context);
    if (output->count())
      writeIR(*module, outputPath);
    if (dumpSymbols)
      symbols.dump(outputPath == "-" ? std::cerr : std::cout);
    if (run)
      warp::runApp(std::move(module));
  } catch (const warp::SourceError &error) {
    std::cerr << filename << ':' << error.location.line << ':'
              << error.location.column << ": error: " << error.what() << '\n';
    return 1;
  } catch (const std::exception &error) {
    std::cerr << filename << ": error: " << error.what() << '\n';
    return 1;
  }
}
