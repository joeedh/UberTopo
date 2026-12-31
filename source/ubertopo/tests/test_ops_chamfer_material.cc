/* ops::chamfer: which face chamfers and end faces follow, the caller's material, and the values of new edges. */

#include <random>

#include "support/chamfer_values.h"
#include "ubertopo/topo/edit/journal.h"

using namespace chamfer_test;
using geom::Lattice;
using ident::ElemKind;
using ops::ChamferCornerMaterial;
using ops::ChamferInput;
using ops::ChamferMaterial;
using From = ops::ChamferMaterial::From;

namespace {

/* What is expected in the column "mat", by the rules as the header states them. */
template <geom::CoordType C> struct Painted {
  Body<C> b;
  Picture before;
  std::map<PersistentId, uint32_t> mat;

  Painted(const Shape &s, const std::function<uint32_t(uint32_t)> &paint, const BuildHow &how = {})
      : b(s, how, true, [&](topo::Complex<C> &k) {
          auto &m = column<uint32_t>(k, Grp::Faces, "mat");
          auto &number = column<uint32_t>(k, Grp::Faces, "number");
          topo::group_of(k, Grp::Faces).template ensure<Column<uint32_t>>("temporary", 0u, litestl::attr::ColumnFlags::Temp);
          auto &side = column<uint32_t>(k, Grp::Sides, "side");
          auto &loop = column<uint32_t>(k, Grp::Loops, "loop");
          for (uint32_t f = 0; f < s.faces.size(); f++) {
            k.faces.for_each_live([&](uint32_t row) {
              if (k.face_id(FaceRef(row)) == face_name(f)) {
                m.set(row, paint(f));
                number.set(row, 100 + f);
                side.set(topo::face_side_index(FaceRef(row), 0), 200 + 2 * f);
                side.set(topo::face_side_index(FaceRef(row), 1), 201 + 2 * f);
                uint32_t n = 0;
                k.for_each_loop(FaceRef(row), [&](topo::LoopRef l) { loop.set(l.i, 300 + 10 * f + n++); });
              }
            });
          }
        })
  {
    UT_CHECK(b.built);
    before = picture<C>(b.k);
    mat = face_values<uint32_t>(b.k, "mat");
  }

  uint32_t get(const char *name, PersistentId face) const
  {
    return column_of<uint32_t>(b.k, Grp::Faces, name)[b.face(face).i];
  }
  /* Everything but "mat" comes from face @p f. */
  bool like(PersistentId face, uint32_t f) const
  {
    const FaceRef row = b.face(face);
    uint32_t loop = 0;
    b.k.for_each_loop(row, [&](topo::LoopRef l) { loop = column_of<uint32_t>(b.k, Grp::Loops, "loop")[l.i]; });
    const auto &side = column_of<uint32_t>(b.k, Grp::Sides, "side");
    return get("number", face) == 100 + f && side[topo::face_side_index(row, 0)] == 200 + 2 * f &&
           side[topo::face_side_index(row, 1)] == 201 + 2 * f && loop == 300 + 10 * f;
  }
};

std::span<const uint8_t> bytes_of(const uint32_t &x)
{
  return {reinterpret_cast<const uint8_t *>(&x), sizeof x};
}

template <geom::CoordType C> void test_material()
{
  /* box(4, 5, 6): 0 is y = 0 (24 large), 3 is x = 0 (30 large), 5 is z = 0 (20 large) */
  const D3 o{0, 0, 0}, x{4, 0, 0}, y{0, 5, 0}, z{0, 0, 6};
  const uint32_t seven = 7, eight = 8;
  const auto one = [&](const ChamferMaterial &all, const std::optional<ChamferMaterial> &own, bool name_side,
                       const std::function<uint32_t(uint32_t)> &paint, uint32_t mat, uint32_t like,
                       std::string_view name = "mat") {
    Painted<C> p(box(4, 5, 6), paint);
    std::vector<ChamferEdge> edges = p.b.input({p.b.edge(o, x)}, 1); /* between 0 and 5 */
    edges[0].material = own;
    if (name_side) {
      edges[0].side_a = p.b.face(face_name(5));
    }
    ChamferInput in;
    in.edges = edges;
    in.material_column = name;
    in.material = all;
    const PersistentId h0 = content_hash(p.b.k);
    const auto r = run_input(p.b, in);
    UT_CHECK(r.refusal == ChamferRefusal::None);
    const PersistentId face = r.chamfers[0].face;
    if (p.get("mat", face) != mat || !p.like(face, like) || !(r.chamfers[0].follows == face_name(like))) {
      fprintf(stderr, "  material %u and number %u instead of %u and %u\n", p.get("mat", face), p.get("number", face), mat,
              100 + like);
      UT_CHECK(false);
    }
    for (const auto &[id, m] : p.mat) {
      UT_CHECK(p.get("mat", id) == m);
    }
    const PersistentId h1 = content_hash(p.b.k);
    UT_CHECK(p.b.ed->undo() == EditCode::Ok && content_hash(p.b.k) == h0);
    UT_CHECK(p.b.ed->redo() == EditCode::Ok && content_hash(p.b.k) == h1);
  };
  const auto own = [](uint32_t f) { return f; };
  const auto same = [](uint32_t f) { return f == 0 || f == 5 ? 9u : f; };
  const ChamferMaterial automatic, a{From::SideA, {}}, b{From::SideB, {}}, custom{From::Custom, bytes_of(seven)},
      other{From::Custom, bytes_of(eight)};
  one(automatic, {}, false, own, 0, 0);
  one(automatic, {}, false, own, 0, 0, "");
  one(automatic, {}, false, same, 9, 0);
  one(a, {}, true, own, 5, 5);
  one(b, {}, true, own, 0, 0);
  one(a, automatic, true, own, 0, 0);
  one(automatic, a, true, own, 5, 5);
  one(a, b, true, own, 0, 0);
  one(custom, {}, false, own, 7, 0);
  one(custom, {}, true, own, 7, 0);
  one(custom, a, true, own, 5, 5);
  one(custom, other, false, own, 8, 0);
  one(a, custom, true, own, 7, 0);

  /* without a named side, side A is what the results say it is: the two settings give one face each */
  std::set<PersistentId> both;
  for (const ChamferMaterial &m : {a, b}) {
    Painted<C> p(box(4, 5, 6), own);
    const auto edges = p.b.input({p.b.edge(o, x)}, 0.5, 1.5);
    ChamferInput in;
    in.edges = edges;
    in.material = m;
    const auto r = run_input(p.b, in);
    both.insert(r.chamfers[0].follows);
    /* side A is trimmed by 0.5 */
    const FaceShape s = shape_of<C>(p.b.k, p.b.face(r.chamfers[0].follows));
    const double width = r.chamfers[0].follows == face_name(0) ? 6 : 5;
    UT_CHECK(std::fabs(len(s.normal) / 2 / 4 - (width - (m.from == From::SideA ? 0.5 : 1.5))) < 0.01);
  }
  UT_CHECK(both.size() == 2);

  /* a tie, and several edges with their own settings at once, in any order */
  std::optional<std::map<PersistentId, uint32_t>> first;
  for (const std::array<int, 3> &order : {std::array{0, 1, 2}, std::array{2, 0, 1}, std::array{1, 2, 0}}) {
    Painted<C> p(box(4, 4, 4), own);
    const std::array<EdgeRef, 3> es = {p.b.edge(o, {4, 0, 0}), p.b.edge(o, {0, 4, 0}), p.b.edge(o, {0, 0, 4})};
    std::vector<ChamferEdge> edges = p.b.input({es[size_t(order[0])], es[size_t(order[1])], es[size_t(order[2])]}, 1);
    for (size_t i = 0; i < 3; i++) {
      if (order[i] == 1) {
        edges[i].material = custom;
      }
      if (order[i] == 2) {
        edges[i].side_a = p.b.face(face_name(3));
        edges[i].material = a;
      }
    }
    ChamferInput in;
    in.edges = edges;
    in.material_column = "mat";
    const auto r = run_input(p.b, in);
    UT_CHECK(r.refusal == ChamferRefusal::None);
    for (size_t i = 0; i < 3; i++) {
      const uint32_t mat = p.get("mat", r.chamfers[i].face);
      if (order[i] == 0) {
        UT_CHECK(r.chamfers[i].follows == std::min(face_name(0), face_name(5)) && face_name(mat) == r.chamfers[i].follows);
      }
      else {
        UT_CHECK(mat == (order[i] == 1 ? 7u : 3u));
      }
    }
    const auto now = face_values<uint32_t>(p.b.k, "mat");
    UT_CHECK(!first || *first == now);
    first = now;
  }
}

/* A patch gets what most of the chamfers at its corner have, unless the corner has a setting of its own. All its faces are
 * alike. */
template <geom::CoordType C> void test_patch()
{
  const Shape slab = cells_of({2, 2, 2}, {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {1, 1, 0}, {0, 0, 1}}, 4);
  const D3 at{4, 4, 4}, to[3] = {{4, 4, 8}, {4, 0, 4}, {0, 4, 4}};
  const uint32_t six = 60, seven = 70, nine = 90;
  for (size_t odd = 0; odd < 3; odd++) {
    for (const bool own : {false, true}) {
      Painted<C> p(slab, [](uint32_t f) { return f; }, rounded());
      std::vector<ChamferEdge> edges;
      for (size_t i = 0; i < 3; i++) {
        edges.push_back(p.b.input({p.b.edge(at, to[i])}, i == odd ? 1.5 : 0.5, 0.75)[0]);
        edges.back().material = ChamferMaterial{From::Custom, i == odd ? bytes_of(seven) : bytes_of(six)};
      }
      const PersistentId v = p.b.k.vert_id(p.b.vert(at));
      const ChamferCornerMaterial corner{p.b.vert(at), {From::Custom, bytes_of(nine)}};
      ChamferInput in;
      in.corner_style = ops::ChamferCornerStyle::Square;
      in.edges = edges;
      in.material_column = "mat";
      if (own) {
        in.corner_materials = {&corner, 1};
      }
      const auto r = run_input(p.b, in);
      UT_CHECK(r.refusal == ChamferRefusal::None);
      size_t faces = 0;
      for (const auto &c : r.corners) {
        for (const auto &f : c.closing) {
          faces += c.vertex == v;
          UT_CHECK(!(c.vertex == v) || p.get("mat", f.face) == (own ? nine : six));
        }
      }
      UT_CHECK(faces > 1);
    }
  }
}

/* End faces with one or more chamfers beside them, whose values are compared with the rule in the header. Of the bodies in
 * these tests, only this roof has corners with end faces. */
template <geom::CoordType C> void test_end_materials(uint32_t rounds)
{
  uint32_t majorities = 0, smaller = 0, ties = 0, equals = 0, checked_ends = 0;
  std::map<From, int> kinds;
  const Shape s = roof();
  for (uint32_t seed = 0; seed < rounds; seed++) {
    const double d = 0.1;
    std::mt19937 rng(seed);
    std::vector<uint32_t> paint(s.faces.size());
    for (uint32_t &x : paint) {
      x = rng() % 3;
    }
    const auto make = [&] { return std::make_unique<Painted<C>>(s, [&](uint32_t f) { return paint[f]; }, rounded()); };
    auto p = make();
    std::vector<ChamferEdge> edges;
    const VertRef corner = p->b.vert({4, 0, 4});
    for (const EdgeRef e : p->b.all_edges()) {
      const auto vs = p->b.k.edge_verts(e);
      if (vs[0] == corner || vs[1] == corner ? rng() % 4 != 0 : rng() % 6 == 0) {
        /* These two are longer than the left half of the ridge, and their faces are at a right angle too. With such distances
         * the chamfers have equal areas. */
        const EdgeRef long_ones[2] = {p->b.edge({4, 0, 4}, {4, 6, 4}), p->b.edge({4, 0, 4}, {4, 6, 1})};
        const double same = e == long_ones[0] ? 4 / 6.0 : e == long_ones[1] ? 4 / std::sqrt(45.0) : 1;
        edges.push_back(p->b.input({e}, d * same * (1 + 4 * (rng() % 2)))[0]);
        edges.back().side_a = p->b.face(p->before.edges.at(p->b.k.edge_id(e)).faces[rng() % 2]);
      }
    }
    if (edges.empty()) {
      continue;
    }
    std::shuffle(edges.begin(), edges.end(), rng);
    std::vector<uint32_t> values(edges.size());
    for (size_t i = 0; i < edges.size(); i++) {
      values[i] = 50 + rng() % 2;
      if (rng() % 2 == 0) {
        edges[i].material = ChamferMaterial{From::Custom, bytes_of(values[i])};
      }
    }
    ChamferInput in;
    in.corner_style = ops::ChamferCornerStyle::Point; /* only that has end faces */
    in.edges = edges;
    in.material_column = "mat";
    std::vector<PersistentId> ids, side_a;
    for (const ChamferEdge &e : edges) {
      ids.push_back(p->b.k.edge_id(e.edge));
      side_a.push_back(p->b.k.face_id(e.side_a));
    }
    auto r = run_input(p->b, in);
    if (r.refusal != ChamferRefusal::None) {
      continue;
    }
    /* use ways with an end face wherever there are some */
    std::map<PersistentId, ops::CornerWayName> ways;
    for (const auto &c : r.corners) {
      std::vector<const ops::CornerWayName *> with_end;
      for (const ops::CornerWayName &way : c.ways) {
        if (std::any_of(way.begin(), way.end(), [](const ops::CornerPlanePair &x) { return x.a.is_end() || x.b.is_end(); })) {
          with_end.push_back(&way);
        }
      }
      if (!with_end.empty()) {
        ways[c.vertex] = *with_end[rng() % with_end.size()];
      }
    }
    if (ways.empty()) {
      continue;
    }
    std::vector<ops::ChamferCornerChoice> choices;
    std::vector<ChamferCornerMaterial> corners;
    const uint32_t nine = 99;
    std::map<PersistentId, From> set;
    for (const auto &c : r.corners) {
      const From from = std::array{From::Automatic, From::SideA, From::SideB, From::Custom}[rng() % 4];
      if (rng() % 4) {
        set[c.vertex] = from;
      }
    }
    p = make();
    p->b.k.verts.for_each_live([&](uint32_t v) {
      const PersistentId id = p->b.k.vert_id(VertRef(v));
      if (const auto it = set.find(id); it != set.end()) {
        corners.push_back({VertRef(v), {it->second, it->second == From::Custom ? bytes_of(nine) : bytes_of(nine).first(0)}});
      }
      if (const auto it = ways.find(id); it != ways.end()) {
        choices.push_back({VertRef(v), {}, it->second});
      }
    });
    in.corner_materials = corners;
    in.choices = choices;
    r = run_input(p->b, in);
    if (r.refusal != ChamferRefusal::None) {
      continue;
    }
    const Picture now = picture<C>(p->b.k);
    for (const auto &c : r.corners) {
      const auto end = end_face(c);
      if (end.face == ident::kNoId) {
        continue;
      }
      checked_ends++;
      const From from = set.count(c.vertex) ? set.at(c.vertex) : From::Automatic;
      kinds[from]++;
      struct Group {
        int count = 0;
        double area = 0, largest = 0;
        PersistentId first, follows; /* the smallest edge, and the face that the largest chamfer follows */
      };
      std::map<uint32_t, Group> groups;
      std::vector<std::pair<PersistentId, size_t>> beside;
      for (size_t i = 0; i < r.chamfers.size(); i++) {
        for (const auto &[id, e] : now.edges) {
          const std::set<PersistentId> faces(e.faces.begin(), e.faces.end());
          if (faces.count(end.face) && faces.count(r.chamfers[i].face)) {
            beside.emplace_back(ids[i], i);
            break;
          }
        }
      }
      std::sort(beside.begin(), beside.end());
      for (const auto &[id, i] : beside) {
        const EdgeShape &e = p->before.edges.at(id);
        PersistentId follows = r.chamfers[i].follows;
        uint32_t mat = p->get("mat", r.chamfers[i].face);
        if (from == From::SideA || from == From::SideB) {
          const PersistentId second = e.faces[0] == side_a[i] ? e.faces[1] : e.faces[0];
          follows = from == From::SideA ? side_a[i] : second;
          mat = p->mat.at(follows);
        }
        /* the chamfer's width, from the angle between the faces */
        const D3 dir = unit(sub(e.at[1], e.at[0]));
        D3 foot[2];
        for (size_t f = 0; f < 2; f++) {
          const FaceShape &shape = p->before.faces.at(e.faces[f]);
          for (const auto &loop : shape.loops) {
            for (size_t j = 0; j < loop.size(); j++) {
              const D3 &a = loop[j], &b = loop[(j + 1) % loop.size()];
              if ((a == e.at[0] && b == e.at[1]) || (a == e.at[1] && b == e.at[0])) {
                const double far = edges[i].distance[e.faces[f] == side_a[i] ? 0 : 1] / unit_of<C>();
                foot[f] = plus({0, 0, 0}, unit(cross(shape.normal, sub(b, a))), far);
              }
            }
          }
        }
        UT_CHECK(std::fabs(dot(sub(foot[0], foot[1]), dir)) < 1e-6);
        const double area = len(sub(e.at[1], e.at[0])) * len(sub(foot[0], foot[1]));
        Group &g = groups[mat];
        g.count++;
        g.area += area;
        if (g.first == ident::kNoId) {
          g.first = id;
        }
        if (area > g.largest * (1 + 1e-9)) {
          g.largest = area;
          g.follows = follows;
        }
      }
      UT_CHECK(!groups.empty());
      auto best = groups.begin();
      bool tie = false;
      for (auto it = groups.begin(); it != groups.end(); ++it) {
        const Group &g = it->second, &h = best->second;
        if (it == best) {
          continue;
        }
        const bool equal = std::fabs(g.area - h.area) <= 1e-9 * g.area;
        tie = tie || g.count == h.count;
        equals += g.count == h.count && equal;
        if (g.count != h.count ? g.count > h.count : equal ? g.first < h.first : g.area > h.area) {
          best = it;
        }
      }
      ties += tie;
      majorities += groups.size() > 1 && !tie;
      smaller += std::any_of(groups.begin(), groups.end(), [&](const auto &g) {
        return g.second.count < best->second.count && g.second.area > best->second.area;
      });
      const uint32_t want = from == From::Custom ? nine : best->first;
      const uint32_t got = p->get("mat", end.face);
      if (got != want || !(end.follows == best->second.follows)) {
        fprintf(stderr, "  seed %u, setting %d: an end face beside %d chamfers has material %u, not %u%s\n", seed, int(from),
                int(beside.size()), got, want, end.follows == best->second.follows ? "" : ", and follows another face");
        UT_CHECK(false);
      }
      for (uint32_t f = 0; f < s.faces.size(); f++) {
        if (face_name(f) == end.follows) {
          UT_CHECK(p->like(end.face, f));
        }
      }
    }
  }
  printf("  end faces: %u, %u with a majority (%u of them smaller), %u with a tie, %u with equal areas; by setting %d %d %d %d\n", checked_ends, majorities, smaller, ties, equals,
         kinds[From::Automatic], kinds[From::SideA], kinds[From::SideB], kinds[From::Custom]);
  UT_CHECK(majorities > 0 && smaller > 0 && ties > 5 && equals > 0 && kinds[From::SideA] > 0 && kinds[From::SideB] > 0 &&
           kinds[From::Custom] > 0);
}

/* An edge between faces with different labels has a mark. If a chamfer counts as a part of the face it follows, that is
 * still so afterwards. The two halves of a chamfered edge's contact lines are told apart by a number. */
template <geom::CoordType C> void test_edges()
{
  int marked = 0, plain = 0, odd = 0, corners = 0, patches = 0;
  for (uint32_t i = 0; i < 24; i++) {
    std::mt19937 rng(i);
    const Shape s = i % 4 == 0   ? box(4, 5, 6)
                    : i % 4 == 1 ? house()
                    : i % 4 == 2 ? *cells({3, 3, 1}, [](int x, int y, int) { return x != 1 || y != 1; }, 4)
                                 : prism({{0, 0}, {8, 0}, {8, 4}, {4, 4}, {4, 8}, {0, 8}}, 5);
    std::map<PersistentId, uint32_t> label;
    Body<C> b(s, rounded(), true, [&](topo::Complex<C> &k) {
      auto &seam = column<uint8_t>(k, Grp::Edges, "seam");
      auto &number = column<uint32_t>(k, Grp::Edges, "number", 5u);
      const Picture p = picture<C>(k);
      for (const auto &[id, f] : p.faces) {
        label[id] = rng() % 3;
      }
      k.edges.for_each_live([&](uint32_t e) {
        const auto &faces = p.edges.at(k.edge_id(EdgeRef(e))).faces;
        seam.set(e, label.at(faces[0]) != label.at(faces[1]));
        number.set(e, 100 + e);
      });
    });
    UT_CHECK(b.built);
    const Picture before = picture<C>(b.k);
    std::vector<EdgeRef> edges;
    std::map<PersistentId, uint32_t> numbers;
    for (const EdgeRef e : b.all_edges()) {
      numbers[b.k.edge_id(e)] = 100 + e.i;
      if (rng() % 3 != 0) {
        edges.push_back(e);
      }
    }
    const auto r = checked<C>(b, b.input(edges, 0.75, 0.5), "marked edges");
    UT_CHECK(r.refusal == ChamferRefusal::None);
    std::map<PersistentId, PersistentId> gone, follows; /* by chamfer, and `follows` also by patch */
    for (const auto &c : r.chamfers) {
      label[c.face] = label.at(c.follows);
      gone[c.face] = c.edge;
      follows[c.face] = c.follows;
    }
    for (const auto &c : r.corners) {
      for (const auto &f : c.closing) {
        label[f.face] = label.at(f.follows);
        follows[f.face] = f.follows;
      }
    }
    b.k.edges.for_each_live([&](uint32_t e) {
      const PersistentId id = b.k.edge_id(EdgeRef(e));
      std::vector<PersistentId> f;
      b.k.for_each_radial(EdgeRef(e), [&](CoedgeRef c) { f.push_back(b.k.face_id(b.k.face_of(c))); });
      const bool seam = column_of<uint8_t>(b.k, Grp::Edges, "seam")[e] != 0;
      const uint32_t number = column_of<uint32_t>(b.k, Grp::Edges, "number")[e];
      odd += seam != (label.at(f[0]) != label.at(f[1]));
      if (numbers.count(id)) {
        UT_CHECK(number == numbers.at(id));
      }
      for (size_t side = 0; side < 2; side++) {
        const auto c = gone.find(f[side]);
        const PersistentId beside = f[1 - side];
        if (c == gone.end() || gone.count(beside)) {
          continue;
        }
        const auto &two = before.edges.at(c->second).faces;
        if (follows.at(f[side]) == beside) {
          plain++;
          UT_CHECK(number == 5);
        }
        else if (two[0] == beside || two[1] == beside) {
          marked++;
          UT_CHECK(number == numbers.at(c->second));
        }
        else {
          /* At the end of the chamfer: the edge there between the face it follows and the other one, or the one that the patch
           * follows. If these are the same or have no edge, it is the default. */
          const bool patch = follows.count(beside) != 0;
          const std::set<PersistentId> want{follows.at(f[side]), patch ? follows.at(beside) : beside};
          bool found = false, any = false;
          for (const auto &[id2, x] : before.edges) {
            if (std::set<PersistentId>(x.faces.begin(), x.faces.end()) == want) {
              any = true;
              found = found || number == numbers.at(id2);
            }
          }
          (patch ? patches : corners)++;
          UT_CHECK(found || (patch && !any && number == 5));
        }
      }
    });
  }
  if (odd != 0) {
    fprintf(stderr, "  %d edges have the wrong mark\n", odd);
  }
  UT_CHECK(odd == 0 && marked > 60 && plain > 60 && corners > 10 && patches > 10);
}

template <geom::CoordType C> void test_refusals()
{
  Painted<C> p(box(4, 5, 6), [](uint32_t f) { return f; });
  Body<C> &b = p.b;
  const EdgeRef e = b.edge({0, 0, 0}, {4, 0, 0});
  const VertRef at = b.vert({0, 0, 0}), away = b.vert({0, 5, 0});
  const uint32_t seven = 7;
  const ChamferMaterial custom{From::Custom, bytes_of(seven)}, small{From::Custom, bytes_of(seven).first(3)},
      none{From::Custom, {}};
  std::vector<ChamferEdge> edges = b.input({e}, 1);
  std::vector<ChamferCornerMaterial> corners;
  ChamferInput in;
  const auto reset = [&] {
    edges = b.input({e}, 1);
    corners.clear();
    in = {};
    in.material_column = "mat";
  };
  const auto refused = [&](ChamferRefusal want, ElemKind kind, PersistentId id, const char *part) {
    in.edges = edges;
    in.corner_materials = corners;
    const PersistentId h0 = content_hash(b.k);
    const uint32_t undo = b.j.undo_count();
    const auto r = run_input(b, in);
    if (r.refusal != want || r.issue.kind != kind || !(r.issue.id == id) || r.message.find(part) == std::string::npos ||
        r.chamfers.size() != 0 || !(content_hash(b.k) == h0) || b.j.undo_count() != undo)
    {
      fprintf(stderr, "  %s instead of %s: %s\n", ops::chamfer_refusal_name(r.refusal), ops::chamfer_refusal_name(want),
              r.message.c_str());
      UT_CHECK(false);
    }
    reset();
  };
  reset();
  in.material_column = "matt";
  refused(ChamferRefusal::NoColumn, ElemKind::Face, {}, "\"matt\"");
  in.material_column = "side";
  refused(ChamferRefusal::ColumnGroup, ElemKind::Face, {}, "\"side\"");
  in.material_column = ".f.flags";
  refused(ChamferRefusal::BadColumn, ElemKind::Face, {}, "\".f.flags\"");
  in.material_column = "temporary";
  refused(ChamferRefusal::BadColumn, ElemKind::Face, {}, "\"temporary\"");
  in.material = small;
  refused(ChamferRefusal::ValueSize, ElemKind::Edge, {}, "3 bytes");
  in.material = none;
  refused(ChamferRefusal::ValueSize, ElemKind::Edge, {}, "0 bytes");
  edges[0].material = small;
  refused(ChamferRefusal::ValueSize, ElemKind::Edge, b.k.edge_id(e), "3 bytes");
  corners = {{at, small}};
  refused(ChamferRefusal::ValueSize, ElemKind::Vertex, b.k.vert_id(at), "3 bytes");
  in.material_column = {};
  in.material = custom;
  refused(ChamferRefusal::CustomWithoutColumn, ElemKind::Edge, {}, "no column");
  in.material_column = {};
  edges[0].material = custom;
  refused(ChamferRefusal::CustomWithoutColumn, ElemKind::Edge, b.k.edge_id(e), "no column");
  in.material_column = {};
  corners = {{at, custom}};
  refused(ChamferRefusal::CustomWithoutColumn, ElemKind::Vertex, b.k.vert_id(at), "no column");
  corners = {{away, {}}};
  refused(ChamferRefusal::BadOverride, ElemKind::Vertex, b.k.vert_id(away), "no chamfer ends");
  corners = {{VertRef(999), {}}};
  refused(ChamferRefusal::BadOverride, ElemKind::Vertex, {}, "no chamfer ends");
  corners = {{at, {}}, {at, custom}};
  refused(ChamferRefusal::BadOverride, ElemKind::Vertex, b.k.vert_id(at), "two materials");
  /* and an override at a corner without an end face does nothing */
  corners = {{at, custom}};
  in.edges = edges;
  in.corner_materials = corners;
  const auto r = run_input(b, in);
  UT_CHECK(r.refusal == ChamferRefusal::None && r.corners[0].closing.size() == 0 && p.get("mat", r.chamfers[0].face) == 0);
}

} // namespace

int main()
{
  const auto all = []<typename C>(C) {
    test_material<C>();
    test_patch<C>();
    test_end_materials<C>(std::is_same_v<C, double> ? 300 : 150);
    test_edges<C>();
    test_refusals<C>();
  };
  all(double());
  all(float());
  all(Lattice());
  return ut_test_end();
}
