#pragma once

/* Compares the corner solver of ops/chamfer with the exact check in chamfer_exact.h. */

#include <cmath>
#include <cstdio>
#include <optional>

#include "ubertopo/ops/chamfer/corner.h"

#include "chamfer_corners.h"
#include "../ut_test.h"

namespace chamfer_check {

using namespace ubertopo;
using ident::PersistentId;

inline PersistentId id_of(const char *kind, int i, uint32_t seed)
{
  return ident::derive(ident::tag::TestOnly, std::string_view(kind), i, seed);
}

/* The solver's input for an exact corner. The ids depend on @p seed only, so their order is random. */
inline ops::ChamferCorner input_of(const ex::Corner &c, uint32_t seed = 1)
{
  ops::ChamferCorner out;
  out.vertex = id_of("vertex", 0, seed);
  for (size_t i = 0; i < c.size(); i++) {
    ops::ChamferCorner::Face f;
    ops::ChamferCorner::Edge e;
    f.id = id_of("face", int(i), seed);
    e.id = id_of("edge", int(i), seed);
    for (size_t x = 0; x < 3; x++) {
      f.normal[x] = double(c.normal[i][x]);
      e.direction[x] = double(c.ray[i][x]);
    }
    e.selected = c.selected[i];
    if (e.selected) {
      e.distance[0] = c.distance(i, 0);
      e.distance[1] = c.distance(i, 1);
    }
    out.faces.append(f);
    out.edges.append(e);
  }
  return out;
}

inline void print(const ex::Corner &c)
{
  for (size_t i = 0; i < c.size(); i++) {
    fprintf(stderr, "    ray %lld %lld %lld  normal %lld %lld %lld  %s %lld %lld (%.3f %.3f) bend %d\n",
            (long long)c.ray[i][0], (long long)c.ray[i][1], (long long)c.ray[i][2], (long long)c.normal[i][0],
            (long long)c.normal[i][1], (long long)c.normal[i][2], c.selected[i] ? "selected" : "kept",
            (long long)c.foot[i][0], (long long)c.foot[i][1], c.distance(i, 0), c.distance(i, 1), c.bend(i));
  }
}

inline ops::CornerPlane plane_name(const ops::ChamferCorner &in, const ex::Entry &e)
{
  if (e.chamfer) {
    return {in.edges[e.source].id, ops::CornerPlaneKind::Chamfer};
  }
  ops::CornerPlane out{in.faces[e.faces[0]].id};
  for (const int f : e.faces) {
    out = std::min(out, ops::CornerPlane{in.faces[f].id});
  }
  return out;
}

/* The name of an end face's plane: the first kind that fits, with the smallest id. */
inline ops::CornerPlane end_name(const ex::Corner &c, const ops::ChamferCorner &in, const ex::Plane &plane)
{
  std::optional<ops::CornerPlane> out;
  for (const ex::End &e : ex::ends_of(c)) {
    if (!e.plane.same_as(plane)) {
      continue;
    }
    using Kind = ops::CornerPlaneKind;
    const ops::CornerPlane p{e.edge ? in.edges[e.source].id : in.faces[e.source].id,
                             e.edge ? (e.against ? Kind::EndAgainstEdge : Kind::EndAlongEdge)
                                    : (e.against ? Kind::EndAgainstFace : Kind::EndLikeFace)};
    if (!out || p.kind < out->kind || (p.kind == out->kind && p.id < out->id)) {
      out = p;
    }
  }
  return *out;
}

inline double largest_distance(const ex::Corner &c)
{
  double most = 0;
  for (size_t i = 0; i < c.size(); i++) {
    most = c.selected[i] ? std::max({most, c.distance(i, 0), c.distance(i, 1)}) : most;
  }
  return most;
}

/* Two faces in one plane are next to each other at the edge from a to b, which is a side of @p f. True if a shorter edge
 * between two other corners would divide what they cover, so that each still ends on its own edges. The points from @p
 * points on are the far ones. */
inline bool shorter_cut(const ex::World &w, int points, const ex::Face &f, const ex::Face &g, int a, int b)
{
  struct Parts {
    std::vector<int> first, far, last; /* around the face from one end of the edge to the other */
  };
  const auto parts = [&](const std::vector<int> &at, int from) {
    Parts out;
    const size_t n = at.size(), start = size_t(std::find(at.begin(), at.end(), from) - at.begin());
    for (size_t i = 0; i < n; i++) {
      const int p = at[(start + i) % n];
      (p >= points ? out.far : out.far.empty() ? out.first : out.last).push_back(p);
    }
    return out;
  };
  const Parts x = parts(f.at, b), y = parts(g.at, a);
  const auto together = [](std::vector<int> p, const std::vector<int> &q, size_t from = 0) {
    p.insert(p.end(), q.begin() + std::ptrdiff_t(from), q.end());
    return p;
  };
  /* the outline of both: one part goes through a, the other one through b */
  const std::vector<int> one = together(x.last, y.first, 1), two = together(y.last, x.first, 1);
  const double length = ex::distance(w[a], w[b]);
  for (size_t p = 0; p < one.size(); p++) {
    for (size_t q = 0; q < two.size(); q++) {
      if (one[p] == two[q] || ex::distance(w[one[p]], w[two[q]]) > length * (1 - 1e-6)) {
        continue;
      }
      const auto head = [](const std::vector<int> &v, size_t to) {
        return std::vector<int>(v.begin(), v.begin() + std::ptrdiff_t(to) + 1);
      };
      const ex::Face h{f.plane, together(together(x.far, head(one, p)), two, q)},
          i{g.plane, together(together(y.far, head(two, q)), one, p)};
      if (w.simple(h) && w.simple(i) && !w.cross_each_other(h, i)) {
        return true;
      }
    }
  }
  return false;
}

/* The entry of the ring that each face and each chamfer belongs to. */
struct Entries {
  std::vector<ex::Entry> ring;
  std::vector<const ex::Entry *> of_face, of_chamfer;

