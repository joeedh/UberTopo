#pragma once

/* For the tests of gen/water (docs/plans/2026-12-30-water.md): graphs with water.lake, water.at and water.body, and a
 * second, slow way to the wet nodes and to sizes and distances. It reads the ground with surface_at(), spreads water by
 * looking at all nodes again until nothing changes, and measures with many points. */

#include "ground_level.h"

#include "ubertopo/gen/water/shore.h"

namespace ubertopo::test {

using water::kFine;
using water::Water;

struct WaterCase {
  Heights h;
  double spacing = 2;
  int64_t margin = 0;
  /** The height of a place is the level of its lake. */
  LevelPlaces lakes;
  /** If there are any, a second water.lake adds them to the water of the first. */
  LevelPlaces more = {};
  bool closed = true;
  /** Where water.at asks. */
  LevelPlaces at = {{"here", 0, 0}};
  double farthest = 50;
  /** Another ground for the second water.lake, or for water.at if there is no second one. */
  bool other_ground = false;
  /** Whether there are bodies too, of the water and of the ground, and what they get. */
  bool bodies = false;
  int64_t steps = kFine, block = 10;
  const char *material = "water";
  /** Another ground for water.body. */
  bool body_elsewhere = false;
};

/** The outputs: 0 the terrain, 1 the water, 2 to 4 the sizes that the last water.lake gives, 5 to 7 what water.at gives,
 * 8 to 10 the sizes of the first water.lake, and with bodies 11 that of the water and 12 that of the ground. */
struct WaterBench : Bench {
  explicit WaterBench(const WaterCase &c)
  {
    table = &product_table();
    options.tier = RunTier::Strict;
    DefMaker d(*table, "d1");
    GroundOptions o;
    o.spacing = c.spacing;
    o.margin = c.margin;
    const std::string ground = add_terrain(d, c.h, o);
    std::string other = ground;
    if (c.other_ground || c.body_elsewhere) {
      Heights changed = c.h;
      changed.at(0, 0) += 0.5;
      other = add_terrain(d, changed, o);
    }
    const std::string first = add_lakes(d, ground, "none", c.lakes, c.closed);
    const std::string later = c.other_ground ? other : ground;
    const std::string last = c.more.empty() ? first : add_lakes(d, later, first, c.more, c.closed);
    const std::string at = d.add("water.at", {{"water", last},
                                              {"terrain", c.more.empty() ? later : ground},
                                              {"at", add_places(d, c.at).places},
                                              {"farthest", number(c.farthest)}});
    d.out("terrain", ground);
    d.out("water", last);
    for (const std::string &node : {last, at, first}) {
      const bool asks = node == at;
      for (const char *name : {asks ? "depth" : "areas", asks ? "distance" : "volumes", asks ? "surface" : "deepest"}) {
        d.out("column", other_output(node, name));
      }
    }
    if (c.bodies) {
      d.out("body", d.add("water.body", {{"terrain", c.body_elsewhere ? other : ground},
                                         {"water", last},
                                         {"steps", whole(c.steps)},
                                         {"material", text_value(c.material)}}));
      o.block = c.block;
      d.out("body", add_ground(d, ground, o));
    }
    use_defs(*this, {&d});
  }

  const Terrain &terrain() const
  {
    return static_cast<const Terrain &>(*r.outputs[0].object());
  }
  const Water &water() const
  {
    return static_cast<const Water &>(*r.outputs[1].object());
  }
  const Body &body() const
  {
    return static_cast<const Body &>(*r.outputs[11].object());
  }
  const Body &ground_body() const
  {
    return static_cast<const Body &>(*r.outputs[12].object());
  }
  std::vector<double> numbers(int output) const
  {
    const Cells &cells = static_cast<const ColumnValues &>(*r.outputs[output].object()).cells();
    std::vector<double> out;
    for (int i = 0; i < cells.size(); i++) {
      out.push_back(cells.number(i));
    }
    return out;
  }
  std::vector<double> areas() const
  {
    return numbers(2);
  }
  std::vector<double> volumes() const
  {
    return numbers(3);
  }
  std::vector<double> deepest() const
  {
    return numbers(4);
  }
  std::vector<double> depths() const
  {
    return numbers(5);
  }
  std::vector<double> distances() const
  {
    return numbers(6);
  }
  std::vector<double> surfaces() const
  {
    return numbers(7);
  }
  /** The number of the lake that the fine nodes have which belong to the place @p key, or 0. */
  int lake(const char *key) const
  {
    for (int i = 0; i < int(water().sources().size()); i++) {
      if (view(water().sources()[i].key) == key) {
        return i + 1;
      }
    }
    return 0;
  }

private:
  static std::string add_lakes(DefMaker &d, const std::string &ground, const std::string &before,
                               const LevelPlaces &lakes, bool closed)
  {
    const std::string places = add_places(d, lakes).places;
    const std::string levels =
        d.add("column.by_text", {{"keys", d.add("attr.get", {{"items", places}, {"name", "key"}})},
                                 {"numbers", named_numbers(lakes, &LevelPlace::height)}});
    return d.add("water.lake", {{"terrain", ground},
                                {"before", before},
                                {"places", places},
                                {"levels", levels},
                                {"closed", flag_value(closed)}});
  }
};

/* ---- The slow way ---- */

/** The nodes of the fine grid, and which of them one lake has. */
struct SlowLake {
  int rows = 0, columns = 0;
  double gap = 0;
  std::vector<double> ground;
  std::vector<char> wet;
  /** Wet cells and the ring round them, divided into kPoints x kPoints squares: whether the lake is in the middle of each.
   * Row by row over the whole tile. */
  static constexpr int kPoints = 8;
  std::vector<char> points;

