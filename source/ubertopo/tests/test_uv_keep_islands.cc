/* uv::keep_islands() (docs/plans/2026-12-30-chamfers/stage-4.md, "UV seams"): after a chamfer, an unwrap by seams finds the same
 * islands as before. Random bodies, seams, corner styles and materials, also with apertures and virtual faces, and the rule
 * itself on a box with islands that are given by hand. */

#include <array>
#include <cstdlib>

#include "support/curve_fixture.h"
#include "support/uv_keep_islands.h"
#include "ubertopo/ops/extrude.h"
#include "ubertopo/topo/freeze.h"
#include "ubertopo/uv/api.h"

using namespace keep_islands_test;
using From = ops::ChamferMaterial::From;
using Style = ops::ChamferCornerStyle;

namespace {

double random(std::mt19937 &rng, double a, double b)
{
  return a + (b - a) * double(rng()) / 4294967296.0;
}

struct Named {
  const char *name;
  Shape shape;
};

std::vector<Named> bodies()
{
  std::vector<Named> out;
  const auto add = [&](const char *name, const Shape &s) { out.push_back({name, s}); };
  add("box", box(4, 5, 6));
  add("house", house());
  add("pyramid with 4 sides", pyramid(4, 5, 6));
  add("pyramid with 7 sides", pyramid(7, 6, 7));
  add("L", prism({{0, 0}, {8, 0}, {8, 4}, {4, 4}, {4, 8}, {0, 8}}, 4));
  add("star", prism({{6, 0}, {2, 2}, {0, 6}, {-2, 2}, {-6, 0}, {-2, -2}, {0, -6}, {2, -2}}, 4, 0.7));
  add("box on a slab", *cells({3, 3, 2}, [](int x, int y, int z) { return z == 0 || (x == 1 && y == 1); }, 4));
  add("tower", cells_of({2, 2, 2}, {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}}, 4));
  add("notch", *cells({2, 2, 2}, [](int x, int y, int z) { return x || y || !z; }, 4));
  add("room", *cells({3, 3, 3}, [](int x, int y, int z) { return x != 1 || y != 1 || z != 1; }, 4));
  add("steps", *cells({3, 2, 3}, [](int x, int, int z) { return x >= z; }, 3));
  add("saddle", *cells({2, 2, 2}, [](int x, int y, int z) { return z == 0 || x == y; }, 4));
  Shape slab = box(8, 6, 5);
  cut(slab, {3, 0, 5}, {4.5, 6, 5});
  cut(slab, {3, 0, 5}, {3, 0, 0});
  cut(slab, {5.5, 0, 5}, {8, 0, 2});
  cut(slab, {0, 0, 2}, {0, 6, 3});
  add("divided box", slab);
  /* edges with three faces */
  Shape wall = box(8, 6, 5);
  const D3 rim[4] = {{4, 0, 0}, {4, 6, 0}, {4, 6, 5}, {4, 0, 5}};
  std::vector<uint32_t> loop;
  for (int i = 0; i < 4; i++) {
    cut(wall, rim[i], rim[(i + 1) % 4]);
  }
  for (const D3 &p : rim) {
    loop.push_back(uint32_t(std::find(wall.verts.begin(), wall.verts.end(), p) - wall.verts.begin()));
  }
  wall.faces.push_back({loop});
  add("box with a wall inside", wall);
  Shape other = box(4, 4, 4);
  for (D3 &p : other.verts) {
    p = plus(p, {4, 4, 4});
  }
  add("boxes that touch", joined(box(4, 4, 4), other));
  return out;
}

ops::ChamferMaterial side(std::mt19937 &rng)
{
  return {rng() % 2 ? From::SideA : From::SideB, {}};
}

