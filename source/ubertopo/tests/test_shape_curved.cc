/* shape/: bodies with curved faces (docs/plans/2026-12-25-terrain-and-road.md, stage 2): ground, a road in it, a road
 * that is cut at a slant, and a small tile. Building, the full check, the saved form, renaming, groups, sizes, and what
 * is refused with which words.
 *
 *   test_shape_curved             all tests
 *   test_shape_curved --hashes    prints the hashes that every compiler has to give, after a change
 *   test_shape_curved --measure   prints the estimates of memory beside what is allocated
 *   test_shape_curved --times     prints how long a tile of 2 km takes to build, to save, to load and to draw
 *   test_shape_curved --check     prints what the full check says of solid tiles, and how long it takes: about 1 min */

#include "support/proc_sizes.h"
#include "support/shape_curved.h"

#include "ubertopo/shape/draw/placed_mesh.h"

#include <chrono>
#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

BodyParts tile(int blocks, bool solid, double wave = 7, double wave_length = 520)
{
  gen::tile::TileOptions options;
  options.blocks = blocks;
  options.wave = wave;
  options.wave_length = wave_length;
  options.solid = solid;
  gen::tile::TilePlan plan;
  CurvedMaker::need(gen::tile::plan_tile(options, plan));
  return tile_parts(plan, solid);
}

struct Sample {
  const char *name;
  std::function<BodyParts()> parts;
  /* of the body: the outside is one of the regions */
  uint32_t faces, regions;
  /* what every compiler has to give: the value, and the saved bytes */
  const char *hash, *bytes;
};
const std::vector<Sample> &samples()
{
  static const std::vector<Sample> all = {
      {"one block of ground", [] { return ground_body(1, false); }, 1, 1,
       "23dfb8e0093b2debaf40a128bae87467", "28a6e6bfa5d6901a1b379a15f19574ed"},
      {"solid ground", [] { return ground_body(2, true); }, 9, 2,
       "1d4f9f5be2655dd7d61d42f4bf6194a6", "b79e1707bbf4a4a543fe6c8d93b69d47"},
      {"a road in the ground", road_body, 6, 1,
       "1b468cf87bb1b4cdd25d5a0da9f43de2", "9b289560ea796ab6da0639460146717a"},
      {"a road cut at a slant", [] { return cut_road_body(); }, 2, 1,
       "62501717fae2aa10b1906b7fdb3e799e", "f5370d0614823d8304f269419a4eeaa4"},
  };
  return all;
}

const Body &as_body(const ObjectPtr &v)
{
  return static_cast<const Body &>(*v);
}
ObjectPtr made(BodyParts parts)
{
  std::string why;
  ObjectPtr out = built_body(std::move(parts), why);
  if (!out) {
    fprintf(stderr, "  a body can't be built: %s\n", why.c_str());
    exit(1);
  }
  return out;
}

/* ---- Building ---- */

/* The value's hash and that of its bytes. */
std::array<std::string, 2> hashes(const Object &body)
{
  const SavedForm form(shape::kBodyType, wire_table());
  Hasher128 h(ident::tag::TestOnly);
  h.str(form.bytes(body));
  string value, bytes;
  append_hash(value, form.hash(body));
  append_hash(bytes, h.finish());
  return {value.c_str(), bytes.c_str()};
}

void test_built()
{
  for (const Sample &s : samples()) {
    const ObjectPtr body = made(s.parts());
    const auto &k = as_body(body).k;
    UT_CHECK(k.faces.live_count() == s.faces && k.regions.live_count() == s.regions);
    UT_CHECK(shape::has_curved_faces(as_body(body)) && passes_body_check(as_body(body)));
    const auto got = hashes(*body);
    UT_CHECK(is_text(got[0], s.hash) && is_text(got[1], s.bytes));
    if (s.regions == 2) {
      UT_CHECK(topo::occupancy(k, topo::RegionRef(1)) == topo::Occupancy::Solid);
    }
  }
  UT_CHECK(!shape::has_curved_faces(Built({kRectangle, equal_storeys(1, 3)}).body(1)));
  UT_CHECK(!shape::has_curved_faces(as_body(made(fan_of_wires(2)))));
}

