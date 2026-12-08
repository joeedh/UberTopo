/* Feedback splits (feedback.h). */

#include "ubertopo/uv/chart/feedback.h"

#include <algorithm>
#include <array>
#include <cmath>

#include "ubertopo/uv/chart/cut.h"
#include "ubertopo/uv/chart/graph.h"
#include "ubertopo/uv/metrics/overlap.h"

namespace ubertopo::uv {

namespace util = litestl::util;
using litestl::math::float2;
using topo::CoedgeRef;

namespace {

uint64_t pair_key(uint32_t a, uint32_t b)
{
  return a < b ? (uint64_t(a) << 32) | b : (uint64_t(b) << 32) | a;
}

/* the faces of chart c's boundary segments that cross or touch, on the
 * chart alone; false if the test was truncated */
bool overlap_faces(const ChartSet &cs, uint32_t c, std::span<const float2> uv, util::Vector<uint8_t> &mark)
{
  const ChartView v = cs.chart(c);
  util::Vector<float2> only;
  only.resize(int(cs.uv_count()));
  for (uint32_t u = 0; u < cs.uv_count(); u++) {
    only[int(u)] = u >= v.uv_begin && u < v.uv_end ? uv[u] : unset_uv();
  }
  OverlapOptions oo;
  oo.between_charts = false;
  OverlapReport rep;
  find_overlaps(cs, std::span<const float2>(only.data(), only.size()), oo, rep);
  if (rep.truncated_chunks) {
    return false;
  }
  /* UV pair -> face slot, from the chart's judge triangles */
  util::Vector<std::array<uint64_t, 2>> pf;
  for (uint32_t t = v.judge_begin; t < v.judge_end; t++) {
    const auto &tv = cs.judge.verts[int(t)];
    const uint64_t slot = cs.slot_of_face[int(cs.judge.face[int(t)])] - v.face_begin;
    for (int i = 0; i < 3; i++) {
      pf.append({pair_key(tv[i], tv[(i + 1) % 3]), slot});
    }
  }
  std::sort(pf.data(), pf.data() + pf.size());
  auto seg_face = [&](uint32_t seg) -> uint32_t {
    /* the loop holding segment seg */
    uint32_t l = v.loop_begin;
    while (l + 1 < v.loop_end && cs.loop_off[int(l) + 1] <= seg) {
      l++;
    }
    const uint32_t b0 = cs.loop_off[int(l)], b1 = cs.loop_off[int(l) + 1];
    const uint32_t a = cs.loop_uv[int(seg)], b = cs.loop_uv[int(seg + 1 < b1 ? seg + 1 : b0)];
    const std::array<uint64_t, 2> key = {pair_key(a, b), 0};
    const auto *it = std::lower_bound(pf.data(), pf.data() + pf.size(), key);
    return it != pf.data() + pf.size() && (*it)[0] == key[0] ? uint32_t((*it)[1]) : graph::kNone;
  };
  const uint32_t s0 = cs.loop_off[int(v.loop_begin)], s1 = cs.loop_off[int(v.loop_end)];
  for (const SegmentHit &h : rep.hits) {
    for (const uint32_t seg : {h.a, h.b}) {
      if (seg < s0 || seg >= s1) {
        continue;
      }
      const uint32_t f = seg_face(seg);
      if (f != graph::kNone) {
        mark[int(f)] = 1;
      }
    }
  }
  return true;
}

} // namespace

bool plan_split(const topo::ComplexBase &k, const LayoutView &view, std::span<const uint8_t> added,
                const ChartSet &cs, uint32_t c, std::span<const float2> uv, const MetricsReport *metrics,
                const AcceptOptions &bound, AcceptCode why, util::Vector<uint32_t> &edges, SplitReport &rep)
{
  rep = SplitReport();
  const ChartView v = cs.chart(c);
  const uint32_t nf = v.face_count();
  if (nf < 2) {
    rep.fail = "one face";
    return false;
  }
  /* the face graph across chart edges, weighted by centroid distance.
   * Both are built independently of the loop heads (W18b): the corners are
   * summed in order of their vertices' persistent IDs (lowest first), not
   * in corner order, and the edges are added in edge-row order (rows are
   * ordered by vertex IDs), not in coedge order. Otherwise rounding breaks a
   * grid's exact distance ties by the loop heads. */
  util::Vector<double3> cen;
  cen.resize(int(nf));
  util::Vector<uint32_t> order;
  for (uint32_t s = 0; s < nf; s++) {
    double3 p(0.0, 0.0, 0.0);
    const uint32_t i0 = cs.face_corner_off[int(v.face_begin + s)], i1 = cs.face_corner_off[int(v.face_begin + s) + 1];
    order.clear();
    for (uint32_t i = i0; i < i1; i++) {
      order.append(i);
    }
    std::sort(order.data(), order.data() + order.size(), [&](uint32_t x, uint32_t y) {
      const auto ix = cs.uv_id[int(cs.corner_uv[int(x)])], iy = cs.uv_id[int(cs.corner_uv[int(y)])];
      return ix != iy ? ix < iy : x < y;
    });
    for (const uint32_t i : order) {
      const double3 &q = cs.uv_pos[int(cs.corner_uv[int(i)])];
      p = double3(p[0] + q[0], p[1] + q[1], p[2] + q[2]);
    }
    const double n = double(i1 - i0);
    cen[int(s)] = double3(p[0] / n, p[1] / n, p[2] / n);
  }
  util::Vector<uint32_t> rank;
  graph::rank_by(
      nf,
      [&](uint32_t x, uint32_t y) {
        const auto ix = k.face_id(topo::FaceRef(cs.faces[int(v.face_begin + x)]));
        const auto iy = k.face_id(topo::FaceRef(cs.faces[int(v.face_begin + y)]));
        return ix != iy ? ix < iy : x < y;
      },
      rank);
  const std::span<const uint32_t> rk(rank.data(), rank.size());
  auto slot_of = [&](uint32_t f) { return cs.slot_of_face[int(f)] - v.face_begin; };
  /* (edge row, coedge) of each chart edge, once per radial pair */
  util::Vector<std::array<uint32_t, 2>> chart_edges;
  for (uint32_t i = v.corner_begin; i < v.corner_end; i++) {
    const uint32_t co = cs.corner_coedge[int(i)];
    const CoedgeRef p = k.radial_next(CoedgeRef(co));
    if (p.i < co || !is_chart_edge(k, view, added, cs, co)) {
      continue;
    }
    chart_edges.append({k.edge_of(CoedgeRef(co)).i, co});
  }
  std::sort(chart_edges.data(), chart_edges.data() + chart_edges.size());
  graph::Graph g;
  g.reset(nf);
  for (const auto &[e, co] : chart_edges) {
    uint32_t a = slot_of(k.face_of(CoedgeRef(co)).i), b = slot_of(k.face_of(k.radial_next(CoedgeRef(co))).i);
    if (rank[int(b)] < rank[int(a)]) {
      std::swap(a, b);
    }
    const double3 &x = cen[int(a)], &y = cen[int(b)];
    const double w = std::sqrt((x[0] - y[0]) * (x[0] - y[0]) + (x[1] - y[1]) * (x[1] - y[1]) +
                               (x[2] - y[2]) * (x[2] - y[2]));
    g.add(a, b, w, e);
  }
  g.finish();

  /* the worst area */
  util::Vector<uint8_t> in_w;
  in_w.resize(int(nf));
  uint32_t w = graph::kNone;
  if (why == AcceptCode::OverBound && metrics) {
    util::Vector<double> score;
    score.resize(int(nf));
    for (uint32_t t = v.judge_begin; t < v.judge_end; t++) {
      const uint32_t s = slot_of(cs.judge.face[int(t)]);
      const TriMetrics &tm = metrics->tri;
      const double an = tm.has(Metric::Angle, t) ? tm.get(Metric::Angle, t) : 0.0;
      const double ar = tm.has(Metric::Area, t) ? std::fabs(tm.get(Metric::Area, t)) : 0.0;
      if (an > bound.angle_p95 || ar > bound.area_p95) {
        in_w[int(s)] = 1;
      }
      const double sc = std::max(an / bound.angle_p95, ar / bound.area_p95);
      if (std::isfinite(sc)) {
        score[int(s)] = std::max(score[int(s)], sc);
      }
    }
    for (uint32_t s = 0; s < nf; s++) {
      if (w == graph::kNone || score[int(s)] > score[int(w)] ||
          (score[int(s)] == score[int(w)] && rank[int(s)] < rank[int(w)])) {
        w = s;
      }
    }
    in_w[int(w)] = 1;
  }
  else if (why == AcceptCode::Overlaps) {
    if (overlap_faces(cs, c, uv, in_w)) {
      for (uint32_t s = 0; s < nf; s++) {
        if (in_w[int(s)] && (w == graph::kNone || rank[int(s)] < rank[int(w)])) {
          w = s;
        }
      }
    }
  }
  if (w == graph::kNone) {
    rep.fallback = 1;
    for (uint32_t s = 0; s < nf; s++) {
      in_w[int(s)] = 1;
      if (w == graph::kNone || rank[int(s)] < rank[int(w)]) {
        w = s;
      }
    }
  }
  util::Vector<uint32_t> wl;
  for (uint32_t s = 0; s < nf; s++) {
    if (in_w[int(s)]) {
      wl.append(s);
    }
  }
  rep.worst = uint32_t(wl.size());
  const std::span<const uint32_t> ws(wl.data(), wl.size());

  /* the seeds */
  util::Vector<double> dist;
  util::Vector<uint32_t> pred, link, label;
  graph::dijkstra(g, rk, std::span<const uint32_t>(&w, 1), dist, pred, link, label);
  const uint32_t a = graph::farthest(dist, rk, ws);
  graph::dijkstra(g, rk, std::span<const uint32_t>(&a, 1), dist, pred, link, label);
  uint32_t b = graph::farthest(dist, rk, ws);
  if (b == a || b == graph::kNone) {
    b = graph::farthest(dist, rk);
  }
  if (a == graph::kNone || b == graph::kNone || b == a) {
    rep.fail = "no second seed";
    return false;
  }
  rep.seed[0] = cs.faces[int(v.face_begin + a)];
  rep.seed[1] = cs.faces[int(v.face_begin + b)];

  /* region growing */
  const uint32_t seeds[2] = {a, b};
  graph::dijkstra(g, rk, std::span<const uint32_t>(seeds, 2), dist, pred, link, label);
  for (uint32_t s = 0; s < nf; s++) {
    if (label[int(s)] == graph::kNone) {
      label[int(s)] = 0; /* unreachable across chart edges (a chart joined only at vertices): with A */
    }
  }

  /* pinches: one pass over the chart's UV vertices */
  util::Vector<uint32_t> around, comp;
  for (uint32_t u = v.uv_begin; u < v.uv_end; u++) {
    around.clear();
    for (const uint32_t co : cs.coedges_of_uv(u)) {
      const uint32_t s = slot_of(k.face_of(CoedgeRef(co)).i);
      bool have = false;
      for (const uint32_t x : around) {
        have |= x == s;
      }
      if (!have) {
        around.append(s);
      }
    }
    if (around.size() < 3) {
      continue;
    }
    /* union-find over the faces around u, joined across chart edges at u within one region */
    comp.resize(around.size());
    for (int i = 0; i < around.size(); i++) {
      comp[i] = uint32_t(i);
    }
    auto find = [&](uint32_t x) {
      while (comp[int(x)] != x) {
        x = comp[int(x)];
      }
      return x;
    };
    auto index_of = [&](uint32_t s) -> int {
      for (int i = 0; i < around.size(); i++) {
        if (around[i] == s) {
          return i;
        }
      }
      return -1;
    };
    for (const uint32_t co : cs.coedges_of_uv(u)) {
      const uint32_t s = slot_of(k.face_of(CoedgeRef(co)).i);
      for (const CoedgeRef x : {CoedgeRef(co), k.prev(CoedgeRef(co))}) {
        if (!is_chart_edge(k, view, added, cs, x.i)) {
          continue;
        }
        const uint32_t t = slot_of(k.face_of(k.radial_next(x)).i);
        const int j = index_of(t);
        if (j < 0 || label[int(s)] != label[int(t)]) {
          continue;
        }
        const uint32_t ra = find(uint32_t(index_of(s))), rb = find(uint32_t(j));
        if (ra != rb) {
          comp[int(std::max(ra, rb))] = std::min(ra, rb);
        }
      }
    }
    for (uint32_t lab = 0; lab < 2; lab++) {
      /* the components of this region around u: keep the largest (ties: lowest rank) */
      util::Vector<uint32_t> roots, sizes, best_rank;
      for (int i = 0; i < around.size(); i++) {
        if (label[int(around[i])] != lab) {
          continue;
        }
        const uint32_t r = find(uint32_t(i));
        int at = -1;
        for (int j = 0; j < roots.size(); j++) {
          at = roots[j] == r ? j : at;
        }
        if (at < 0) {
          roots.append(r);
          sizes.append(0);
          best_rank.append(rank[int(around[i])]);
          at = roots.size() - 1;
        }
        sizes[at]++;
        best_rank[at] = std::min(best_rank[at], rank[int(around[i])]);
      }
      if (roots.size() < 2) {
        continue;
      }
      int keep = 0;
      for (int j = 1; j < roots.size(); j++) {
        if (sizes[j] > sizes[keep] || (sizes[j] == sizes[keep] && best_rank[j] < best_rank[keep])) {
          keep = j;
        }
      }
      for (int i = 0; i < around.size(); i++) {
        const uint32_t s = around[i];
        if (label[int(s)] == lab && find(uint32_t(i)) != roots[keep]) {
          label[int(s)] = 1 - lab;
          rep.moved++;
        }
      }
    }
  }

  /* the split */
  util::Vector<uint32_t> rows;
  for (uint32_t s = 0; s < nf; s++) {
    rep.region[label[int(s)]]++;
    for (uint32_t e = g.off[int(s)]; e < g.off[int(s) + 1]; e++) {
      if (label[int(g.to[int(e)])] != label[int(s)]) {
        rows.append(g.link[int(e)]);
      }
    }
  }
  if (!rep.region[0] || !rep.region[1] || rows.size() == 0) {
    rep.fail = "region growing gave one region";
    return false;
  }
  rows.sort();
  for (int i = 0; i < rows.size(); i++) {
    if (i == 0 || rows[i] != rows[i - 1]) {
      edges.append(rows[i]);
    }
  }
  return true;
}

} // namespace ubertopo::uv