template <geom::CoordType C> void test_random(uint32_t seed, int rounds, bool print)
{
  std::mt19937 rng(seed);
  const std::vector<Named> all = bodies();
  Sum sum;
  int made = 0, refused = 0;
  for (int round = 0; round < rounds; round++) {
    /* in order, so that a short run has them all */
    const size_t pick = size_t(round) % (all.size() + 4);
    std::string name;
    Shape s;
    if (pick < all.size()) {
      name = all[pick].name, s = all[pick].shape;
    }
    else if (pick < all.size() + 2) {
      name = "hull", s = random_hull(rng, 5 + int(rng() % 6));
    }
    else {
      name = "open", s = all[rng() % 13].shape;
      std::vector<uint32_t> gone;
      for (uint32_t n = 1 + rng() % 3; n > 0; n--) {
        gone.push_back(uint32_t(rng() % s.faces.size()));
      }
      s = without(s, gone);
    }
    name += ", round " + std::to_string(round);
    BuildHow how;
    if (std::is_same_v<C, double> && rng() % 2) { /* the other types need exactly flat faces */
      how.map = turned(random(rng, 0.1, 3));
    }
    /* faces that an unwrap leaves out */
    std::map<uint32_t, uint8_t> flags;
    if (rng() % 2) {
      for (uint32_t f = 0; f < s.faces.size(); f++) {
        if (rng() % 7 == 0) {
          flags[f] = rng() % 2 ? topo::face_flags::Aperture : topo::face_flags::Virtual;
        }
      }
      how.flags = [&](uint32_t f) { return flags.count(f) ? flags[f] : uint8_t(0); };
    }
    /* Some have a layout without a seam column too. chamfer_and_check() checks that it needs no mark. */
    Body<C> b(s, how, true, [&](auto &k) {
      if (round % 3 == 0) {
        uv::ensure<"coord">(k, "no seams");
      }
    });
    if (!b.built) {
      continue;
    }
    for (const char *layout : {"L", "two.M"}) {
      UT_CHECK(uv::create_layout(*b.ed, layout) == EditCode::Ok);
      const double share = std::array{0.0, 0.15, 0.3, 0.6, 0.9}[rng() % 5];
      std::vector<uint32_t> rows;
      for (const EdgeRef e : b.all_edges()) {
        if (random(rng, 0, 1) < share) {
          rows.push_back(e.i);
        }
      }
      set_seams(*b.ed, layout, rows);
    }
    const double share = std::array{0.1, 0.3, 0.6, 1.0}[rng() % 4];
    std::set<uint32_t> closed; /* vertices where nothing can be chamfered */
    const auto faces_at = [&](EdgeRef e) {
      std::vector<FaceRef> out;
      b.k.for_each_radial(e, [&](ident::CoedgeRef c) { out.push_back(b.k.face_of(c)); });
      return out;
    };
    for (const EdgeRef e : b.all_edges()) {
      const auto fs = faces_at(e);
      if (fs.size() > 2 || std::any_of(fs.begin(), fs.end(), [&](FaceRef f) { return !uv::islands_of(b.k, "L", {&f, 1}).of.size(); })) {
        for (const VertRef v : b.k.edge_verts(e)) {
          closed.insert(v.i);
        }
      }
    }
    std::vector<EdgeRef> edges;
    for (const EdgeRef e : b.all_edges()) {
      const auto fs = faces_at(e);
      const auto ends = b.k.edge_verts(e);
      if (fs.size() == 2 && !closed.count(ends[0].i) && !closed.count(ends[1].i) && random(rng, 0, 1) < share &&
          len(cross(unit(shape_of<C>(b.k, fs[0]).normal), unit(shape_of<C>(b.k, fs[1]).normal))) > 1e-6)
      {
        edges.push_back(e);
      }
    }
    if (edges.empty()) {
      continue;
    }
    auto input = b.input(edges, random(rng, 0.1, 0.6));
    std::vector<ops::ChamferCornerMaterial> corners;
    std::set<uint32_t> seen;
    const bool sides = rng() % 2;
    for (ChamferEdge &e : input) {
      if (rng() % 2 && name.find("divided") == std::string::npos) {
        e.distance[0] *= random(rng, 0.5, 1.5);
      }
      if (rng() % 2) {
        e.material = side(rng);
      }
      for (const VertRef v : b.k.edge_verts(e.edge)) {
        if (sides && seen.insert(v.i).second && rng() % 2) {
          corners.push_back({v, side(rng)});
        }
      }
    }
    ops::ChamferInput in;
    in.edges = input;
    in.corner_materials = corners;
    in.corner_style = std::array{Style::Automatic, Style::Point, Style::Flat, Style::Square}[rng() % 4];
    (chamfer_and_check(b, in, name, sum) ? made : refused)++;
  }
  if (print) {
    printf("%d chamfers, %d refused; %d layouts, %d with faces left out; two islands would be one in %d; cut off in %d (%d groups, %d "
           "marks cleared)\n",
           made, refused, sum.layouts, sum.left_out, sum.needed, sum.cut_off, sum.cut_off_end, sum.cleared);
  }
  /* the cases that matter occur */
  UT_CHECK(made > rounds / 3 && sum.left_out > made / 10 && sum.needed > made / 50 && sum.cut_off > made / 50 && sum.cleared > 0);
}

