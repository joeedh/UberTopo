/* Automatic charting (auto.h). */

#include "ubertopo/uv/chart/auto.h"

#include <algorithm>
#include <cmath>

#include "ubertopo/geom/coord.h"
#include "ubertopo/topo/flat_enough.h"
#include "ubertopo/uv/chart/cut.h"
#include "ubertopo/uv/chart/graph.h"

namespace ubertopo::uv {

namespace util = litestl::util;
using topo::CoedgeRef;

namespace {

constexpr uint32_t kNone = graph::kNone;
constexpr double kPi = 3.14159265358979323846;

double3 sub(const double3 &a, const double3 &b)
{
  return double3(a[0] - b[0], a[1] - b[1], a[2] - b[2]);
}
double3 add(const double3 &a, const double3 &b)
{
  return double3(a[0] + b[0], a[1] + b[1], a[2] + b[2]);
}
double3 cross(const double3 &a, const double3 &b)
{
  return double3(a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]);
}
double dot(const double3 &a, const double3 &b)
{
  return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}
double len(const double3 &a)
{
  return std::sqrt(dot(a, a));
}

struct Adj {
  uint32_t to;   /* local face */
  uint32_t edge; /* edge row */
  double len;
};

/* one base chart's faces, local 0..nf-1 in slot order */
struct Faces {
  uint32_t nf = 0;
  util::Vector<double3> va;  /* vector area */
  util::Vector<double3> n;   /* unit normal, or zero */
  util::Vector<uint8_t> has_n;
  util::Vector<double> area, perim;
  util::Vector<uint8_t> base_edge; /* the face has an edge on the base chart's boundary */
  util::Vector<uint32_t> rank;
  util::Vector<uint32_t> adj_off;
  util::Vector<Adj> adj;
  graph::Graph g; /* dual, weighted by centroid distance */
};

void gather(const topo::ComplexBase &k, const LayoutView &view, const ChartSet &cs, uint32_t c, Faces &F)
{
  const ChartView v = cs.chart(c);
  const uint32_t nf = v.face_count();
  F.nf = nf;
  F.va.resize(int(nf));
  F.n.resize(int(nf));
  F.has_n.resize(int(nf));
  F.area.resize(int(nf));
  F.perim.resize(int(nf));
  F.base_edge.resize(int(nf));
  util::Vector<double3> cen;
  cen.resize(int(nf));
  /* coedge -> corner, for this chart */
  util::Vector<std::array<uint32_t, 2>> corner_of;
  for (uint32_t i = v.corner_begin; i < v.corner_end; i++) {
    corner_of.append({cs.corner_coedge[int(i)], i});
  }
  std::sort(corner_of.data(), corner_of.data() + corner_of.size());
  auto corner = [&](uint32_t co) -> uint32_t {
    const std::array<uint32_t, 2> key = {co, 0u};
    const auto *it = std::lower_bound(corner_of.data(), corner_of.data() + corner_of.size(), key);
    return it != corner_of.data() + corner_of.size() && (*it)[0] == co ? (*it)[1] : kNone;
  };
  util::Vector<Adj> raw;
  util::Vector<uint32_t> raw_from;
  for (uint32_t s = 0; s < nf; s++) {
    const uint32_t slot = v.face_begin + s;
    double3 va(0.0, 0.0, 0.0);
    double area = 0.0;
    for (uint32_t t = cs.face_tri_off[int(slot)]; t < cs.face_tri_off[int(slot) + 1]; t++) {
      const auto &tv = cs.judge.verts[int(t)];
      const double3 &a = cs.uv_pos[int(tv[0])];
      const double3 x = cross(sub(cs.uv_pos[int(tv[1])], a), sub(cs.uv_pos[int(tv[2])], a));
      va = add(va, x);
      area += 0.5 * len(x);
    }
    va = double3(0.5 * va[0], 0.5 * va[1], 0.5 * va[2]);
    F.va[int(s)] = va;
    F.area[int(s)] = area;
    const double l = len(va);
    F.has_n[int(s)] = uint8_t(l > 0.0 && std::isfinite(l));
    F.n[int(s)] = F.has_n[int(s)] ? double3(va[0] / l, va[1] / l, va[2] / l) : double3(0.0, 0.0, 0.0);
    double3 p(0.0, 0.0, 0.0);
    double perim = 0.0;
    const uint32_t i0 = cs.face_corner_off[int(slot)], i1 = cs.face_corner_off[int(slot) + 1];
    for (uint32_t i = i0; i < i1; i++) {
      const uint32_t co = cs.corner_coedge[int(i)];
      p = add(p, cs.uv_pos[int(cs.corner_uv[int(i)])]);
      const uint32_t ni = corner(k.next(CoedgeRef(co)).i);
      const double el = ni == kNone ? 0.0 : len(sub(cs.uv_pos[int(cs.corner_uv[int(ni)])], cs.uv_pos[int(cs.corner_uv[int(i)])]));
      perim += el;
      if (is_chart_edge(k, view, {}, cs, co)) {
        const uint32_t other = cs.slot_of_face[int(k.face_of(k.radial_next(CoedgeRef(co))).i)] - v.face_begin;
        raw.append({other, k.edge_of(CoedgeRef(co)).i, el});
        raw_from.append(s);
      }
      else {
        F.base_edge[int(s)] = 1;
      }
    }
    F.perim[int(s)] = perim;
    const double nc = double(i1 - i0);
    cen[int(s)] = double3(p[0] / nc, p[1] / nc, p[2] / nc);
  }
  /* CSR adjacency, each face's in corner order */
  F.adj_off.clear();
  F.adj_off.resize(int(nf) + 1);
  for (const uint32_t f : raw_from) {
    F.adj_off[int(f) + 1]++;
  }
  for (uint32_t s = 0; s < nf; s++) {
    F.adj_off[int(s) + 1] += F.adj_off[int(s)];
  }
  F.adj.resize(raw.size());
  util::Vector<uint32_t> cur;
  cur.resize(int(nf));
  for (uint32_t s = 0; s < nf; s++) {
    cur[int(s)] = F.adj_off[int(s)];
  }
  F.g.reset(nf);
  for (int i = 0; i < raw.size(); i++) {
    const uint32_t a = raw_from[i];
    F.adj[int(cur[int(a)]++)] = raw[i];
    if (a < raw[i].to) {
      F.g.add(a, raw[i].to, len(sub(cen[int(a)], cen[int(raw[i].to)])), raw[i].edge);
    }
  }
  F.g.finish();
  graph::rank_by(
      nf,
      [&](uint32_t x, uint32_t y) {
        const auto ix = k.face_id(topo::FaceRef(cs.faces[int(v.face_begin + x)]));
        const auto iy = k.face_id(topo::FaceRef(cs.faces[int(v.face_begin + y)]));
        return ix != iy ? ix < iy : x < y;
      },
      F.rank);
}

struct ChartState {
  double3 s;  /* summed vector area */
  double3 N;  /* proxy normal, if has_n */
  bool has_n = false;
  double area = 0.0, perim = 0.0;
  uint32_t seed = kNone;
};

struct Item {
  double cost;
  uint32_t rank, chart, face;
};
bool item_after(const Item &a, const Item &b)
{
  if (a.cost != b.cost) {
    return a.cost > b.cost;
  }
  if (a.rank != b.rank) {
    return a.rank > b.rank;
  }
  return a.chart > b.chart;
}

class Grower {
public:
  Grower(const Faces &F, const AutoChartOptions &opt) : F_(F), opt_(opt)
  {
    double ang = opt.max_angle;
    if (!(ang > 0.0 && ang <= 0.5 * kPi)) {
      ang = defaults::kChartMaxAngle;
    }
    cos_max_ = std::cos(ang);
    label.resize(int(F.nf));
    reset();
  }