/* The parts of a body give it again, also if they come in another order and each edge the other way round. */
void test_order()
{
  for (const Sample &s : samples()) {
    const ObjectPtr body = made(s.parts());
    BodyParts parts;
    UT_CHECK(shape::parts_of(as_body(body), parts));
    std::reverse(parts.edges.begin(), parts.edges.end());
    for (BodyParts::Edge &e : parts.edges) {
      std::swap(e.from, e.to);
      std::swap(e.t0, e.t1);
    }
    std::reverse(parts.vertices.begin(), parts.vertices.end());
    const uint32_t last = uint32_t(parts.vertices.size()) - 1;
    for (uint32_t &corner : parts.corners) {
      corner = last - corner;
    }
    for (BodyParts::Edge &e : parts.edges) {
      e.from = last - e.from;
      e.to = last - e.to;
    }
    const SavedForm form(shape::kBodyType, wire_table());
    UT_CHECK(form.bytes(*made(std::move(parts))) == form.bytes(*body));
  }
}

/* ---- The saved form, renaming, groups ---- */

void test_saved()
{
  const SavedForm form(shape::kBodyType, wire_table());
  for (const Sample &s : samples()) {
    const ObjectPtr body = made(s.parts());
    form.check_rename(*body);
    form.check(*body, (form.bytes(*body).size() / 60) | 1);
    /* a renamed one is as good, though many of its edges run the other way */
    IdList ids;
    form.fns.ids(*body, ids);
    IdMap map;
    int number = 0;
    for (const PersistentId &id : ids.elements) {
      map.set(id, ident::derive(ident::tag::TestOnly, "renamed", number++));
    }
    string why;
    const ObjectPtr renamed = form.fns.rename(*body, map, why);
    UT_CHECK(renamed && passes_body_check(as_body(renamed)));
  }
}

/* A changed complex with a correct hash. */
void test_damaged()
{
  const SavedForm form(shape::kBodyType, wire_table());
  const ObjectPtr body = made(cut_road_body());
  const auto refuses = [&](const std::function<void(topo::Complex<geom::Lattice> &)> &change, const char *part) {
    Body other = as_body(body);
    change(other.k);
    return form.refuses(other, part);
  };
  constexpr const char *kOther = "a complex that body.finish doesn't make";
  UT_CHECK(refuses([](auto &k) { k.edges.template get<".e.tol">().set(0, -1.0); }, "the tolerance of an edge is neg"));
  UT_CHECK(refuses([](auto &k) { k.edges.template get<".e.tol">().set(0, double(NAN)); }, "the tolerance of an edge"));
  UT_CHECK(refuses([](auto &k) { k.global.template get<".g.skeleton_tol">().set(0, double(NAN)); }, "a tolerance of "));
  UT_CHECK(refuses([](auto &k) { k.global.template get<".g.curve_tol">().set(0, 3.0); }, kOther));
  UT_CHECK(refuses([](auto &k) { k.faces.template get<".f.surface">().set(0, {}); }, "but no surface that takes one"));
  UT_CHECK(refuses([](auto &k) { k.coedges.template get<".c.pcurve">().set(0, {}); }, "but one of them has none"));
}

/* At two depths of groups, where each has other ids. */
void test_groups()
{
  for (const Sample &s : samples()) {
    WireBench b(std::vector<const DefMaker *>{});
    body_makers() = {s.parts};
    DefMaker d(*b.table, "d1");
    d.out("body", d.add("test.body", {}));
    use_two_depths(b, d, {"body"});
    b.run_ok();
    UT_CHECK(!(b.r.outputs[0].hash() == b.r.outputs[1].hash()));
    UT_CHECK(passes_body_check(b.body(0)) && passes_body_check(b.body(1)));
  }
}

/* ---- What is refused ---- */