/* A box whose faces are in islands that are given by hand. */
struct ByHand {
  Body<double> b;
  uv::Islands islands;
  std::vector<uv::NewFace> made;
  uv::KeptIslands kept;

  explicit ByHand(const Shape &s = box(4, 5, 6), BuildHow how = {}) : b(s, how)
  {
    UT_CHECK(uv::create_layout(*b.ed, "L") == EditCode::Ok);
    islands.layout = "L";
  }
  EdgeRef between(uint32_t f, uint32_t g) const
  {
    EdgeRef out;
    b.k.edges.for_each_live([&](uint32_t e) {
      std::set<PersistentId> at;
      b.k.for_each_radial(EdgeRef(e), [&](ident::CoedgeRef c) { at.insert(b.k.face_id(b.k.face_of(c))); });
      if (at == std::set<PersistentId>{face_name(f), face_name(g)}) {
        out = EdgeRef(e);
      }
    });
    return out;
  }
  bool is_seam(uint32_t f, uint32_t g) const
  {
    return uv::LayoutView::of(b.k, "L").is_seam(between(f, g).i);
  }
  void seam(uint32_t f, uint32_t g)
  {
    set_seams(*b.ed, "L", {between(f, g).i});
  }
  void old(uint32_t f, uint32_t island)
  {
    islands.of.add_overwrite(face_name(f), island);
  }
  void face(uint32_t f, PersistentId follows = ident::kNoId)
  {
    made.push_back({face_name(f), follows});
  }
  EditCode run()
  {
    std::vector<PersistentId> verts;
    b.k.verts.for_each_live([&](uint32_t v) { verts.push_back(b.k.vert_id(VertRef(v))); });
    return uv::keep_islands<double>(*b.ed, {&islands, 1}, made, verts, kept);
  }
};

