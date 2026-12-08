/* Topology cuts (cut.h). */

#include "ubertopo/uv/chart/cut.h"

#include <algorithm>
#include <cmath>

#include "ubertopo/uv/chart/graph.h"

namespace ubertopo::uv {

namespace util = litestl::util;
using topo::CoedgeRef;

const char *cut_kind_name(CutKind k)
{
  switch (k) {
    case CutKind::None: return "none";
    case CutKind::Path: return "path";
    case CutKind::CutGraph: return "cut graph";
    case CutKind::Orient: return "orient";
  }
  return "?";
}

bool is_chart_edge(const topo::ComplexBase &k, const LayoutView &view, std::span<const uint8_t> added,
                   const ChartSet &cs, uint32_t c)
{
  const CoedgeRef cc(c);
  const CoedgeRef p = k.radial_next(cc);
  if (p.i == c || k.radial_next(p).i != c) {
    return false;
  }
  const uint32_t fc = k.face_of(cc).i, fp = k.face_of(p).i;
  if (fc == fp || fc >= uint32_t(cs.chart_of_face.size()) || fp >= uint32_t(cs.chart_of_face.size())) {
    return false;
  }
  const uint32_t ch = cs.chart_of_face[int(fc)];
  if (ch == topo::NONE || cs.chart_of_face[int(fp)] != ch) {
    return false;
  }
  const uint32_t e = k.edge_of(cc).i;
  return !view.is_seam(e) && !(e < added.size() && added[e]);
}

namespace {

/* one UV edge of a chart: an unordered pair of its UV vertices, and the
 * coedges (sides) that run along it */
struct Side {
  uint64_t key;    /* lo << 32 | hi, the ranks of its chart-local UV vertices */
  uint32_t coedge; /* the side's coedge */
  uint32_t slot;   /* its face slot, chart-local */
  bool operator<(const Side &o) const
  {
    return key != o.key ? key < o.key : coedge < o.coedge;
  }
};

struct UvEdge {
  uint32_t a, b;            /* chart-local UV vertices */
  uint32_t side0, side1;    /* indices into sides; side1 = kNone for a boundary edge */
  uint32_t users;           /* sides */
  uint32_t loop = graph::kNone; /* chart-local boundary loop, for a boundary edge */
  bool chart = false;       /* a chart edge (cut.h), so cutting it changes the chart */
};

struct ChartGraph {
  uint32_t u0 = 0, nu = 0, s0 = 0, nf = 0, nl = 0;
  util::Vector<Side> sides;
  util::Vector<UvEdge> edges;
  util::Vector<uint32_t> rank; /* per UV vertex: by (persistent ID, index) */
  util::Vector<uint32_t> by_rank; /* rank -> UV vertex */
  graph::Graph g;              /* primal: UV vertices, every UV edge; link = edge index */
};

void build_graph(const topo::ComplexBase &k, const LayoutView &view, std::span<const uint8_t> added,
                 const ChartSet &cs, uint32_t c, ChartGraph &out)
{
  const ChartView v = cs.chart(c);
  out.u0 = v.uv_begin;
  out.nu = v.uv_count();
  out.s0 = v.face_begin;
  out.nf = v.face_count();
  out.nl = v.loop_end - v.loop_begin;
  /* coedge -> corner, for this chart's corners */
  util::Vector<std::array<uint32_t, 2>> corner_of;
  for (uint32_t i = v.corner_begin; i < v.corner_end; i++) {
    corner_of.append({cs.corner_coedge[int(i)], i});
  }
  std::sort(corner_of.data(), corner_of.data() + corner_of.size());
  auto corner = [&](uint32_t co) -> uint32_t {
    const std::array<uint32_t, 2> key = {co, 0u};
    const auto *it = std::lower_bound(corner_of.data(), corner_of.data() + corner_of.size(), key);
    return it != corner_of.data() + corner_of.size() && (*it)[0] == co ? (*it)[1] : graph::kNone;
  };
  /* Edges are keyed and ordered by their ends' ranks, not by the UV vertex
   * indices: UV vertices are numbered in order of first appearance over the
   * corners, which follows the loop heads, so an index order would make the
   * cotree (and the adjacency order) depend on them (W18's loop-head probe). */
  graph::rank_by(
      out.nu,
      [&](uint32_t x, uint32_t y) {
        const auto ix = cs.uv_id[int(out.u0 + x)], iy = cs.uv_id[int(out.u0 + y)];
        return ix != iy ? ix < iy : x < y;
      },
      out.rank);
  out.by_rank.resize(int(out.nu));
  for (uint32_t u = 0; u < out.nu; u++) {
    out.by_rank[int(out.rank[int(u)])] = u;
  }
  out.sides.clear();
  for (uint32_t s = v.face_begin; s < v.face_end; s++) {
    for (uint32_t i = cs.face_corner_off[int(s)]; i < cs.face_corner_off[int(s) + 1]; i++) {
      const uint32_t co = cs.corner_coedge[int(i)];
      const uint32_t ni = corner(k.next(CoedgeRef(co)).i);
      if (ni == graph::kNone) {
        continue;
      }
      uint32_t a = out.rank[int(cs.corner_uv[int(i)] - v.uv_begin)], b = out.rank[int(cs.corner_uv[int(ni)] - v.uv_begin)];
      if (a == b) {
        continue;
      }
      if (a > b) {
        std::swap(a, b);
      }
      out.sides.append({(uint64_t(a) << 32) | b, co, s - v.face_begin});
    }
  }
  std::sort(out.sides.data(), out.sides.data() + out.sides.size());
  out.edges.clear();
  for (uint32_t i = 0; i < uint32_t(out.sides.size());) {
    uint32_t j = i + 1;
    while (j < uint32_t(out.sides.size()) && out.sides[int(j)].key == out.sides[int(i)].key) {
      j++;
    }
    UvEdge e;
    e.a = out.by_rank[int(out.sides[int(i)].key >> 32)];
    e.b = out.by_rank[int(out.sides[int(i)].key & 0xFFFFFFFFu)];
    e.side0 = i;
    e.side1 = j - i >= 2 ? i + 1 : graph::kNone;
    e.users = j - i;
    e.chart = e.users == 2 && is_chart_edge(k, view, added, cs, out.sides[int(i)].coedge);
    out.edges.append(e);
    i = j;
  }
  /* boundary loops: each loop segment's UV edge */
  for (uint32_t l = v.loop_begin; l < v.loop_end; l++) {
    const std::span<const uint32_t> lp = cs.loop(l);
    for (uint32_t i = 0; i < uint32_t(lp.size()); i++) {
      uint32_t a = out.rank[int(lp[i] - v.uv_begin)], b = out.rank[int(lp[(i + 1) % lp.size()] - v.uv_begin)];
      if (a > b) {
        std::swap(a, b);
      }
      const uint64_t key = (uint64_t(a) << 32) | b;
      uint32_t lo = 0, hi = uint32_t(out.edges.size());
      while (lo < hi) {
        const uint32_t mid = (lo + hi) / 2;
        const uint64_t mk = out.sides[int(out.edges[int(mid)].side0)].key;
        if (mk < key) {
          lo = mid + 1;
        }
        else {
          hi = mid;
        }
      }
      if (lo < uint32_t(out.edges.size()) && out.sides[int(out.edges[int(lo)].side0)].key == key) {
        out.edges[int(lo)].loop = l - v.loop_begin;
      }
    }
  }
  out.g.reset(out.nu);
  for (uint32_t ei = 0; ei < uint32_t(out.edges.size()); ei++) {
    const UvEdge &e = out.edges[int(ei)];
    const double3 &p = cs.uv_pos[int(out.u0 + e.a)], &q = cs.uv_pos[int(out.u0 + e.b)];
    const double w = std::sqrt((p[0] - q[0]) * (p[0] - q[0]) + (p[1] - q[1]) * (p[1] - q[1]) +
                               (p[2] - q[2]) * (p[2] - q[2]));
    out.g.add(e.a, e.b, w, ei);
  }
  out.g.finish();
}

/* the graph restricted to chart edges */
void chart_edge_graph(const ChartGraph &cg, graph::Graph &g)
{
  g.reset(cg.nu);
  for (const graph::Graph::Raw &r : cg.g.raw) {
    if (cg.edges[int(r.id)].chart) {
      g.add(r.a, r.b, r.w, r.id);
    }
  }
  g.finish();
}

uint32_t root_of(const ChartGraph &cg)
{
  uint32_t r = 0;
  for (uint32_t u = 1; u < cg.nu; u++) {
    if (cg.rank[int(u)] < cg.rank[int(r)]) {
      r = u;
    }
  }
  return r;
}

void emit(const topo::ComplexBase &k, const ChartGraph &cg, std::span<const uint32_t> edge_ids,
          util::Vector<uint32_t> &out)
{
  util::Vector<uint32_t> rows;
  for (const uint32_t ei : edge_ids) {
    const UvEdge &e = cg.edges[int(ei)];
    if (e.chart) {
      rows.append(k.edge_of(CoedgeRef(cg.sides[int(e.side0)].coedge)).i);
    }
  }
  rows.sort();
  for (int i = 0; i < rows.size(); i++) {
    if (i == 0 || rows[i] != rows[i - 1]) {
      out.append(rows[i]);
    }
  }
}

bool cut_path(const topo::ComplexBase &k, const ChartGraph &cg, util::Vector<uint32_t> &out)
{
  graph::Graph g;
  chart_edge_graph(cg, g);
  const std::span<const uint32_t> rank(cg.rank.data(), cg.rank.size());
  util::Vector<double> dist;
  util::Vector<uint32_t> pred, link, label;
  const uint32_t r = root_of(cg);
  graph::dijkstra(g, rank, std::span<const uint32_t>(&r, 1), dist, pred, link, label);
  const uint32_t a = graph::farthest(dist, rank);
  if (a == graph::kNone) {
    return false;
  }
  graph::dijkstra(g, rank, std::span<const uint32_t>(&a, 1), dist, pred, link, label);
  const uint32_t b = graph::farthest(dist, rank);
  if (b == graph::kNone || b == a) {
    return false;
  }
  util::Vector<uint32_t> path;
  for (uint32_t x = b; pred[int(x)] != graph::kNone; x = pred[int(x)]) {
    path.append(link[int(x)]);
  }
  if (path.size() == 1) {
    /* a one-edge slit changes nothing: extend from b by its lowest-ranked other neighbour */
    uint32_t best = graph::kNone, best_edge = graph::kNone;
    for (uint32_t e = g.off[int(b)]; e < g.off[int(b) + 1]; e++) {
      const uint32_t w = g.to[int(e)];
      if (w != a && (best == graph::kNone || cg.rank[int(w)] < cg.rank[int(best)])) {
        best = w;
        best_edge = g.link[int(e)];
      }
    }
    if (best_edge != graph::kNone) {
      path.append(best_edge);
    }
  }
  emit(k, cg, std::span<const uint32_t>(path.data(), path.size()), out);
  return path.size() > 0;
}

bool cut_graph(const topo::ComplexBase &k, const ChartGraph &cg, util::Vector<uint32_t> &out)
{
  const uint32_t ne = uint32_t(cg.edges.size());
  const std::span<const uint32_t> rank(cg.rank.data(), cg.rank.size());
  util::Vector<double> dist;
  util::Vector<uint32_t> pred, link, label;
  const uint32_t r = root_of(cg);
  graph::dijkstra(cg.g, rank, std::span<const uint32_t>(&r, 1), dist, pred, link, label);
  util::Vector<uint8_t> in_t, in_c;
  in_t.resize(int(ne));
  in_c.resize(int(ne));
  for (uint32_t u = 0; u < cg.nu; u++) {
    if (link[int(u)] != graph::kNone) {
      in_t[int(link[int(u)])] = 1;
    }
  }
  /* the dual: faces 0..nf-1, then the boundary loops */
  const uint32_t nd = cg.nf + cg.nl;
  graph::Graph d;
  d.reset(nd);
  for (uint32_t ei = 0; ei < ne; ei++) {
    const UvEdge &e = cg.edges[int(ei)];
    if (in_t[int(ei)]) {
      continue;
    }
    if (e.users == 2) {
      const uint32_t f0 = cg.sides[int(e.side0)].slot, f1 = cg.sides[int(e.side1)].slot;
      if (f0 != f1) {
        d.add(f0, f1, 1.0, ei);
      }
    }
    else if (e.users == 1 && e.loop != graph::kNone) {
      d.add(cg.sides[int(e.side0)].slot, cg.nf + e.loop, 1.0, ei);
    }
  }
  d.finish();
  util::Vector<uint8_t> seen;
  seen.resize(int(nd));
  util::Vector<uint32_t> queue;
  if (nd) {
    seen[0] = 1;
    queue.append(0);
  }
  for (int qi = 0; qi < queue.size(); qi++) {
    const uint32_t x = queue[qi];
    for (uint32_t e = d.off[int(x)]; e < d.off[int(x) + 1]; e++) {
      const uint32_t y = d.to[int(e)];
      if (!seen[int(y)]) {
        seen[int(y)] = 1;
        in_c[int(d.link[int(e)])] = 1;
        queue.append(y);
      }
    }
  }
  /* the cut graph: T and the edges in neither; prune degree-1 vertices */
  util::Vector<uint8_t> in_g;
  in_g.resize(int(ne));
  util::Vector<uint32_t> deg;
  deg.resize(int(cg.nu));
  for (uint32_t ei = 0; ei < ne; ei++) {
    if (in_t[int(ei)] || !in_c[int(ei)]) {
      in_g[int(ei)] = 1;
      deg[int(cg.edges[int(ei)].a)]++;
      deg[int(cg.edges[int(ei)].b)]++;
    }
  }
  queue.clear();
  for (uint32_t u = 0; u < cg.nu; u++) {
    if (deg[int(u)] == 1) {
      queue.append(u);
    }
  }
  for (int qi = 0; qi < queue.size(); qi++) {
    const uint32_t u = queue[qi];
    if (deg[int(u)] != 1) {
      continue;
    }
    for (uint32_t e = cg.g.off[int(u)]; e < cg.g.off[int(u) + 1]; e++) {
      const uint32_t ei = cg.g.link[int(e)];
      if (!in_g[int(ei)]) {
        continue;
      }
      in_g[int(ei)] = 0;
      deg[int(u)]--;
      const uint32_t w = cg.g.to[int(e)];
      if (--deg[int(w)] == 1) {
        queue.append(w);
      }
      break;
    }
  }
  util::Vector<uint32_t> ids;
  for (uint32_t ei = 0; ei < ne; ei++) {
    if (in_g[int(ei)]) {
      ids.append(ei);
    }
  }
  const int before = out.size();
  emit(k, cg, std::span<const uint32_t>(ids.data(), ids.size()), out);
  return out.size() > before;
}

bool cut_orient(const topo::ComplexBase &k, const ChartGraph &cg, const ChartSet &cs, util::Vector<uint32_t> &out)
{
  util::Vector<uint32_t> ids;
  for (uint32_t ei = 0; ei < uint32_t(cg.edges.size()); ei++) {
    const UvEdge &e = cg.edges[int(ei)];
    if (!e.chart) {
      continue;
    }
    const CoedgeRef c(cg.sides[int(e.side0)].coedge);
    const CoedgeRef p = k.radial_next(c);
    const int8_t sc = cs.face_sign[int(cs.slot_of_face[int(k.face_of(c).i)])];
    const int8_t sp = cs.face_sign[int(cs.slot_of_face[int(k.face_of(p).i)])];
    const int8_t want = int8_t(k.sense(c) != k.sense(p) ? sc : -sc);
    if (sp != want) {
      ids.append(ei);
    }
  }
  const int before = out.size();
  emit(k, cg, std::span<const uint32_t>(ids.data(), ids.size()), out);
  return out.size() > before;
}

} // namespace

CutKind plan_cut(const topo::ComplexBase &k, const LayoutView &view, std::span<const uint8_t> added,
                 const ChartSet &cs, uint32_t c, util::Vector<uint32_t> &edges)
{
  const ChartInfo &info = cs.info[int(c)];
  if (info.cls == ChartClass::Disk || info.cls == ChartClass::DiskWithHoles) {
    return CutKind::None;
  }
  ChartGraph cg;
  build_graph(k, view, added, cs, c, cg);
  switch (info.cls) {
    case ChartClass::NonOrientable: return cut_orient(k, cg, cs, edges) ? CutKind::Orient : CutKind::None;
    case ChartClass::Closed: return cut_path(k, cg, edges) ? CutKind::Path : CutKind::None;
    case ChartClass::Handles: return cut_graph(k, cg, edges) ? CutKind::CutGraph : CutKind::None;
    default: break;
  }
  return CutKind::None;
}

} // namespace ubertopo::uv
