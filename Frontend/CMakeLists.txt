cmake_minimum_required(VERSION 3.28)
project(warp_frontend LANGUAGES C CXX)

find_program(ANTLR4_EXECUTABLE NAMES antlr4 REQUIRED)
find_package(antlr4-runtime CONFIG REQUIRED)
find_package(CLI11 CONFIG REQUIRED)
find_package(LLVM CONFIG REQUIRED)
find_package(SDL2 CONFIG REQUIRED)

set(GRAMMAR "${CMAKE_CURRENT_SOURCE_DIR}/Warp.g4")
set(GENERATED_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")
set(GENERATED_SOURCES
    "${GENERATED_DIR}/WarpLexer.cpp"
    "${GENERATED_DIR}/WarpParser.cpp"
    "${GENERATED_DIR}/WarpVisitor.cpp"
    "${GENERATED_DIR}/WarpBaseVisitor.cpp"
)
set(GENERATED_HEADERS
    "${GENERATED_DIR}/WarpLexer.h"
    "${GENERATED_DIR}/WarpParser.h"
    "${GENERATED_DIR}/WarpVisitor.h"
    "${GENERATED_DIR}/WarpBaseVisitor.h"
)

add_custom_command(
    OUTPUT ${GENERATED_SOURCES} ${GENERATED_HEADERS}
    BYPRODUCTS
        "${GENERATED_DIR}/Warp.interp"
        "${GENERATED_DIR}/Warp.tokens"
        "${GENERATED_DIR}/WarpLexer.interp"
        "${GENERATED_DIR}/WarpLexer.tokens"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${GENERATED_DIR}"
    COMMAND "${ANTLR4_EXECUTABLE}" -Werror -Dlanguage=Cpp -visitor -no-listener
            -Xexact-output-dir -o "${GENERATED_DIR}" "${GRAMMAR}"
    DEPENDS "${GRAMMAR}"
    VERBATIM
)

add_custom_target(warp_parser DEPENDS ${GENERATED_SOURCES} ${GENERATED_HEADERS})

add_executable(warpc
    src/main.cpp
    src/AstBuilder.cpp
    src/Semantics.cpp
    src/IRGen.cpp
    src/Jit.cpp
    ../src/sim.c
    ${GENERATED_SOURCES}
    ${GENERATED_HEADERS}
)
add_dependencies(warpc warp_parser)
target_compile_features(warpc PRIVATE cxx_std_17)
target_include_directories(warpc PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/../include"
    "${GENERATED_DIR}"
)
target_include_directories(warpc SYSTEM PRIVATE ${LLVM_INCLUDE_DIRS})
target_link_libraries(warpc PRIVATE antlr4_shared CLI11::CLI11 LLVM SDL2::SDL2)
set_target_properties(warpc PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