/* The box has the walls 0 to 3, the top 4 and the bottom 5. It is 4 by 5 by 6. Walls 0 and 2 are 4 wide, 1 and 3 are 5 wide. */
void test_rule()
{
  { /* old faces only: what divides two islands is marked */
    ByHand h;
    for (uint32_t f = 0; f < 6; f++) {
      h.old(f, f == 4 ? 1 : 0);
    }
    const uint32_t undo = h.b.j.undo_count();
    UT_CHECK(h.run() == EditCode::Ok && h.kept.marked == 4 && h.kept.cleared == 0 && h.b.j.undo_count() == undo + 1);
    for (uint32_t f = 0; f < 4; f++) {
      UT_CHECK(h.is_seam(f, 4) && !h.is_seam(f, 5) && !h.is_seam(f, (f + 1) % 4));
    }
    /* again: nothing to do, and no undo step */
    UT_CHECK(h.run() == EditCode::Ok && h.kept.marked == 0 && h.b.j.undo_count() == undo + 1);
  }
  { /* a new face is where the followed face was, also if that is gone */
    ByHand h;
    for (uint32_t f = 1; f < 6; f++) {
      h.old(f, f == 4 ? 1 : 0);
    }
    const PersistentId gone = face_name(100);
    h.islands.of.add(gone, 1);
    h.face(0, gone);
    UT_CHECK(h.run() == EditCode::Ok && h.kept.marked == 6);
    UT_CHECK(!h.is_seam(0, 4) && h.is_seam(0, 1) && h.is_seam(0, 3) && h.is_seam(0, 5));
  }
  for (const bool follows : {false, true}) {
    /* The top is cut off, or follows nothing. Its longest edges are those to the walls 1 and 3, which are in islands of their own. */
    ByHand h;
    for (uint32_t f = 0; f < 6; f++) {
      h.old(f, f);
    }
    h.face(4, follows ? face_name(5) : ident::kNoId);
    h.seam(1, 4);
    h.seam(3, 4);
    const uint32_t to = h.b.k.edge_id(h.between(1, 4)) < h.b.k.edge_id(h.between(3, 4)) ? 1 : 3;
    UT_CHECK(h.run() == EditCode::Ok && h.kept.cleared == 1 && h.kept.marked == 10);
    UT_CHECK(!h.is_seam(to, 4) && h.is_seam(4 - to, 4) && h.is_seam(0, 4) && h.is_seam(2, 4));
  }
  { /* The walls 1 and 3 are in one island: once the top joins it, the other edge needs no mark either. */
    ByHand h;
    const uint32_t islands[6] = {0, 7, 2, 7, 4, 5};
    for (uint32_t f = 0; f < 6; f++) {
      h.old(f, islands[f]);
    }
    h.face(4, face_name(5));
    UT_CHECK(h.run() == EditCode::Ok && h.kept.cleared == 0 && h.kept.marked == 10);
    UT_CHECK(!h.is_seam(1, 4) && !h.is_seam(3, 4));
  }
  { /* Two new faces beside each other are one group, and take their longest edge together: the top, 4 by 5, and wall 0, which is 6
     * high. */
    ByHand h;
    for (uint32_t f = 0; f < 6; f++) {
      h.old(f, f);
    }
    h.face(0), h.face(4);
    const uint32_t to = h.b.k.edge_id(h.between(0, 1)) < h.b.k.edge_id(h.between(0, 3)) ? 1 : 3;
    UT_CHECK(h.run() == EditCode::Ok);
    UT_CHECK(!h.is_seam(0, 4) && !h.is_seam(0, to) && !h.is_seam(4, to) && h.is_seam(0, 4 - to) && h.is_seam(4, 4 - to) &&
             h.is_seam(4, 2));
  }
  { /* With a seam between them they are two groups. All walls are new, so the top waits for them, and they for the bottom. */
    ByHand h;
    h.old(5, 3);
    for (uint32_t f = 0; f < 5; f++) {
      h.face(f);
      for (uint32_t g = 0; g < f; g++) {
        if (h.between(f, g)) {
          h.seam(f, g);
        }
      }
    }
    UT_CHECK(h.run() == EditCode::Ok && h.kept.marked == 0 && h.kept.cleared == 1);
    UT_CHECK((h.is_seam(1, 4) != h.is_seam(3, 4)) && h.is_seam(0, 4) && h.is_seam(2, 4));
  }
  { /* nobody to join */
    ByHand h;
    for (uint32_t f = 0; f < 6; f++) {
      h.face(f, face_name(f));
      h.old(f, f);
    }
    UT_CHECK(h.run() == EditCode::Ok && h.kept.marked == 12 && h.kept.cleared == 0);
  }
  { /* An old face without an island is ignored: nobody joins it, and its edges stay. */
    ByHand h;
    h.old(5, 0), h.old(0, 1);
    h.face(4);
    UT_CHECK(h.run() == EditCode::Ok && h.kept.marked == 1 && h.is_seam(0, 5) && !h.is_seam(0, 4));
  }
  for (const uint8_t flag : {topo::face_flags::Aperture, topo::face_flags::Virtual}) { /* so are faces that an unwrap leaves out */
    BuildHow how;
    how.flags = [&](uint32_t f) { return f == 1 || f == 3 ? flag : uint8_t(0); };
    ByHand h(box(4, 5, 6), how);
    for (uint32_t f = 0; f < 6; f++) {
      h.old(f, f);
    }
    h.face(4);
    const uint32_t to = h.b.k.edge_id(h.between(0, 4)) < h.b.k.edge_id(h.between(2, 4)) ? 0 : 2;
    UT_CHECK(h.run() == EditCode::Ok && h.kept.marked == 3 && !h.is_seam(to, 4) && h.is_seam(2 - to, 4));
    UT_CHECK(!h.is_seam(1, 4) && !h.is_seam(1, 0) && !h.is_seam(3, 5));
  }
}

