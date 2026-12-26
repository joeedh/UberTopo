/* gen/terrain: the type `terrain`, the surface, and the body of a tile of ground (docs/design/procedural-terrain.md),
 * without coredcc. test_terrain_ops.cc has what the ops refuse, and ground.height.
 *
 *   test_terrain             all tests
 *   test_terrain --hashes    prints the hashes that every compiler has to give, after a change
 *   test_terrain --times     prints how long tiles of 400 m and 2 km take */

#include "support/terrain_ground.h"

#include <chrono>
#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;
using shape::BodyParts;

namespace {

/* ---- The type ---- */

void test_type()
{
  const Heights h(9, 12, hill);
  const ObjectPtr v = terrain_of(h, 2.5, 1);
  const Terrain &t = static_cast<const Terrain &>(*v);
  UT_CHECK(t.rows() == 9 && t.columns() == 12 && t.margin() == 1 && t.spacing() == 2.5);
  UT_CHECK(t.cell_rows() == 6 && t.cell_columns() == 9);
  UT_CHECK(t.field().x0 == -5.5 * 2.5 * 8192 && t.field().y0 == -4 * 2.5 * 8192);

  const SavedForm form(terrain::kTerrainType, product_table());
  form.check(*v, 1);
  string why;
  UT_CHECK(form.hash(*form.fns.rename(*v, IdMap(), why)) == form.hash(*v));
  /* the hash is over everything */
  Heights other = h;
  other.at(8, 11) += 1 / 1024.0;
  std::set<std::string> all;
  for (const ObjectPtr &p : {v, terrain_of(other, 2.5, 1), terrain_of(h, 2.625, 1), terrain_of(h, 2.5, 2),
                             terrain_of(Heights(12, 9, [&](int j, int i) { return h.z[size_t(9 * j + i)]; }), 2.5, 1)})
  {
    all.insert(hash_text(form.hash(*p)));
  }
  UT_CHECK(all.size() == 5);
  /* a spacing between two multiples of 2^-30 m is rounded, so that it has one form, and -0 is 0 */
  UT_CHECK(form.hash(*terrain_of(h, 0.3, 1)) == form.hash(*terrain_of(h, 0.3 + 1e-12, 1)));
  UT_CHECK(form.hash(*terrain_of(Heights(4, 4, [](int, int) { return -0.0; }), 1, 0)) ==
           form.hash(*terrain_of(Heights(4, 4, [](int, int) { return 0.0; }), 1, 0)));
  /* and nothing else is read */
  std::string bytes = form.bytes(*v);
  const double odd = 2.5 + 0x1p-40, minus = -0.0;
  std::string changed = bytes;
  memcpy(changed.data() + 12, &odd, 8);
  UT_CHECK(!form.read(changed, why));
  changed = bytes;
  memcpy(changed.data() + 20, &minus, 8);
  UT_CHECK(!form.read(changed, why));

  const int64_t before = allocated_bytes();
  const ObjectPtr large = terrain_of(Heights(80, 90, hill), 5, 0);
  UT_CHECK(good_size("a terrain", Size{form.fns.bytes(*large), allocated_bytes() - before}));
}

/* ---- The body ---- */

struct Tile {
  const char *name;
  int rows, columns;
  GroundOptions options;
  const char *classes;
  /* what every compiler has to give: the value, and the saved bytes */
  const char *hash, *bytes;
};
const Tile kTiles[] = {
    {"9 blocks", 13, 13, {5, 0, 4}, "9 terrain 1 terrain_bottom 4 terrain_side",
     "9bac3ecb6c59f043515d2393d05ad7af", "2d166b330df60d0b52d0b6c87dc6335c"},
    {"with a margin, not square, and another block", 14, 20, {7.3, 2, 3}, "15 terrain 1 terrain_bottom 4 terrain_side",
     "cf230cb988e45d820c9c2f432d1ab766", "b67679fab69128420dc575758eded76c"},
    {"one block, close samples", 6, 6, {0.1, 1, 3, "", 1, ""}, "1 terrain 1 terrain_bottom 4 terrain_side",
     "2ee22f2a126e0501223ddbd20cda0b6b", "81cbef640817d4f049014c79f004e5b5"},
};

void test_bodies()
{
  for (const Tile &tile : kTiles) {
    const Heights h(tile.rows, tile.columns, hill);
    const GroundOptions &o = tile.options;
    GroundBench b(h, o);
    b.run_ok();
    const Body &body = b.body();
    UT_CHECK(is_text(classes_of(body), tile.classes) && is_good_ground(body));
    UT_CHECK(body.materials.size() == (*o.material ? 2 : 1) && std::string(body.materials[0].c_str()) == o.earth);

    /* every corner is on the surface, or at the bottom */
    const double low = *std::min_element(h.z.begin(), h.z.end()) - o.depth, step = shape::kStep;
    const double half[2] = {(tile.columns - 1 - 2 * o.margin) * o.spacing / 2,
                            (tile.rows - 1 - 2 * o.margin) * o.spacing / 2};
    int bottom = 0, border = 0;
    for (uint32_t i = 0; i < body.k.verts.live_count(); i++) {
      const auto steps = geom::to_double3<geom::Lattice>(body.k.pos(topo::VertRef(i)));
      const double x = steps[0] * step, y = steps[1] * step, z = steps[2] * step;
      const bool at_end[2] = {std::fabs(std::fabs(x) - half[0]) < 1.01 * step,
                              std::fabs(std::fabs(y) - half[1]) < 1.01 * step};
      UT_CHECK(std::fabs(x) <= half[0] && std::fabs(y) <= half[1]);
      border += at_end[0] || at_end[1];
      if (at_end[0] && at_end[1] && std::fabs(z - low) <= step) {
        bottom++;
        continue;
      }
      UT_CHECK(std::fabs(z - surface_at(h, o.spacing, x, y).height) <= step * 0.6);
    }
    const int blocks[2] = {int((tile.columns - 1 - 2 * o.margin) / o.block),
                           int((tile.rows - 1 - 2 * o.margin) / o.block)};
    UT_CHECK(bottom == 4 && border == 4 + 2 * (blocks[0] + blocks[1]));

    const auto got = hashes_of(body, shape::kBodyType);
    UT_CHECK(is_text(got[0], tile.hash) && is_text(got[1], tile.bytes));
    SavedForm(shape::kBodyType, product_table()).check_rename(body);
  }
}

/* A block, a side and the bottom keep their ids when heights change, and a changed height changes only them. */
void test_ids()
{
  Heights h(13, 13, hill);
  GroundBench b(h, {});
  b.run_ok();
  const std::set<PersistentId> before = ids_of(b.body());
  const std::string old = hashes_of(b.body(), shape::kBodyType)[0];
  UT_CHECK(before.size() == 16 + 4 + 9 + 4 + 1 + 1);
  h.at(6, 6) += 3;
  b.heights(h);
  b.run_ok();
  UT_CHECK(ids_of(b.body()) == before && hashes_of(b.body(), shape::kBodyType)[0] != old);
  /* blocks of another size have the ids of their rows and columns */
  b.set("d1", 2, whole(6), ValueSlot::Kind::Input, 1);
  b.run_ok();
  UT_CHECK(is_text(classes_of(b.body()), "4 terrain 1 terrain_bottom 4 terrain_side") && is_good_ground(b.body()));
  const std::set<PersistentId> fewer = ids_of(b.body());
  UT_CHECK(std::includes(before.begin(), before.end(), fewer.begin(), fewer.end()));
}

/* ---- The bottom of steep ground ---- */

void test_steep()
{
  /* A wall of 400 m between two samples: beside it the surface goes about 30 m below the lowest sample. */
  const Heights cliff(9, 9, [](int, int i) { return i < 4 ? 0.0 : 400.0; });
  GroundOptions o;
  GroundBench b(cliff, o);
  UT_CHECK(
      b.fails(ErrorCode::OpFailed, "terrain.body: between the samples near row 0, column 2 the ground can go below"));
  o.depth = 80;
  GroundBench deep(cliff, o);
  deep.run_ok();
  UT_CHECK(is_good_ground(deep.body()));
  /* A slope of about 63 degrees: the blocks face the side more than they face up. They are still seen from above. */
  o.depth = 20;
  const auto slope = [](int bumps) {
    return Heights(9, 9, [bumps](int j, int i) { return 10.0 * i + bumps * ((3 * i + 5 * j) % 7) / 8.0; });
  };
  GroundBench low(slope(1), o);
  low.run_ok();
  UT_CHECK(is_good_ground(low.body()));
  /* without bumps the corners of a block are in one plane */
  low.heights(slope(0));
  low.run_ok();
  UT_CHECK(is_good_ground(low.body()));
  SavedForm(shape::kBodyType, product_table()).check(low.body(), 97);
}

/* ---- Finding the faces of a body again ---- */

bool finds(const BodyParts &parts, const Terrain &t, const char *part)
{
  terrain::GroundFaces found;
  string why;
  const bool good =
      !terrain::find_ground_faces(parts, t, found, why) && std::string(why.c_str()).find(part) != std::string::npos;
  if (!good) {
    fprintf(stderr, "  got: %s\n  wanted: %s\n", why.c_str(), part);
  }
  return good;
}

void test_found()
{
  const Heights h(14, 20, hill);
  const GroundOptions o = {7.3, 2, 3};
  GroundBench b(h, o);
  b.run_ok();
  BodyParts parts;
  UT_CHECK(shape::parts_of(b.body(), parts));
  terrain::GroundFaces found;
  string why;
  UT_CHECK(terrain::find_ground_faces(parts, b.terrain(), found, why));
  UT_CHECK(found.blocks.size() == 15 && !found.surface.none());
  /* the corners of the bottom, and the sides between them */
  const auto place = [&](uint32_t vertex, int axis) { return parts.vertices[int(vertex)].at[axis].raw; };
  constexpr int kSigns[4][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}};
  for (int c = 0; c < 4; c++) {
    UT_CHECK((place(found.low[c], 0) > 0 ? 1 : -1) == kSigns[c][0]);
    UT_CHECK((place(found.low[c], 1) > 0 ? 1 : -1) == kSigns[c][1]);
    uint32_t first = 0;
    for (uint32_t f = 0; f < found.sides[c]; f++) {
      first += parts.loop_sizes[int(f)];
    }
    std::set<uint32_t> corners;
    for (uint32_t i = 0; i < parts.loop_sizes[int(found.sides[c])]; i++) {
      corners.insert(parts.corners[int(first + i)]);
    }
    UT_CHECK(corners.contains(found.low[c]) && corners.contains(found.low[(c + 1) % 4]));
  }

