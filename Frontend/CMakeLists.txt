cmake_minimum_required(VERSION 3.28)
project(warp_frontend LANGUAGES C CXX)

find_program(ANTLR4_EXECUTABLE NAMES antlr4 REQUIRED)
find_package(antlr4-runtime CONFIG REQUIRED)
find_package(LLVM CONFIG REQUIRED)
find_package(SDL2 CONFIG REQUIRED)

set(CPM_DOWNLOAD_VERSION 0.42.3)
set(CPM_FILE "${CMAKE_CURRENT_BINARY_DIR}/cmake/CPM_${CPM_DOWNLOAD_VERSION}.cmake")
file(DOWNLOAD
    "https://github.com/cpm-cmake/CPM.cmake/releases/download/v${CPM_DOWNLOAD_VERSION}/CPM.cmake"
    "${CPM_FILE}"
    EXPECTED_HASH SHA256=a609e875fd532b067174250f6abbc3dac22fe2d64869783fb1e80bda1625c844
    TLS_VERIFY ON
)
include("${CPM_FILE}")

set(CLI11_VERSION 2.6.1)
CPMAddPackage(
    NAME CLI11
    VERSION ${CLI11_VERSION}
    URL "https://codeload.github.com/CLIUtils/CLI11/tar.gz/refs/tags/v${CLI11_VERSION}"
    URL_HASH SHA256=377691f3fac2b340f12a2f79f523c780564578ba3d6eaf5238e9f35895d5ba95
    SYSTEM YES
    EXCLUDE_FROM_ALL YES
)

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
