/* spatial/near_pairs.h (plan 2026-12-22-clearance-overlap-thickness, stage 0).
 *
 * Two sets of random boxes, one under a BoxTree, the other under a BoxTree or
 * cut into Treelets (blocks of count 0 are boxes). Against brute force over
 * every pair of input boxes:
 *  - with a fixed cutoff, every pair within it is in a visited leaf pair;
 *  - visited bounds don't decrease, and each is at most the distance of
 *    every box pair the two leaves hold;
 *  - with fn lowering the cutoff to the nearest pair so far, the least
 *    distance found is the brute-force minimum, and unvisited is at least it;
 *  - a power-of-two scale gives the same pairs, scaled;
 *  - stopping in fn reports stopped and a bound for what was left. */

#include <cmath>
#include <cstdio>
#include <vector>

#include "support/splitmix64.h"
#include "ubertopo/spatial/block.h"
#include "ubertopo/spatial/near_pairs.h"
#include "ut_test.h"

using namespace ubertopo;
using namespace ubertopo::spatial;
using litestl::test::SplitMix64;

namespace {

using B = Block<double>;

double unit(SplitMix64 &r)
{
  return double(r.next() >> 11) * 0x1p-53;
}

std::vector<Box> random_boxes(SplitMix64 &r, int n, double off)
{
  std::vector<Box> out;
  for (int i = 0; i < n; i++) {
    Box b;
    double lo[3], hi[3];
    for (int k = 0; k < 3; k++) {
      lo[k] = off + 100 * unit(r);
      hi[k] = lo[k] + 3 * unit(r);
    }
    b.add(lo);
    b.add(hi);
    out.push_back(b);
  }
  return out;
}

double exact_dist(const Box &a, const Box &b)
{
  double s = 0;
  for (int i = 0; i < 3; i++) {
    const double g = std::max({0.0, b.lo[i] - a.hi[i], a.lo[i] - b.hi[i]});
    s += g * g;
  }
  return std::sqrt(s);
}

/* the input boxes a leaf holds */
std::vector<uint32_t> held(const BoxTree &t, const NearItem &leaf)
{
  std::vector<uint32_t> out;
  for (uint32_t p = leaf.ref; p < leaf.ref + leaf.count; p++) {
    out.push_back(t.order()[p]);
  }
  return out;
}
std::vector<uint32_t> held(const TreeletSource<B> &s, const NearItem &leaf)
{
  std::vector<uint32_t> out;
  const B *b = s.blocks(leaf);
  for (uint32_t i = 0; i < leaf.count; i++) {
    out.push_back(b[i].face);
  }
  return out;
}

template <typename SB, typename HeldB>
void run_case(const std::vector<Box> &ba, const BoxTree &ta, const std::vector<Box> &bb, const SB &sb, HeldB &&hb,
              double cutoff)
{
  BoxTreeSource sa{&ta, 1};
  /* a fixed cutoff */
  std::vector<std::vector<uint8_t>> seen(ba.size(), std::vector<uint8_t>(bb.size(), 0));
  double last = 0;
  bool ordered = true, bounded = true;
  near_pairs(
      sa, sb, [&] { return cutoff; },
      [&](const NearItem &la, const NearItem &lb, double lower) {
        ordered = ordered && lower >= last;
        last = lower;
        for (uint32_t i : held(ta, la)) {
          for (uint32_t j : hb(lb)) {
            seen[i][j] = 1;
            bounded = bounded && lower <= exact_dist(ba[i], bb[j]);
          }
        }
        return true;
      });
  UT_CHECK(ordered);
  UT_CHECK(bounded);
  int missed = 0;
  double best = INFINITY;
  for (size_t i = 0; i < ba.size(); i++) {
    for (size_t j = 0; j < bb.size(); j++) {
      const double d = exact_dist(ba[i], bb[j]);
      best = std::min(best, d);
      missed += d <= cutoff && !seen[i][j];
    }
  }
  UT_CHECK(missed == 0);
  /* a cutoff lowered by fn */
  double c = INFINITY, found = INFINITY;
  const NearPairs np = near_pairs(
      sa, sb, [&] { return c; },
      [&](const NearItem &la, const NearItem &lb, double) {
        for (uint32_t i : held(ta, la)) {
          for (uint32_t j : hb(lb)) {
            found = std::min(found, exact_dist(ba[i], bb[j]));
          }
        }
        c = found;
        return true;
      });
  UT_CHECK(found == best);
  UT_CHECK(!np.stopped);
  UT_CHECK(np.unvisited >= best * (1 - 1e-14) || np.unvisited == INFINITY);
  /* stopping at once */
  const NearPairs st = near_pairs(sa, sb, [] { return INFINITY; }, [&](const NearItem &, const NearItem &, double) {
    return false;
  });
  UT_CHECK(st.stopped && st.leaf_pairs == 1);
  UT_CHECK(st.unvisited <= 1e300);
}

} // namespace

int main()
{
  SplitMix64 r(0xbe57);
  for (int round = 0; round < 6; round++) {
    const std::vector<Box> ba = random_boxes(r, 300, 0), bb = random_boxes(r, 400, round * 20.0);
    BoxTree ta, tb;
    ta.build(std::span<const Box>(ba.data(), ba.size()));
    tb.build(std::span<const Box>(bb.data(), bb.size()));
    const double cutoff = 2 + round;
    run_case(ba, ta, bb, BoxTreeSource{&tb, 1}, [&](const NearItem &l) { return held(tb, l); }, cutoff);
    /* treelets over blocks that are boxes */
    std::vector<B> blocks(bb.size());
    for (size_t i = 0; i < bb.size(); i++) {
      B &b = blocks[i];
      b = B();
      b.count = 0;
      b.face = uint32_t(i);
      b.x[0] = bb[i].lo[0], b.y[0] = bb[i].lo[1], b.z[0] = bb[i].lo[2];
      b.x[1] = bb[i].hi[0], b.y[1] = bb[i].hi[1], b.z[1] = bb[i].hi[2];
    }
    Treelets<B> tl;
    tl.build(tb, std::span<const B>(blocks.data(), blocks.size()), 16);
    TreeletSource<B> ts{&tl, 1};
    run_case(ba, ta, bb, ts, [&](const NearItem &l) { return held(ts, l); }, cutoff);
    /* scaled by 2^-3: the same leaves, distances scaled */
    std::vector<Box> bs = bb;
    for (Box &b : bs) {
      for (int k = 0; k < 3; k++) {
        b.lo[k] *= 0.125;
        b.hi[k] *= 0.125;
      }
    }
    std::vector<Box> as = ba;
    for (Box &b : as) {
      for (int k = 0; k < 3; k++) {
        b.lo[k] *= 0.125;
        b.hi[k] *= 0.125;
      }
    }
    BoxTree tas;
    tas.build(std::span<const Box>(as.data(), as.size()));
    TreeletSource<B> ts8{&tl, 0.125};
    run_case(as, tas, bs, ts8, [&](const NearItem &l) { return held(ts8, l); }, cutoff * 0.125);
  }
  return ut_test_end();
}
