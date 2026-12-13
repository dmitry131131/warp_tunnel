#include "warp/AstBuilder.hpp"
#include "warp/Semantics.hpp"

#include <CLI/CLI.hpp>

#include <fstream>
#include <iostream>
#include <string>

int main(int argc, char **argv) {
  CLI::App app{"Parse and check a Warp source file", "warpc"};
  std::string filename;
  bool dumpSymbols = false;

  app.add_option("input", filename, "Warp source file")->required();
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
    if (dumpSymbols)
      symbols.dump(std::cout);
  } catch (const warp::SourceError &error) {
    std::cerr << filename << ':' << error.location.line << ':'
              << error.location.column << ": error: " << error.what() << '\n';
    return 1;
  }
}
