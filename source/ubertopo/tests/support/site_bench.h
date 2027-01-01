#pragma once

/* Runs the graph data/proc/small_site.*: a fenced compound with a table of buildings, a gate, lamps, masts and a drive,
 * beside a road on hills with trees (docs/plans/2026-12-28-small-site.md, stage 5). SitePlan has what a user would type
 * into its tables, so that tests can change it. */

#include "ground_level.h"
#include "shape_lines.h"
#include "tile_bench.h"

#include "ubertopo/proc/nodes/place/assembly.h"

namespace ubertopo::test {

/** The `small_site` graph uses node d13 as the root and node d5 for the compound. The ground and the road have the
 * numbers of tile::Node. */
namespace small_site {
constexpr const char *kRoot = "d13", *kCompound = "d5";
/** The outlines of the buildings, in the group that makes one building. */
constexpr const char *kBuilding = "d2";
constexpr int64_t kOutlines = 116;
/** Nodes of the root. */
constexpr int64_t kCompoundNode = 18, kTreeClearing = 53, kShrubArea = 54, kTreePoints = 101, kShrubPoints = 111;
/** Nodes of the compound. */
constexpr int64_t kPlaces = 10, kWidths = 12, kDepths = 13, kStoreyCounts = 14, kLevel = 20, kLevelGround = 23,
                  kSpacings = 37, kFence = 40, kGatePosts = 60, kGate = 74, kMasts = 80, kLampParts = 110, kLamps = 111,
                  kDrive = 120, kDriveGround = 125, kPan = 145, kTilt = 147, kPitches = 190;
/** Inputs of the compound. */
constexpr int64_t kSiteSeed = 2, kGateAngle = 3, kDriveWidth = 6, kGateRoom = 7;
/** The outputs of the file, and those that SiteBench adds. */
enum Output {
  kTile,
  kParts,
  kLampCopies,
  kTrees,
  kShrubs,
  kMastCopies,
  /** The ground that everything stands on, the corridor, the rows with a building before they have one, the lines of
   * the fence and the drive's body on the ground. */
  kGround,
  kCorridor,
  kBuildings,
  kFenceLine,
  kDriveLine,
  /** The rows that the copies of the lamp and the mast stand on. */
  kLampPlaces,
  kMastPlaces,
  /** Where the drive meets the road. */
  kMouth,
};
/** The samples of the ground are 2 m apart. */
constexpr double kSpacing = 2;
constexpr int kSide = 121;
} // namespace small_site

/** Gentle hills for the site, in metres, with a row from the south and a column from the west. They are rounded to 1 mm
 * and need no function of libm. */
inline double site_height(int row, int column, double hills)
{
  const double z = 5 * height_wave(column + 70, 151) + 4 * height_wave(row + 20, 173) +
                   1.5 * height_wave(column + 2 * row, 127) + 0.02 * column + 0.03 * row;
  return 100 + double(int64_t(hills * z * 1000 + 0.5)) / 1000;
}

struct SitePlan {
  struct Place {
    std::string key;
    /** The middle. */
    double x = 0, y = 0, direction = 0;
    double width = 10, depth = 8, storeys = 1, spacing = 2.5;
    /** Whether the ground is made level here. The guard's hut stands on the level place of the entrance. */
    bool level = true;
    /** Of a gable roof: how far it rises in 1 m. 0 is a flat roof. */
    double pitch = 0;
  };
  struct Spot {
    std::string key;
    double x = 0, y = 0, direction = 0;
  };
  struct Mast {
    std::string key;
    double x = 0, y = 0, pan = 0, tilt = 0;
  };
  using Outline = std::vector<std::array<double, 2>>;