  /* another terrain: a height, the spacing, the margin */
  Heights other = h;
  other.at(0, 0) += 1;
  const auto terrain_like = [](const ObjectPtr &p) -> const Terrain & { return static_cast<const Terrain &>(*p); };
  const ObjectPtr higher = terrain_of(other, 7.3, 2), wider = terrain_of(h, 7.4, 2), inner = terrain_of(h, 7.3, 1);
  UT_CHECK(finds(parts, terrain_like(higher), "belongs to another terrain"));
  UT_CHECK(finds(parts, terrain_like(wider), "belongs to another terrain"));
  UT_CHECK(finds(parts, terrain_like(inner), "another size, spacing or margin"));

  const auto changed = [&](const std::function<void(BodyParts &)> &change, const char *part) {
    BodyParts p;
    UT_CHECK(shape::parts_of(b.body(), p));
    change(p);
    return finds(p, b.terrain(), part);
  };
  UT_CHECK(changed([](BodyParts &p) { p.classes[0] = "road"; }, "a face of the class \"road\""));
  UT_CHECK(changed([](BodyParts &p) { p.inside[0].second = topo::Occupancy::Empty; }, "isn't one solid space"));
  UT_CHECK(changed([](BodyParts &p) { std::swap(p.classes[1], p.classes[2]); }, "one bottom with four corners"));
  UT_CHECK(changed([&](BodyParts &p) { p.faces[int(found.blocks[3])].surface = litestl::attr::PoolRef(); },
                   "isn't on a terrain"));
  UT_CHECK(finds(BodyParts(), b.terrain(), "isn't one solid space"));
}