  void reset()
  {
    for (int i = 0; i < label.size(); i++) {
      label[i] = kNone;
    }
    charts.clear();
    heap_.clear();
  }

  /* starts a chart at @p f (unassigned), pushing its neighbours */
  uint32_t seed(uint32_t f)
  {
    const uint32_t c = uint32_t(charts.size());
    charts.append(ChartState());
    charts[int(c)].seed = f;
    join(f, c, 1.0);
    return c;
  }

  void grow()
  {
    while (heap_.size()) {
      std::pop_heap(heap_.data(), heap_.data() + heap_.size(), item_after);
      const Item it = heap_[heap_.size() - 1];
      heap_.resize(heap_.size() - 1);
      if (label[int(it.face)] != kNone) {
        continue;
      }
      double cost, d;
      if (!cost_of(it.face, it.chart, cost, d)) {
        continue;
      }
      if (cost != it.cost) {
        push({cost, it.rank, it.chart, it.face});
        continue;
      }
      join(it.face, it.chart, d);
    }
  }

  util::Vector<uint32_t> label;
  util::Vector<ChartState> charts;
  double worst_dot = 1.0;

private:
  void push(const Item &it)
  {
    heap_.append(it);
    std::push_heap(heap_.data(), heap_.data() + heap_.size(), item_after);
  }

