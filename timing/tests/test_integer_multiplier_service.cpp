#include "integer_multiplier_timing.hpp"
#include <boost/multiprecision/cpp_int.hpp>
#include <cassert>
#include <iostream>
#include <random>
#include <vector>
using namespace spike_timing;
using Big = boost::multiprecision::cpp_int;
// Literal register/edge interpreter of the selected Multiplier.scala s_mul
// state (w=mulw=64, mulUnroll=8, mulEarlyOut, fastMulW). It computes the
// architectural product as well, independently checking the early-out law.
static Big mask(unsigned w) { return (Big(1) << w) - 1; }
static Big field(const Big &x, unsigned hi, unsigned lo) { return (x >> lo) & mask(hi - lo + 1); }
static bool bit(const Big &x, unsigned i) { return bool((x >> i) & 1); }
static Big as_signed(const Big &x, unsigned w) { return bit(x, w - 1) ? x - (Big(1) << w) : x; }
static Big wrap(Big x, unsigned w) { x %= Big(1) << w; if (x < 0) x += Big(1) << w; return x; }
struct Rtl { unsigned cycles; std::uint64_t data; };
// x_signed resolves the decode table's X for MUL/MULW (both resolutions must agree).
static Rtl rtl(std::uint64_t bits, std::uint64_t lhs, std::uint64_t rhs, bool x_signed) {
  const bool half = (bits & 127) == 0x3b;
  const unsigned fn = (bits >> 12) & 7;
  const bool hi = fn != 0, ls = fn == 1 || fn == 2 || (fn == 0 && x_signed), rs = fn == 1 || (fn == 0 && x_signed);
  auto sext = [&](std::uint64_t x, bool sign_on, bool &sign) {
    sign = sign_on && (half ? bool((x >> 31) & 1) : bool(x >> 63));
    const std::uint64_t upper = half ? (sign ? 0xffffffffull : 0) : x >> 32;
    return Big((upper << 32) | std::uint32_t(x));
  };
  bool lsign, rsign;
  const Big lin = sext(lhs, ls, lsign), rin = sext(rhs, rs, rsign);
  unsigned count = half ? 4 : 0, cycles = 0;
  const bool neg = hi ? lsign : lsign != rsign;
  const Big divisor = (Big(rsign) << 64) | rin;
  Big rem = lin;
  bool res_hi = false;
  for (;;) {
    assert(++cycles <= 8);
    const Big mul_reg = (field(rem, 129, 65) << 64) | field(rem, 63, 0);
    const bool mplier_sign = bit(rem, 64);
    const Big mplier = field(mul_reg, 63, 0);
    const Big accum = as_signed(field(mul_reg, 128, 64), 65), mpcand = as_signed(divisor, 65);
    const Big digit = as_signed((Big(mplier_sign) << 8) | field(mplier, 7, 0), 9);
    const Big prod = wrap(digit * mpcand + accum, 74);
    const Big next = (prod << 56) | field(mplier, 63, 8);
    const bool next_sign = count == 6 && neg;
    const unsigned shift = (count * 8) & 63;
    const Big emask = mask(64) ^ mask(64 - shift);
    const bool eout = count != 7 && count != 0 && !hi && (mplier & (mask(64) ^ emask)) == 0;
    const Big eres = mul_reg >> ((64 - count * 8) & 63);
    const Big next1 = (field(next, 128, 64) << 64) | field(eout ? eres : next, 63, 0);
    rem = ((next1 >> 64) << 65) | (Big(next_sign) << 64) | field(next1, 63, 0);
    const bool last = count == 7;
    ++count;
    if (eout || last) { res_hi = hi; break; }
  }
  const Big result = res_hi ? field(rem, 128, 65) : field(rem, 63, 0);
  const Big lo = half ? field(result, 63, 32) : field(result, 31, 0);
  const Big up = half ? (bit(lo, 31) ? Big(0xffffffffull) : Big(0)) : field(result, 63, 32);
  return {cycles, static_cast<std::uint64_t>((up << 32) | lo)};
}
static std::uint64_t expected(std::uint64_t bits, std::uint64_t a, std::uint64_t b) {
  const bool half = (bits & 127) == 0x3b;
  const unsigned fn = (bits >> 12) & 7;
  if (half) return std::uint64_t(std::int64_t(std::int32_t(std::uint32_t(a) * std::uint32_t(b))));
  const Big sa = as_signed(Big(a), 64), sb = as_signed(Big(b), 64);
  const Big product = fn == 0 ? Big(a) * Big(b) : fn == 1 ? sa * sb : fn == 2 ? sa * Big(b) : Big(a) * Big(b);
  return static_cast<std::uint64_t>(fn == 0 ? wrap(product, 64) : wrap(product >> 64, 64));
}
int main() {
  std::mt19937_64 random(29);
  std::vector<std::uint64_t> edges{0, 1, 2, 0x7f, 0x80, 0xff, 0x100, 0xffff, 0x10000, 0xffffff, 0x1000000,
      0x7fffffff, 0x80000000, 0xffffffff, 0x100000000ull, 0xffffffffffull, 0x1000000000000ull,
      0xffffffffffffull, 0x7fffffffffffffffull, 0x8000000000000000ull, ~0ull, ~0ull - 0x7f};
  unsigned cases = 0;
  for (unsigned op : {0x33u, 0x3bu}) for (unsigned fn : {0u, 1u, 2u, 3u}) {
    if (op == 0x3b && fn) continue;  // only MULW in the word opcode
    const auto bits = (1u << 25) | (fn << 12) | op;
    std::vector<std::pair<std::uint64_t, std::uint64_t>> operands;
    for (auto a : edges) for (auto b : edges) operands.emplace_back(a, b);
    for (unsigned i = 0; i < 2048; ++i) {
      const auto a = random() >> (random() % 64), b = random();
      operands.emplace_back(a, b);
      operands.emplace_back(std::uint64_t(std::int64_t(std::int8_t(a))), std::uint64_t(std::int64_t(std::int8_t(b))));
    }
    for (auto [a, b] : operands) {
      const auto one = rtl(bits, a, b, false), other = rtl(bits, a, b, true);
      if (one.data != expected(bits, a, b) || other.data != one.data || other.cycles != one.cycles) {
        std::cerr << std::hex << bits << ' ' << a << ' ' << b << " got=" << one.data << '/' << other.data
                  << " expected=" << expected(bits, a, b) << std::dec << " cycles=" << one.cycles << '/' << other.cycles << '\n';
        return 1;
      }
      const auto service = integer_multiplier_service(bits, a, b, 2);
      if (service.states != one.cycles || service.latency != one.cycles + 2 || service.occupancy != service.latency) {
        std::cerr << std::hex << bits << ' ' << a << ' ' << b << std::dec << " rtl=" << one.cycles
                  << " service=" << service.states << '\n';
        return 1;
      }
      ++cases;
    }
  }
  const auto mul = (1u << 25) | 0x33u, mulw = (1u << 25) | 0x3bu, mulhu = (1u << 25) | (3u << 12) | 0x33u;
  assert(integer_multiplier_states(mul, 0) == 2 && integer_multiplier_states(mul, 0xff) == 2);
  assert(integer_multiplier_states(mul, 0x100) == 3 && integer_multiplier_states(mul, ~0ull) == 8);
  assert(integer_multiplier_states(mulw, 0) == 1 && integer_multiplier_states(mulw, 0xff) == 2);
  assert(integer_multiplier_states(mulw, ~0ull) == 4 && integer_multiplier_states(mulw, 0xffff00000000ull) == 1);
  assert(integer_multiplier_states(mulhu, 1) == 8);
  std::cout << cases << " multiply operand cases match the selected RTL register interpreter and architectural results\n";
}
