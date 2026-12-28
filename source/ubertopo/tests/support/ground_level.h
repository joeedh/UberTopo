#pragma once

/* For the tests of terrain.level and terrain.level_along (docs/plans/2026-12-28-small-site/ops.md): a graph with both,
 * and their rule in a second way, without a short cut. Every sample looks at every fixed one, and which samples a
 * rectangle touches comes from cutting one polygon with another. */

#include "shape_paths.h"
#include "terrain_ground.h"

#include "ubertopo/proc/nodes/columns/text_ops.h"
#include "ubertopo/proc/nodes/place/points.h"

namespace ubertopo::test {

/** A rectangle that has to be level. The direction is in degrees. */
struct LevelPlace {
  std::string key;
  double x = 0, y = 0, width = 10, depth = 8, height = 0, direction = 0;
};
using LevelPlaces = std::vector<LevelPlace>;

/** A line with a bed. */
struct LevelLine {
  PathPoints points;
  double width = 5, slope = 0.5, above = 0;
  bool closed = false;
};

struct LevelCase {
  Heights h;
  double spacing = 2;
  int64_t margin = 0;
  LevelPlaces places;
  double slope = 0.5;
  /** Used after the places are level, if it has points. */
  LevelLine line = {};
  /** Whether the line keeps the places, and whether terrain.level runs before it. */
  bool keeps = true, levels = true;
};

inline Value named_numbers(const LevelPlaces &places, double LevelPlace::*member, const OpTable &t = product_table())
{
  const TypeId type = t.find_type(kTextNumberType);
  ListBuilder b(t.type(type)->list);
  for (const LevelPlace &p : places) {
    const Value v[2] = {text_value(p.key.c_str()), number(p.*member)};
    b.append(v);
  }
  return list_value(type, b.finish());
}

/** Nodes for the frames, the widths and the depths. */
struct PlaceNodes {
  std::string places, widths, depths;
};
/** @p t is the table that the graph runs with. */
inline PlaceNodes add_places(DefMaker &d, const LevelPlaces &places, const OpTable &t = product_table())
{
  const TypeId type = t.find_type(kPlacePointType);
  ListBuilder b(t.type(type)->list);
  for (const LevelPlace &p : places) {
    const Value v[4] = {text_value(p.key.c_str()), number(p.x), number(p.y), number(p.direction)};
    b.append(v);
  }
  const std::string points = d.add("place.points", {{"points", list_value(type, b.finish())}});
  const std::string keys = d.add("attr.get", {{"items", points}, {"name", "key"}});
  const auto column = [&](double LevelPlace::*member) {
    return d.add("column.by_text", {{"keys", keys}, {"numbers", named_numbers(places, member, t)}});
  };
  const std::string heights = column(&LevelPlace::height);
  return {d.add("place.offset", {{"items", points}, {"heights", heights}}), column(&LevelPlace::width),
          column(&LevelPlace::depth)};
}

inline std::string add_level(DefMaker &d, const std::string &ground, const PlaceNodes &p, double slope)
{
  return d.add("terrain.level", {{"terrain", ground},
                                 {"places", p.places},
                                 {"widths", p.widths},
                                 {"depths", p.depths},
                                 {"slope", number(slope)}});
}
inline std::string add_straight_line(DefMaker &d, const PathPoints &points, bool closed = false)
{
  return d.add("curve.polyline", {{"points", waypoint_list(points, product_table())}, {"closed", flag_value(closed)}});
}
/** @p keep is null for a line that keeps nothing. */
inline std::string add_level_along(DefMaker &d, const std::string &ground, const std::string &curve, const LevelLine &l,
                                   const PlaceNodes *keep)
{
  std::map<std::string, From> given = {{"terrain", ground},
                                       {"curve", curve},
                                       {"width", number(l.width)},
                                       {"slope", number(l.slope)},
                                       {"above", number(l.above)}};
  if (keep) {
    given.emplace("keep", keep->places);
    given.emplace("keep_widths", keep->widths);
    given.emplace("keep_depths", keep->depths);
  }
  return d.add("terrain.level_along", given);
}

/** The outputs 0 to 2 are the ground, the deepest cut and the highest fill of the last op, and 3 is the ground before a
 * line. */
struct LevelBench : Bench {
  LevelBench()
  {
    table = &product_table();
    options.tier = RunTier::Strict;
  }
  explicit LevelBench(const LevelCase &c) : LevelBench()
  {
    use_case(c);
  }
  void use_case(const LevelCase &c)
  {
    DefMaker d(*table, "d1");
    GroundOptions o;
    o.spacing = c.spacing;
    o.margin = c.margin;
    const std::string first = add_terrain(d, c.h, o);
    const PlaceNodes places = add_places(d, c.places);
    std::string made = c.levels ? add_level(d, first, places, c.slope) : first;
    const std::string before = made;
    if (!c.line.points.empty()) {
      made = add_level_along(d, made, add_straight_line(d, c.line.points, c.line.closed), c.line,
                             c.keeps && !c.places.empty() ? &places : nullptr);
    }
    d.out("terrain", made);
    if (made != first) {
      d.out("float", other_output(made, "deepest_cut"));
      d.out("float", other_output(made, "highest_fill"));
      d.out("terrain", before);
    }
    use_defs(*this, {&d});
  }
  const Terrain &terrain(int output = 0) const
  {
    return static_cast<const Terrain &>(*r.outputs[output].object());
  }
  double metres(int output) const
  {
    return r.outputs[output].value().f[0];
  }
  double cut() const
  {
    return metres(1);
  }
  double fill() const
  {
    return metres(2);
  }
  /** The heights in metres. */
  Heights heights(int output = 0) const
  {
    const Terrain &t = terrain(output);
    return Heights(t.rows(), t.columns(),
                   [&](int row, int column) { return t.field().z[row * t.columns() + column] / 8192; });
  }
  std::string error() const
  {
    return r.error.message.c_str();
  }
};

/* ---- The rule in a second way ---- */

struct PlanPoint {
  double x, y;
};
inline std::array<PlanPoint, 4> corners_of(const LevelPlace &p)
{
  const double angle = p.direction * 3.14159265358979323846 / 180, c = std::cos(angle), s = std::sin(angle);
  const double a = p.width / 2, b = p.depth / 2;
  std::array<PlanPoint, 4> out;
  const double along[4] = {a, a, -a, -a}, across[4] = {-b, b, b, -b};
  for (int i = 0; i < 4; i++) {
    out[i] = {p.x + along[i] * c - across[i] * s, p.y + along[i] * s + across[i] * c};
  }
  return out;
}

/** What is left of the rectangle in the square of half size @p reach around (x, y): its extent, 0 if nothing is. */
inline double overlap_of(const LevelPlace &p, double x, double y, double reach)
{
  const auto corners = corners_of(p);
  std::vector<PlanPoint> shape(corners.begin(), corners.end());
  for (int side = 0; side < 4 && !shape.empty(); side++) {
    /* how far a point is inside */
    const auto inside = [&](const PlanPoint &q) {
      return side == 0   ? q.x - (x - reach)
             : side == 1 ? x + reach - q.x
             : side == 2 ? q.y - (y - reach)
                         : y + reach - q.y;
    };
    std::vector<PlanPoint> cut;
    for (size_t i = 0; i < shape.size(); i++) {
      const PlanPoint a = shape[i], b = shape[(i + 1) % shape.size()];
      const double u = inside(a), v = inside(b);
      if (u >= 0) {
        cut.push_back(a);
      }
      if ((u > 0 && v < 0) || (u < 0 && v > 0)) {
        cut.push_back({a.x + (b.x - a.x) * u / (u - v), a.y + (b.y - a.y) * u / (u - v)});
      }
    }
    shape = cut;
  }
  double area = 0;
  for (size_t i = 0; i < shape.size(); i++) {
    const PlanPoint a = shape[i], b = shape[(i + 1) % shape.size()];
    area += (a.x - shape[0].x) * (b.y - shape[0].y) - (b.x - shape[0].x) * (a.y - shape[0].y);
  }
  return shape.empty() ? 0 : std::fabs(area) / 2;
}

/** The place in metres of a row or a column. */
inline double sample_at(int i, int count, double spacing)
{
  return (i - (count - 1) / 2.0) * spacing;
}

/** Fixed heights, by sample. */
using FixedHeights = std::map<int, double>;
inline FixedHeights level_samples(const LevelCase &c)
{
  FixedHeights out;
  for (const LevelPlace &p : c.places) {
    for (int row = 0; row < c.h.rows; row++) {
      for (int column = 0; column < c.h.columns; column++) {
        if (overlap_of(p, sample_at(column, c.h.columns, c.spacing), sample_at(row, c.h.rows, c.spacing),
                       2 * c.spacing) > 0)
        {
          out[row * c.h.columns + column] = p.height;
        }
      }
    }
  }
  return out;
}

/** The ground with these samples fixed. The order of the operations is that of the product, so the bits have to be
 * equal too. */
inline Heights second_ground(const Heights &h, double spacing, const FixedHeights &fixed, double slope)
{
  const double fall = slope * spacing;
  struct Fixed {
    double x, y, height;
  };
  std::vector<Fixed> all;
  for (const auto &[sample, height] : fixed) {
    all.push_back({double(sample % h.columns), double(sample / h.columns), height});
  }
  return Heights(h.rows, h.columns, [&](int row, int column) {
    const auto own = fixed.find(row * h.columns + column);
    if (own != fixed.end()) {
      return own->second;
    }
    double low = -HUGE_VAL, high = HUGE_VAL;
    for (const Fixed &f : all) {
      const double x = f.x - column, y = f.y - row, far = fall * std::sqrt(x * x + y * y);
      low = std::max(low, f.height - far);
      high = std::min(high, f.height + far);
    }
    return std::min(std::max(h.z[row * h.columns + column], low), high);
  });
}

/** Whether no two neighbours, across corners too, are steeper than @p slope, unless they were so before. */
inline bool keeps_slope(const Heights &before, const Heights &after, double spacing, double slope)
{
  Heights a = before, b = after;
  for (int row = 0; row < a.rows; row++) {
    for (int column = 0; column < a.columns; column++) {
      for (const auto &[r, c] : {std::pair{0, 1}, {1, 0}, {1, 1}, {1, -1}}) {
        if (row + r >= a.rows || column + c >= a.columns || column + c < 0) {
          continue;
        }
        const double run = spacing * std::sqrt(double(r * r + c * c));
        const double was = std::fabs(a.at(row, column) - a.at(row + r, column + c)) / run;
        const double is = std::fabs(b.at(row, column) - b.at(row + r, column + c)) / run;
        if (is > std::max(was, slope) + 1e-6) {
          fprintf(stderr, "row %d column %d: the slope is %g and was %g, with a limit of %g\n", row, column, is, was,
                  slope);
          return false;
        }
      }
    }
  }
  return true;
}

/** The largest difference between the place's height and the surface, at @p count x @p count points of the place. */
inline double unevenness(const Terrain &t, const LevelPlace &p, int count)
{
  const auto corner = corners_of(p);
  const curves::HeightfieldView surface(&t.field());
  double out = 0;
  for (int i = 0; i < count; i++) {
    for (int j = 0; j < count; j++) {
      const double u = double(i) / (count - 1), v = double(j) / (count - 1);
      const double x = corner[2].x + (corner[1].x - corner[2].x) * u + (corner[3].x - corner[2].x) * v;
      const double y = corner[2].y + (corner[1].y - corner[2].y) * u + (corner[3].y - corner[2].y) * v;
      if (std::fabs(x) * 8192 <= -t.field().x0 && std::fabs(y) * 8192 <= -t.field().y0) {
        out = std::max(out, std::fabs(surface.height(x * 8192, y * 8192) / 8192 - p.height));
      }
    }
  }
  return out;
}

/** Hills of @p height metres that are about @p wide samples across, without a function of libm. */
inline Heights hills(int rows, int columns, double height, int wide)
{
  const auto wave = [](int at, int period) {
    const double t = double(at % period) / period;
    return 16 * t * t * (1 - t) * (1 - t);
  };
  return Heights(rows, columns, [&](int row, int column) {
    return height * (0.6 * wave(column + 3, wide) + 0.4 * wave(row + column / 2 + 5, wide * 3 / 2));
  });
}

} // namespace ubertopo::test