/* What is left out, by what the faces are. */
void test_left_out()
{
  const auto out = [](const Body<double> &b) {
    std::set<uint32_t> faces;
    const uv::Islands islands = uv::islands_of(b.k, "L");
    for (uint32_t f = 0; f < 6; f++) {
      if (islands.find(face_name(f)) == NONE) {
        faces.insert(f);
      }
    }
    return faces;
  };
  ByHand h;
  UT_CHECK(out(h.b).empty());
  h.b.ed->options().validate = topo::ValidateMode::None;
  const EdgeRef e = h.between(1, 4);
  const auto ends = h.b.k.edge_verts(e);
  litestl::attr::PoolRef curve;
  double length = 0;
  UT_CHECK(test::arc_carrier<double>(*h.b.ed, ends[0], ends[1], 0.3, &curve, &length) == EditCode::Ok);
  UT_CHECK(h.b.ed->set_edge_curve(e, curve, 0, length) == EditCode::Ok);
  UT_CHECK((out(h.b) == std::set<uint32_t>{1, 4}));
  UT_CHECK(same_groups(charts<double>(h.b.k, "L"), listed(h.b.k, uv::islands_of(h.b.k, "L"))));
  /* keep_islands() ignores them too */
  for (uint32_t f = 0; f < 6; f++) {
    h.old(f, f);
  }
  UT_CHECK(h.run() == EditCode::Ok && h.kept.marked == 5 && !h.is_seam(1, 4) && !h.is_seam(1, 0) && h.is_seam(0, 5));
  /* A surface. Only the reference to one counts. */
  Body<double> s(box(4, 5, 6));
  UT_CHECK(uv::create_layout(*s.ed, "L") == EditCode::Ok);
  s.k.faces.get<".f.surface">().set(s.face(face_name(2)).i, curve);
  UT_CHECK(out(s) == std::set<uint32_t>{2});
}

