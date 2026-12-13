#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <variant>
#include <vector>

namespace sim {

/// Number of addressable general-purpose registers in the simulated machine.
inline constexpr unsigned register_count = 64;

enum class Opcode {
  Mov,
  Add,
  Sub,
  Mul,
  Sdiv,
  Udiv,
  Srem,
  Shl,
  Ashr,
  Or,
  Sext32,
  Abs,
  Umax,
  Clamp8,
  Mdiv,
  Alloc,
  Ld,
  St,
  Jmp,
  Bcmp,
  Brect,
  Call,
  Ret,
  Init,
  Exit,
  Flush,
  Putpixel,
  Rand,
  Hasclick,
  Getclick
};

enum class Predicate { None, Eq, Slt, Sgt };

/// A register operand in an assembly instruction.
struct Register {
  /// Zero-based index into the register file.
  unsigned index;
};

/// An integer literal operand in an assembly instruction.
struct Immediate {
  /// Literal representation, using two's complement for negative values.
  std::uint64_t bits;
};

/// A label reference that the parser resolves to an instruction index.
struct LabelTarget {
  /// Label spelling in the assembly source.
  std::string name;
  /// Resolved target index, populated after parsing the source.
  std::size_t instruction_index;
};

using Operand = std::variant<Register, Immediate, LabelTarget>;

/// A decoded instruction with its operands and source position.
struct Instruction {
  /// Operation selected by the mnemonic.
  Opcode opcode;
  /// Operand width of 8, 32, or 64 bits, or zero for unsized operations.
  unsigned width;
  /// Comparison to perform for a conditional comparison branch.
  Predicate predicate;
  /// Parsed operands in assembly order.
  std::vector<Operand> operands;
  /// One-based assembly line containing the instruction.
  std::size_t source_line;
};

/// A named position in the assembly instruction stream.
struct Label {
  /// Index of the instruction immediately following the label.
  std::size_t instruction_index;
  /// One-based assembly line declaring the label.
  std::size_t source_line;
};

/// A parsed assembly program with all branch targets resolved.
struct Program {
  /// Instructions in source order, excluding label declarations.
  std::vector<Instruction> instructions;
  /// Defined labels keyed by their source spelling.
  std::unordered_map<std::string, Label> labels;
  /// Index of the first instruction to execute, selected by `app` if present.
  std::size_t entry_point = 0;
};

/// An assembly syntax or label-resolution failure.
class ParseError : public std::runtime_error {
public:
  ParseError(std::size_t line, const std::string &message);
  std::size_t line() const noexcept { return line_; }

private:
  /// One-based source line associated with the error.
  std::size_t line_;
};

// Parses the entire source and resolves label references before returning.
// Throws ParseError on invalid source. No partial Program is returned.
Program parse(std::string_view source);

// Reads the entire file before parsing. I/O errors throw std::runtime_error.
Program parse_file(const std::filesystem::path &path);

} // namespace sim
