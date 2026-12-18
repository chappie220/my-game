#include "engine/economy/piecework.hpp"
#include "engine/core/wide_integer.hpp"
#include <limits>
#include <stdexcept>
namespace omg::economy {
Cents piecework(Quote q, unsigned quality) {
  using Wide = Int128;
  constexpr Wide scale = 1'000'000'000'000;
  if (!quality || !q.difficulty || !q.skill)
    return 0;
  Wide n = q.base;
  for (unsigned factor : {quality, q.skill, q.difficulty}) {
#if defined(__SIZEOF_INT128__)
    if (__builtin_mul_overflow(n, Wide(factor), &n))
      throw std::overflow_error("piecework product");
#else
    // Factors are strictly positive, so division preserves both bounds.
    if (n < std::numeric_limits<Wide>::min() / factor ||
        n > std::numeric_limits<Wide>::max() / factor)
      throw std::overflow_error("piecework product");
    n *= factor;
#endif
  }
  Wide rounded =
      n / scale + (n % scale >= scale / 2) - (n % scale <= -scale / 2);
  if (rounded > std::numeric_limits<Cents>::max() ||
      rounded < std::numeric_limits<Cents>::min())
    throw std::overflow_error("piecework cents");
  return Cents(rounded);
}
const Receipt &Ledger::post(Key key, Cents value) {
  if (!key.player || !key.task || !key.unit || value < 0)
    throw std::invalid_argument("invalid settlement");
  auto old = payments_.find(key);
  if (old != payments_.end()) {
    if (old->second.credit != value)
      throw std::logic_error("conflicting receipt");
    return old->second;
  }
  if (player_ > std::numeric_limits<Cents>::max() - value)
    throw std::overflow_error("wallet overflow");
  const Cents next = player_ + value;
  // Allocation is the last potentially throwing operation.
  auto it = payments_.emplace(key, Receipt{value, -value}).first;
  player_ = next;
  employer_ = -next;
  return it->second;
}
const Receipt &Ledger::reverse(Key key) {
  auto &r = payments_.at(key);
  if (!r.reversed) {
    player_ -= r.credit;
    employer_ -= r.debit;
    r.reversed = true;
  }
  return r;
}
} // namespace omg::economy