/* Layouts that lack something, and refusals. */
void test_columns()
{
  const auto corner = [](const Body<double> &b) { return std::vector{b.k.vert_id(b.vert({0, 0, 0}))}; };
  { /* no layout */
    Body<double> b(box(4, 5, 6));
    UT_CHECK(uv::islands_of(b.k).size() == 0 && uv::islands_of(b.k, "L").of.size() == 0);
    const PersistentId h0 = content_hash(b.k);
    uv::KeptIslands kept;
    UT_CHECK(uv::keep_islands<double>(*b.ed, {}, {}, corner(b), kept) == EditCode::Ok && kept.marked == 0);
    const uv::Islands none = uv::islands_of(b.k, "L");
    UT_CHECK(uv::keep_islands<double>(*b.ed, {&none, 1}, {}, corner(b), kept) == EditCode::Ok && kept.marked == 0);
    UT_CHECK(content_hash(b.k) == h0 && b.j.undo_count() == 0);
  }
  { /* a layout without a seam column: a chamfer needs no marks, and no column is added */
    Body<double> b(pyramid(4, 5, 6), {}, true, [](auto &k) { uv::ensure<"coord">(k, "L"); });
    const auto input = b.input(b.all_edges(), 0.3);
    ops::ChamferInput in;
    in.edges = input;
    Sum sum;
    UT_CHECK(chamfer_and_check(b, in, "no seam column", sum) && sum.layouts == 1 && sum.needed == 0);
    UT_CHECK(!uv::find<"seam">(b.k, "L"));
  }
  { /* if marks were needed, it says so */
    Body<double> b(box(4, 5, 6), {}, true, [](auto &k) { uv::ensure<"coord">(k, "L"); });
    uv::Islands islands = uv::islands_of(b.k, "L");
    islands.of.add_overwrite(face_name(0), 77);
    const uint32_t undo = b.j.undo_count();
    uv::KeptIslands kept;
    UT_CHECK(uv::keep_islands<double>(*b.ed, {&islands, 1}, {}, corner(b), kept) == EditCode::Ok);
    UT_CHECK(kept.missing == 2 && kept.marked == 0 && b.j.undo_count() == undo && !uv::find<"seam">(b.k, "L"));
  }
  { /* only the edges at these vertices; refusals; inside a transaction that is rolled back */
    ByHand h;
    Body<double> &b = h.b;
    for (uint32_t f = 0; f < 6; f++) {
      h.old(f, f);
    }
    const PersistentId h0 = content_hash(b.k);
    std::vector<PersistentId> verts = corner(b);
    uv::KeptIslands kept;
    verts.push_back(vert_name(99));
    UT_CHECK(uv::keep_islands<double>(*b.ed, {&h.islands, 1}, {}, verts, kept) == EditCode::DeadElement && kept.marked == 0);
    UT_CHECK(content_hash(b.k) == h0);
    UT_CHECK(b.ed->begin("outer") == EditCode::Ok);
    UT_CHECK(uv::keep_islands<double>(*b.ed, {&h.islands, 1}, {}, corner(b), kept) == EditCode::Ok && kept.marked == 3);
    UT_CHECK(b.ed->depth() == 1 && h.is_seam(0, 5) && b.ed->rollback() == EditCode::Ok && content_hash(b.k) == h0);
    UT_CHECK(topo::freeze(b.k) == topo::FreezeResult::Ok);
    UT_CHECK(uv::keep_islands<double>(*b.ed, {&h.islands, 1}, {}, corner(b), kept) == EditCode::Frozen && kept.marked == 0);
  }
  { /* islands_of() lists the faces that it is asked for */
    ByHand h;
    const FaceRef two[] = {h.b.face(face_name(0)), h.b.face(face_name(4))};
    UT_CHECK(uv::islands_of(h.b.k, "L", two).of.size() == 2 && uv::islands_of(h.b.k, "L").of.size() == 6);
    const VertRef v = h.b.vert({0, 0, 6});
    UT_CHECK(uv::faces_around<double>(h.b.k, {&v, 1}).size() == 3);
  }
}

