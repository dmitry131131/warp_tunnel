#pragma once

#include <memory>

namespace llvm {
class Module;
} // namespace llvm

namespace warp {

/// Execute the verified module's app entry point with the simulator runtime.
void runApp(std::unique_ptr<llvm::Module> Module);

} // namespace warp