bool says(const std::string &got, const char *part)
{
  const bool good = got.find(part) != std::string::npos;
  if (!good) {
    fprintf(stderr, "  got: %s\n  wanted: %s\n", got.c_str(), part);
  }
  return good;
}
bool refuses(BodyParts parts, const std::function<void(BodyParts &)> &change, const char *part,
             shape::BodyFault::Kind kind)
{
  change(parts);
  Body body;
  uint32_t bent = 0;
  shape::BodyFault fault;
  return !shape::build_body(std::move(parts), body, bent, fault) && fault.kind == kind &&
         says(fault.text.c_str(), part);
}

/* What build_body() finds. */
void test_unbuildable()
{
  using Kind = shape::BodyFault::Kind;
  const auto road = [](const std::function<void(BodyParts &)> &change, const char *part, Kind kind = Kind::Other) {
    return refuses(cut_road_body(), change, part, kind);
  };
  UT_CHECK(road([](BodyParts &p) { p.lines[1] = {}; }, "needs a line for each of its edges, but one", Kind::Face));
  UT_CHECK(road([](BodyParts &p) { p.lines.clear(); }, "needs a line for each of its edges, but one", Kind::Face));
  UT_CHECK(road([](BodyParts &p) { p.lines.pop_back(); }, "as many lines on surfaces as corners"));
  UT_CHECK(road([](BodyParts &p) { p.lines[1] = p.lines[0]; }, "has a curve on its surface for an edge that is str",
                Kind::Face));
  UT_CHECK(road([](BodyParts &p) { p.lines[0] = p.lines[1]; }, "has a straight line on its surface for an edge that ",
                Kind::Face));
  UT_CHECK(road([](BodyParts &p) { p.faces[0].surface = {}; }, "has a line for an edge, but no surface", Kind::Face));
  UT_CHECK(road([](BodyParts &p) { p.faces[0].surface = p.lines[0]; }, "has a surface that isn't one", Kind::Face));
  UT_CHECK(road([](BodyParts &p) { p.edges[0].curve = p.lines[0]; }, "the curve of an edge isn't a curve in space"));
  UT_CHECK(road([](BodyParts &p) { p.edges[0].t1 = p.edges[0].t0; }, "an edge has no part of its curve"));
  UT_CHECK(road([](BodyParts &p) { p.edges[0].tolerance = NAN; }, "the tolerance of an edge is negative, or larger"));
  UT_CHECK(road([](BodyParts &p) { p.edge_tolerance /= 4; }, "the tolerance of an edge is negative, or larger"));
  UT_CHECK(road([](BodyParts &p) { p.skeleton_tolerance = -1; }, "a tolerance of the body is negative"));
  UT_CHECK(road([](BodyParts &p) { p.edges.append(p.edges[0]); }, "an edge is stated twice"));
  UT_CHECK(road([](BodyParts &p) { std::swap(p.edges[0].to, p.edges[1].to); }, "for an edge that no face has"));

  UT_CHECK(refuses(ground_body(2, true), [](BodyParts &p) { p.faces[8].reversed = true; },
                   "is said to be on the back of a surface, but has none", Kind::Face));
  UT_CHECK(refuses(ground_body(1, false),
                   [](BodyParts &p) {
                     curves::Segment2 line;
                     CurvedMaker::need(curves::Segment2::make(0, 0, 1, 1, line));
                     p.lines[0] = curves::store_interner(p.geometry)(curves::segment2_kind(), line);
                   },
                   "has a line for an edge, but no surface that takes one", Kind::Face));
  UT_CHECK(refuses(ground_body(1, false),
                   [](BodyParts &p) {
                     BodyParts::Wire wire;
                     wire.id = test_id("wire");
                     wire.from = 0;
                     wire.to = 2;
                     wire.catenary = 50 * 8192;
                     wire.radius = 0.01;
                     p.wires.append(wire);
                   },
                   "a body can't have wires and curved faces", Kind::Other));
  /* a space with two names, one that isn't closed, and one that nobody named */
  UT_CHECK(refuses(ground_body(2, true), [](BodyParts &p) { p.faces[1].side[1] = test_id("other"); }, "",
                   Kind::OneRoom));
  UT_CHECK(refuses(ground_body(2, true), [](BodyParts &p) { p.faces[1].side[1] = {}; }, "", Kind::NoSpace));
  UT_CHECK(refuses(ground_body(2, false), [](BodyParts &p) { p.faces[1].side[1] = test_id("space"); }, "",
                   Kind::Open));
}