/* All edges of bodies with a few seams, a seam at every edge, and the seams of an automatic layout. */
void test_table()
{
  struct Case {
    const char *name;
    Shape shape;
    std::vector<std::array<uint32_t, 2>> few; /* seams between these faces */
    uint32_t islands[2]; /* an automatic layout can have any number */
  };
  const Shape slab = *cells({3, 3, 2}, [](int x, int y, int z) { return z == 0 || (x == 1 && y == 1); }, 4);
  /* the top is an island */
  const std::vector<std::array<uint32_t, 2>> top = {{0, 4}, {1, 4}, {2, 4}, {3, 4}};
  const Case cases[] = {
      {"box", box(4, 5, 6), top, {2, 6}},
      {"box on a slab", slab, {}, {1, 11}},
      {"house", house(), {}, {1, 7}},
      /* Opposite sides are islands, and the other two are one with the bottom. Only the apex joins them. */
      {"pyramid", pyramid(4, 5, 6), {{0, 1}, {1, 2}, {2, 3}, {3, 0}, {0, 4}, {2, 4}}, {3, 5}},
  };
  for (const Case &c : cases) {
    for (int how = 0; how < 3; how++) {
      ByHand h(c.shape);
      Body<double> &b = h.b;
      if (how == 0) {
        for (const auto &[f, g] : c.few) {
          h.seam(f, g);
        }
      }
      else if (how == 1) {
        std::vector<uint32_t> rows;
        for (const EdgeRef e : b.all_edges()) {
          rows.push_back(e.i);
        }
        set_seams(*b.ed, "L", rows);
      }
      else {
        uv::UnwrapOptions o;
        o.layout = "L";
        o.charting.mode = uv::ChartingMode::Auto;
        o.pack.mode = uv::PackMode::None;
        uv::UnwrapReport rep;
        UT_CHECK(uv::unwrap(*b.ed, o, rep) == uv::UnwrapCode::Ok);
      }
      const uint32_t was = count(charts<double>(b.k, "L"));
      auto input = b.input(b.all_edges(), 0.5);
      ops::ChamferInput in;
      in.edges = input;
      Sum sum;
      uv::KeptIslands kept;
      UT_CHECK(chamfer_and_check(b, in, c.name, sum, &kept));
      const uint32_t is = count(charts<double>(b.k, "L"));
      /* only at the apex islands would grow together */
      const bool marks = !strcmp(c.name, "pyramid");
      if ((how < 2 && was != c.islands[how]) || is != was || kept.cleared != 0 || marks != (kept.marked > 0) ||
          marks != (sum.needed > 0))
      {
        fprintf(stderr, "  %s, %d: %u islands, then %u, %u marks, %d needed\n", c.name, how, was, is, kept.marked,
                sum.needed);
        UT_CHECK(false);
      }
    }
  }
}

/* Another edit than a chamfer: the top of a box is extruded, and the new walls follow it. */
void test_extrude()
{
  for (const bool apart : {false, true}) {
    ByHand h;
    Body<double> &b = h.b;
    h.seam(0, 1);
    for (uint32_t f = 0; f < 4 && apart; f++) {
      h.seam(f, 4);
    }
    const Charts was = charts<double>(b.k, "L");
    const auto islands = uv::islands_of(b.k);
    const FaceRef top = b.face(face_name(4));
    ops::ExtrudeResult r;
    UT_CHECK(b.ed->begin("test") == EditCode::Ok);
    UT_CHECK(ops::extrude<double>(*b.ed, {&top, 1}, {0, 0, 2}, ops::extrude_root("x", {}), r) == EditCode::Ok);
    std::vector<uv::NewFace> faces;
    for (const PersistentId &f : r.side_ids) {
      faces.push_back({f, face_name(4)});
    }
    std::vector<PersistentId> verts(r.vert_ids.begin(), r.vert_ids.end());
    verts.insert(verts.end(), r.vert_sources.begin(), r.vert_sources.end());
    uv::KeptIslands kept;
    UT_CHECK(uv::keep_islands<double>(*b.ed, {islands.data(), islands.size()}, faces, verts, kept) == EditCode::Ok);
    UT_CHECK(b.ed->commit() == EditCode::Ok);
    const Charts now = charts<double>(b.k, "L");
    UT_CHECK(count(was) == (apart ? 2 : 1) && count(now) == count(was) && same_groups(was, now));
  }
}

} // namespace

int main(int argc, char **argv)
{
  /* with arguments, more random bodies: the type, the seed and the number */
  if (argc > 3) {
    const uint32_t seed = uint32_t(atoi(argv[2]));
    const int rounds = atoi(argv[3]);
    switch (argv[1][0]) {
    case 'd':
      test_random<double>(seed, rounds, true);
      break;
    case 'f':
      test_random<float>(seed, rounds, true);
      break;
    default:
      test_random<geom::Lattice>(seed, rounds, true);
    }
    return ut_test_end();
  }
  test_rule();
  test_left_out();
  test_columns();
  test_table();
  test_extrude();
  test_random<double>(1, 600, true);
  test_random<float>(2, 200, true);
  test_random<geom::Lattice>(3, 200, true);
  return ut_test_end();
}
