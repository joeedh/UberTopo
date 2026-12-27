#pragma once

/* Prisms with holes that go through them, and the checks that hold for every
 * cut into bands, for the tests of ops/bands. No coredcc. */

#include "ubertopo/ops/bands.h"

#include "twists.h"

#include <cstring>
#include <map>

namespace ops_test {

/* The outline and the holes (all counter-clockwise) from z = 0 to @p height, then turned. */
inline ops::MeshArrays tunnels(const Outline &outline, const std::vector<Outline> &holes, double height,
                               const Turn &turn = Turn())
{
  ops::MeshArrays a;
  std::vector<uint32_t> first;
  uint32_t n = 0;
  std::vector<Outline> loops = {outline};
  loops.insert(loops.end(), holes.begin(), holes.end());
  const auto face = [&](std::initializer_list<uint32_t> vs) {
    for (const uint32_t v : vs) {
      a.loops.append(v);
    }
    a.loop_sizes.append(uint32_t(vs.size()));
    a.face_loops.append(1);
  };
  for (const Outline &o : loops) { /* corner i of the bottom is 2 i, of the top 2 i + 1 */
    first.push_back(n);
    for (const auto &[x, y] : o) {
      for (const double z : {0.0, height}) {
        for (const double c : turn(V3{x, y, z})) {
          a.positions.append(c);
        }
      }
    }
    const uint32_t size = uint32_t(o.size());
    for (uint32_t i = 0; i < size; i++) {
      const uint32_t p = n + 2 * i, q = n + 2 * ((i + 1) % size);
      if (&o == &loops[0]) {
        face({p, q, q + 1, p + 1});
      }
      else {
        face({q, p, p + 1, q + 1});
      }
    }
    n += 2 * size;
  }
  for (const uint32_t top : {0u, 1u}) {
    for (size_t l = 0; l < loops.size(); l++) {
      const uint32_t size = uint32_t(loops[l].size());
      for (uint32_t i = 0; i < size; i++) {
        const uint32_t at = (top == 1) == (l == 0) ? i : size - 1 - i;
        a.loops.append(first[l] + 2 * at + top);
      }
      a.loop_sizes.append(size);
    }
    a.face_loops.append(uint32_t(loops.size()));
  }
  return a;
}

/* a hole with corners up, down, left and right of its middle */
inline Outline diamond(double x, double y, double r)
{
  return {{x + r, y}, {x, y + r}, {x - r, y}, {x, y - r}};
}
inline Outline square(double x, double y, double r)
{
  return {{x - r, y - r}, {x + r, y - r}, {x + r, y + r}, {x - r, y + r}};
}

inline ops::BandCuts bands(const V3 &along, uint32_t count)
{
  ops::BandCuts c;
  std::copy(along.begin(), along.end(), c.along);
  c.count = count;
  return c;
}
inline ops::BandCuts places(const V3 &along, std::vector<double> at)
{
  ops::BandCuts c = bands(along, 0);
  c.at = std::move(at);
  return c;
}

inline topo::EditCode cut(topo::Editor<double> &ed, const std::vector<topo::FaceRef> &fs, const ops::BandCuts &c,
                          ops::CutBandsResult &r)
{
  return ops::cut_bands<double>(ed, {fs.data(), fs.size()}, c, r);
}

/* twice the face's area as a vector */
inline V3 area_vector(const topo::Complex<double> &k, topo::FaceRef f)
{
  V3 out{0, 0, 0}, o{0, 0, 0};
  bool any = false;
  k.for_each_loop(f, [&](topo::LoopRef l) {
    k.for_each_coedge(l, [&](topo::CoedgeRef c) {
      const auto &p = k.pos(k.start_vert(c)), &q = k.pos(k.start_vert(k.next(c)));
      o = any ? o : V3{p[0], p[1], p[2]};
      any = true;
      const V3 a{p[0] - o[0], p[1] - o[1], p[2] - o[2]}, b{q[0] - o[0], q[1] - o[1], q[2] - o[2]};
      out = {out[0] + a[1] * b[2] - a[2] * b[1], out[1] + a[2] * b[0] - a[0] * b[2],
             out[2] + a[0] * b[1] - a[1] * b[0]};
    });
  });
  return out;
}

using Id = std::pair<uint64_t, uint64_t>;
inline Id id_of(ident::PersistentId i)
{
  return {i.hi, i.lo};
}
inline std::map<Id, Id> sources(const ops::CutBandsResult &r)
{
  std::map<Id, Id> out;
  for (size_t i = 0; i < r.pieces.face_ids.size(); i++) {
    out[id_of(r.pieces.face_ids[i])] = id_of(r.pieces.source_ids[i]);
  }
  UT_CHECK(out.size() == r.pieces.face_ids.size() && r.pieces.source_ids.size() == r.pieces.face_ids.size());
  return out;
}

/* Cuts every face of @p m and checks all that is always true: each piece is in
 * one band, the areas and the volume stay, the same call again changes nothing,
 * undo and redo, and any order of the list gives the same ids. Leaves it cut. */
inline bool cuts_well(Made &m, topo::Editor<double> &ed, const ops::BandCuts &c, const char *what,
                      ops::CutBandsResult *result = nullptr)
{
  bool ok = m.ok;
  const auto want = [&](bool b, const char *name) {
    if (!b) {
      fprintf(stderr, "  %s: %s\n", what, name);
    }
    ok = ok && b;
  };
  const ident::PersistentId h0 = content_hash(m.k);
  const double v0 = volume(m.k);
  const uint32_t steps = m.j.undo_count();
  const std::vector<topo::FaceRef> fs = every_face(m.k);
  std::map<Id, V3> area;
  double size = 0;
  for (const topo::FaceRef f : fs) {
    const V3 a = area_vector(m.k, f);
    area[id_of(m.k.face_id(f))] = a;
    size = std::max({size, std::fabs(a[0]), std::fabs(a[1]), std::fabs(a[2])});
  }
  ops::CutBandsResult r;
  const topo::EditCode code = cut(ed, fs, c, r);
  if (code != topo::EditCode::Ok) {
    fprintf(stderr, "  %s: %s, %s%s\n", what, topo::edit_code_name(code), r.message.c_str(),
            r.pieces.issue.detail ? r.pieces.issue.detail : "");
    return false;
  }
  want(m.j.undo_count() <= steps + 1, "one undo step");
  want(m.valid(ed), "valid");
  want(r.cuts > 0 && r.pieces.rows.size() == r.pieces.face_ids.size(), "the lists");

  /* the places, worked out here again */
  const double len = std::sqrt(c.along[0] * c.along[0] + c.along[1] * c.along[1] + c.along[2] * c.along[2]);
  std::vector<double> at = c.at;
  const double from = c.from.value_or(r.reach[0]), to = c.to.value_or(r.reach[1]);
  for (uint32_t i = 0; c.count && i <= c.count; i++) {
    const double p = from + (to - from) * i / c.count, end = (to - from) / c.count / 1000;
    if (p > r.reach[0] + end && p < r.reach[1] - end) {
      at.push_back(p);
    }
  }
  std::sort(at.begin(), at.end());
  const double near = 3e-6 * (r.reach[1] - r.reach[0]);
  const auto band = [&](topo::FaceRef f) { /* the band's number, or -1 if the face is in two */
    double lo = 1e300, hi = -1e300;
    m.k.for_each_loop(f, [&](topo::LoopRef l) {
      m.k.for_each_coedge(l, [&](topo::CoedgeRef e) {
        const auto &p = m.k.pos(m.k.start_vert(e));
        const double h = (p[0] * c.along[0] + p[1] * c.along[1] + p[2] * c.along[2]) / len;
        lo = std::min(lo, h), hi = std::max(hi, h);
      });
    });
    const int a = int(std::upper_bound(at.begin(), at.end(), lo + near) - at.begin());
    const int b = int(std::lower_bound(at.begin(), at.end(), hi - near) - at.begin());
    return b > a ? -1 : a;
  };
  for (const topo::FaceRef f : every_face(m.k)) {
    want(band(f) >= 0, "a face is in one band");
  }
  int last = -1;
  for (size_t i = 0; i < r.pieces.face_ids.size(); i++) {
    const auto found = ed.find_id(topo::Grp::Faces, r.pieces.face_ids[i]);
    want(found.count == 1, "the piece exists");
    const V3 a = area_vector(m.k, topo::FaceRef(found.row));
    V3 &rest = area[id_of(r.pieces.source_ids[i])];
    rest = {rest[0] - a[0], rest[1] - a[1], rest[2] - a[2]};
    const int b = band(topo::FaceRef(found.row));
    const bool more = i + 1 < r.pieces.face_ids.size() && r.pieces.source_ids[i + 1] == r.pieces.source_ids[i];
    want(i == 0 || r.pieces.source_ids[i - 1] != r.pieces.source_ids[i] || b >= last, "from the lowest band up");
    last = b;
    if (!more) {
      want(std::fabs(rest[0]) + std::fabs(rest[1]) + std::fabs(rest[2]) < 1e-9 * size, "the areas");
    }
  }
  want(std::fabs(volume(m.k) - v0) <= 1e-9 * (1 + std::fabs(v0)), "the volume");

  const ident::PersistentId h1 = content_hash(m.k);
  const uint32_t after = m.j.undo_count();
  ops::CutBandsResult again;
  want(cut(ed, every_face(m.k), c, again) == topo::EditCode::Ok && again.pieces.face_ids.size() == 0 &&
           again.vert_ids.size() == 0 && again.cuts == r.cuts && m.j.undo_count() == after && content_hash(m.k) == h1,
       "the same call again changes nothing");
  while (m.j.undo_count() > steps && ed.undo() == topo::EditCode::Ok) {
  }
  want(content_hash(m.k) == h0, "undo");
  for (uint32_t i = steps; i < after; i++) {
    want(ed.redo() == topo::EditCode::Ok, "redo runs");
  }
  want(content_hash(m.k) == h1, "redo");
  while (m.j.undo_count() > steps && ed.undo() == topo::EditCode::Ok) {
  }
  std::vector<topo::FaceRef> other(fs.rbegin(), fs.rend());
  std::rotate(other.begin(), other.begin() + other.size() / 3, other.end());
  want(cut(ed, other, c, again) == topo::EditCode::Ok && sources(again) == sources(r) && m.valid(ed),
       "another order of the list");
  if (result) {
    *result = std::move(again);
  }
  return ok;
}

} // namespace ops_test
