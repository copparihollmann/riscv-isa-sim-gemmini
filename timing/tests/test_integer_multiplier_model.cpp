#include "integer_multiplier_timing.hpp"
#include "cpu_decode.hpp"
#include <iostream>
int main(int argc, char **argv) {
  if (argc != 3) return 2;
  const std::string mode(argv[2]);
  try {
    spike_timing::Model model(argv[1]);
    if (mode == "reject") return 1;
    const auto selected = spike_timing::integer_multiplier_selection(model);
    if (bool(selected) != (mode == "selected")) return 1;
    if (selected && selected->response_cycles != 2) return 1;
    if (!selected && !model.cycles("cpu.multiply.latency_cycles")) return 1;
    // MUL, MULH, MULHSU, MULHU and MULW decode as the multiply class with two
    // register operands, which the service reads before execution.
    for (unsigned opcode : {0x33u, 0x3bu}) for (unsigned funct3 : {0u, 1u, 2u, 3u}) {
      if (opcode == 0x3b && funct3) continue;
      const auto decoded = spike_timing::decode_cpu((1u<<25)|(4u<<20)|(3u<<15)|(funct3<<12)|(2u<<7)|opcode);
      if (!decoded.known || std::string(decoded.kind) != "cpu.multiply" ||
          decoded.read_count != 2 || decoded.reads[0] != 3 || decoded.reads[1] != 4 ||
          decoded.write_count != 1 || decoded.writes[0] != 2) return 1;
    }
  } catch (const std::exception &e) {
    if (mode == "reject") return 0;
    std::cerr << e.what() << '\n'; return 1;
  }
  return 0;
}
