#ifndef GEMMINI_LOCAL_ADDRESS_HPP
#define GEMMINI_LOCAL_ADDRESS_HPP
// Gemmini local (scratchpad and accumulator) addresses, decoded as the RTL
// decodes them (gemmini/LocalAddr.scala). Every provider site that reads a
// local address goes through this one decoder.
//
// With M = max(log2ceil(scratchpad rows), log2ceil(accumulator rows)) data
// bits (14 for 4 x 4096 scratchpad and 1024 accumulator rows), the 32-bit
// address is, from the top:
//   is_acc[31] accumulate[30] read_full[29] norm_cmd[28:26]
//   garbage[25:M+1] garbage_bit[M] data[M-1:0]
// is_garbage = is_acc && accumulate && read_full && data.andR && garbage_bit.
// Scratchpad rows come from data[log2ceil(scratchpad rows)-1:0] and
// accumulator rows from data[log2ceil(accumulator rows)-1:0]; every other bit
// is ignored by the row decode. 0xFFFFFFFF is one garbage address; so are
// 0xE0007FFF and 0xE3FFFFFF in the configuration above.
#include <cstdint>
#include <stdexcept>

namespace gemmini_annotated_spike {

// What producers write for a disabled operand (libgemmini's all-ones default).
inline constexpr std::uint32_t garbage_local_address = 0xffffffffu;

class LocalAddressSpace {
public:
  struct Address {
    std::uint32_t bits = garbage_local_address;
    bool is_acc = true, accumulate = true, read_full = true, garbage_bit = true, garbage = true;
    std::uint32_t norm = 7, data = 0;
    std::uint32_t sp_row = 0, acc_row = 0;  // the data field's scratchpad / accumulator row bits

    // A non-garbage address of scratchpad or accumulator storage.
    bool scratchpad() const { return !garbage && !is_acc; }
    bool accumulator() const { return !garbage && is_acc; }
    // The row in the addressed memory.
    std::uint32_t row() const { return is_acc ? acc_row : sp_row; }
  };

  LocalAddressSpace(std::uint32_t scratchpad_rows, std::uint32_t accumulator_rows)
      : sp_bits_(ceil_log2(scratchpad_rows)), acc_bits_(ceil_log2(accumulator_rows)),
        data_bits_(sp_bits_ > acc_bits_ ? sp_bits_ : acc_bits_) {
    // LocalAddr.scala asserts maxAddrBits + 6 metadata bits < 32; one more
    // bit is needed for the garbage bit this decoder always has.
    if (data_bits_ + 7 > 32) throw std::invalid_argument("local address geometry exceeds 32-bit LocalAddr");
  }

  Address operator()(std::uint64_t packet) const {
    Address a;
    a.bits = std::uint32_t(packet);
    a.is_acc = (a.bits >> 31) & 1;
    a.accumulate = (a.bits >> 30) & 1;
    a.read_full = (a.bits >> 29) & 1;
    a.norm = (a.bits >> 26) & 7;
    a.garbage_bit = (a.bits >> data_bits_) & 1;
    a.data = a.bits & mask(data_bits_);
    a.garbage = a.is_acc && a.accumulate && a.read_full && a.garbage_bit && a.data == mask(data_bits_);
    a.sp_row = a.data & mask(sp_bits_);
    a.acc_row = a.data & mask(acc_bits_);
    return a;
  }

  unsigned data_bits() const { return data_bits_; }

private:
  static unsigned ceil_log2(std::uint32_t value) {
    unsigned bits = 0;
    while (bits < 32 && (std::uint64_t{1} << bits) < value) ++bits;
    return bits;
  }
  static std::uint32_t mask(unsigned bits) { return bits >= 32 ? ~0u : (1u << bits) - 1; }
  unsigned sp_bits_, acc_bits_, data_bits_;
};

} // namespace gemmini_annotated_spike
#endif
