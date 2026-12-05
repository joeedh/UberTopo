#include "ubertopo/csg/provenance.h"

#include <algorithm>
#include <cmath>

#include "litestl/util/map.h"

namespace ubertopo::csg {

namespace {

/* exact coordinates cut off at 2^-20, so that measures don't depend on the
 * compiler */
double coord(const Arrangement &a, uint32_t p, int axis)
{
  return double(floor_at(a.in.points[p], axis, 20));
}

double length(const Arrangement &a, uint32_t p, uint32_t q)
{
  double s = 0;
  for (int i = 0; i < 3; i++) {
    const double d = coord(a, q, i) - coord(a, p, i);
    s += d * d;
  }
  return std::sqrt(s);
}

template <typename P, typename O> double area(const Arrangement &a, const P &pts, const O &off)
{
  double n[3] = {0, 0, 0};
  for (int l = 0; l + 1 < int(off.size()); l++) {
    for (uint32_t i = off[l]; i < off[l + 1]; i++) {
      const uint32_t o = pts[0], p = pts[int(i)], q = pts[int(i + 1 < off[l + 1] ? i + 1 : off[l])];
      for (int c = 0; c < 3; c++) {
        const int u = (c + 1) % 3, v = (c + 2) % 3;
        n[c] += (coord(a, p, u) - coord(a, o, u)) * (coord(a, q, v) - coord(a, o, v)) -
                (coord(a, p, v) - coord(a, o, v)) * (coord(a, q, u) - coord(a, o, u));
      }
    }
  }
  return std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
}

/* sums of measures by source */
struct Totals {
  litestl::util::Map<uint64_t, double> sum;

