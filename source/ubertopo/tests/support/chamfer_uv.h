#pragma once

/* For the tests of what ops::chamfer does with UVs: a linear map on each face, and a check of all corners afterwards. */

#include <cstring>
#include <random>

#include "chamfer_values.h"

namespace chamfer_test {

using litestl::math::float2;
using ops::ChamferMaterial;

/* A map from the plane of a face to UVs that keeps lengths. Each face has its own, so every edge is a seam. */
struct FaceMap {
  D3 u, v;
  double at[2];
  double2 operator()(const D3 &p) const
  {
    return double2(dot(u, p) + at[0], dot(v, p) + at[1]);
  }
};
inline FaceMap map_of(const FaceShape &s, uint32_t seed)
{
  std::mt19937 rng(seed);
  const D3 n = unit(s.normal), a = unit(cross(n, std::fabs(n[0]) < 0.8 ? D3{1, 0, 0} : D3{0, 1, 0})), b = cross(n, a);
  const double angle = double(rng() % 6283) / 1000, c = std::cos(angle), d = std::sin(angle);
  const double x = double(rng() % 100) / 7, y = double(rng() % 100) / 9;
  const auto mix = [&](double s, double t) { return plus(D3{a[0] * s, a[1] * s, a[2] * s}, b, t); };
  return {mix(c, d), mix(-d, c), {x, y}};
}

inline double2 minus(const double2 &a, const double2 &b)
{
  return double2(a[0] - b[0], a[1] - b[1]);
}
inline double size(const double2 &a)
{
  return std::sqrt(a[0] * a[0] + a[1] * a[1]);
}
/* Twice the area that UVs enclose, negative if they are mirrored. */
inline double enclosed(const std::vector<double2> &p)
{
  double out = 0;
  for (size_t i = 0; i < p.size(); i++) {
    const double2 &a = p[i], &b = p[(i + 1) % p.size()];
    out += a[0] * b[1] - a[1] * b[0];
  }
  return out;
}

/**
 * How far UVs can be from where the corner's place says. A corner's values come from its place along an edge or in a
 * triangle, but its place was rounded: across the edge by up to a step, which the UVs don't follow. On an unfolded face,
 * both the contact line and the corner are off. The solver's own numbers are off by 1e-9 at most. Weights below 1e-9 are left
 * out, which moves a UV by up to 1e-9 of the face's size.
 */
template <geom::CoordType C> constexpr double uv_slack()
{
  return 4 * slack<C>() + 2e-8;
}

/* How often something happened, so that a test can say that it had such cases. */
struct Seen {
  int longer = 0, holes = 0, ends = 0, unfolded = 0, other_side = 0;
  /* patches, those of several faces, the most corners of one that is a single face, triangles with a fourth corner on a side,
   * patches whose chamfer follows another face, and those without an edge beside that chamfer */
  int patches = 0, divided = 0, most = 0, fourth = 0, patch_other_side = 0, none = 0;
};

/* Gives each face a map of its own. Its corners have that map's values in the columns "exact" and "uv". */
template <geom::CoordType C> std::map<PersistentId, FaceMap> add_uvs(topo::Complex<C> &k)
{
  std::map<PersistentId, FaceMap> maps;
  uint32_t n = 0;
  for (const auto &[id, f] : picture<C>(k).faces) {
    maps[id] = map_of(f, n++);
  }
  auto &exact = column<double2>(k, Grp::Coedges, "exact");
  auto &uv = column<float2>(k, Grp::Coedges, "uv");
  each_corner(k, [&](PersistentId f, PersistentId, CoedgeRef c) {
    const double2 x = maps.at(f)(place<C>(k, k.start_vert(c)));
    exact.set(c.i, x);
    uv.set(c.i, float2(float(x[0]), float(x[1])));
  });
  return maps;
}

/* A face as it is now: its corners in order, with their places and UVs. */
struct UvFace {
  std::vector<PersistentId> verts;
  std::vector<D3> places;
  std::vector<double2> exact;
  std::vector<float2> uv;