  /* the cost of adding @p f to @p c, and n.N (1 if not tested); false if
   * f may not join */
  bool cost_of(uint32_t f, uint32_t c, double &cost, double &d) const
  {
    const ChartState &ch = charts[int(c)];
    double l = 0.0;
    for (uint32_t e = F_.adj_off[int(f)]; e < F_.adj_off[int(f) + 1]; e++) {
      if (label[int(F_.adj[int(e)].to)] == c) {
        l += F_.adj[int(e)].len;
      }
    }
    d = 1.0;
    double nt = 0.0;
    if (ch.has_n && F_.has_n[int(f)]) {
      d = dot(F_.n[int(f)], ch.N);
      if (!(d >= cos_max_)) {
        return false;
      }
      nt = (1.0 - d) / (1.0 - cos_max_);
    }
    const double a2 = ch.area + F_.area[int(f)];
    const double p2 = ch.perim + F_.perim[int(f)] - 2.0 * l;
    const double round = p2 > 0.0 ? 1.0 - 4.0 * kPi * a2 / (p2 * p2) : 0.0;
    const double pf = F_.perim[int(f)];
    const double nb = pf > 0.0 ? (pf - 2.0 * l) / pf : 0.0;
    cost = nt + opt_.w_compact * round + opt_.w_boundary * nb;
    return std::isfinite(cost) && cost <= opt_.max_cost;
  }

  void join(uint32_t f, uint32_t c, double d)
  {
    ChartState &ch = charts[int(c)];
    double l = 0.0;
    for (uint32_t e = F_.adj_off[int(f)]; e < F_.adj_off[int(f) + 1]; e++) {
      if (label[int(F_.adj[int(e)].to)] == c) {
        l += F_.adj[int(e)].len;
      }
    }
    worst_dot = std::min(worst_dot, d);
    label[int(f)] = c;
    ch.s = add(ch.s, F_.va[int(f)]);
    ch.area += F_.area[int(f)];
    ch.perim += F_.perim[int(f)] - 2.0 * l;
    const double sl = len(ch.s);
    ch.has_n = sl > 0.0 && std::isfinite(sl);
    if (ch.has_n) {
      ch.N = double3(ch.s[0] / sl, ch.s[1] / sl, ch.s[2] / sl);
    }
    for (uint32_t e = F_.adj_off[int(f)]; e < F_.adj_off[int(f) + 1]; e++) {
      const uint32_t g = F_.adj[int(e)].to;
      double cost, dd;
      if (label[int(g)] == kNone && cost_of(g, c, cost, dd)) {
        push({cost, F_.rank[int(g)], c, g});
      }
    }
  }