  static uint64_t key(uint32_t leaf, uint32_t slot)
  {
    return (uint64_t(leaf) << 32) | slot;
  }
  void add(uint64_t k, double x)
  {
    double *t = sum.lookup_ptr(k);
    t ? void(*t += x) : void(sum.add(k, x));
  }
  double share(uint64_t k, double x) const
  {
    return x / *sum.lookup_ptr(k);
  }
};

/* a corner between corners x and y, at s along the segment from x to y: on
 * the edge of a coedge whose corners they are (or between), else nothing */
CornerSource between(const CornerSource &x, const CornerSource &y, double s)
{
  if (x.from == kNone || y.from == kNone) {
    return {};
  }
  auto make = [](uint32_t from, uint32_t next, double t) {
    return t <= 0   ? CornerSource{from, next, 0.0}
           : t >= 1 ? CornerSource{next, kNone, 0.0}
                    : CornerSource{from, next, t};
  };
  if (x.from == y.from) {
    return make(x.from, x.next, x.t + s * (y.t - x.t));
  }
  if (y.t == 0 && x.next == y.from) {
    return make(x.from, x.next, x.t + s * (1 - x.t));
  }
  if (x.t == 0 && y.next == x.from) {
    return make(y.from, y.next, y.t + (1 - s) * (1 - y.t));
  }
  return {};
}

/* the corners of the result's faces, from the polygons' (Input::corner_src) */
void find_corners(const Arrangement &a, const Result &result, const Names &names, Provenance &out)
{
  out.corners.clear();
  out.corner_off.clear();
  out.corner_off.append(0);
  /* polygons of one face are consecutive: by polygon, the first of its face */
  const auto &polygons = a.in.polygons;
  litestl::util::Vector<uint32_t> group;
  group.resize(int(polygons.size()));
  for (uint32_t s = 0; s < polygons.size(); s++) {
    const bool same = s > 0 && polygons[int(s)].leaf == polygons[int(s - 1)].leaf &&
                      polygons[int(s)].face == polygons[int(s - 1)].face;
    /* (sized first: append(group[s - 1]) would read freed memory when it grows) */
    group[int(s)] = same ? group[int(s - 1)] : s;
  }
  /* (group, point): its corner in Input::corner_src; the first one, of a point
   * a face has twice */
  litestl::util::Map<uint64_t, uint32_t> corner;
  for (uint32_t s = 0; s < polygons.size(); s++) {
    const Polygon &g = polygons[int(s)];
    if (g.corners == kNone) {
      continue;
    }
    for (uint32_t i = 0; i < g.pts.size(); i++) {
      corner.add((uint64_t(group[int(s)]) << 32) | g.pts[int(i)], g.corners + i);
    }
  }
  litestl::util::Map<uint64_t, uint32_t> edge_of; /* result edge, by its points */
  for (uint32_t x = 0; x < result.edges.size(); x++) {
    const ResultEdge &re = result.edges[int(x)];
    edge_of.add((uint64_t(re.a) << 32) | re.b, x);
  }
  auto corner_at = [&](uint32_t g, uint32_t p) {
    const uint32_t *c = corner.lookup_ptr((uint64_t(g) << 32) | p);
    return c ? a.in.corner_src[int(*c)] : CornerSource();
  };
  /* p on a source edge that the result edge p-q is on */
  auto on_edge = [&](uint32_t g, uint32_t p, uint32_t q) {
    const uint32_t *x = edge_of.lookup_ptr((uint64_t(std::min(p, q)) << 32) | std::max(p, q));
    if (!x || names.edge_src.size() <= *x) {
      return CornerSource();
    }
    auto from = [&](uint32_t i) {
      const SrcEdge &e = a.in.edges[int(i)];
      const uint32_t *ca = corner.lookup_ptr((uint64_t(g) << 32) | e.a);
      const uint32_t *cb = corner.lookup_ptr((uint64_t(g) << 32) | e.b);
      if (e.edge == kNone || !ca || !cb) {
        return CornerSource();
      }
      const double s = length(a, e.a, p) / length(a, e.a, e.b);
      return between(a.in.corner_src[int(*ca)], a.in.corner_src[int(*cb)], s);
    };
    CornerSource c;
    if (names.edge_src[int(*x)] != kNone) {
      c = from(names.edge_src[int(*x)]);
    }
    if (names.edge_also_off.size() > *x + 1) {
      for (uint32_t i = names.edge_also_off[int(*x)]; i < names.edge_also_off[int(*x + 1)] && c.from == kNone; i++) {
        c = from(names.edge_also[int(i)]);
      }
    }
    return c;
  };
  for (const ResultFace &r : result.faces) {
    const uint32_t g = group[int(r.source)];
    for (int l = 0; l + 1 < int(r.off.size()); l++) {
      const uint32_t b = r.off[l], n = r.off[l + 1] - b;
      for (uint32_t i = 0; i < n; i++) {
        const uint32_t p = r.pts[int(b + i)];
        CornerSource c = corner_at(g, p);
        if (c.from == kNone && !corner.contains((uint64_t(g) << 32) | p)) {
          c = on_edge(g, p, r.pts[int(b + (i + 1) % n)]);
          if (c.from == kNone) {
            c = on_edge(g, p, r.pts[int(b + (i + n - 1) % n)]);
          }
        }
        out.corners.append(c);
      }
    }
    out.corner_off.append(uint32_t(out.corners.size()));
  }
}

} // namespace

void find_provenance(const Arrangement &a, const Result &result, const Names &names, Provenance &out)
{
  out = Provenance();
  for (uint32_t i : names.vertex_src) {
    out.verts.append({});
    if (i != kNone) {
      const SrcVert &v = a.in.verts[int(i)];
      out.verts[int(out.verts.size()) - 1] = {v.leaf, v.vert};
    }
  }
  if (names.edge_src.size() > 0) {
    /* a source edge is as long as its pieces */
    Totals total;
    for (const SrcEdge &e : a.in.edges) {
      if (e.edge != kNone) {
        total.add(Totals::key(e.leaf, e.edge), length(a, e.a, e.b));
      }
    }
    for (uint32_t x = 0; x < names.edge_src.size(); x++) {
      const uint32_t i = names.edge_src[int(x)];
      out.edges.append({});
      if (i != kNone) {
        const SrcEdge &e = a.in.edges[int(i)];
        const ResultEdge &re = result.edges[int(x)];
        out.edges[int(x)] = {e.leaf, e.edge, total.share(Totals::key(e.leaf, e.edge), length(a, re.a, re.b))};
      }
    }
    out.also_off.append(0);
    for (uint32_t x = 0; x < names.edge_src.size(); x++) {
      const ResultEdge &re = result.edges[int(x)];
      for (uint32_t i = names.edge_also_off[int(x)]; i < names.edge_also_off[int(x + 1)]; i++) {
        const SrcEdge &e = a.in.edges[int(names.edge_also[int(i)])];
        out.also.append({e.leaf, e.edge, total.share(Totals::key(e.leaf, e.edge), length(a, re.a, re.b))});
      }
      out.also_off.append(uint32_t(out.also.size()));
    }
    find_corners(a, result, names, out);
  }
  Totals total;
  for (const Polygon &g : a.in.polygons) {
    total.add(Totals::key(g.leaf, g.face), area(a, g.pts, g.off));
  }
  for (const ResultFace &r : result.faces) {
    const Polygon &g = a.in.polygons[int(r.source)];
    out.faces.append({g.leaf, g.face, r.reversed,
                      r.whole ? 1.0 : total.share(Totals::key(g.leaf, g.face), area(a, r.pts, r.off))});
  }
}

void compose_provenance(const Provenance &before, const Provenance &first, std::span<const uint32_t> root,
                        const Arrangement &a, const Result &result, const Names &names, Provenance &out)
{
  out = Provenance();
  for (uint32_t i : names.vertex_src) {
    out.verts.append(i == kNone ? Provenance::Vertex() : before.verts[int(a.in.verts[int(i)].vert)]);
  }
  if (names.edge_src.size() > 0) {
    Totals total;
    auto source = [&](uint32_t x) {
      const uint32_t i = names.edge_src[int(x)];
      return i == kNone ? kNone : a.in.edges[int(i)].edge;
    };
    auto measure = [&](uint32_t x) { return length(a, result.edges[int(x)].a, result.edges[int(x)].b); };
    for (uint32_t x = 0; x < names.edge_src.size(); x++) {
      total.add(source(x), measure(x));
    }
    /* (what else it is on: what its sources are on besides, at its share) */
    out.also_off.append(0);
    auto also = [&](uint32_t s, double share, bool self) {
      auto add = [&](Provenance::Edge e) {
        const Provenance::Edge &first = out.edges[int(out.edges.size()) - 1];
        bool seen = e.leaf == kNone || (e.leaf == first.leaf && e.edge == first.edge);
        for (uint32_t i = out.also_off[int(out.also_off.size()) - 1]; i < out.also.size() && !seen; i++) {
          seen = out.also[int(i)].leaf == e.leaf && out.also[int(i)].edge == e.edge;
        }
        if (!seen) {
          e.part *= share;
          out.also.append(e);
        }
      };
      if (self) {
        add(before.edges[int(s)]);
      }
      if (before.also_off.size() > s + 1) {
        for (uint32_t i = before.also_off[int(s)]; i < before.also_off[int(s + 1)]; i++) {
          add(before.also[int(i)]);
        }
      }
    };
    for (uint32_t x = 0; x < names.edge_src.size(); x++) {
      const uint32_t s = source(x);
      Provenance::Edge e;
      double share = 1;
      if (s != kNone) {
        e = before.edges[int(s)];
        share = total.share(s, measure(x));
        e.part *= share;
      }
      out.edges.append(e);
      if (s != kNone) {
        also(s, share, false);
      }
      for (uint32_t i = names.edge_also_off[int(x)]; i < names.edge_also_off[int(x + 1)]; i++) {
        const uint32_t t = a.in.edges[int(names.edge_also[int(i)])].edge;
        if (t != kNone) {
          also(t, share, true);
        }
      }
      out.also_off.append(uint32_t(out.also.size()));
    }
    find_corners(a, result, names, out);
  }
  Totals total;
  for (uint32_t i = 0; i < result.faces.size(); i++) {
    total.add(root[i], area(a, result.faces[int(i)].pts, result.faces[int(i)].off));
  }
  for (uint32_t i = 0; i < result.faces.size(); i++) {
    const ResultFace &r = result.faces[int(i)];
    Provenance::Face f = first.faces[int(root[i])];
    f.part *= total.share(root[i], area(a, r.pts, r.off));
    out.faces.append(f);
  }
}

} // namespace ubertopo::csg