  double x(double column) const
  {
    return (column - (columns - 1) / 2.0) * gap;
  }
  double y(double row) const
  {
    return (row - (rows - 1) / 2.0) * gap;
  }
  /** The middle of a small square. */
  double point_x(int column) const
  {
    return x((column + 0.5) / kPoints);
  }
  double point_y(int row) const
  {
    return y((row + 0.5) / kPoints);
  }
  int point_rows() const
  {
    return (rows - 1) * kPoints;
  }
  int point_columns() const
  {
    return (columns - 1) * kPoints;
  }
};

/** Lets water spread over a grid from where @p wet has some, to neighbours along rows and columns that @p may. */
template <typename May> void spread_slowly(std::vector<char> &wet, int rows, int columns, May &&may)
{
  const auto visit = [&](int row, int column) {
    const size_t at = size_t(row) * size_t(columns) + size_t(column);
    if (wet[at] || !((row > 0 && wet[at - size_t(columns)]) || (row + 1 < rows && wet[at + size_t(columns)]) ||
                     (column > 0 && wet[at - 1]) || (column + 1 < columns && wet[at + 1])))
    {
      return false;
    }
    wet[at] = may(row, column);
    return bool(wet[at]);
  };
  for (bool changed = true; changed;) {
    changed = false;
    for (int row = 0; row < rows; row++) {
      for (int column = 0; column < columns; column++) {
        changed |= visit(row, column);
      }
    }
    for (int row = rows - 1; row >= 0; row--) {
      for (int column = columns - 1; column >= 0; column--) {
        changed |= visit(row, column);
      }
    }
  }
}

/** The lake at @p level that has the node nearest to @p place, which has to be wet. */
inline SlowLake slow_lake(const Heights &h, double spacing, const LevelPlace &place, bool with_points)
{
  SlowLake s;
  s.rows = (h.rows - 1) * kFine + 1;
  s.columns = (h.columns - 1) * kFine + 1;
  s.gap = spacing / kFine;
  for (int row = 0; row < s.rows; row++) {
    for (int column = 0; column < s.columns; column++) {
      s.ground.push_back(surface_at(h, spacing, s.x(column), s.y(row)).height);
    }
  }
  const auto is_low = [&](int row, int column) {
    return s.ground[size_t(row) * size_t(s.columns) + size_t(column)] < place.height;
  };
  const int row = int(std::floor(place.y / s.gap + (s.rows - 1) / 2.0 + 0.5));
  const int column = int(std::floor(place.x / s.gap + (s.columns - 1) / 2.0 + 0.5));
  s.wet.assign(s.ground.size(), 0);
  UT_CHECK(is_low(row, column));
  s.wet[size_t(row) * size_t(s.columns) + size_t(column)] = 1;
  spread_slowly(s.wet, s.rows, s.columns, is_low);
  if (!with_points) {
    return s;
  }
  constexpr int n = SlowLake::kPoints;
  std::vector<char> may(size_t(s.point_rows()) * size_t(s.point_columns()), 0);
  s.points = may;
  const auto is_wet = [&](int r, int c) {
    return r >= 0 && c >= 0 && r < s.rows && c < s.columns && s.wet[size_t(r) * size_t(s.columns) + size_t(c)];
  };
  for (int r = 0; r + 1 < s.rows; r++) {
    for (int c = 0; c + 1 < s.columns; c++) {
      bool near = false;
      for (int k = 0; k < 16; k++) {
        near = near || is_wet(r - 1 + k / 4, c - 1 + k % 4);
      }
      for (int k = 0; near && k < n * n; k++) {
        const int pr = r * n + k / n, pc = c * n + k % n;
        const size_t at = size_t(pr) * size_t(s.point_columns()) + size_t(pc);
        may[at] = surface_at(h, spacing, s.point_x(pc), s.point_y(pr)).height < place.height;
        /* the squares at a wet corner of the cell */
        const int kr = k / n, kc = k % n;
        s.points[at] = may[at] && (kr == 0 || kr == n - 1) && (kc == 0 || kc == n - 1) && is_wet(r + kr / (n - 1), c + kc / (n - 1));
      }
    }
  }
  spread_slowly(s.points, s.point_rows(), s.point_columns(),
                [&](int r, int c) { return may[size_t(r) * size_t(s.point_columns()) + size_t(c)]; });
  return s;
}

/** Whether a node beside the lake lies below its level without being in it. The water of the two then meets in a channel
 * that is narrower than a fine cell, and how it is shared between them isn't compared. */
inline bool has_rival(const SlowLake &s, double level)
{
  for (int row = 0; row < s.rows; row++) {
    for (int column = 0; column < s.columns; column++) {
      const size_t at = size_t(row) * size_t(s.columns) + size_t(column);
      if (s.wet[at] || !(s.ground[at] < level)) {
        continue;
      }
      for (int r = std::max(row - 3, 0); r <= std::min(row + 3, s.rows - 1); r++) {
        for (int c = std::max(column - 3, 0); c <= std::min(column + 3, s.columns - 1); c++) {
          if (s.wet[size_t(r) * size_t(s.columns) + size_t(c)]) {
            return true;
          }
        }
      }
    }
  }
  return false;
}

} // namespace ubertopo::test