  const Faces &F_;
  const AutoChartOptions &opt_;
  double cos_max_ = 0.0;
  util::Vector<Item> heap_;
};

/* incremental distance to the nearest seed: lowers dist from @p s */
void lower_from(const graph::Graph &g, uint32_t s, util::Vector<double> &dist)
{
  util::Vector<std::pair<double, uint32_t>> heap;
  auto later = [](const std::pair<double, uint32_t> &a, const std::pair<double, uint32_t> &b) {
    return a.first != b.first ? a.first > b.first : a.second > b.second;
  };
  dist[int(s)] = 0.0;
  heap.append({0.0, s});
  while (heap.size()) {
    std::pop_heap(heap.data(), heap.data() + heap.size(), later);
    const auto it = heap[heap.size() - 1];
    heap.resize(heap.size() - 1);
    if (it.first != dist[int(it.second)]) {
      continue;
    }
    for (uint32_t e = g.off[int(it.second)]; e < g.off[int(it.second) + 1]; e++) {
      const uint32_t v = g.to[int(e)];
      const double nd = it.first + g.w[int(e)];
      if (nd < dist[int(v)]) {
        dist[int(v)] = nd;
        heap.append({nd, v});
        std::push_heap(heap.data(), heap.data() + heap.size(), later);
      }
    }
  }
}

/* farthest-point seeds for every unassigned face, each grown alone */
void fill_leftovers(const Faces &F, Grower &gr)
{
  util::Vector<double> dist;
  dist.resize(int(F.nf));
  for (uint32_t f = 0; f < F.nf; f++) {
    dist[int(f)] = INFINITY;
  }
  for (const ChartState &ch : gr.charts) {
    lower_from(F.g, ch.seed, dist);
  }
  for (;;) {
    uint32_t best = kNone;
    for (uint32_t f = 0; f < F.nf; f++) {
      if (gr.label[int(f)] != kNone) {
        continue;
      }
      /* the farthest; unreached (infinite) counts as farthest; ties by rank */
      if (best == kNone || dist[int(f)] > dist[int(best)] ||
          (dist[int(f)] == dist[int(best)] && F.rank[int(f)] < F.rank[int(best)])) {
        best = f;
      }
    }
    if (best == kNone) {
      return;
    }
    gr.seed(best);
    gr.grow();
    lower_from(F.g, best, dist);
  }
}

/* each chart's face farthest from its boundary (ties by rank); its old seed if
 * it has no boundary face */
void lloyd_seeds(const Faces &F, const Grower &gr, util::Vector<uint32_t> &seeds)
{
  const uint32_t nc = uint32_t(gr.charts.size());
  graph::Graph g;
  g.reset(F.nf);
  for (uint32_t f = 0; f < F.nf; f++) {
    for (uint32_t e = F.g.off[int(f)]; e < F.g.off[int(f) + 1]; e++) {
      const uint32_t v = F.g.to[int(e)];
      if (f < v && gr.label[int(f)] == gr.label[int(v)]) {
        g.add(f, v, F.g.w[int(e)], F.g.link[int(e)]);
      }
    }
  }
  g.finish();
  util::Vector<uint32_t> src;
  for (uint32_t f = 0; f < F.nf; f++) {
    bool b = F.base_edge[int(f)] != 0;
    for (uint32_t e = F.adj_off[int(f)]; e < F.adj_off[int(f) + 1] && !b; e++) {
      b = gr.label[int(F.adj[int(e)].to)] != gr.label[int(f)];
    }
    if (b) {
      src.append(f);
    }
  }
  util::Vector<double> dist;
  util::Vector<uint32_t> pred, pl, lab;
  graph::dijkstra(g, std::span<const uint32_t>(F.rank.data(), F.rank.size()),
                  std::span<const uint32_t>(src.data(), src.size()), dist, pred, pl, lab);
  seeds.resize(int(nc));
  for (uint32_t c = 0; c < nc; c++) {
    seeds[int(c)] = kNone;
  }
  for (uint32_t f = 0; f < F.nf; f++) {
    const uint32_t c = gr.label[int(f)];
    if (!std::isfinite(dist[int(f)])) {
      continue;
    }
    const uint32_t b = seeds[int(c)];
    if (b == kNone || dist[int(f)] > dist[int(b)] || (dist[int(f)] == dist[int(b)] && F.rank[int(f)] < F.rank[int(b)])) {
      seeds[int(c)] = f;
    }
  }
  for (uint32_t c = 0; c < nc; c++) {
    if (seeds[int(c)] == kNone) {
      seeds[int(c)] = gr.charts[int(c)].seed;
    }
  }
}

void sort_by_rank(const Faces &F, util::Vector<uint32_t> &v)
{
  std::sort(v.data(), v.data() + v.size(), [&](uint32_t a, uint32_t b) { return F.rank[int(a)] < F.rank[int(b)]; });
}

} // namespace