/* ---- Times ---- */

void print_times()
{
  using Clock = std::chrono::steady_clock;
  for (const int size : {101, 421}) {
    const int margin = size == 421 ? 10 : 0;
    const Heights h(size, size, wide_hills);
    const auto ms = [](Clock::time_point from) {
      return std::chrono::duration<double, std::milli>(Clock::now() - from).count();
    };
    double grid = 1e9, body = 1e9, hash = 1e9, save = 1e9, load = 1e9;
    size_t bytes = 0;
    const SavedForm form(shape::kBodyType, product_table());
    const Value heights = heights_value(h);
    for (int round = 0; round < 3; round++) {
      Bench b;
      b.table = &product_table();
      DefMaker d(*b.table, "d1");
      const std::string made =
          d.add("terrain.grid", {{"heights", heights}, {"spacing", number(5)}, {"margin", whole(margin)}});
      d.out("terrain", made);
      use_defs(b, {&d});
      auto at = Clock::now();
      b.run_ok();
      grid = std::min(grid, ms(at));
      GroundBench g(h, {5, margin, 10});
      at = Clock::now();
      g.run_ok();
      body = std::min(body, ms(at));
      at = Clock::now();
      form.hash(g.body());
      hash = std::min(hash, ms(at));
      at = Clock::now();
      const std::string saved = form.bytes(g.body());
      save = std::min(save, ms(at));
      bytes = saved.size();
      string why;
      at = Clock::now();
      UT_CHECK(form.read(saved, why));
      load = std::min(load, ms(at));
    }
    printf(
        "%d x %d samples: terrain.grid %.1f ms, with terrain.body %.1f ms (its hash %.1f ms in it), save %.1f ms and "
        "%.2f MB, load %.1f ms\n",
        size, size, grid, body, hash, save, double(bytes) * 1e-6, load);
  }
}

} // namespace

int main(int argc, char **argv)
{
  if (argc == 2 && !strcmp(argv[1], "--hashes")) {
    for (const Tile &tile : kTiles) {
      GroundBench b(Heights(tile.rows, tile.columns, hill), tile.options);
      b.run_ok();
      const auto got = hashes_of(b.body(), shape::kBodyType);
      printf("%s\n     \"%s\", \"%s\"},\n", tile.name, got[0].c_str(), got[1].c_str());
    }
    return ut_test_end();
  }
  if (argc == 2 && !strcmp(argv[1], "--times")) {
    print_times();
    return ut_test_end();
  }
  test_type();
  test_bodies();
  test_ids();
  test_steep();
  test_found();
  return ut_test_end();
}
