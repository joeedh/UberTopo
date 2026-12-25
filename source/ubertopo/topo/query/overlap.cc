/* overlap() (overlap.h; plan 2026-12-24-overlap). */

#include "ubertopo/topo/query/overlap.h"

#include "ubertopo/geom/segment_tri.h"
#include "ubertopo/topo/query/overlap_grow.h"
#include "ubertopo/topo/query/overlap_section.h"

namespace ubertopo::topo {

using litestl::math::double3;

int PlacedSolid::winding(const double3 &p, bool *boundary) const
{
  const double x[3] = {p[0], p[1], p[2]};
  for (int i = 0; i < 3; i++) {
    if (!(x[i] >= bounds.lo[i] && x[i] <= bounds.hi[i])) {
      return 0;
    }
  }
  const double3 lo(bounds.lo[0], bounds.lo[1], bounds.lo[2]), hi(bounds.hi[0], bounds.hi[1], bounds.hi[2]);
  double3 q;
  if (!geom::exit_point<double>(p, lo, hi, q)) {
    return 0;
  }
  const double y[3] = {q[0], q[1], q[2]};
  const auto order = tree.order();
  int w = 0;
  bool on = false;
  tree.for_each_leaf(spatial::SegmentTest(x, y), [&](uint32_t first, uint32_t count) {
    for (uint32_t i = first; i < first + count; i++) {
      const Tri &t = tris[int(order[i])];
      const geom::SegTri s = geom::segment_tri<double>(p, q, t.p[0], t.p[1], t.p[2]);
      on = on || s.kind == geom::SegTriKind::Boundary;
      w += s.sign;
    }
  });
  if (on && boundary) {
    *boundary = true;
  }
  return on ? 0 : w;
}

namespace {

/** Sets of numbers 0 .. n - 1 that are joined two at a time. */
struct Joined {
  litestl::util::Vector<uint32_t> up;