  explicit Entries(const ex::Corner &c) : ring(ex::ring_of(c)), of_face(c.size()), of_chamfer(c.size())
  {
    for (const ex::Entry &e : ring) {
      if (e.chamfer) {
        of_chamfer[size_t(e.source)] = &e;
      }
      for (const int f : e.faces) {
        of_face[size_t(f)] = &e;
      }
    }
  }
};

/* An end face or a face of a patch. */
template <typename P> struct Closing {
  ops::CornerPlane name;
  std::vector<int> at;
  /* Holds the face itself. A nearly flat face is covered by triangles instead. */
  std::vector<ex::FaceIn<P>> parts;
};

/* The outlines of a way as polygons that are closed with far points. The names of closing faces come last. */
struct Polygons {
  std::vector<ex::Face> faces;
  std::vector<ops::CornerPlane> names;

  const ex::Face &of(const ops::CornerPlane &name) const
  {
    return faces[size_t(std::find(names.begin(), names.end(), name) - names.begin())];
  }
};

/* Checks the outlines and the new edges of a way: null if all is well. @p w must start with the points of the way,
 * under the same numbers. */
template <typename P>
const char *wrong_outlines(const ex::Corner &c, const Entries &entries, const ops::ChamferCorner &in,
                           const ops::CornerWay &way, ex::World &w, const std::vector<Closing<P>> &closing, Polygons &out)
{
  const int k = int(c.size());
  const int points = int(way.points.size());
  std::vector<ex::Face> &polygons = out.faces;
  std::vector<ops::CornerPlane> &names = out.names;
  size_t corners = 0;
  const auto named = [&](const auto &from, const ops::CornerPlane &name) {
    corners += from.size();
    return from.size() > 0 && std::all_of(from.begin(), from.end(), [&](auto p) {
             return int(p) < points && std::count(way.points[int(p)].planes.begin(), way.points[int(p)].planes.end(), name);
           });
  };
  /* the first and last point of an outline lie on the lines of its edges */
  const auto on_line = [&](int point, size_t edge, int s) {
    if (c.selected[edge]) {
      const size_t f = s == 0 ? (edge + size_t(k) - 1) % size_t(k) : edge;
      return side(entries.of_chamfer[edge]->plane, w[point]) == 0 && side(entries.of_face[f]->plane, w[point]) == 0;
    }
    const ex::B3 r = ex::cross(w[point].x, ex::big(c.ray[edge]));
    return r[0].sign() == 0 && r[1].sign() == 0 && r[2].sign() == 0;
  };
  const auto ray_end = [&](size_t i, int s) {
    return c.selected[i] ? ex::far_point(c.square(i, s), c.foot[i][size_t(s)], c.ray[i])
                         : ex::far_point({0, 0, 0}, 0, c.ray[i]);
  };
  for (int i = 0; i < k; i++) {
    const size_t a = size_t(i), b = size_t((i + 1) % k);
    ex::Face f;
    f.plane = entries.of_face[a]->plane;
    f.at.push_back(w.add(ray_end(a, 1)));
    std::vector<I3> dirs;
    ex::sweep(f.plane.n, c.ray[a], c.ray[b], dirs);
    for (const I3 d : dirs) {
      f.at.push_back(w.add(ex::far_point({0, 0, 0}, 0, d)));
    }
    f.at.push_back(w.add(ray_end(b, 0)));
    const ops::CornerPlane name{in.faces[i].id};
    if (!named(way.faces[i], name)) {
      return "a face's outline";
    }
    f.at.insert(f.at.end(), way.faces[i].begin(), way.faces[i].end());
    if (!on_line(int(way.faces[i][0]), b, 0) || !on_line(f.at.back(), a, 1)) {
      return "a face's outline doesn't end on its edges";
    }
    polygons.push_back(f);
    names.push_back(name);
    if (!c.selected[a]) {
      if (way.chamfers[i].size() > 0) {
        return "a chamfer on an edge that isn't selected";
      }
      continue;
    }
    ex::Face h;
    h.plane = entries.of_chamfer[a]->plane;
    h.at = {w.add(ray_end(a, 0)), w.add(ray_end(a, 1))};
    const ops::CornerPlane chamfer{in.edges[i].id, ops::CornerPlaneKind::Chamfer};
    if (!named(way.chamfers[i], chamfer)) {
      return "a chamfer's outline";
    }
    h.at.insert(h.at.end(), way.chamfers[i].begin(), way.chamfers[i].end());
    if (!on_line(int(way.chamfers[i][0]), a, 1) || !on_line(h.at.back(), a, 0)) {
      return "a chamfer's outline doesn't end on its contact lines";
    }
    polygons.push_back(h);
    names.push_back(chamfer);
  }
  for (const ex::Face &f : polygons) {
    if (!w.simple(f)) {
      return "an outline isn't simple";
    }
  }
  for (size_t i = 0; i < polygons.size(); i++) {
    for (size_t j = 0; j < i; j++) {
      if (w.cross_each_other(polygons[i], polygons[j])) {
        return "two faces cross";
      }
    }
  }
  std::vector<std::vector<int>> outlines;
  for (const ex::Face &f : polygons) {
    outlines.push_back(f.at);
  }
  for (size_t i = 0; i < closing.size(); i++) {
    if (!named(closing[i].at, closing[i].name)) {
      return "the outline of an end face or a patch";
    }
    for (const ex::FaceIn<P> &f : closing[i].parts) {
      if (!w.simple(f)) {
        return "the outline of an end face or a patch isn't simple";
      }
      for (const ex::Face &g : polygons) {
        if (w.cross_each_other(f, g)) {
          return "an end face or a patch crosses another face";
        }
      }
      for (size_t j = 0; j < i; j++) {
        for (const ex::FaceIn<P> &g : closing[j].parts) {
          if (w.cross_each_other(f, g)) {
            return "two faces of a patch cross";
          }
        }
      }
    }
    names.push_back(closing[i].name);
    outlines.push_back(closing[i].at);
  }
  for (const ops::CornerWay::Point &q : way.points) {
    corners -= q.planes.size();
  }
  if (corners != 0) {
    return "a point names a plane that doesn't have it";
  }
  std::vector<bool> finite(w.points.size(), false);
  std::fill(finite.begin(), finite.begin() + points, true);
  if (!ex::World::one_fan_each(outlines, finite)) {
    return "a point without one fan";
  }

  /* the list of new edges */
  size_t edges = 0;
  for (size_t i = 0; i < outlines.size(); i++) {
    for (size_t x = 0; x < outlines[i].size(); x++) {
      const int a = outlines[i][x], b = outlines[i][(x + 1) % outlines[i].size()];
      if (a >= points || b >= points || a > b) {
        continue;
      }
      edges++;
      bool listed = false;
      for (const ops::CornerWay::Edge &e : way.new_edges) {
        for (size_t j = 0; j < outlines.size(); j++) {
          listed = listed || (int(e.a) == a && int(e.b) == b && e.left == names[i] && e.right == names[j] && j != i &&
                              ex::World::has_edge(outlines[j], a, b));
        }
      }
      if (!listed) {
        return "a new edge isn't listed";
      }
    }
  }
  if (edges != way.new_edges.size()) {
    return "the number of new edges";
  }
  return nullptr;
}

/* Checks one solver way as exact polygons. Returns null on success and otherwise describes the fault. */
inline const char *wrong_with(const ex::Corner &c, const ops::ChamferCorner &in, const ops::CornerWay &way)
{
  const int k = int(c.size());
  const Entries entries(c);
  const std::vector<ex::Entry> &ring = entries.ring;
  std::optional<ex::Entry> end;
  if (way.end.size() > 0) {
    for (const ex::End &e : ex::ends_of(c)) {
      if (end_name(c, in, e.plane) == way.end_plane) {
        end.emplace();
        end->plane = e.plane;
      }
    }
    if (!end) {
      return "an unknown end face";
    }
    const double l = std::sqrt(double(dot(end->plane.n, end->plane.n)));
    for (size_t x = 0; x < 3; x++) {
      if (std::fabs(double(end->plane.n[x]) / l - way.end_normal[x]) > 1e-9) {
        return "the end face's normal";
      }
    }
  }
  const auto entry_of = [&](const ops::CornerPlane &p, int &index) -> const ex::Entry * {
    if (end && p == way.end_plane) {
      return &*end;
    }
    for (int i = 0; i < k && !p.is_end(); i++) {
      if (p.is_chamfer() ? in.edges[i].id == p.id : in.faces[i].id == p.id) {
        index = i;
        return p.is_chamfer() ? entries.of_chamfer[size_t(i)] : entries.of_face[size_t(i)];
      }
    }
    return nullptr;
  };
  const double far_off = std::ldexp(largest_distance(c), ex::kFine);
  if (int(way.faces.size()) != k || int(way.chamfers.size()) != k) {
    return "the number of outlines";
  }

  /* the exact points */
  ex::World w;
  std::vector<int> number; /* the exact point of each point */
  std::set<std::vector<ops::CornerPlane>> plane_sets;
  for (const ops::CornerWay::Point &p : way.points) {
    std::vector<const ex::Entry *> planes;
    std::set<int> faces;
    std::vector<ops::CornerPlane> set;
    for (const ops::CornerPlane &q : p.planes) {
      int index = -1;
      const ex::Entry *e = entry_of(q, index);
      if (!e) {
        return "a point names an unknown plane";
      }
      if (q.kind == ops::CornerPlaneKind::Face) {
        faces.insert(index);
      }
      planes.push_back(e);
      set.push_back(q);
    }
    if (!plane_sets.insert(set).second) {
      return "two points with the same planes";
    }
    /* a point may be a billionth of the largest distance from where it was computed, because close points are merged */
    const auto fits = [&](const ex::Point &x) {
      for (int i = 0; i < 3; i++) {
        const double size = std::max({std::fabs(x.f[0]), std::fabs(x.f[1]), std::fabs(x.f[2])});
        if (std::fabs(x.f[i] - std::ldexp(p.at[i], ex::kFine)) > 1e-7 * size + 2e-9 * far_off) {
          return false;
        }
      }
      return std::all_of(planes.begin(), planes.end(), [&](const ex::Entry *e) { return side(e->plane, x) == 0; });
    };
    std::optional<ex::Point> at;
    ex::Point x;
    for (size_t a = 0; a < planes.size() && !at; a++) {
      for (size_t b = 0; b < a && !at; b++) {
        for (size_t d = 0; d < b && !at; d++) {
          if (meet(planes[a]->plane, planes[b]->plane, planes[d]->plane, x) && fits(x)) {
            at = x;
          }
        }
      }
    }
    /* on an edge between two faces in one plane */
    for (const int f : faces) {
      const I3 r = c.ray[size_t(f)];
      if (at || c.bend(size_t(f)) != 0 || !faces.count((f + k - 1) % k)) {
        continue;
      }
      for (const ex::Entry *e : planes) {
        const int64_t d = dot(e->plane.n, r);
        if (d != 0 && !at) {
          x = ex::Point({ex::big(r[0]) * e->plane.d, ex::big(r[1]) * e->plane.d, ex::big(r[2]) * e->plane.d}, ex::big(d));
          if (fits(x)) {
            at = x;
          }
        }
      }
    }
    /* on an edge that goes straight through, closest to the vertex */
    for (size_t a = 0; a < planes.size() && !at; a++) {
      for (size_t b = 0; b < a && !at; b++) {
        if (ex::Enumerator::nearest(planes[a]->plane, planes[b]->plane, x) && fits(x)) {
          at = x;
        }
      }
    }
    x = ex::Point(ex::big(I3{0, 0, 0}), ex::big(1));
    if (!at && fits(x)) {
      at = x;
    }
    if (!at) {
      return "a point isn't where its planes meet";
    }
    if (at->x[0].sign() == 0 && at->x[1].sign() == 0 && at->x[2].sign() == 0 && (p.at[0] || p.at[1] || p.at[2])) {
      return "a point is only close to the vertex";
    }
    number.push_back(w.add(*at));
    if (number.back() != int(number.size()) - 1) {
      return "two points at one place";
    }
  }

  /* the outlines */
  std::vector<Closing<ex::Plane>> closing;
  if (end) {
    closing.push_back({way.end_plane, {way.end.begin(), way.end.end()}, {}});
    closing[0].parts.push_back({end->plane, closing[0].at});
  }
  const int points = int(way.points.size());
  Polygons polygons;
  if (const char *why = wrong_outlines(c, entries, in, way, w, closing, polygons)) {
    return why;
  }

  /* Their length. Neighbours in the ring don't count: an edge that divides faces in one plane can cut the line between them
   * into an old and a new part. Neither do edges inside a group of faces in one plane. */
  const auto apart = [&](int a, int b) { return std::ldexp(ex::distance(w[a], w[b]), -ex::kFine); };
  double length = 0;
  const ops::CornerWay::Edge *cut = nullptr;
  for (const ops::CornerWay::Edge &e : way.new_edges) {
    int index = -1;
    const ex::Entry *left = entry_of(e.left, index), *right = entry_of(e.right, index);
    if (left == right) {
      continue;
    }
    if ((!end || (left != &*end && right != &*end))) {
      const auto off = (left - ring.data() - (right - ring.data()) + std::ptrdiff_t(ring.size())) % std::ptrdiff_t(ring.size());
      if (off == 1 || off == std::ptrdiff_t(ring.size()) - 1) {
        continue;
      }
    }
    length += apart(int(e.a), int(e.b));
    if (left->plane.same_as(right->plane)) {
      cut = &e;
    }
  }
  if (std::fabs(length - way.length) > 1e-7 * std::max(length, largest_distance(c))) {
    return "the length of the new edges";
  }
  bool groups = false;
  for (int i = 0; i < k; i++) {
    groups = groups || c.bend(size_t(i)) == 0;
  }
  if (way.joined == 1 && !groups) {
    if (!cut) {
      return "joined faces without an edge between them";
    }
    if (shorter_cut(w, points, polygons.of(cut->left), polygons.of(cut->right), int(cut->a), int(cut->b))) {
      return "a joined face could be divided by a shorter edge";
    }
  }
  return nullptr;
}

struct Tally {
  uint32_t corners = 0, none = 0, several = 0, joined = 0, ends = 0, ends_joined = 0, far = 0, crossing = 0, points = 0,
           most_ways = 0;
  double reach = 0;