  double hills = 1, gate_angle = 60, drive_width = 5;
  /** Between the drive and each post of the gate. */
  double gate_room = 1.5;
  int64_t seed = 7;
  std::vector<Place> places = {{"office", -10, 25, 0, 16, 10, 2, 2.5, true, 0.75},
                               {"store", 30, 26, 90, 20, 12, 1, 4},
                               {"guard", 19, -3, 0, 4, 4, 1, 2, false},
                               {"entrance", 12, -6, 0, 22, 14, 0, 0}};
  /** From the middle of the gate to the right around to it again. The graph leaves the gate open. */
  PathPoints fence = {{"gate_right", 12, -10, 0}, {"se", 45, -10, 0},  {"ne", 45, 40, 0},
                      {"nw", -25, 40, 0},         {"sw", -25, -10, 0}, {"gate_left", 12, -10, 0}};
  /** Both are in the middle of the gate, and the direction is that of the closed leaf. The graph moves them apart. */
  std::vector<Spot> gate_posts = {{"left", 12, -10, 0}, {"right", 12, -10, 180}};
  std::vector<Spot> lamps = {{"l1", 4, -8, 90},   {"l2", 22, -8, 90}, {"l3", -23, 15, 0},
                             {"l4", 5, 38, 270}, {"l5", 43, 5, 180}, {"l6", 14, 12, 90}};
  std::vector<Mast> masts = {{"south_west", -21, -6, 35, 20},
                             {"south_east", 41, -6, 145, 15},
                             {"north_east", 41, 36, -140, 25},
                             {"north_west", -21, 36, -30, 10}};
  PathPoints drive = {{"gate", 12, -6, 0}, {"road", 12, -41, 0}};
  Turns road = {{"a", -200, -60, 0, 0}, {"b", 0, -44, 300, 30}, {"c", 200, -60, 0, 0}};
  /** No tree grows in the first, and all shrubs in the second. */
  Outline clearing = {{-31, -16}, {51, -16}, {51, 46}, {-31, 46}}, shrubs = {{-22, -7}, {42, -7}, {42, 37}, {-22, 37}};

  /** Turns the compound with everything in it to the left. The road and the drive's end stay. */
  void turn_compound(double degrees, double about_x, double about_y)
  {
    const double angle = degrees * 3.14159265358979323846 / 180, c = std::cos(angle), s = std::sin(angle);
    const auto turn = [&](double &x, double &y) {
      const double a = x - about_x, b = y - about_y;
      x = about_x + a * c - b * s;
      y = about_y + a * s + b * c;
    };
    for (Place &p : places) {
      turn(p.x, p.y);
      p.direction += degrees;
    }
    for (std::vector<Spot> *spots : {&gate_posts, &lamps}) {
      for (Spot &p : *spots) {
        turn(p.x, p.y);
        p.direction += degrees;
      }
    }
    for (Mast &p : masts) {
      turn(p.x, p.y);
      p.pan = p.pan + degrees > 180 ? p.pan + degrees - 360 : p.pan + degrees;
    }
    for (auto &p : fence) {
      turn(p.x, p.y);
    }
    for (size_t i = 0; i + 1 < drive.size(); i++) {
      turn(drive[i].x, drive[i].y);
    }
    for (Outline *outline : {&clearing, &shrubs}) {
      for (auto &p : *outline) {
        turn(p[0], p[1]);
      }
    }
  }
  void turn_road(double degrees, double about_x, double about_y)
  {
    const double angle = degrees * 3.14159265358979323846 / 180, c = std::cos(angle), s = std::sin(angle);
    for (Turn &p : road) {
      const double a = p.x - about_x, b = p.y - about_y;
      p.x = about_x + a * c - b * s;
      p.y = about_y + a * s + b * c;
    }
  }
  /** Moves the road and the end of the drive by @p by metres to the north. */
  void move_road(double by)
  {
    for (Turn &p : road) {
      p.y += by;
    }
    drive.back().y += by;
  }
  Heights heights() const
  {
    return Heights(small_site::kSide, small_site::kSide,
                   [this](int row, int column) { return site_height(row, column, hills); });
  }
};

/** The graph, with the outputs that only the tests need. */
inline std::string site_text(bool with_more)
{
  std::string text = read_file("small_site.graph.txt");
  if (with_more) {
    text = replaced(text, "  out 315 mouth \"mouth\"\n",
                    "  out 315 mouth \"mouth\"\n  out 320 curve \"fence_line\"\n");
    text = replaced(text, "  result 315 = 129 mouth\n", "  result 315 = 129 mouth\n  result 320 = 41 curve\n");
    text = replaced(text, "  out 6 assembly \"masts\"\n",
                    "  out 6 assembly \"masts\"\n  out 11 terrain \"ground\"\n  out 12 corridor \"corridor\"\n"
                    "  out 13 coll \"buildings\"\n  out 14 curve \"fence_line\"\n  out 15 curve \"drive_line\"\n"
                    "  out 801 coll \"lamp_places\"\n  out 802 coll \"mast_places\"\n  out 803 mouth \"mouth\"\n");
    text = replaced(text, "  result 6 = 18 309\n",
                    "  result 6 = 18 309\n  result 11 = 18 301\n  result 12 = 46 corridor\n  result 13 = 18 305\n"
                    "  result 14 = 18 320\n  result 15 = 18 314\n  result 801 = 18 307\n  result 802 = 18 308\n"
                    "  result 803 = 18 315\n");
  }
  return text;
}

struct SiteBench : Bench {
  /** With the values of the file and the hills. @p change changes the text. */
  explicit SiteBench(bool with_more = true, const OpTable &ops = product_table(),
                     const std::function<std::string(std::string)> &change = nullptr)
  {
    table = &ops;
    options.tier = RunTier::Strict;
    const std::string text = site_text(with_more);
    use(change ? change(text) : text);
    Error error;
    if (!read_values(read_file("small_site.values.txt"), program, *table, layout,
                     hash_graph_text(read_file("small_site.graph.txt")), Limits(), values, error))
    {
      fprintf(stderr, "%s\n", error.describe().c_str());
      UT_CHECK(false);
      exit(1);
    }
    heights(SitePlan().heights());
  }

