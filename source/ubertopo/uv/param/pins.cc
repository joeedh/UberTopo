/* Pins and anchors (pins.h). */

#include "ubertopo/uv/param/pins.h"

#include <algorithm>
#include <cmath>

#include "litestl/math/predicates.h"
#include "litestl/math/predicates/expansion.h"

namespace ubertopo::uv {

namespace util = litestl::util;
namespace pd = litestl::math::pred::detail;
using topo::NONE;

namespace {

/* |a - b|^2 as an expansion (increasing magnitude, zeros eliminated) into
 * @p h, which holds 18 doubles; returns its length */
int sq_dist_expansion(const double3 &a, const double3 &b, double *h)
{
  double sq[3][6];
  for (int i = 0; i < 3; i++) {
    double d1, d0;
    pd::Two_Diff(a[i], b[i], d1, d0);
    pd::Two_Square(d1, d0, sq[i][5], sq[i][4], sq[i][3], sq[i][2], sq[i][1], sq[i][0]);
  }
  double t[12];
  const int tl = pd::fast_expansion_sum_zeroelim(6, sq[0], 6, sq[1], t);
  return pd::fast_expansion_sum_zeroelim(tl, t, 6, sq[2], h);
}

struct Cand {
  uint32_t uv;
  double r; /* distance from the box centre */
};

} // namespace

int compare_sq_dist(const double3 &a, const double3 &b, const double3 &c, const double3 &d)
{
  double e[18], f[18], h[36];
  const int el = sq_dist_expansion(a, b, e);
  const int fl = sq_dist_expansion(c, d, f);
  for (int i = 0; i < fl; i++) {
    f[i] = -f[i];
  }
  const int hl = pd::fast_expansion_sum_zeroelim(el, e, fl, f, h);
  if (hl == 0) {
    return 0;
  }
  return h[hl - 1] > 0.0 ? 1 : (h[hl - 1] < 0.0 ? -1 : 0);
}

bool find_anchors(const ChartSet &cs, uint32_t c, uint32_t &a_out, uint32_t &b_out)
{
  const ChartView v = cs.chart(c);
  util::Vector<Cand> cand;
  for (uint32_t l = v.loop_begin; l < v.loop_end; l++) {
    for (const uint32_t u : cs.loop(l)) {
      cand.append(Cand{u, 0.0});
    }
  }
  if (cand.size() < 2) {
    return false;
  }
  /* unique UV vertices, ascending */
  std::sort(cand.data(), cand.data() + cand.size(), [](const Cand &x, const Cand &y) { return x.uv < y.uv; });
  cand.resize(int(std::unique(cand.data(), cand.data() + cand.size(),
                              [](const Cand &x, const Cand &y) { return x.uv == y.uv; }) -
                  cand.data()));
  double3 lo = cs.uv_pos[int(cand[0].uv)], hi = lo;
  for (const Cand &k : cand) {
    const double3 &p = cs.uv_pos[int(k.uv)];
    for (int i = 0; i < 3; i++) {
      lo[i] = std::min(lo[i], p[i]);
      hi[i] = std::max(hi[i], p[i]);
    }
  }
  const double3 mid((lo[0] + hi[0]) * 0.5, (lo[1] + hi[1]) * 0.5, (lo[2] + hi[2]) * 0.5);
  for (Cand &k : cand) {
    const double3 &p = cs.uv_pos[int(k.uv)];
    const double x = p[0] - mid[0], y = p[1] - mid[1], z = p[2] - mid[2];
    k.r = std::sqrt(x * x + y * y + z * z);
  }
  /* farthest from the centre first; ties by UV vertex, so the order is fixed */
  std::sort(cand.data(), cand.data() + cand.size(), [](const Cand &x, const Cand &y) {
    return x.r != y.r ? x.r > y.r : x.uv < y.uv;
  });

  /* The double distance of the best pair so far is a lower bound on the
   * diameter, up to rounding; |p - q| <= r_p + r_q bounds every pair from
   * above, so pairs whose bound is below the best (with a relative margin of
   * 2^-30, far above the rounding of these few operations) can't beat it. */
  constexpr double kMargin = 1.0 + 0x1p-30;
  uint32_t ba = NONE, bb = NONE;
  double best = -1.0;
  auto id_key_less = [&](uint32_t a, uint32_t b, uint32_t c2, uint32_t d) {
    /* (min id, max id), then (min uv, max uv) of pair (a, b) against (c2, d) */
    const ident::PersistentId &ia = cs.uv_id[int(a)], &ib = cs.uv_id[int(b)];
    const ident::PersistentId &ic = cs.uv_id[int(c2)], &id = cs.uv_id[int(d)];
    const ident::PersistentId p0 = std::min(ia, ib), p1 = std::max(ia, ib);
    const ident::PersistentId q0 = std::min(ic, id), q1 = std::max(ic, id);
    if (p0 != q0) {
      return p0 < q0;
    }
    if (p1 != q1) {
      return p1 < q1;
    }
    const uint32_t u0 = std::min(a, b), u1 = std::max(a, b), w0 = std::min(c2, d), w1 = std::max(c2, d);
    return u0 != w0 ? u0 < w0 : u1 < w1;
  };
  const int n = cand.size();
  for (int i = 0; i + 1 < n; i++) {
    if (best >= 0.0 && (cand[i].r + cand[i + 1].r) * kMargin < best) {
      break; /* every later pair is bounded by this one's partner bound */
    }
    for (int j = i + 1; j < n; j++) {
      if (best >= 0.0 && (cand[i].r + cand[j].r) * kMargin < best) {
        break;
      }
      const uint32_t ua = cand[i].uv, ub = cand[j].uv;
      const double3 &p = cs.uv_pos[int(ua)], &q = cs.uv_pos[int(ub)];
      const double x = p[0] - q[0], y = p[1] - q[1], z = p[2] - q[2];
      const double d = std::sqrt(x * x + y * y + z * z);
      if (ba != NONE && d * kMargin < best) {
        continue;
      }
      int cmp = 1;
      if (ba != NONE) {
        cmp = compare_sq_dist(p, q, cs.uv_pos[int(ba)], cs.uv_pos[int(bb)]);
        if (cmp == 0) {
          cmp = id_key_less(ua, ub, ba, bb) ? 1 : -1;
        }
      }
      if (cmp > 0) {
        ba = ua;
        bb = ub;
        best = std::max(best, d);
      }
    }
  }
  if (ba == NONE || compare_sq_dist(cs.uv_pos[int(ba)], cs.uv_pos[int(bb)], cs.uv_pos[int(ba)],
                                    cs.uv_pos[int(ba)]) <= 0)
  {
    return false;
  }
  /* the anchor with the smaller persistent ID first (then the smaller UV vertex) */
  const ident::PersistentId &ia = cs.uv_id[int(ba)], &ib = cs.uv_id[int(bb)];
  if (ib < ia || (ib == ia && bb < ba)) {
    std::swap(ba, bb);
  }
  a_out = ba;
  b_out = bb;
  return true;
}

SimilarityFit fit_similarity(std::span<const double2> from, std::span<const double2> to)
{
  SimilarityFit f;
  const size_t n = std::min(from.size(), to.size());
  if (n == 0) {
    return f;
  }
  double mzx = 0.0, mzy = 0.0, mwx = 0.0, mwy = 0.0;
  for (size_t i = 0; i < n; i++) {
    mzx += from[i][0];
    mzy += from[i][1];
    mwx += to[i][0];
    mwy += to[i][1];
  }
  mzx /= double(n);
  mzy /= double(n);
  mwx /= double(n);
  mwy /= double(n);
  /* sz = sum |z|^2, sw = sum |w|^2, k = sum conj(z) w, r = sum z w */
  double sz = 0.0, sw = 0.0, kx = 0.0, ky = 0.0, rx = 0.0, ry = 0.0;
  for (size_t i = 0; i < n; i++) {
    const double zx = from[i][0] - mzx, zy = from[i][1] - mzy;
    const double wx = to[i][0] - mwx, wy = to[i][1] - mwy;
    sz += zx * zx + zy * zy;
    sw += wx * wx + wy * wy;
    kx += zx * wx + zy * wy;
    ky += zx * wy - zy * wx;
    rx += zx * wx - zy * wy;
    ry += zx * wy + zy * wx;
  }
  const double k2 = kx * kx + ky * ky, r2 = rx * rx + ry * ry;
  if (sz > 0.0) {
    f.keep = std::max(0.0, sw - k2 / sz);
    f.reflect = std::max(0.0, sw - r2 / sz);
  }
  else {
    f.keep = f.reflect = sw;
  }
  /* the residuals differ by (k2 - r2) / sz: compare those directly */
  f.reflect_better = sz > 0.0 && r2 > k2;
  return f;
}

const char *pin_mode_name(PinMode m)
{
  switch (m) {
    case PinMode::Anchors: return "anchors";
    case PinMode::Translate: return "translate";
    case PinMode::Pinned: return "pinned";
  }
  return "?";
}

namespace {

/* pins at one point: keep the one whose source vertex has the smallest
 * persistent ID, then the smallest UV vertex */
bool keep_before(const ChartSet &cs, uint32_t a, uint32_t b)
{
  const ident::PersistentId &ia = cs.uv_id[int(a)], &ib = cs.uv_id[int(b)];
  return ia != ib ? ia < ib : a < b;
}

bool same_point(const double2 &a, const double2 &b)
{
  return a[0] == b[0] && a[1] == b[1];
}

/* sorts @p pins by target (bitwise order of the doubles' values), keeps the
 * first of each point by keep_before, and moves the rest to @p dropped */
void dedupe(const ChartSet &cs, util::Vector<uint32_t> &pins, util::Vector<uint32_t> &dropped)
{
  std::sort(pins.data(), pins.data() + pins.size(), [&](uint32_t a, uint32_t b) {
    const double2 &ta = cs.uv_pin_target[int(a)], &tb = cs.uv_pin_target[int(b)];
    if (ta[0] != tb[0]) {
      return ta[0] < tb[0];
    }
    if (ta[1] != tb[1]) {
      return ta[1] < tb[1];
    }
    /* a hard pin is kept before a soft one at the same point */
    const bool ha = cs.uv_pin[int(a)] == PinTarget::Kind::Hard, hb = cs.uv_pin[int(b)] == PinTarget::Kind::Hard;
    if (ha != hb) {
      return ha;
    }
    return keep_before(cs, a, b);
  });
  util::Vector<uint32_t> kept;
  for (int i = 0; i < pins.size(); i++) {
    if (kept.size() && same_point(cs.uv_pin_target[int(kept.last())], cs.uv_pin_target[int(pins[i])])) {
      dropped.append(pins[i]);
    }
    else {
      kept.append(pins[i]);
    }
  }
  pins = std::move(kept);
}

} // namespace

void plan_pins(const ChartSet &cs, uint32_t c, PinPlan &out)
{
  out = PinPlan();
  const ChartView v = cs.chart(c);
  util::Vector<uint32_t> hard, soft;
  for (uint32_t u = v.uv_begin; u < v.uv_end; u++) {
    const PinTarget::Kind k = cs.uv_pin[int(u)];
    const double2 &t = cs.uv_pin_target[int(u)];
    if (!std::isfinite(t[0]) || !std::isfinite(t[1])) {
      continue; /* resolve_pin never makes one; ignored if it did */
    }
    if (k == PinTarget::Kind::Hard) {
      hard.append(u);
    }
    else if (k == PinTarget::Kind::Soft) {
      soft.append(u);
    }
  }
  dedupe(cs, hard, out.dropped);
  if (hard.size() >= 2) {
    out.mode = PinMode::Pinned;
    out.unused = std::move(soft);
    if (hard.size() >= 3) {
      /* not collinear: some target off the line through the first two */
      const double2 &t0 = cs.uv_pin_target[int(hard[0])], &t1 = cs.uv_pin_target[int(hard[1])];
      for (int i = 2; i < hard.size() && !out.reflect_test; i++) {
        out.reflect_test = litestl::math::pred::orient2d(t0, t1, cs.uv_pin_target[int(hard[i])]) != 0;
      }
    }
  }
  else {
    /* soft pins count: drop those at a kept pin's point */
    util::Vector<uint32_t> all = hard;
    for (const uint32_t s : soft) {
      all.append(s);
    }
    dedupe(cs, all, out.dropped);
    hard.clear();
    if (all.size() >= 2) {
      out.mode = PinMode::Pinned;
      for (const uint32_t u : all) {
        (cs.uv_pin[int(u)] == PinTarget::Kind::Hard ? hard : out.soft).append(u);
      }
    }
    else if (all.size() == 1) {
      out.mode = PinMode::Translate;
      out.one = all[0];
    }
  }
  out.hard = std::move(hard);
  std::sort(out.hard.data(), out.hard.data() + out.hard.size());
  std::sort(out.soft.data(), out.soft.data() + out.soft.size());
  std::sort(out.dropped.data(), out.dropped.data() + out.dropped.size());
  std::sort(out.unused.data(), out.unused.data() + out.unused.size());
}

} // namespace ubertopo::uv
