/* Boundary self-intersection and overlap between charts (plan
 * 2026-12-02-uv-generation §5.2, W3). See overlap.h. */

#include "ubertopo/uv/metrics/overlap.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "litestl/math/predicates.h"
#include "litestl/util/sort.h"
#include "litestl/util/task.h"
#include "ubertopo/uv/layout.h"

namespace ubertopo::uv {

namespace util = litestl::util;
namespace task = litestl::task;
namespace pred = litestl::math::pred;
using litestl::math::float2;

namespace {

template <typename V> bool same_vec(const V &a, const V &b)
{
  return a.size() == b.size() && (a.size() == 0 || memcmp(a.data(), b.data(), a.size() * sizeof(*a.data())) == 0);
}

/* cells per chunk of the parallel pair test: fixed, so the staging doesn't
 * depend on the thread count */
constexpr int kCellChunk = 64;

struct Seg {
  uint32_t ua = 0, ub = 0; /* UV vertices */
  uint32_t chart = 0;
  uint32_t id = 0; /* index into loop_uv */
  double x0 = 0, y0 = 0, x1 = 0, y1 = 0; /* box */
};

/* p on the segment a-b, given that the three are collinear */
bool within(const float2 &a, const float2 &b, const float2 &p)
{
  return (std::min)(a[0], b[0]) <= p[0] && p[0] <= (std::max)(a[0], b[0]) && (std::min)(a[1], b[1]) <= p[1] &&
         p[1] <= (std::max)(a[1], b[1]);
}

/* a and b, collinear with v, lie on the same side of v */
bool same_side(const float2 &v, const float2 &a, const float2 &b)
{
  for (int k = 0; k < 2; k++) {
    if (a[k] != v[k]) {
      return (a[k] > v[k]) == (b[k] > v[k]) && b[k] != v[k];
    }
  }
  return false; /* a is v: no direction */
}

uint32_t classify(const Seg &s, const Seg &t, std::span<const float2> uv)
{
  const float2 &pa = uv[s.ua], &pb = uv[s.ub], &qa = uv[t.ua], &qb = uv[t.ub];
  /* neighbours: they meet at their shared UV vertex, which is no touch */
  uint32_t shared = topo::NONE, so = 0, to = 0;
  if (s.ua == t.ua || s.ua == t.ub) {
    shared = s.ua;
    so = s.ub;
    to = s.ua == t.ua ? t.ub : t.ua;
  }
  else if (s.ub == t.ua || s.ub == t.ub) {
    shared = s.ub;
    so = s.ua;
    to = s.ub == t.ua ? t.ub : t.ua;
  }
  if (shared != topo::NONE) {
    const float2 &v = uv[shared], &a = uv[so], &b = uv[to];
    if (so != to && pred::orient2d(v, a, b) == 0 && same_side(v, a, b)) {
      return overlap_kind::Touch; /* folded back over each other */
    }
    return 0;
  }
  const int o1 = pred::orient2d(pa, pb, qa), o2 = pred::orient2d(pa, pb, qb);
  const int o3 = pred::orient2d(qa, qb, pa), o4 = pred::orient2d(qa, qb, pb);
  if (o1 * o2 < 0 && o3 * o4 < 0) {
    return overlap_kind::Cross;
  }
  if ((o1 == 0 && within(pa, pb, qa)) || (o2 == 0 && within(pa, pb, qb)) || (o3 == 0 && within(qa, qb, pa)) ||
      (o4 == 0 && within(qa, qb, pb)))
  {
    return overlap_kind::Touch;
  }
  return 0;
}

bool pair_less(const ChartOverlap &x, const ChartOverlap &y)
{
  return x.a != y.a ? x.a < y.a : (x.b != y.b ? x.b < y.b : x.kind < y.kind);
}

bool boxes_meet(const Seg &s, const Seg &t)
{
  return s.x0 <= t.x1 && t.x0 <= s.x1 && s.y0 <= t.y1 && t.y0 <= s.y1;
}

/* a uniform grid over the segments' boxes: cell(x) is monotone in x, so two
 * boxes that meet share a cell */
struct Grid {
  double x0 = 0, y0 = 0, sx = 0, sy = 0;
  int n = 1;
  int cx(double x) const
  {
    return std::clamp(int((x - x0) * sx), 0, n - 1);
  }
  int cy(double y) const
  {
    return std::clamp(int((y - y0) * sy), 0, n - 1);
  }
};

struct ChartBox {
  double x0 = 0, y0 = 0, x1 = -1, y1 = -1;
  bool empty() const
  {
    return x1 < x0;
  }
};

/* a point of chart @p c for the containment test: a boundary vertex if the
 * chart has one with a set UV, else any vertex with a set UV; NONE if none */
uint32_t probe_vertex(const ChartSet &cs, std::span<const float2> uv, uint32_t c)
{
  const ChartView ch = cs.chart(c);
  for (uint32_t l = ch.loop_begin; l < ch.loop_end; l++) {
    for (const uint32_t u : cs.loop(l)) {
      if (uv_state(uv[u]) == UvState::Set) {
        return u;
      }
    }
  }
  for (uint32_t u = ch.uv_begin; u < ch.uv_end; u++) {
    if (uv_state(uv[u]) == UvState::Set) {
      return u;
    }
  }
  return topo::NONE;
}

/* the segments of chart @p c's loops with both ends set, appended to
 * @p segs; @p uv holds UV vertex u at uv[u - base] */
void chart_segments(const ChartSet &cs, uint32_t c, std::span<const float2> uv, uint32_t base, util::Vector<Seg> &segs,
                    uint32_t &skipped)
{
  const ChartView ch = cs.chart(c);
  for (uint32_t l = ch.loop_begin; l < ch.loop_end; l++) {
    const uint32_t b = cs.loop_off[int(l)], e = cs.loop_off[int(l) + 1];
    for (uint32_t i = b; i < e; i++) {
      Seg s;
      s.ua = cs.loop_uv[int(i)] - base;
      s.ub = cs.loop_uv[int(i + 1 < e ? i + 1 : b)] - base;
      s.chart = c;
      s.id = i;
      if (uv_state(uv[s.ua]) != UvState::Set || uv_state(uv[s.ub]) != UvState::Set) {
        skipped++;
        continue;
      }
      const float2 &p = uv[s.ua], &q = uv[s.ub];
      s.x0 = (std::min)(p[0], q[0]);
      s.x1 = (std::max)(p[0], q[0]);
      s.y0 = (std::min)(p[1], q[1]);
      s.y1 = (std::max)(p[1], q[1]);
      segs.append(s);
    }
  }
}

/* the pairs of @p segs that cross or touch (classify, on @p uv, indexed like
 * the segments' ua and ub), sorted by (a, b); chunks that reached the cap are
 * added to @p truncated_chunks */
void segment_hits(const util::Vector<Seg> &segs, std::span<const float2> uv, const OverlapOptions &opt,
                  util::Vector<SegmentHit> &hits, uint32_t &truncated_chunks)
{
  const int n = segs.size();
  if (n <= 1) {
    return;
  }
  Grid g;
  double X0 = segs[0].x0, Y0 = segs[0].y0, X1 = segs[0].x1, Y1 = segs[0].y1;
  for (const Seg &s : segs) {
    X0 = (std::min)(X0, s.x0);
    Y0 = (std::min)(Y0, s.y0);
    X1 = (std::max)(X1, s.x1);
    Y1 = (std::max)(Y1, s.y1);
  }
  g.n = std::clamp(int(std::sqrt(double(n))), 1, 1024);
  g.x0 = X0;
  g.y0 = Y0;
  g.sx = X1 > X0 ? double(g.n) / (X1 - X0) : 0.0;
  g.sy = Y1 > Y0 ? double(g.n) / (Y1 - Y0) : 0.0;
  if (!std::isfinite(g.sx)) {
    g.sx = 0.0;
  }
  if (!std::isfinite(g.sy)) {
    g.sy = 0.0;
  }
  const int ncell = g.n * g.n;
  util::Vector<uint32_t> cell_off;
  cell_off.resize(ncell + 1);
  for (int i = 0; i <= ncell; i++) {
    cell_off[i] = 0;
  }
  auto for_cells = [&](const Seg &s, auto &&f) {
    const int i0 = g.cx(s.x0), i1 = g.cx(s.x1), j0 = g.cy(s.y0), j1 = g.cy(s.y1);
    for (int j = j0; j <= j1; j++) {
      for (int i = i0; i <= i1; i++) {
        f(j * g.n + i);
      }
    }
  };
  for (const Seg &s : segs) {
    for_cells(s, [&](int cell) { cell_off[cell + 1]++; });
  }
  for (int i = 0; i < ncell; i++) {
    cell_off[i + 1] += cell_off[i];
  }
  util::Vector<uint32_t> cursor, entries;
  cursor.resize(ncell);
  for (int i = 0; i < ncell; i++) {
    cursor[i] = cell_off[i];
  }
  entries.resize(int(cell_off[ncell]));
  for (int k = 0; k < n; k++) {
    for_cells(segs[k], [&](int cell) { entries[int(cursor[cell]++)] = uint32_t(k); });
  }

  const int nchunks = (ncell + kCellChunk - 1) / kCellChunk;
  util::Vector<util::Vector<SegmentHit>> staged;
  util::Vector<uint8_t> truncated;
  staged.resize(nchunks);
  truncated.resize(nchunks);
  const uint32_t cap = opt.max_hits_per_chunk ? opt.max_hits_per_chunk : 1;
  task::parallel_for_chunks(util::IndexRange(0, ncell), kCellChunk, [&](int ci, util::IndexRange r) {
    util::Vector<SegmentHit> &st = staged[ci];
    truncated[ci] = 0;
    for (const int cell : r) {
      if (truncated[ci]) {
        break;
      }
      const int ci_x = cell % g.n, ci_y = cell / g.n;
      for (uint32_t p = cell_off[cell]; p < cell_off[cell + 1] && !truncated[ci]; p++) {
        const Seg &s = segs[int(entries[int(p)])];
        for (uint32_t q = p + 1; q < cell_off[cell + 1]; q++) {
          const Seg &t = segs[int(entries[int(q)])];
          if (!boxes_meet(s, t)) {
            continue;
          }
          /* test each pair once: in the first cell both boxes cover */
          if ((std::max)(g.cx(s.x0), g.cx(t.x0)) != ci_x || (std::max)(g.cy(s.y0), g.cy(t.y0)) != ci_y) {
            continue;
          }
          const uint32_t kind = classify(s, t, uv);
          if (kind) {
            SegmentHit h;
            h.a = (std::min)(s.id, t.id);
            h.b = (std::max)(s.id, t.id);
            h.kind = kind;
            st.append(h);
            if (uint32_t(st.size()) >= cap) {
              truncated[ci] = 1;
              break;
            }
          }
        }
      }
    }
  });
  for (const uint8_t t : truncated) {
    truncated_chunks += t;
  }
  for (const auto &st : staged) {
    for (const SegmentHit &h : st) {
      hits.append(h);
    }
  }
  util::sort_unique_keys(util::span<SegmentHit>(hits.data(), size_t(hits.size())),
                         [](const SegmentHit &x, const SegmentHit &y) { return x.a != y.a ? x.a < y.a : x.b < y.b; });
}

} // namespace

bool OverlapReport::same_as(const OverlapReport &o) const
{
  return same_vec(hits, o.hits) && same_vec(seg_flags, o.seg_flags) && same_vec(chart_pairs, o.chart_pairs) &&
         same_vec(self_cross, o.self_cross) && same_vec(self_touch, o.self_touch) &&
         skipped_segments == o.skipped_segments && truncated_chunks == o.truncated_chunks;
}

int point_in_chart(const ChartSet &cs, std::span<const float2> uv, uint32_t c, const float2 &p)
{
  const ChartView ch = cs.chart(c);
  bool inside = false;
  for (uint32_t l = ch.loop_begin; l < ch.loop_end; l++) {
    const auto lp = cs.loop(l);
    for (size_t i = 0; i < lp.size(); i++) {
      const float2 &a = uv[lp[i]], &b = uv[lp[(i + 1) % lp.size()]];
      if (uv_state(a) != UvState::Set || uv_state(b) != UvState::Set) {
        continue;
      }
      const int o = pred::orient2d(a, b, p);
      if (o == 0 && within(a, b, p)) {
        return -1;
      }
      /* the ray from p towards +x crosses a-b: a half-open rule on y */
      if ((a[1] > p[1]) != (b[1] > p[1])) {
        if (b[1] > a[1] ? o > 0 : o < 0) {
          inside = !inside;
        }
      }
    }
  }
  return inside ? 1 : 0;
}

void find_overlaps(const ChartSet &cs, std::span<const float2> uv, const OverlapOptions &opt, OverlapReport &out)
{
  out = OverlapReport();
  const uint32_t nch = cs.chart_count();
  const uint32_t nseg = uint32_t(cs.loop_uv.size());
  out.seg_flags.resize(nseg);
  out.self_cross.resize(nch);
  out.self_touch.resize(nch);
  for (uint32_t i = 0; i < nseg; i++) {
    out.seg_flags[int(i)] = 0;
  }
  for (uint32_t c = 0; c < nch; c++) {
    out.self_cross[int(c)] = 0;
    out.self_touch[int(c)] = 0;
  }
  if (uv.size() != cs.uv_count()) {
    return;
  }

  /* the segments with both ends set */
  util::Vector<Seg> segs;
  util::Vector<SegmentHit> hits;
  for (uint32_t c = 0; c < nch; c++) {
    chart_segments(cs, c, uv, 0, segs, out.skipped_segments);
    if (!opt.between_charts) {
      /* A grid for each chart: charts on top of each other, as single stages leave them, would put every segment in
       * most cells of a shared one. Charts' segments ascend, so the hits do too. */
      util::Vector<SegmentHit> own;
      segment_hits(segs, uv, opt, own, out.truncated_chunks);
      for (const SegmentHit &h : own) {
        hits.append(h);
      }
      segs.clear();
    }
  }
  if (opt.between_charts) {
    segment_hits(segs, uv, opt, hits, out.truncated_chunks);
  }

  /* per segment, per chart, and the chart pairs the hits give */
  util::Vector<uint32_t> seg_chart;
  seg_chart.resize(int(nseg));
  for (uint32_t c = 0; c < nch; c++) {
    const ChartView ch = cs.chart(c);
    for (uint32_t i = cs.loop_off[int(ch.loop_begin)]; i < cs.loop_off[int(ch.loop_end)]; i++) {
      seg_chart[int(i)] = c;
    }
  }
  util::Vector<ChartOverlap> pairs;
  for (const SegmentHit &h : hits) {
    out.seg_flags[int(h.a)] |= uint8_t(h.kind);
    out.seg_flags[int(h.b)] |= uint8_t(h.kind);
    const uint32_t ca = seg_chart[int(h.a)], cb = seg_chart[int(h.b)];
    if (ca == cb) {
      (h.kind == overlap_kind::Cross ? out.self_cross : out.self_touch)[int(ca)]++;
    }
    else {
      ChartOverlap p;
      p.a = (std::min)(ca, cb);
      p.b = (std::max)(ca, cb);
      p.kind = h.kind;
      pairs.append(p);
    }
  }
  out.hits = std::move(hits);

  if (opt.between_charts && nch > 1 && out.truncated_chunks == 0) {
    /* containment, for chart pairs whose boxes meet and whose boundaries
     * don't */
    util::Vector<ChartBox> box;
    box.resize(int(nch));
    for (uint32_t c = 0; c < nch; c++) {
      const ChartView ch = cs.chart(c);
      ChartBox b;
      for (uint32_t u = ch.uv_begin; u < ch.uv_end; u++) {
        const float2 &p = uv[u];
        if (uv_state(p) != UvState::Set) {
          continue;
        }
        if (b.empty()) {
          b.x0 = b.x1 = p[0];
          b.y0 = b.y1 = p[1];
        }
        else {
          b.x0 = (std::min)(b.x0, double(p[0]));
          b.x1 = (std::max)(b.x1, double(p[0]));
          b.y0 = (std::min)(b.y0, double(p[1]));
          b.y1 = (std::max)(b.y1, double(p[1]));
        }
      }
      box[int(c)] = b;
    }
    util::Vector<uint32_t> order;
    for (uint32_t c = 0; c < nch; c++) {
      if (!box[int(c)].empty()) {
        order.append(c);
      }
    }
    util::sort_unique_keys(util::span<uint32_t>(order.data(), size_t(order.size())), [&](uint32_t x, uint32_t y) {
      return box[int(x)].x0 != box[int(y)].x0 ? box[int(x)].x0 < box[int(y)].x0 : x < y;
    });
    /* the hit pairs, sorted, to skip them */
    /* equal entries are identical, so a stable sort is as good as any */
    util::stable_sort(util::span<ChartOverlap>(pairs.data(), size_t(pairs.size())), pair_less);
    auto hit_pair = [&](uint32_t a, uint32_t b) {
      const ChartOverlap key{a, b, 0};
      const ChartOverlap *end = pairs.data() + pairs.size();
      const ChartOverlap *begin = pairs.data();
      const ChartOverlap *it = std::lower_bound(begin, end, key,
                                                [](const ChartOverlap &x, const ChartOverlap &y) {
                                                  return x.a != y.a ? x.a < y.a : x.b < y.b;
                                                });
      return it != end && it->a == a && it->b == b;
    };
    util::Vector<uint32_t> probe;
    probe.resize(int(nch));
    for (uint32_t c = 0; c < nch; c++) {
      probe[int(c)] = probe_vertex(cs, uv, c);
    }
    util::Vector<ChartOverlap> contain;
    for (int i = 0; i < order.size(); i++) {
      const ChartBox &bi = box[int(order[i])];
      for (int j = i + 1; j < order.size() && box[int(order[j])].x0 <= bi.x1; j++) {
        const ChartBox &bj = box[int(order[j])];
        if (bj.y0 > bi.y1 || bi.y0 > bj.y1) {
          continue;
        }
        const uint32_t a = (std::min)(order[i], order[j]), b = (std::max)(order[i], order[j]);
        if (hit_pair(a, b)) {
          continue;
        }
        const bool in = (probe[int(b)] != topo::NONE && point_in_chart(cs, uv, a, uv[probe[int(b)]]) != 0) ||
                        (probe[int(a)] != topo::NONE && point_in_chart(cs, uv, b, uv[probe[int(a)]]) != 0);
        if (in) {
          contain.append(ChartOverlap{a, b, overlap_kind::Contain});
        }
      }
    }
    for (const ChartOverlap &p : contain) {
      pairs.append(p);
    }
    /* equal entries are identical, so a stable sort is as good as any */
    util::stable_sort(util::span<ChartOverlap>(pairs.data(), size_t(pairs.size())), pair_less);
  }
  /* merge the kinds of each pair */
  for (int i = 0; i < pairs.size();) {
    ChartOverlap m = pairs[i];
    int j = i + 1;
    for (; j < pairs.size() && pairs[j].a == m.a && pairs[j].b == m.b; j++) {
      m.kind |= pairs[j].kind;
    }
    out.chart_pairs.append(m);
    i = j;
  }
}

void find_chart_overlaps(const ChartSet &cs, uint32_t c, std::span<const float2> uv, const OverlapOptions &opt,
                         ChartSelfOverlap &out)
{
  out = ChartSelfOverlap();
  const ChartView ch = cs.chart(c);
  if (uv.size() != ch.uv_count()) {
    return;
  }
  util::Vector<Seg> segs;
  chart_segments(cs, c, uv, ch.uv_begin, segs, out.skipped_segments);
  util::Vector<SegmentHit> hits;
  segment_hits(segs, uv, opt, hits, out.truncated_chunks);
  for (const SegmentHit &h : hits) {
    (h.kind == overlap_kind::Cross ? out.cross : out.touch)++;
  }
}

} // namespace ubertopo::uv
