#pragma once

/* Meshes for the tests of the rule for crossing faces (topo/may_cross.h): sheets and boxes given by corners in whole
 * numbers, in parts that share no vertices with each other. */

#include <algorithm>
#include <map>
#include <set>
#include <utility>
#include <vector>

#include "ubertopo/topo/may_cross.h"

#include "edit_fixture.h"

namespace ubertopo::test {

/** Faces by the numbers that CrossingSheets::face gave them, the smaller first. */
using NumberPairs = std::set<std::pair<int, int>>;

template <geom::CoordType C> struct CrossingSheets {
  Complex<C> k;
  Journal<C> j;
  int faces = 0;

  /** @p order: another one gives other ids, and with them another order of the vertices and faces. */
  explicit CrossingSheets(int64_t order = 0)
      : root_(ident::derive_generator(ident::derive(ident::tag::TestOnly, std::string_view("sheets")), "order", order))
  {
  }

  /** Corners at the same place are one vertex if the @p part is the same. Returns the face's number. */
  int face(int part, const std::vector<std::vector<I3>> &loops, bool marked = true)
  {
    std::vector<uint32_t> keys, sizes;
    for (const auto &l : loops) {
      sizes.push_back(uint32_t(l.size()));
      for (const I3 &p : l) {
        const auto [it, fresh] = corners_.try_emplace({part, p}, 0);
        if (fresh) {
          it->second = b_.vertex(ident::derive_generator(root_, "v", part, p[0] * 1000000 + p[1], p[2]), pt<C>(p));
        }
        keys.push_back(it->second);
      }
    }
    b_.face(ident::derive_generator(root_, "f", faces), keys, sizes, {}, {}, marked ? face_flags::MayCross : uint8_t(0));
    return faces++;
  }
  /** Its sides are -z, +z, -y, +y, -x, +x, with the fronts outside; @p open is one to leave out. Returns the first number. */
  int box(int part, const I3 &lo, const I3 &hi, bool marked = true, int open = -1)
  {
    const int first = faces;
    const auto [x0, y0, z0] = lo;
    const auto [x1, y1, z1] = hi;
    const std::vector<I3> sides[6] = {{{x0, y0, z0}, {x0, y1, z0}, {x1, y1, z0}, {x1, y0, z0}},
                                      {{x0, y0, z1}, {x1, y0, z1}, {x1, y1, z1}, {x0, y1, z1}},
                                      {{x0, y0, z0}, {x1, y0, z0}, {x1, y0, z1}, {x0, y0, z1}},
                                      {{x0, y1, z0}, {x0, y1, z1}, {x1, y1, z1}, {x1, y1, z0}},
                                      {{x0, y0, z0}, {x0, y0, z1}, {x0, y1, z1}, {x0, y1, z0}},
                                      {{x1, y0, z0}, {x1, y1, z0}, {x1, y1, z1}, {x1, y0, z1}}};
    for (int s = 0; s < 6; s++) {
      if (s != open) {
        face(part, {sides[s]}, marked);
      }
    }
    return first;
  }
  void wire(int part, const I3 &a, const I3 &b)
  {
    uint32_t key[2];
    for (int i = 0; i < 2; i++) {
      const I3 &p = i ? b : a;
      key[i] = b_.vertex(ident::derive_generator(root_, "w", part, i), pt<C>(p));
    }
    b_.wire(ident::derive_generator(root_, "e", part), key[0], key[1]);
  }

  bool build(bool regions = true)
  {
    BuildReport br;
    RegionReport rr;
    const bool ok = b_.build(k, br) && (!regions || build_regions(k, rr));
    UT_CHECK(ok);
    if (!ok) {
      fprintf(stderr, "  %zu build issues, %u region errors, the first is %s\n", size_t(br.issues.size()), rr.errors,
              rr.errors ? region_code_name(rr.issues[0].code) : "none");
    }
    return ok;
  }

  /** The row of a face, for as long as it lives. */
  FaceRef operator[](int number) const
  {
    const ident::PersistentId id = ident::derive_generator(root_, "f", number);
    FaceRef out;
    k.faces.for_each_live([&](uint32_t f) { out = k.face_id(FaceRef(f)) == id ? FaceRef(f) : out; });
    return out;
  }
  std::vector<FaceRef> every_face() const
  {
    std::vector<FaceRef> out;
    k.faces.for_each_live([&](uint32_t f) { out.push_back(FaceRef(f)); });
    return out;
  }
  VertRef corner(int part, const I3 &p) const
  {
    const ident::PersistentId id = ident::derive_generator(root_, "v", part, p[0] * 1000000 + p[1], p[2]);
    VertRef out;
    k.verts.for_each_live([&](uint32_t v) { out = k.vert_id(VertRef(v)) == id ? VertRef(v) : out; });
    return out;
  }
  EdgeRef edge(VertRef a, VertRef b) const
  {
    EdgeRef out;
    k.edges.for_each_live([&](uint32_t e) {
      const auto v = k.edge_verts(EdgeRef(e));
      out = (v[0] == a && v[1] == b) || (v[0] == b && v[1] == a) ? EdgeRef(e) : out;
    });
    return out;
  }
  bool marked(FaceRef f) const
  {
    return k.face_flags(f) & face_flags::MayCross;
  }

  /** Valid, with the crossings that the marks allow. */
  bool valid() const
  {
    const ValidationReport rep = validate(k, ValidateLevel::Global);
    if (!rep.ok()) {
      rep.print(stderr);
    }
    return rep.ok();
  }

  /** The crossings in a report. A face without a number, which an edit made, is -1. */
  NumberPairs pairs(const ValidationReport &rep) const
  {
    std::map<uint32_t, int> number;
    for (int n = 0; n < faces; n++) {
      const FaceRef f = (*this)[n];
      if (f.i != NONE) {
        number[f.i] = n;
      }
    }
    NumberPairs out;
    for (const ValidationIssue &i : rep.issues) {
      if (i.code == ValidateCode::FaceIntersection) {
        const auto a = number.find(i.index), b = number.find(i.other_face);
        out.insert(std::minmax(a == number.end() ? -1 : a->second, b == number.end() ? -1 : b->second));
      }
    }
    return out;
  }

private:
  Builder<C> b_;
  ident::PersistentId root_;
  std::map<std::pair<int, I3>, uint32_t> corners_;
};

/** Everything a refused edit has to leave as it was. */
template <geom::CoordType C> struct Before {
  ident::PersistentId content, whole;
  uint32_t undo, redo;
  bool regions_dirty;

  Before(const Complex<C> &k, const Journal<C> &j)
      : content(content_hash(k)), whole(complex_hash(k)), undo(j.undo_count()), redo(j.redo_count()),
        regions_dirty(k.regions_dirty)
  {
  }
  friend bool operator==(const Before &, const Before &) = default;
};

} // namespace ubertopo::test