void auto_chart(const topo::ComplexBase &k, const LayoutView &view, const ChartSet &base, const AutoChartOptions &opt,
                util::Vector<uint8_t> &seams, AutoChartReport &rep)
{
  rep = AutoChartReport();
  seams.clear();
  seams.resize(int(k.edges.capacity()));
  rep.chart_of_face.resize(int(k.faces.capacity()));
  for (int i = 0; i < rep.chart_of_face.size(); i++) {
    rep.chart_of_face[i] = topo::NONE;
  }
  rep.base = base.chart_count();
  uint32_t next_id = 0;
  for (uint32_t bc = 0; bc < base.chart_count(); bc++) {
    Faces F;
    gather(k, view, base, bc, F);
    if (F.nf == 0) {
      continue;
    }
    Grower gr(F, opt);
    /* farthest-point seeds: the first is the face farthest from the lowest-ranked one */
    uint32_t low = 0;
    for (uint32_t f = 1; f < F.nf; f++) {
      if (F.rank[int(f)] < F.rank[int(low)]) {
        low = f;
      }
    }
    {
      util::Vector<double> dist;
      util::Vector<uint32_t> pred, pl, lab;
      const uint32_t src[1] = {low};
      graph::dijkstra(F.g, std::span<const uint32_t>(F.rank.data(), F.rank.size()), src, dist, pred, pl, lab);
      const uint32_t first = graph::farthest(dist, std::span<const uint32_t>(F.rank.data(), F.rank.size()));
      gr.seed(first == kNone ? low : first);
      gr.grow();
    }
    fill_leftovers(F, gr);
    rep.seeds_first += uint32_t(gr.charts.size());

    /* Lloyd passes */
    util::Vector<uint32_t> prev, seeds;
    for (int pass = 0; pass < opt.lloyd_passes; pass++) {
      prev.clear();
      for (const ChartState &ch : gr.charts) {
        prev.append(ch.seed);
      }
      sort_by_rank(F, prev);
      lloyd_seeds(F, gr, seeds);
      sort_by_rank(F, seeds);
      bool same = seeds.size() == prev.size();
      for (int i = 0; same && i < seeds.size(); i++) {
        same = seeds[i] == prev[i];
      }
      if (same) {
        break;
      }
      gr.reset();
      for (const uint32_t s : seeds) {
        if (gr.label[int(s)] == kNone) {
          gr.seed(s);
        }
      }
      gr.grow();
      fill_leftovers(F, gr);
      rep.passes++;
    }

    /* number the charts by their seed's rank */
    const uint32_t nc = uint32_t(gr.charts.size());
    util::Vector<uint32_t> order, id;
    for (uint32_t c = 0; c < nc; c++) {
      order.append(c);
    }
    std::sort(order.data(), order.data() + order.size(), [&](uint32_t a, uint32_t b) {
      return F.rank[int(gr.charts[int(a)].seed)] < F.rank[int(gr.charts[int(b)].seed)];
    });
    id.resize(int(nc));
    for (uint32_t i = 0; i < nc; i++) {
      id[int(order[int(i)])] = next_id + i;
    }
    next_id += nc;
    const ChartView v = base.chart(bc);
    for (uint32_t f = 0; f < F.nf; f++) {
      rep.chart_of_face[int(base.faces[int(v.face_begin + f)])] = id[int(gr.label[int(f)])];
      for (uint32_t e = F.adj_off[int(f)]; e < F.adj_off[int(f) + 1]; e++) {
        const Adj &a = F.adj[int(e)];
        if (gr.label[int(a.to)] != gr.label[int(f)] && !seams[int(a.edge)]) {
          seams[int(a.edge)] = 1;
          rep.edges++;
        }
      }
    }
    rep.worst_join_dot = std::min(rep.worst_join_dot, gr.worst_dot);
  }
  rep.charts = next_id;
}

