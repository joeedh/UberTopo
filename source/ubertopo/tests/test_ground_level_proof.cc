/* The road of plan 7 and the masks and plants of plan 8 on ground that terrain.level and terrain.level_along changed
 * (docs/plans/2026-12-28-small-site.md, stage 2). The graphs are data/proc/terrain_road.* and stand.*. */

#include "support/ground_level.h"
#include "support/second_road.h"
#include "support/stand_bench.h"
#include "support/tile_bench.h"

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

/* ---- The road ---- */

/* The tile of 200 m with a hut and a yard beside its road, and with a drive between them. The road is fitted to that
 * ground and passes all its checks, and the ground under both is level in the body too. */
void test_road()
{
  LevelCase c{small_heights(),
              kTileSpacing,
              kTileMargin,
              {{"hut", -40, 62, 12, 9, 104, 25}, {"yard", 55, -60, 25, 18, 103, -10}},
              0.4};
  c.line = {{{"a", -40, 62, 104}, {"b", -28, 58, 104}, {"c", 30, 52, 105}}, 4, 0.6, 0};
  LevelBench level(c);
  level.run_ok();
  const Heights ground = level.heights();
  double cut = 0, fill = 0;
  for (size_t i = 0; i < c.h.z.size(); i++) {
    const double up = ground.z[i] - c.h.z[i];
    cut = std::max(cut, 0 - up);
    fill = std::max(fill, up);
  }
  printf("the tile with a road: up to %.2f m cut and %.2f m filled\n", cut, fill);
  UT_CHECK(cut > 0.5 && fill > 0.5);

  TileBench plain("terrain_road", "", true), b("terrain_road", "", true);
  plain.run_ok();
  b.heights(ground);
  b.run_ok();
  const ObjectPtr body = b.tile_body();
  PlacedFacts facts;
  UT_CHECK(is_text(check_placed(b.ground(), b.corridor(), static_cast<const Body &>(*body), facts), ""));
  UT_CHECK(is_good_ground(static_cast<const Body &>(*body)));
  const shape::PlacedMesh mesh = mesh_of(body);
  int points = 0;
  double worst = 0;
  for (const LevelPlace &p : c.places) {
    UT_CHECK(unevenness(level.terrain(), p, 200) < 1e-11);
    const auto corner = corners_of(p);
    for (int i = 0; i <= 8; i++) {
      for (int j = 0; j <= 8; j++) {
        const double u = i / 8.0, v = j / 8.0;
        const double x = corner[2].x + (corner[1].x - corner[2].x) * u + (corner[3].x - corner[2].x) * v;
        const double y = corner[2].y + (corner[1].y - corner[2].y) * u + (corner[3].y - corner[2].y) * v;
        const OnTop top = top_at(mesh, x, y);
        UT_CHECK(top.material == "grass");
        worst = std::max(worst, std::fabs(top.z - p.height));
        points++;
      }
    }
  }
  /* a body has steps of 0.12 mm, and the triangles are floats */
  printf("the ground's triangles under two places: %.5f m off at most, at %d points\n", worst, points);
  UT_CHECK(worst < 0.0003);
}

/* ---- The stand ---- */

/* The nodes of terrain.level in the root of `stand`. All others get their ground from it. */
constexpr const char *kLevelNodes = "  node 941 place.points\n    before = none\n"
                                    "  node 942 attr.get\n    param name \"key\"\n    items = 941 items\n"
                                    "  node 943 column.by_text\n    keys = 942 values\n    before = none\n"
                                    "  node 944 place.offset\n    items = 941 items\n    by = none\n"
                                    "    heights = 943 values\n"
                                    "  node 945 column.by_text\n    keys = 942 values\n    before = none\n"
                                    "  node 946 column.by_text\n    keys = 942 values\n    before = none\n"
                                    "  node 950 terrain.level\n    terrain = GRID\n    places = 944 items\n"
                                    "    widths = 945 values\n    depths = 946 values\n    slope = value\n";

/* Their values, as in a file. */
std::string level_values(const LevelCase &c)
{
  const std::string count = std::to_string(c.places.size());
  const auto row = [](const LevelPlace &p, std::initializer_list<double> numbers) {
    string out;
    append(out, "  row ");
    append_quoted(out, p.key);
    for (const double v : numbers) {
      append(out, " ");
      append_float(out, v);
    }
    return std::string(out.c_str()) + "\n";
  };
  std::string out = "list d9/941.points place_point " + count + " key x y direction\n";
  for (const LevelPlace &p : c.places) {
    out += row(p, {p.x, p.y, p.direction});
  }
  const std::pair<int, double LevelPlace::*> columns[] = {
      {943, &LevelPlace::height}, {945, &LevelPlace::width}, {946, &LevelPlace::depth}};
  for (const auto &[node, member] : columns) {
    out += "list d9/" + std::to_string(node) + ".numbers text_number " + count + " text number\n";
    for (const LevelPlace &p : c.places) {
      out += row(p, {p.*member});
    }
  }
  return out + "value d9/950.slope 0.5\n";
}