/* A sheet that lies on the bottom of the ground: its rooms can't be found. Which faces touch isn't said, as only the
 * full check knows it. */
void test_touching()
{
  BodyParts parts = ground_body(2, true);
  parts.edges.append(BodyParts::Edge{0, 0, PoolRef(), 0, 0, 1});
  BodyParts::Face sheet;
  sheet.id = test_id("sheet");
  sheet.loops = 1;
  parts.loop_sizes.append(3);
  for (const std::array<double, 2> &at : {std::array{2.0, 2.0}, std::array{5.0, 2.0}, std::array{2.0, 5.0}}) {
    geom::Point<geom::Lattice> p;
    UT_CHECK(topo::round_point<geom::Lattice>(litestl::math::double3(at[0] * 8192, at[1] * 8192, -5 * 8192.0), p));
    parts.corners.append(uint32_t(parts.vertices.size()));
    parts.vertices.append(BodyParts::Vertex{test_id("sheet", at[0], at[1]), p});
    parts.lines.append(PoolRef());
  }
  parts.edges[int(parts.edges.size()) - 1].from = uint32_t(parts.vertices.size()) - 2;
  parts.edges[int(parts.edges.size()) - 1].to = uint32_t(parts.vertices.size()) - 1;
  parts.faces.append(sheet);
  Body body;
  uint32_t bent = 0;
  shape::BodyFault fault;
  UT_CHECK(!shape::build_body(std::move(parts), body, bent, fault));
  UT_CHECK(fault.kind == shape::BodyFault::Kind::Touching && fault.faces.size() == 0);
  UT_CHECK(says(fault.text.c_str(), "TouchingShell"));
}

/* What only the full check finds. */
bool check_says(BodyParts parts, const char *part, size_t faces)
{
  const ObjectPtr body = made(std::move(parts));
  shape::BodyIssue issue;
  return !shape::check_body(as_body(body), issue) && issue.faces.size() == faces && says(issue.text.c_str(), part);
}
void test_wrong()
{
  /* the cut is 3 cm from the road, and may only be 1.5 cm or nothing */
  UT_CHECK(check_says(cut_road_body(1 / 64.0), "an edge leaves the surface of its face by more than its tolerance", 1));
  UT_CHECK(check_says(cut_road_body(0), "an edge leaves the surface of its face by more than its tolerance", 1));

  /* an edge that lies on other ground, which has the same corners */
  BodyParts parts = ground_body(1, false);
  CurvedMaker m;
  m.parts = std::move(parts);
  const PoolRef other = m.add_ground(0, 0, 3, [](int i, int j) { return ((7 * i + 5 * j) % 11) / 8.0 + (i == 1); });
  m.parts.edges.remove_at(0, true);
  m.drape(other, m.parts.corners[0], m.parts.corners[1]);
  UT_CHECK(check_says(std::move(m.parts), "an edge or a corner of a face is farther from the ground than its", 1));

  parts = ground_body(1, false);
  parts.faces[0].reversed = true;
  UT_CHECK(check_says(std::move(parts), "a face looks to the other side than its surface", 1));
  parts = cut_road_body();
  parts.edges[0].t1 *= 0.75;
  UT_CHECK(check_says(std::move(parts), "the curve of an edge doesn't end at the points of the edge", 1));
}

/* ---- Sizes ---- */

Size size_of_one(const Object &body)
{
  string why;
  const SavedForm form(shape::kBodyType, wire_table());
  const std::string bytes = form.bytes(body);
  const int64_t before = allocated_bytes();
  const ObjectPtr copy = form.read(bytes, why);
  return {form.fns.bytes(*copy), allocated_bytes() - before};
}
void test_size()
{
  for (const Sample &s : samples()) {
    UT_CHECK(good_size(s.name, size_of_one(*made(s.parts()))));
  }
  UT_CHECK(good_size("a small tile", size_of_one(*made(tile(8, true)))));
}

