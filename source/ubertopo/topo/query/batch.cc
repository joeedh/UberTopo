/* Batches of queries (plan 2026-11-24-bvh W9, §4.11).
 *
 * A batch runs its queries in the Morton order of their first points, so the
 * queries a band runs one after another start near each other and meet the
 * same nodes and blocks while those are still in the cache. Each writes its
 * own output slot, so the order and the band count change nothing but time. */

#include "ubertopo/topo/query/face_query.h"

namespace ubertopo::topo {

namespace {

/* the low 21 bits of x, spread to every third bit */
uint64_t spread3(uint64_t x)
{
  x &= 0x1fffff;
  x = (x | x << 32) & 0x1f00000000ffffull;
  x = (x | x << 16) & 0x1f0000ff0000ffull;
  x = (x | x << 8) & 0x100f00f00f00f00full;
  x = (x | x << 4) & 0x10c30c30c30c30c3ull;
  x = (x | x << 2) & 0x1249249249249249ull;
  return x;
}

} // namespace

template <geom::CoordType C> void FaceQuery<C>::batch_order(std::span<const Point> p, litestl::util::Vector<uint32_t> &order) const
{
  using T = geom::CoordTraits<C>;
  const size_t n = p.size();
  litestl::util::Vector<std::pair<uint64_t, uint32_t>> keyed;
  keyed.resize(n);
  double lo[3] = {0, 0, 0}, scale[3] = {0, 0, 0};
  if (!bvh_.tree().empty()) {
    const Point a = bvh_.lo(), b = bvh_.hi();
    for (int i = 0; i < 3; i++) {
      lo[i] = T::to_double(a[i]);
      const double ext = T::to_double(b[i]) - lo[i];
      scale[i] = ext > 0 ? double((1 << 21) - 1) / ext : 0;
    }
  }
  litestl::task::parallel_for_chunks(litestl::util::IndexRange(0, int(n)), 4096, [&](int, litestl::util::IndexRange r) {
    for (const int k : r) {
      uint64_t code = 0;
      for (int i = 0; i < 3; i++) {
        const double x = (T::to_double(p[size_t(k)][i]) - lo[i]) * scale[i];
        /* outside the box, and NaN, to its faces */
        const uint64_t c = x >= double((1 << 21) - 1) ? (1 << 21) - 1 : x > 0 ? uint64_t(x) : 0;
        code |= spread3(c) << i;
      }
      keyed[k] = {code, uint32_t(k)};
    }
  });
  std::sort(keyed.begin(), keyed.end());
  order.resize(n);
  for (size_t k = 0; k < n; k++) {
    order[int(k)] = keyed[int(k)].second;
  }
}

template <geom::CoordType C> void FaceQuery<C>::locate(std::span<const Point> p, std::span<Located> out) const
{
  assert(out.size() == p.size());
  run_batch(p, [&](uint32_t i) { out[i] = locate(p[i]); });
}

template void FaceQuery<double>::batch_order(std::span<const geom::Point<double>>, litestl::util::Vector<uint32_t> &) const;
template void FaceQuery<float>::batch_order(std::span<const geom::Point<float>>, litestl::util::Vector<uint32_t> &) const;
template void FaceQuery<geom::Lattice>::batch_order(std::span<const geom::Point<geom::Lattice>>,
                                                    litestl::util::Vector<uint32_t> &) const;
template void FaceQuery<double>::locate(std::span<const geom::Point<double>>, std::span<Located>) const;
template void FaceQuery<float>::locate(std::span<const geom::Point<float>>, std::span<Located>) const;
template void FaceQuery<geom::Lattice>::locate(std::span<const geom::Point<geom::Lattice>>, std::span<Located>) const;

} // namespace ubertopo::topo