  size_t size() const
  {
    return verts.size();
  }
  /* The place of the edge from vertex @p a to @p b in the outline, or size(). */
  size_t edge(PersistentId a, PersistentId b) const
  {
    for (size_t i = 0; i < size(); i++) {
      if (verts[i] == a && verts[(i + 1) % size()] == b) {
        return i;
      }
    }
    return size();
  }
  bool same(size_t i, const UvFace &f, size_t j) const
  {
    return std::memcmp(&exact[i], &f.exact[j], sizeof exact[i]) == 0 && std::memcmp(&uv[i], &f.uv[j], sizeof uv[i]) == 0;
  }
  /* The largest difference between a length in the UVs and in space. */
  double stretched() const
  {
    double worst = 0;
    for (size_t i = 0; i < size(); i++) {
      for (size_t j = 0; j < i; j++) {
        worst = std::max(worst, std::fabs(chamfer_test::size(minus(exact[i], exact[j])) - len(sub(places[i], places[j]))));
      }
    }
    return worst;
  }
  /* Wide enough that rounding can't turn it over. */
  bool wide(double off) const
  {
    D3 area{0, 0, 0};
    double around = 0;
    for (size_t i = 0; i < size(); i++) {
      const D3 &p = places[i], &q = places[(i + 1) % size()];
      area = plus(area, cross(sub(p, places[0]), sub(q, places[0])));
      around += len(sub(q, p));
    }
    return len(area) > 8 * off * around;
  }
};
template <geom::CoordType C> UvFace uv_face(const Body<C> &b, PersistentId face)
{
  UvFace out;
  const auto &exact = column_of<double2>(b.k, Grp::Coedges, "exact");
  const auto &uv = column_of<float2>(b.k, Grp::Coedges, "uv");
  b.k.for_each_loop(b.face(face), [&](topo::LoopRef l) {
    if (out.verts.empty()) {
      b.k.for_each_coedge(l, [&](CoedgeRef c) {
        out.verts.push_back(b.k.vert_id(b.k.start_vert(c)));
        out.places.push_back(place<C>(b.k, b.k.start_vert(c)));
        out.exact.push_back(exact[c.i]);
        out.uv.push_back(uv[c.i]);
      });
    }
  });
  return out;
}

/* What is wrong with the UVs of a patch, or null: each of its faces keeps its lengths and isn't mirrored, they are one piece,
 * and the piece lies beside the chamfer that the rule in chamfer.h names. That leaves only one place for each corner. @p cuts
 * are the chamfers' planes in the order of the result, and @p from is the corner's setting. */
template <geom::CoordType C>
const char *wrong_patch(const Body<C> &b, const Picture &before, const std::map<PersistentId, FaceMap> &maps,
                        const std::vector<Cut> &cuts, const ops::ChamferResult &r, const ops::ChamferResult::Corner &c,
                        ChamferMaterial::From from, Seen &seen)
{
  std::vector<Voter<PersistentId>> voters; /* without a material column, the followed faces count */
  for (size_t i = 0; i < r.chamfers.size(); i++) {
    const EdgeShape &e = before.edges.at(r.chamfers[i].edge);
    if (e.ends[0] == c.vertex || e.ends[1] == c.vertex) {
      const PersistentId f = from == ChamferMaterial::From::SideA   ? cuts[i].face[0] :
                             from == ChamferMaterial::From::SideB ? cuts[i].face[1] :
                                                                      r.chamfers[i].follows;
      voters.push_back({r.chamfers[i].edge, cuts[i].area(), f, f, i});
    }
  }
  const Vote<PersistentId> vote = count_votes(voters);
  const FaceMap &map = maps.at(vote.follows);
  const Cut &cut = cuts[vote.chamfer];
  const size_t side = cut.face[0] == vote.follows ? 0 : 1;
  const double front = enclosed(uv_face(b, vote.follows).exact);

  std::vector<UvFace> faces;
  for (const auto &x : c.closing) {
    if (!(x.follows == vote.follows)) {
      return "it follows another face";
    }
    faces.push_back(uv_face(b, x.face));
    const UvFace &f = faces.back();
    if (f.stretched() > 2 * uv_slack<C>()) {
      return "a length has changed";
    }
    if (f.wide(slack<C>()) && (enclosed(f.exact) > 0) != (front > 0)) {
      return "a face is mirrored";
    }
    bool fourth = false;
    for (size_t i = 0; i < f.size(); i++) {
      const D3 p = sub(f.places[(i + 1) % f.size()], f.places[i]), q = sub(f.places[(i + 2) % f.size()], f.places[i]);
      fourth = fourth || (f.size() == 4 && len(cross(p, q)) < 4 * slack<C>() * len(q));
    }
    seen.fourth += fourth && c.closing.size() > 1;
  }
  size_t inner = 0;
  for (const UvFace &f : faces) {
    for (const UvFace &g : faces) {
      for (size_t i = 0; i < f.size(); i++) {
        const size_t j = g.edge(f.verts[(i + 1) % f.size()], f.verts[i]);
        if (j != g.size()) {
          inner++;
          if (!f.same(i, g, (j + 1) % g.size()) || !f.same((i + 1) % f.size(), g, j)) {
            return "it is torn";
          }
        }
      }
    }
  }
  if (inner != 2 * (faces.size() - 1)) {
    return "its faces aren't divided by diagonals";
  }

  /* the longest edge with the chamfer */
  const UvFace chamfer = uv_face(b, r.chamfers[vote.chamfer].face);
  const UvFace *beside = nullptr;
  size_t at = 0, on = 0;
  double longest = 0;
  for (const UvFace &f : faces) {
    for (size_t i = 0; i < f.size(); i++) {
      const PersistentId v = f.verts[i], w = f.verts[(i + 1) % f.size()];
      const size_t j = std::min(chamfer.edge(v, w), chamfer.edge(w, v));
      const double l = len(sub(f.places[(i + 1) % f.size()], f.places[i]));
      if (j != chamfer.size() && l > longest) {
        beside = &f, at = i, on = j;
        longest = l;
      }
    }
  }
  seen.patches++;
  seen.divided += faces.size() > 1;
  seen.most = std::max(seen.most, faces.size() == 1 ? int(faces[0].size()) : 0);
  seen.none += !beside;
  if (!beside) {
    return nullptr;
  }
  const bool follows = r.chamfers[vote.chamfer].follows == vote.follows;
  seen.patch_other_side += !follows;
  const auto expected = [&](const D3 &p) { return map(cut.unfolded(side, p)); };
  const size_t next = (at + 1) % beside->size();
  for (const size_t i : {at, next}) {
    if (size(minus(beside->exact[i], expected(beside->places[i]))) > 2 * uv_slack<C>()) {
      return "it isn't where its chamfer ends";
    }
    const size_t j = chamfer.verts[on] == beside->verts[i] ? on : (on + 1) % chamfer.size();
    if (follows && !beside->same(i, chamfer, j)) {
      return "it is torn off its chamfer";
    }
  }
  /* on the other side of that edge than the chamfer */
  const double2 a = beside->exact[at], d = minus(beside->exact[next], a);
  double sides[2] = {0, 0};
  for (size_t i = 0; i < beside->size(); i++) {
    const double2 e = minus(beside->exact[i], a);
    sides[0] += (d[0] * e[1] - d[1] * e[0]) / double(beside->size());
  }
  for (const D3 &p : chamfer.places) {
    const double2 e = minus(expected(p), a);
    sides[1] += (d[0] * e[1] - d[1] * e[0]) / double(chamfer.size());
  }
  const double sure = 8 * slack<C>() * size(d);
  if (std::fabs(sides[0]) > sure && std::fabs(sides[1]) > sure && (sides[0] > 0) == (sides[1] > 0)) {
    return "it lies on its chamfer";
  }
  return nullptr;
}

/* Chamfers a body with a linear map on each face, and checks the UVs of all corners of the result. @p edges gives the input,
 * and @p end is the setting for all its corners. False if it is refused. */
template <geom::CoordType C, typename Edges>
bool check_uvs(const Shape &s, const BuildHow &how, ops::ChamferCornerStyle style, ChamferMaterial::From end, const Edges &edges,
               const char *what, Seen &seen)
{
  using From = ChamferMaterial::From;
  std::map<PersistentId, FaceMap> maps;
  Body<C> body(s, how, true, [&](topo::Complex<C> &k) { maps = add_uvs(k); });
  UT_CHECK(body.built);
  body.style = style;
  const Picture before = picture<C>(body.k);
  std::vector<ChamferEdge> list = edges(body);
  std::vector<Cut> cuts;
  for (ChamferEdge &e : list) { /* where faces look inwards, side A has to be named */
    if (!e.side_a) {
      body.k.for_each_radial(e.edge, [&](CoedgeRef c) { e.side_a = body.k.face_of(c); });
    }
    cuts.push_back(cut_of<C>(before, body.k.edge_id(e.edge), body.k.face_id(e.side_a), e));
  }
  std::vector<ops::ChamferCornerMaterial> ends; /* the side that end faces and patches follow */
  if (end != From::Automatic) {
    std::set<uint32_t> at;
    for (const ChamferEdge &e : list) {
      for (const VertRef v : body.k.edge_verts(e.edge)) {
        at.insert(v.i);
      }
    }
    for (const uint32_t v : at) {
      ends.push_back({VertRef(v), {end, {}}});
    }
  }
  const auto r = checked<C>(body, list, what, {}, {}, ends);
  if (r.refusal != ChamferRefusal::None) {
    return false;
  }
  const Picture now = picture<C>(body.k);
  const auto exact = corner_values<double2>(body.k, "exact");
  const auto uv = corner_values<float2>(body.k, "uv");
  double worst = 0, worst_float = 0, worst_unfolded = 0;
  int off_line = 0, mirrored = 0;
  for (const auto &[key, x] : exact) {
    const float2 y = uv.at(key);
    worst_float = std::max(worst_float, size(minus(x, double2(y[0], y[1]))));
    if (maps.count(key.first)) {
      worst = std::max(worst, size(minus(x, maps.at(key.first)(now.verts.at(key.second)))));
    }
  }
  for (const auto &[id, e] : before.edges) {
    const auto it = now.edges.find(id);
    seen.longer += it != now.edges.end() && len(sub(it->second.at[1], it->second.at[0])) > len(sub(e.at[1], e.at[0])) + 0.01;
  }
  for (const auto &[id, f] : before.faces) {
    seen.holes += f.loops.size() > 1;
  }

  /* Chamfers and end faces: lengths, orientation, and for a chamfer the same values as the followed face where they touch.
   * An end face can touch that face too, but it is unfolded about its edge with the chamfer. */
  const auto check_unfolded = [&](PersistentId face, PersistentId follows, bool chamfer) {
    const UvFace f = uv_face(body, face);
    int shared = 0;
    for (size_t i = 0; i < f.size(); i++) {
      const auto it = exact.find({follows, f.verts[i]});
      if (it != exact.end()) {
        shared++;
        off_line += chamfer && (it->second != f.exact[i] || !(f.uv[i] == uv.at({follows, f.verts[i]})));
      }
    }
    worst_unfolded = std::max(worst_unfolded, f.stretched());
    const double area = len(shape_of<C>(body.k, body.face(face)).normal);
    mirrored += area > 1e-3 && (enclosed(f.exact) > 0) != (enclosed(uv_face(body, follows).exact) > 0);
    seen.unfolded++;
    return shared;
  };
  for (const auto &c : r.chamfers) {
    UT_CHECK(check_unfolded(c.face, c.follows, true) >= 2);
  }
  for (const auto &c : r.corners) {
    if (const auto end_face = chamfer_test::end_face(c); !(end_face.face == ident::kNoId)) {
      seen.ends++;
      check_unfolded(end_face.face, end_face.follows, false);
      /* It continues a chamfer that follows the same face. If the corner has another side, no chamfer may follow that one, but
       * where the end face and a chamfer touch it, the values agree. */
      bool joined = false;
      for (const auto &x : r.chamfers) {
        const bool other = !(x.follows == end_face.follows);
        int same = 0, apart = 0;
        for (const auto &[key, value] : exact) {
          if (key.first == end_face.face && exact.count({x.face, key.second})) {
            const auto it = exact.find({other ? end_face.follows : x.face, key.second});
            same += it != exact.end() && it->second == value;
            apart += it != exact.end() && it->second != value;
          }
        }
        joined = joined || (other ? end != From::Automatic && apart == 0 : same >= 2);
      }
      UT_CHECK(joined);
      seen.other_side += end != From::Automatic && r.chamfers.size() == 1 && !(r.chamfers[0].follows == end_face.follows);
    }
    else if (c.closing.size() != 0) {
      if (const char *why = wrong_patch(body, before, maps, cuts, r, c, end, seen)) {
        fprintf(stderr, "  %s: the UVs of a patch of %d faces: %s\n", what, int(c.closing.size()), why);
        UT_CHECK(false);
      }
    }
  }
  /* float2 has 24 bits, UVs are below 32, and at most six are added */
  if (worst > uv_slack<C>() || worst_float > 1e-5 || worst_unfolded > 2 * uv_slack<C>() || off_line || mirrored) {
    fprintf(stderr, "  %s: UVs off by %g, %g as floats, unfolded by %g; %d differ on a contact line, %d mirrored\n", what, worst,
            worst_float, worst_unfolded, off_line, mirrored);
    UT_CHECK(false);
  }
  return true;
}

} // namespace chamfer_test