template <geom::CoordType C> bool chart_is_coplanar(const topo::Complex<C> &k, const ChartSet &cs, uint32_t c)
{
  const ChartView v = cs.chart(c);
  if (v.uv_count() < 3) {
    return false;
  }
  const uint32_t a = v.uv_begin;
  const double3 &pa = cs.uv_pos[int(a)];
  uint32_t b = a;
  double best = -1.0;
  for (uint32_t u = v.uv_begin; u < v.uv_end; u++) {
    const double d = dot(sub(cs.uv_pos[int(u)], pa), sub(cs.uv_pos[int(u)], pa));
    if (d > best) {
      best = d, b = u;
    }
  }
  const double3 ab = sub(cs.uv_pos[int(b)], pa);
  const double ab2 = dot(ab, ab);
  uint32_t t = a;
  best = -1.0;
  for (uint32_t u = v.uv_begin; u < v.uv_end; u++) {
    const double d = len(cross(ab, sub(cs.uv_pos[int(u)], pa)));
    if (d > best) {
      best = d, t = u;
    }
  }
  if (!(ab2 > 0.0) || !(best > std::ldexp(ab2, -30))) {
    return false;
  }
  using T = geom::CoordTraits<C>;
  const auto &qa = k.pos(topo::VertRef(cs.uv_vert[int(a)]));
  const auto &qb = k.pos(topo::VertRef(cs.uv_vert[int(b)]));
  const auto &qc = k.pos(topo::VertRef(cs.uv_vert[int(t)]));
  bool exact = true;
  for (uint32_t u = v.uv_begin; u < v.uv_end && exact; u++) {
    exact = T::orient3d(qa, qb, qc, k.pos(topo::VertRef(cs.uv_vert[int(u)]))) == 0;
  }
  if constexpr (topo::kFlatTolerance<C>) {
    if (!exact) {
      util::Vector<double3> pts;
      for (uint32_t u = v.uv_begin; u < v.uv_end; u++) {
        pts.append(k.pos(topo::VertRef(cs.uv_vert[int(u)])));
      }
      double3 across(0, 0, 0);
      for (uint32_t t = v.judge_begin; t < v.judge_end; t++) {
        const auto &tv = cs.judge.verts[int(t)];
        const double3 &p = cs.uv_pos[int(tv[0])];
        across = add(across, cross(sub(cs.uv_pos[int(tv[1])], p), sub(cs.uv_pos[int(tv[2])], p)));
      }
      return topo::points_flatness(std::span<const double3>(pts.data(), pts.size()), &across).flat();
    }
  }
  return exact;
}

template bool chart_is_coplanar<double>(const topo::Complex<double> &, const ChartSet &, uint32_t);
template bool chart_is_coplanar<float>(const topo::Complex<float> &, const ChartSet &, uint32_t);
template bool chart_is_coplanar<geom::Lattice>(const topo::Complex<geom::Lattice> &, const ChartSet &, uint32_t);

} // namespace ubertopo::uv
