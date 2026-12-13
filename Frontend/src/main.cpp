#include "warp/AstBuilder.hpp"
#include "warp/IRGen.hpp"
#include "warp/Semantics.hpp"

#include <CLI/CLI.hpp>
#include <llvm/Support/Error.h>
#include <llvm/Support/FileSystem.h>
#include <llvm/Support/raw_ostream.h>

#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

namespace {

/// Publish the verified module atomically when writing to a file.
void writeIR(const std::string &IR, const std::string &Path) {
  if (Path == "-") {
    std::cout << IR << std::flush;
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
    Output << IR;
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
  CLI::App app{"Check a Warp source file and generate LLVM IR", "warpc"};
  std::string filename;
  std::string outputPath;
  bool dumpSymbols = false;

  app.add_option("input", filename, "Warp source file")->required();
  auto *output = app.add_option("-o,--output", outputPath,
                                "Write LLVM IR to a file or '-' for stdout");
  app.add_flag("--dump-symbols", dumpSymbols, "Print the symbol table");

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
      writeIR(warp::generateIR(*program, symbols, filename), outputPath);
    }
    if (dumpSymbols)
      symbols.dump(outputPath == "-" ? std::cerr : std::cout);
  } catch (const warp::SourceError &error) {
    std::cerr << filename << ':' << error.location.line << ':'
              << error.location.column << ": error: " << error.what() << '\n';
    return 1;
  } catch (const std::exception &error) {
    std::cerr << filename << ": error: " << error.what() << '\n';
    return 1;
  }
}
