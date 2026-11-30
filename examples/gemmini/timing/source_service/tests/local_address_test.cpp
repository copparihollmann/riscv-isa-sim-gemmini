// RTL LocalAddr decoding (gemmini/LocalAddr.scala) shared by every provider site,
// and the address forms the RTL accepts that the provider used to refuse.
#include "local_address.hpp"
#include "provider.hpp"

#include <cassert>
#include <cstdint>
#include <iostream>
#include <stdexcept>

namespace G = gemmini_annotated_spike;

namespace {
G::HardwareConfig hardware() { return G::HardwareConfig{16, 16384, 1024, 1, 4, 32, true, true, std::uint8_t{0}, false}; }
std::uint64_t packet(std::uint32_t address, std::uint32_t rows, std::uint32_t cols) {
  return address | (std::uint64_t(rows) << 48) | (std::uint64_t(cols) << 32);
}

void decoder() {
  const G::LocalAddressSpace L(16384, 1024);
  assert(L.data_bits() == 14);
  // Garbage: is_acc, accumulate, read_full, all data bits and the garbage bit.
  for (std::uint32_t bits : {0xffffffffu, 0xe0007fffu, 0xe3ffffffu, 0xfc007fffu}) assert(L(bits).garbage);
  // Any missing term is an ordinary address.
  for (std::uint32_t bits : {0x60007fffu, 0xa0007fffu, 0xc0007fffu, 0xe0003fffu, 0xe0007ffeu, 0x7fffffffu})
    assert(!L(bits).garbage);
  // Rows come from data only: SP data[13:0], ACC data[9:0].
  assert(L(0x00000005).scratchpad() && L(0x00000005).sp_row == 5);
  assert(L(0x00100005).sp_row == 5);              // bit 20 (garbage field) ignored
  assert(L(0x60000005).scratchpad() && L(0x60000005).sp_row == 5);  // accumulate/read_full ignored for SP
  assert(L(0x00003fff).sp_row == 16383);
  assert(L(0x80000405).accumulator() && L(0x80000405).acc_row == 5);  // bit 10 wraps to the row
  assert(L(0xa0000007).accumulator() && L(0xa0000007).read_full && L(0xa0000007).acc_row == 7);
  assert(L(0xc0000003).accumulate && L(0xc0000003).row() == 3);
  assert(L(0x9c000001).norm == 7 && L(0x9c000001).acc_row == 1);
  // The garbage bit sits just above the widest data field.
  assert(G::LocalAddressSpace(4096, 4096).data_bits() == 12);
  assert(G::LocalAddressSpace(4096, 4096)(0xe0001fffu).garbage);
  assert(!G::LocalAddressSpace(4096, 4096)(0xe0000fffu).garbage);
  bool refused = false;
  try { G::LocalAddressSpace(1u << 26, 1024); } catch (const std::invalid_argument &) { refused = true; }
  assert(refused);
}

// The architectural observer accepts the forms the RTL accepts and reads the
// rows the RTL reads.
struct Observed { bool legal, known; };

Observed compute(std::uint32_t a, std::uint32_t bd, std::uint32_t preload_d, std::uint32_t c) {
  std::vector<merlin_timing::ResourceSpec> resources;
  for (unsigned i = 0; i < 4; ++i) resources.push_back({i, 1, 128});
  G::Engine engine(18000, resources);
  G::TargetObserver observer(engine, hardware(), {}, {}, 0, {},
      [&](const auto &, const merlin_timing::Event &event, auto, auto, auto, auto, const auto &) {
        return engine.submit(event);
      });
  // CONFIG_EX: WS, a_stride 1; c_stride 1 in rs2[63:48].
  observer.observe_command(0, 0, (1ull << 2) | (1ull << 16), 1ull << 48);
  observer.observe_command(4, 6, packet(preload_d, 16, 16), packet(c, 16, 16));
  observer.observe_command(8, 4, packet(a, 16, 16), packet(bd, 16, 16));
  return {observer.last_legal(), observer.last_semantics_known()};
}

void observer_forms() {
  // Standard: SP A, garbage D, ACC overwrite C.
  const auto standard = compute(0, 0xffffffffu, 0x100, 0x80000000u);
  assert(standard.legal && standard.known);
  // D = 0xE0007FFF and 0xE3FFFFFF are garbage, like 0xFFFFFFFF.
  for (std::uint32_t d : {0xe0007fffu, 0xe3ffffffu}) {
    const auto r = compute(0, d, 0x100, 0x80000000u);
    assert(r.legal && r.known);
  }
  // ACC output row with bit 10 set wraps to the row.
  { const auto r = compute(0, 0xffffffffu, 0x100, 0x80000400u); assert(r.legal && r.known); }
  // SP A with a garbage-field bit (bit 20) set.
  { const auto r = compute(0x00100000u, 0xffffffffu, 0x100, 0x80000000u); assert(r.legal && r.known); }
  // read_full on the preload C output is ignored for the write.
  { const auto r = compute(0, 0xffffffffu, 0x100, 0xa0000000u); assert(r.legal && r.known); }
  // An ACC address as a compute operand stays refused.
  { const auto r = compute(0x80000000u, 0xffffffffu, 0x100, 0x80000000u); assert(!r.legal); }
}
} // namespace

int main() {
  decoder();
  observer_forms();
  std::cout << "local address decoding: ok\n";
}