  explicit Joined(uint32_t n)
  {
    up.resize(n);
    for (uint32_t i = 0; i < n; i++) {
      up[i] = i;
    }
  }
  uint32_t of(uint32_t i)
  {
    while (up[i] != i) {
      up[i] = up[up[i]];
      i = up[i];
    }
    return i;
  }
  void join(uint32_t a, uint32_t b)
  {
    up[of(a)] = of(b);
  }
};

} // namespace

void PlacedSolid::join()
{
  const uint32_t n = uint32_t(tris.size());
  litestl::util::Vector<uint32_t> order_;
  order_.resize(3 * n);
  for (uint32_t i = 0; i < 3 * n; i++) {
    order_[i] = i;
  }
  const auto at = [&](uint32_t i) -> const double3 & { return tris[int(i / 3)].p[i % 3]; };
  const auto before = [&](uint32_t a, uint32_t b) {
    const double3 &p = at(a), &q = at(b);
    return p[0] != q[0] ? p[0] < q[0] : p[1] != q[1] ? p[1] < q[1] : p[2] < q[2];
  };
  std::sort(order_.begin(), order_.end(), before);
  corners = 0;
  for (uint32_t i = 0; i < 3 * n; i++) {
    corners += i > 0 && before(order_[i - 1], order_[i]);
    tris[int(order_[i] / 3)].corner[order_[i] % 3] = corners;
  }
  corners += n > 0;
  Joined j(corners);
  for (const Tri &t : tris) {
    j.join(t.corner[0], t.corner[1]);
    j.join(t.corner[0], t.corner[2]);
  }
  litestl::util::Vector<uint32_t> number;
  number.resize(corners);
  std::fill(number.begin(), number.end(), ident::NONE);
  patches = 0;
  for (Tri &t : tris) {
    uint32_t &x = number[j.of(t.corner[0])];
    if (x == ident::NONE) {
      x = patches++;
    }
    t.patch = x;
  }
}

namespace overlap_detail {
namespace {

spatial::Box grown(const spatial::Box &b, double by)
{
  spatial::Box g = b;
  for (int i = 0; i < 3; i++) {
    g.lo[i] -= by;
    g.hi[i] += by;
  }
  return g;
}

/** The triangles of @p s whose boxes meet @p b. */
void meeting(const PlacedSolid &s, const spatial::Box &b, litestl::util::Vector<uint32_t> &out)
{
  out.clear();
  const auto order = s.tree.order();
  s.tree.for_each_leaf(b, [&](uint32_t first, uint32_t count) {
    for (uint32_t i = first; i < first + count; i++) {
      if (s.tris[int(order[i])].box().overlaps(b)) {
        out.append(order[i]);
      }
    }
  });
}

/** A candidate under the middle of a clear triangle. */
void add_clear(const PlacedSolid::Tri &t, double delta, litestl::util::Vector<Candidate> &out)
{
  double3 n;
  if (!unit_normal(t, n)) {
    return;
  }
  Candidate c;
  c.at = (t.p[0] + t.p[1] + t.p[2]) * (1.0 / 3) - n * delta;
  double shortest = INFINITY;
  for (int i = 0; i < 3; i++) {
    shortest = std::min(shortest, length(t.p[(i + 1) % 3] - t.p[i]));
  }
  c.size = shortest;
  out.append(c);
}

/** Candidates under the surface of @p s that lie in @p o. @p mine: the triangles of s that o's box meets.
 * @p other: whether any triangle of o meets s's box. */
void candidates(const PlacedSolid &s, const PlacedSolid &o, const litestl::util::Vector<uint32_t> &mine, bool other,
                double delta, Section &section, litestl::util::Vector<Candidate> &out)
{
  if (!other) {
    /* no surface of o is near: each patch of s is all inside it or all outside */
    litestl::util::Vector<uint8_t> in;
    in.resize(s.patches);
    std::fill(in.begin(), in.end(), uint8_t(0));
    for (const uint32_t i : mine) {
      const PlacedSolid::Tri &t = s.tris[int(i)];
      if (in[t.patch] == 0) {
        in[t.patch] = o.winding(t.p[0]) > 0 ? 2 : 1;
      }
      if (in[t.patch] == 2) {
        add_clear(t, delta, out);
      }
    }
    return;
  }
  litestl::util::Vector<uint32_t> clear, near;
  Joined joined(s.corners);
  for (const uint32_t i : mine) {
    if (section.gave_up()) {
      break;
    }
    const PlacedSolid::Tri &t = s.tris[int(i)];
    meeting(o, grown(t.box(), delta), near);
    if (near.isEmpty()) {
      clear.append(i);
      joined.join(t.corner[0], t.corner[1]);
      joined.join(t.corner[0], t.corner[2]);
    }
    else {
      section.run(t, o, std::span<const uint32_t>(near.data(), near.size()), delta, out);
    }
  }
  if (clear.isEmpty()) {
    return;
  }
  litestl::util::Vector<uint8_t> in;
  in.resize(s.corners);
  std::fill(in.begin(), in.end(), uint8_t(0));
  for (const uint32_t i : clear) {
    const PlacedSolid::Tri &t = s.tris[int(i)];
    uint8_t &x = in[joined.of(t.corner[0])];
    if (x == 0) {
      x = o.winding(t.p[0]) > 0 ? 2 : 1;
    }
    if (x == 2) {
      add_clear(t, delta, out);
    }
  }
}

/** Grows balls and keeps the largest, and the last few to skip starts inside them. */
class Search {
public:
  Search(const PlacedSolid &a, const PlacedSolid &b, uint64_t work, Overlap &out)
      : grower_(a, b), before_(work), out_(out)
  {
  }
  /** From @p at, unless it lies in a ball that is known. Stops at a radius over @p enough, and gives up a ball that
   * isn't getting to @p need. */
  void from(const double3 &at, double enough = INFINITY, double need = 0)
  {
    for (int i = 0; i < std::min(known_, kKnown); i++) {
      if (length(at - balls_[i].centre) < balls_[i].radius) {
        return;
      }
    }
    out_.grown++;
    const Ball b = grower_.grow(at, enough, need);
    if (b.radius > 0) {
      balls_[known_++ % kKnown] = b;
    }
    /* wide enough as computed, but rounding, as with very long triangles, leaves it open */
    doubt_ = doubt_ || (2 * b.reach > out_.tolerance * 1.001 && !(2 * b.radius > out_.tolerance));
    if (2 * b.radius > out_.diameter) {
      out_.diameter = 2 * b.radius;
      out_.centre = b.centre;
    }
  }