  void heights(const Heights &h)
  {
    set(small_site::kRoot, tile::kGrid, heights_value(h, *table));
  }
  /** Puts everything into the tables. */
  void use_plan(const SitePlan &p)
  {
    using namespace small_site;
    heights(p.heights());
    set(kRoot, tile::kLine, turn_list(p.road, *table));
    input(kCompoundNode, kSiteSeed, whole(p.seed));
    input(kCompoundNode, kGateAngle, number(p.gate_angle));
    input(kCompoundNode, kDriveWidth, number(p.drive_width));
    input(kCompoundNode, kGateRoom, number(p.gate_room));
    set(kRoot, kTreeClearing, corners(p.clearing));
    set(kRoot, kShrubArea, corners(p.shrubs));

    points(kPlaces, p.places, [](const SitePlan::Place &a) { return a.direction; });
    numbers(kWidths, p.places, [](const SitePlan::Place &a) { return a.width; });
    numbers(kDepths, p.places, [](const SitePlan::Place &a) { return a.depth; });
    numbers(kStoreyCounts, p.places, [](const SitePlan::Place &a) { return a.storeys; });
    numbers(kLevel, p.places, [](const SitePlan::Place &a) { return a.level ? 1.0 : 0.0; });
    numbers(kSpacings, p.places, [](const SitePlan::Place &a) { return a.spacing; });
    numbers(kPitches, p.places, [](const SitePlan::Place &a) { return a.pitch; });
    set(kCompound, kFence, waypoint_list(p.fence, *table));
    points(kGatePosts, p.gate_posts, [](const SitePlan::Spot &a) { return a.direction; });
    points(kLamps, p.lamps, [](const SitePlan::Spot &a) { return a.direction; });
    points(kMasts, p.masts, [](const SitePlan::Mast &) { return 0.0; });
    numbers(kPan, p.masts, [](const SitePlan::Mast &a) { return a.pan; });
    numbers(kTilt, p.masts, [](const SitePlan::Mast &a) { return a.tilt; });
    set(kCompound, kDrive, waypoint_list(p.drive, *table));
  }

  const Collection &rows(int output) const
  {
    return static_cast<const Collection &>(*r.outputs[output].object());
  }
  const AssemblyTables &assembly(int output) const
  {
    return static_cast<const AssemblyTables &>(*r.outputs[output].object());
  }
  const Terrain &ground() const
  {
    return static_cast<const Terrain &>(*r.outputs[small_site::kGround].object());
  }
  const Corridor &corridor() const
  {
    return static_cast<const Corridor &>(*r.outputs[small_site::kCorridor].object());
  }

private:
  void input(int64_t node, int64_t key, Value v)
  {
    set(small_site::kRoot, node, std::move(v), ValueSlot::Kind::Input, key);
  }
  template <typename T, typename F> void points(int64_t node, const std::vector<T> &all, F &&direction)
  {
    const TypeId type = table->find_type(kPlacePointType);
    ListBuilder b(table->type(type)->list);
    for (const T &p : all) {
      const Value v[4] = {text_value(p.key.c_str()), number(p.x), number(p.y), number(direction(p))};
      b.append(v);
    }
    set(small_site::kCompound, node, list_value(type, b.finish()));
  }
  template <typename T, typename F> void numbers(int64_t node, const std::vector<T> &all, F &&of)
  {
    const TypeId type = table->find_type(kTextNumberType);
    ListBuilder b(table->type(type)->list);
    for (const T &p : all) {
      const Value v[2] = {text_value(p.key.c_str()), number(of(p))};
      b.append(v);
    }
    set(small_site::kCompound, node, list_value(type, b.finish()));
  }
  Value corners(const SitePlan::Outline &points) const
  {
    const TypeId type = table->find_type(shape::kCornerType);
    ListBuilder b(table->type(type)->list);
    for (size_t i = 0; i < points.size(); i++) {
      const char key[2] = {char('a' + i), 0};
      const Value v[4] = {text_value(key), number(points[i][0]), number(points[i][1]), whole(0)};
      b.append(v);
    }
    return list_value(type, b.finish());
  }
};

} // namespace ubertopo::test