struct LevelStand : StandBench {
  explicit LevelStand(const LevelCase &c)
      : StandBench("stand",
                   {{"coll", "103 41"},
                    {"coll", "102 41"},
                    {"coll", "101 41"},
                    {"corridor", "41 corridor"},
                    {"terrain", "950 terrain"}},
                   {/* the body, the road's heights, its fit, and the plants */
                    {" = 16 terrain\n", " = 950 terrain\n"},
                    {" = 16 terrain\n", " = 950 terrain\n"},
                    {" = 16 terrain\n", " = 950 terrain\n"},
                    {" = 16 terrain\n", " = 950 terrain\n"},
                    {"GRID", "16 terrain"},
                    {"op place.set 1\n", "op place.points 1\nop place.set 1\n"},
                    {"op terrain.grid 1\n", "op terrain.grid 1\nop terrain.level 1\n"},
                    /* only the mask of the road */
                    {"    items = in 1\n    flags = 113 flags\n", "    items = in 1\n    flags = 107 flags\n"}},
                   kLevelNodes, level_values(c))
  {
    heights();
  }
};

void test_stand()
{
  const Heights before = stand_heights();
  LevelCase c{before, kTileSpacing, kTileMargin, {}, 0.5};
  /* 2 m above or below the ground, two of them beside the road */
  for (const auto &[key, x, y, up] : {std::tuple{"north", -100.0, 150.0, 2.0},
                                      {"south", 120.0, -200.0, -2.0},
                                      {"road", -110.0, -85.0, 0.5},
                                      {"bend", 100.0, 105.0, -1.0}})
  {
    c.places.push_back({key, x, y, 24, 16, surface_at(before, kTileSpacing, x, y).height + up, x});
  }
  LevelStand b(c);
  b.run_ok();
  const Terrain &terrain = static_cast<const Terrain &>(*b.r.outputs[4].object());
  const Heights ground(terrain.rows(), terrain.columns(),
                       [&](int row, int column) { return terrain.field().z[row * terrain.columns() + column] / 8192; });
  for (const LevelPlace &p : c.places) {
    UT_CHECK(unevenness(terrain, p, 60) < 1e-11);
  }
  /* every plant stands on the new ground */
  const Placements plants = b.placed(0);
  double worst = 0;
  int moved = 0, level = 0;
  for (int i = 0; i < plants.size(); i++) {
    const Frame f = plants.frame(i);
    worst = std::max(worst, std::fabs(f.at[2] - surface_at(ground, kTileSpacing, f.at[0], f.at[1]).height));
    moved += std::fabs(f.at[2] - surface_at(before, kTileSpacing, f.at[0], f.at[1]).height) > 0.1;
    for (const LevelPlace &p : c.places) {
      /* inside, by a square of 1 cm */
      if (overlap_of(p, f.at[0], f.at[1], 0.005) > 0.0000999) {
        level++;
        UT_CHECK(std::fabs(f.at[2] - p.height) < 1e-9);
      }
    }
  }
  printf("%d plants, %d of them moved with the ground, %d on level places\n", plants.size(), moved, level);
  UT_CHECK(worst < 1e-9 && moved > 60 && level > 15);
  /* the mask of the road takes away those that are less than 3 m from its slopes on this ground, and no others */
  const Collection &all = b.rows(2);
  std::set<PersistentId> stays;
  for (const PersistentId &id : b.rows(1).ids()->all()) {
    stays.insert(id);
  }
  const SecondRoad road(static_cast<const Corridor &>(*b.r.outputs[3].object()), 0.5);
  int gone = 0, wrong = 0, near = 0;
  for (int i = 0; i < all.size(); i++) {
    const Frame f = frame_in(*all.find("frame"), i);
    const double room = road.distance({f.at[0], f.at[1]}) - 3;
    const bool is_there = stays.count(all.ids()->all()[i]) > 0;
    gone += !is_there;
    near += std::fabs(room) < 0.001;
    wrong += std::fabs(room) >= 0.001 && is_there != (room > 0);
  }
  printf("the road takes %d of %d seedlings away\n", gone, all.size());
  UT_CHECK(wrong == 0 && near < 10 && gone > 100);
}

} // namespace

int main()
{
  test_road();
  test_stand();
  return ut_test_end();
}