  void print(const char *what) const
  {
    printf("  %s: %u corners, %u with several ways (at most %u), %u joined, %u with an end face because there was no other "
           "way (%u of them joined), %u to reach less, %u refused; reach %.2f, %u points; %u others cross\n",
           what, corners, several, most_ways, joined, ends, ends_joined, far, none, reach, points, crossing);
  }
};

struct NameLess {
  bool operator()(const ops::CornerWayName &a, const ops::CornerWayName &b) const
  {
    return std::lexicographical_compare(a.begin(), a.end(), b.begin(), b.end());
  }
};

/* Solves a corner and compares everything with the exact answer. Returns false if something differs. */
inline bool same_answer(const ex::Corner &c, uint32_t seed, const char *what, Tally *tally = nullptr,
                        ops::CornerSolution *out = nullptr)
{
  const ops::ChamferCorner in = input_of(c, seed);
  const ops::CornerSolution s = ops::solve_corner(in);
  if (out) {
    *out = s;
  }
  const auto fail = [&](const char *why) {
    fprintf(stderr, "  %s, ids %u: %s (%s)\n", what, seed, why, s.message.c_str());
    print(c);
    UT_CHECK(false);
    return false;
  };
  if (!ex::original_valid(c)) {
    if (tally) {
      tally->crossing++;
    }
    return s.code == ops::CornerCode::FacesCross || fail("the faces cross, but it was solved");
  }
  ex::Enumerator all(c);
  const auto names_of = [&](const ex::Ways &ways) {
    std::map<ops::CornerWayName, double, NameLess> names;
    for (const auto &[n, reach] : ways.names) {
      ops::CornerWayName name;
      const auto plane = [&](int i) {
        const int k = int(all.ring().size());
        return i < k ? plane_name(in, all.ring()[size_t(i)]) : end_name(c, in, all.ends()[size_t(i - k)].plane);
      };
      for (const std::array<int, 2> &p : n) {
        const ops::CornerPlane a = plane(p[0]), b = plane(p[1]);
        name.append(a < b ? ops::CornerPlanePair{a, b} : ops::CornerPlanePair{b, a});
      }
      if (reach > ops::kMostReach * largest_distance(c)) {
        continue;
      }
      name.sort([](const ops::CornerPlanePair &p, const ops::CornerPlanePair &q) { return p < q ? -1 : q < p ? 1 : 0; });
      names.emplace(name, reach);
    }
    return names;
  };
  const double largest = largest_distance(c);

  /* the ways without an end face: they come last */
  const ex::Ways plain = all.run();
  const auto plain_names = names_of(plain);
  const int listed = int(s.ways.size()), ends = std::max(0, listed - int(plain_names.size()));
  double reach = plain_names.empty() ? HUGE_VAL : 0;
  if (!plain_names.empty() && s.ok() && listed > 0) {
    const auto best = plain_names.find(s.ways[ends < listed ? ends : 0].name);
    if (best == plain_names.end()) {
      if (plain.joined == 0) {
        return fail("the best way without an end face is unknown");
      }
      reach = s.ways[ends].reach; /* the names of joined planes can differ */
    }
    else {
      reach = best->second;
    }
  }
  ex::Ways end;
  if (reach > ops::kFarReach * largest) {
    end = all.run(true, reach * (1 - 1e-6));
  }
  const auto end_names = names_of(end);
  if (tally) {
    tally->corners++;
    tally->none += plain_names.empty() && end_names.empty();
    tally->several += plain_names.size() + end_names.size() > 1;
    tally->most_ways = std::max(tally->most_ways, uint32_t(plain_names.size() + end_names.size()));
    tally->joined += !plain_names.empty() && plain.joined > 0;
    tally->ends += plain_names.empty() && !end_names.empty();
    tally->ends_joined += plain_names.empty() && !end_names.empty() && end.joined > 0;
    tally->far += !plain_names.empty() && !end_names.empty();
  }
  if (plain_names.empty() && end_names.empty()) {
    return s.code == ops::CornerCode::NoWay || fail("there is no way, but it was solved");
  }
  if (!s.ok()) {
    return fail("refused, but there is a way");
  }
  if (listed != int(plain_names.size() + end_names.size())) {
    fprintf(stderr, "  %d ways instead of %d and %d with an end face\n", listed, int(plain_names.size()),
            int(end_names.size()));
    return fail("the number of ways");
  }
  double length = 0;
  for (int i = 0; i < listed; i++) {
    const ops::CornerWay &w = s.ways[i];
    const bool has_end = i < ends;
    if ((w.end.size() > 0) != has_end) {
      return fail("the end faces aren't first");
    }
    const ex::Ways &from = has_end ? end : plain;
    const auto &names = has_end ? end_names : plain_names;
    /* joins of three planes are listed under their smallest id by both */
    if (int(w.joined) != from.joined) {
      return fail("the number of joined planes");
    }
    const auto known = names.find(w.name);
    if (from.joined == 0 && known == names.end()) {
      return fail("a way with another name");
    }
    if (known != names.end() && std::fabs(known->second - w.reach) > 1e-7 * known->second) {
      return fail("a way's reach");
    }
    if (const char *why = wrong_with(c, in, w)) {
      return fail(why);
    }
    if (i > 0 && i != ends && w.length < length * (1 - 1e-5)) {
      return fail("the order of the ways");
    }
    length = w.length;
  }
  if (tally) {
    tally->reach = std::max(tally->reach, s.ways[0].reach / largest);
    tally->points = std::max(tally->points, uint32_t(s.ways[0].points.size()));
  }
  return true;
}

} // namespace chamfer_check
