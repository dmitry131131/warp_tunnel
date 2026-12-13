# Warp tunnel simulation
A small graphical app written on C lang. This app renders the beautiful view of the Warp.

![Warp tunnel example](img/Warp.png)

# Dependencies
- SDL2 lib

# Build
```bash 
    mkdir build
    cd build

    cmake -G "Unix Makefiles" -S ../ -B Release -DCMAKE_BUILD_TYPE=Release

    cmake --build ./Release
```

# IR generator build

```bash
    cmake --build build/Release --target app_ir_gen
    ./build/Release/bin/app_ir_gen > IR/app_gen.ll
```

# Warp language

`Frontend/app.warp` expresses the same simulation in the proposed language.
See the [grammar, language rules, and tests](Frontend/README.md).

# C and C++ navigation

From the repository root, refresh clangd's compilation database with

```bash
python3 tools/update-compile-commands.py
```

The script uses the project's CMake dependencies and combines the commands
from the application, frontend, IR generators, and assembly simulator.
It also generates the ANTLR headers used by the frontend. The project
`.clangd` reads `build/clangd/compile_commands.json`. Run the script again
after adding sources or changing build flags. For Zed, open the repository
root so it can find the project configuration.
