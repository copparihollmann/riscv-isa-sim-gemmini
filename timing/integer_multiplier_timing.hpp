#ifndef SPIKE_TIMING_INTEGER_MULTIPLIER_TIMING_HPP
#define SPIKE_TIMING_INTEGER_MULTIPLIER_TIMING_HPP
#include "model.hpp"
#include <set>
#include <stdexcept>

namespace spike_timing {
// Rocket's iterative MulDiv multiplier (Multiplier.scala) with the selected
// mulUnroll=8 and mulEarlyOut=true of WithNHugeCores, xLen=64. Each s_mul cycle
// consumes eight multiplier (rs1) bits. A 64-bit MUL starts at count 0; MULW
// starts at count 4 (fastMulW). At count c, c != 0 and c != 7, the unit leaves
// early when the not-yet-consumed rs1 bits are zero; MULH/MULHSU/MULHU never
// leave early. count 7 always finishes.
struct IntegerMultiplierSelection {
  // s_done_mul response cycle plus the dependent's ID->EX edge: the long-latency
  // writeback clears and bypasses the scoreboard in the response cycle, so a
  // dependent (or the next MulDiv request) executes the cycle after it.
  merlin_timing::Cycle response_cycles;
};
inline std::optional<IntegerMultiplierSelection> integer_multiplier_selection(const Model &model) {
  const auto selected = model.document.get_child_optional("cpu.integer_multiplier_service");
  if (!selected) return {};
  const std::set<std::string> expected{"schema", "xlen", "mul_unroll", "early_out", "response_cycles",
      "response_ready", "rtl_sha256", "source_sha256"};
  std::set<std::string> keys;
  for (const auto &entry : *selected) {
    if (!entry.second.empty()) throw std::invalid_argument("nested multiplier selection");
    keys.insert(entry.first);
  }
  const auto response = selected->get<unsigned>("response_cycles");
  if (keys != expected || selected->get<std::string>("schema") != "merlin.rocket_integer_multiplier_operand_service" ||
      selected->get<unsigned>("xlen") != 64 || selected->get<unsigned>("mul_unroll") != 8 ||
      !selected->get<bool>("early_out") || response < 1 || response > 16 ||
      selected->get<std::string>("response_ready") != "assumed_immediate" ||
      !is_digest(selected->get<std::string>("rtl_sha256")) ||
      !is_digest(selected->get<std::string>("source_sha256")))
    throw std::invalid_argument("unsupported Rocket integer-multiplier service configuration");
  if (model.parameter("cpu.multiply.latency_cycles") || model.parameter("cpu.multiply.occupancy_cycles"))
    throw std::invalid_argument("multiplier service conflicts with explicit multiply prices");
  const auto &mappings = model.document.get_child("cpu_execution_resources");
  const auto multiply = mappings.find("cpu.multiply");
  if (multiply == mappings.not_found()) throw std::invalid_argument("multiplier service requires a MulDiv resource");
  const auto divide = mappings.find("cpu.divide");
  if (divide != mappings.not_found() && divide->second.data() != multiply->second.data())
    throw std::invalid_argument("multiplier service requires the shared multiply/divide resource");
  const auto id = model.resource(multiply->second.data());
  bool single = false;
  for (const auto &resource : model.resources)
    if (id && resource.id == *id) single = resource.capacity == 1 && resource.queue_capacity == 0;
  if (!single) throw std::invalid_argument("multiplier service requires one unqueued MulDiv unit");
  return IntegerMultiplierSelection{response};
}
struct IntegerMultiplierService {
  merlin_timing::Cycle states, latency, occupancy;
  std::uint64_t lhs, rhs;
  bool half, high;
};
// Number of s_mul cycles for an M-extension multiply encoding and its actual rs1.
inline merlin_timing::Cycle integer_multiplier_states(std::uint64_t bits, std::uint64_t lhs) {
  const bool half = (bits & 127) == 0x3b, high = ((bits >> 12) & 7) != 0;
  // MULW multiplies the low 32 bits; the bits consumed at count c are rs1[8c-32 .. 31].
  // MUL consumes rs1[8c .. 63]. The upper (sign-extension) half of MULW is never consulted.
  const unsigned first = half ? 4 : 0;
  for (unsigned count = first;; ++count) {
    if (count == 7) return count - first + 1;
    if (count == 0 || high) continue;
    const unsigned low = half ? 8 * count - 32 : 8 * count;
    const std::uint64_t remaining = half ? (std::uint32_t(lhs) >> low) : (lhs >> low);
    if (!remaining) return count - first + 1;
  }
}
inline IntegerMultiplierService integer_multiplier_service(std::uint64_t bits, std::uint64_t lhs,
                                                           std::uint64_t rhs, merlin_timing::Cycle response) {
  const auto states = integer_multiplier_states(bits, lhs);
  return {states, states + response, states + response, lhs, rhs, (bits & 127) == 0x3b, ((bits >> 12) & 7) != 0};
}
} // namespace spike_timing
#endif