void print_times()
{
  using Clock = std::chrono::steady_clock;
  const SavedForm form(shape::kBodyType, wire_table());
  for (const bool solid : {false, true}) {
    BodyParts parts = tile(40, solid);
    printf("a tile of 2 km, %s: %d faces\n", solid ? "solid" : "a sheet", int(parts.faces.size()));
    const Clock::time_point start = Clock::now();
    const ObjectPtr body = made(std::move(parts));
    const Clock::time_point built = Clock::now();
    const std::string bytes = form.bytes(*body);
    const Clock::time_point saved = Clock::now();
    string why;
    const ObjectPtr read = form.read(bytes, why);
    const Clock::time_point loaded = Clock::now();
    UT_CHECK(read && form.hash(*read) == form.hash(*body));
    const auto seconds = [](Clock::duration d) { return std::chrono::duration<double>(d).count(); };
    printf("  built in %.2f s, saved in %.2f s (%.2f MB), loaded in %.2f s\n", seconds(built - start),
           seconds(saved - built), double(bytes.size()) / 1e6, seconds(loaded - saved));
    print("  its size", size_of_one(*body));
    Vector<shape::PlacedBody, 1> bodies;
    bodies.append(shape::PlacedBody());
    bodies.last().body = body;
    shape::PlacedMesh mesh;
    const Clock::time_point meshed = Clock::now();
    UT_CHECK(shape::build_placed_mesh({bodies.data(), bodies.size()}, shape::MeshLimits(), mesh, why));
    printf("  drawn in %.2f s: %d triangles, %.1f MB without the body\n", seconds(Clock::now() - meshed),
           int(mesh.indices.size() / 3), double(mesh.bytes() - form.fns.bytes(*body)) / 1e6);
  }
}

void print_checks()
{
  using Clock = std::chrono::steady_clock;
  struct Tile {
    int blocks;
    double wave, wave_length;
  };
  for (const Tile &t : {Tile{8, 7, 520}, Tile{8, 3, 260}, Tile{40, 7, 520}}) {
    const ObjectPtr body = made(tile(t.blocks, true, t.wave, t.wave_length));
    const Clock::time_point start = Clock::now();
    shape::BodyIssue issue;
    const bool good = shape::check_body(as_body(body), issue);
    printf("%d blocks, a wave of %g m each %g m: %d faces, checked in %.1f s: %s\n", t.blocks, t.wave, t.wave_length,
           int(as_body(body).k.faces.live_count()), std::chrono::duration<double>(Clock::now() - start).count(),
           good ? "good" : issue.text.c_str());
    for (const PersistentId &id : issue.faces) {
      string text;
      append_hash(text, id);
      printf("  the face %s\n", text.c_str());
    }
    fflush(stdout);
  }
}

} // namespace

int main(int argc, char **argv)
{
  if (argc == 2 && !strcmp(argv[1], "--hashes")) {
    for (const Sample &s : samples()) {
      const auto got = hashes(*made(s.parts()));
      printf("%s\n       \"%s\", \"%s\"},\n", s.name, got[0].c_str(), got[1].c_str());
    }
    return ut_test_end();
  }
  if (argc == 2 && !strcmp(argv[1], "--measure")) {
    for (const Sample &s : samples()) {
      print(s.name, size_of_one(*made(s.parts())));
    }
    print("a small tile", size_of_one(*made(tile(8, true))));
    return ut_test_end();
  }
  if (argc == 2 && !strcmp(argv[1], "--times")) {
    print_times();
    return ut_test_end();
  }
  if (argc == 2 && !strcmp(argv[1], "--check")) {
    print_checks();
    return ut_test_end();
  }
  test_built();
  test_order();
  test_saved();
  test_damaged();
  test_groups();
  test_unbuildable();
  test_touching();
  test_wrong();
  test_size();
  return ut_test_end();
}