  uint64_t work() const
  {
    return before_ + grower_.work();
  }
  /** A ball looked wide enough, but that couldn't be certified. */
  bool doubt() const
  {
    return doubt_;
  }

private:
  static constexpr int kKnown = 64;
  Grower grower_;
  uint64_t before_; /* the sections' work */
  bool doubt_ = false;
  Overlap &out_;
  Ball balls_[kKnown];
  int known_ = 0; /* ever kept */
};

} // namespace
} // namespace overlap_detail

double overlap_slack(const PlacedSolid &a, const PlacedSolid &b)
{
  return 64 * std::max(a.eps, b.eps);
}

Overlap overlap(const PlacedSolid &a, const PlacedSolid &b, const OverlapOptions &opt)
{
  namespace d = overlap_detail;
  Overlap out;
  out.tolerance = std::max(opt.tolerance, overlap_slack(a, b));
  const double tol = out.tolerance;
  if (a.tris.isEmpty() || b.tris.isEmpty()) {
    return out;
  }
  for (int i = 0; i < 3; i++) {
    if (!(std::min(a.bounds.hi[i], b.bounds.hi[i]) - std::max(a.bounds.lo[i], b.bounds.lo[i]) > tol)) {
      return out;
    }
  }
  const double delta = tol / 4;
  litestl::util::Vector<uint32_t> of_a, of_b;
  d::meeting(a, d::grown(b.bounds, delta), of_a);
  d::meeting(b, d::grown(a.bounds, delta), of_b);
  litestl::util::Vector<d::Candidate> cs;
  d::Section section(opt.max_work);
  d::candidates(a, b, of_a, !of_b.isEmpty(), delta, section, cs);
  d::candidates(b, a, of_b, !of_a.isEmpty(), delta, section, cs);
  std::sort(cs.begin(), cs.end(), [](const d::Candidate &x, const d::Candidate &y) { return x.size > y.size; });
  out.candidates = uint32_t(cs.size());

  d::Search search(a, b, section.work(), out);
  const double enough = opt.measure ? INFINITY : tol / 2;
  size_t i = 0;
  for (; i < size_t(cs.size()) && !(out.diameter > tol); i++) {
    if (out.grown >= opt.max_grown || search.work() - section.work() > opt.max_work) {
      out.status = OverlapStatus::Undecided;
      out.work = search.work();
      return out;
    }
    search.from(cs[i].at, enough, tol / 2);
  }
  out.work = search.work();
  if (!(out.diameter > tol)) {
    out.status = section.gave_up() || search.doubt() ? OverlapStatus::Undecided : OverlapStatus::NotFound;
    return out;
  }
  out.status = OverlapStatus::Overlapping;
  /* a thicker place: over the whole list, as the widest candidates can all be in one thin part */
  const size_t left = size_t(cs.size()) - i, most = std::min(left, size_t(opt.measure));
  const uint64_t stop = search.work() + opt.measure_work;
  for (size_t j = 0; j < most && search.work() < stop; j++) {
    search.from(cs[i + j * left / most].at);
  }
  out.work = search.work();
  return out;
}

} // namespace ubertopo::topo
