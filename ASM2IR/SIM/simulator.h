#pragma once

#include "parser.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

namespace sim {

/// A runtime fault in interpreted or JIT-compiled assembly code.
class ExecutionError : public std::runtime_error {
public:
  ExecutionError(std::size_t line, const std::string &message);
  std::size_t line() const noexcept { return line_; }

private:
  /// One-based assembly line of the instruction that caused the fault.
  std::size_t line_;
};

/// Interprets an assembly program with 64-bit registers and memory words.
class Simulator {
public:
  // Memory capacity is measured in 64-bit words. Addresses in registers are
  // byte offsets into this array, never pointers into the host process.
  explicit Simulator(const Program &program,
                     std::size_t memory_words = 1024 * 1024);
  void run();
  const std::array<std::uint64_t, register_count> &registers() const {
    return registers_;
  }

private:
  friend class JitRunner;

  /// Half-open range of word indices for an active allocation.
  struct Allocation {
    /// Index of the first word in the allocation.
    std::size_t begin;
    /// Exclusive end index of the allocation.
    std::size_t end;
  };

  /// Immutable instruction stream and resolved labels used by this machine.
  const Program &program_;
  /// Values of the simulated general-purpose registers.
  std::array<std::uint64_t, register_count> registers_{};
  /// Backing storage for the simulated memory, indexed in 64-bit words.
  std::vector<std::uint64_t> memory_;
  /// Tracks which memory words have been written since the last reset.
  std::vector<bool> initialized_;
  /// Active allocations in ascending order of their start indices.
  std::vector<Allocation> allocations_;
  /// Instruction indices to resume at after nested calls return.
  std::vector<std::size_t> return_stack_;
  /// Next free word aligned to 16 bytes, starting after the reserved null
  /// address.
  std::size_t next_word_ = 2;
  /// Index of the next instruction to execute.
  std::size_t pc_ = 0;
  /// Assembly line currently being executed, or zero before dispatch.
  std::size_t source_line_ = 0;
  /// Indicates that the top-level return ended execution.
  bool halted_ = false;
  /// Tracks whether this interpreter has opened the graphics simulator.
  bool sim_initialized_ = false;

  [[noreturn]] void fail(const std::string &message) const;
  std::uint64_t read(const Operand &operand) const;
  void write(const Instruction &instruction, std::uint64_t value);
  std::size_t target(const Operand &operand) const;
  std::size_t memory_index(std::uint64_t base, std::uint64_t index) const;
  std::uint64_t divide(std::uint64_t a, std::uint64_t b, unsigned width,
                       bool remainder) const;
  void ensure_sim();
  void close_sim();
  void dispatch(const Instruction &instruction);
  void reset();

  void handle_mov(const Instruction &);
  void handle_add(const Instruction &);
  void handle_sub(const Instruction &);
  void handle_mul(const Instruction &);
  void handle_sdiv(const Instruction &);
  void handle_udiv(const Instruction &);
  void handle_srem(const Instruction &);
  void handle_shl(const Instruction &);
  void handle_ashr(const Instruction &);
  void handle_or(const Instruction &);
  void handle_sext32(const Instruction &);
  void handle_abs(const Instruction &);
  void handle_umax(const Instruction &);
  void handle_clamp8(const Instruction &);
  void handle_mdiv(const Instruction &);
  void handle_alloc(const Instruction &);
  void handle_ld(const Instruction &);
  void handle_st(const Instruction &);
  void handle_jmp(const Instruction &);
  void handle_bcmp(const Instruction &);
  void handle_brect(const Instruction &);
  void handle_call(const Instruction &);
  void handle_ret(const Instruction &);
  void handle_init(const Instruction &);
  void handle_exit(const Instruction &);
  void handle_flush(const Instruction &);
  void handle_putpixel(const Instruction &);
  void handle_rand(const Instruction &);
  void handle_hasclick(const Instruction &);
  void handle_getclick(const Instruction &);
};

} // namespace sim
