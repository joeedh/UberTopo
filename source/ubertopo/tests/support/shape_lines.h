#pragma once

/* For the tests of a road's line (docs/plans/2026-12-25-terrain-and-road/ops.md, "The road's line"): lists for
 * curve.alignment and curve.profile, a bench with one line and its stations, and the same line in a second way: places
 * and lengths come from a numerical integration of the curvature, with the sines of libm. */

#include "proc_building_proof.h"
#include "proc_placements.h"
#include "shape_paths.h"
#include "shape_saved.h"
#include "splitmix64.h"

#include "ubertopo/proc/nodes/columns/text_ops.h"
#include "ubertopo/proc/nodes/place/points.h"
#include "ubertopo/shape/path/measured.h"

namespace ubertopo::test {

using shape::Measured;
using shape::Path;

/** All ops of the product, and `height.rows`, which makes a table with the columns `distance` and `height`. Each thread
 * has its own, because no two threads may share one: Shared doesn't count its holders for more than one thread. */
inline const OpTable &line_table()
{
  static thread_local const OpTable table = [] {
    OpTable t = make_product_table();
    string why;
    ListDef height;
    height.name = "height";
    height.key = "key";
    height.fields.append(FieldDef{"key", kInt, Value()});
    height.fields.append(FieldDef{"distance", kFloat, Value()});
    height.fields.append(FieldDef{"height", kFloat, Value()});
    const TypeId heights = t.add_list(height, why);
    UT_CHECK(heights >= 0 && add_list_rows(t, heights, why) >= 0);
    return t;
  }();
  return table;
}

/** A point of curve.alignment. */
struct Turn {
  std::string key;
  double x, y, radius = 0, transition = 0;
};
using Turns = std::vector<Turn>;
inline Value turn_list(const Turns &points, const OpTable &table = line_table())
{
  const TypeId type = table.find_type(shape::kBendPointType);
  ListBuilder b(table.type(type)->list);
  for (const Turn &p : points) {
    const Value v[5] = {text_value(p.key.c_str()), number(p.x), number(p.y), number(p.radius), number(p.transition)};
    b.append(v);
  }
  return list_value(type, b.finish());
}

struct HeightAt {
  double distance, height;
};
using HeightsAt = std::vector<HeightAt>;
/** Their keys count from 1. */
inline Value height_list(const HeightsAt &rows)
{
  const TypeId type = line_table().find_type("height");
  ListBuilder b(line_table().type(type)->list);
  for (size_t i = 0; i < rows.size(); i++) {
    const Value v[3] = {whole(int64_t(i) + 1), number(rows[i].distance), number(rows[i].height)};
    b.append(v);
  }
  return list_value(type, b.finish());
}

/** A stretch of a line with a height that it needs there, for curve.raise. */
struct SpanOf {
  std::string key;
  double from, to, height = 0;
};
using SpansOf = std::vector<SpanOf>;
/** A column of a table, and the member of a row that is in it. */
template <typename Row> struct NumberOf {
  const char *name;
  double Row::*member;
};
/** Nodes that make a table with the column `key` and those in @p columns. */
template <typename Row>
std::string add_keyed_rows(DefMaker &d, const std::vector<Row> &rows, const std::vector<NumberOf<Row>> &columns)
{
  const OpTable &table = line_table();
  const TypeId point = table.find_type(kPlacePointType), pair = table.find_type(kTextNumberType);
  ListBuilder points(table.type(point)->list);
  for (const Row &row : rows) {
    const Value v[4] = {text_value(row.key.c_str()), number(0), number(0), number(0)};
    points.append(v);
  }
  std::string last = d.add("place.points", {{"points", list_value(point, points.finish())}});
  const std::string keys = get_column(d, last, "key");
  for (const NumberOf<Row> &column : columns) {
    ListBuilder b(table.type(pair)->list);
    for (const Row &row : rows) {
      const Value v[2] = {text_value(row.key.c_str()), number(row.*column.member)};
      b.append(v);
    }
    const Value numbers = list_value(pair, b.finish());
    last = set_column(d, last, column.name, d.add("column.by_text", {{"keys", keys}, {"numbers", numbers}}));
  }
  return last;
}
/** curve.raise with a table that the graph has already. */
inline std::string add_raise(DefMaker &d, const std::string &curve, const std::string &spans, double ramp = 60)
{
  return d.add(
      "curve.raise",
      {{"curve", curve}, {"spans", spans}, {"heights", get_column(d, spans, "height")}, {"ramp", number(ramp)}});
}

inline std::string add_line(DefMaker &d, const Turns &points)
{
  return d.add("curve.alignment", {{"points", turn_list(points, line_table())}});
}
/** Three nodes, and the fourth is curve.profile. */
inline std::string add_heights(DefMaker &d, const std::string &curve, const HeightsAt &heights)
{
  const std::string rows = d.add("height.rows", {{"items", height_list(heights)}});
  const std::string distance = get_column(d, rows, "distance"), height = get_column(d, rows, "height");
  return d.add("curve.profile", {{"curve", curve}, {"at", rows}, {"distance", distance}, {"height", height}});
}
/** Its stations. */
inline std::string add_line_stations(DefMaker &d, const std::string &curve, double spacing, bool even = false,
                                     double anchor = 0)
{
  Value spread;
  spread.type = line_table().find_type(shape::kSpreadType);
  spread.i = even ? 1 : 0;
  return d.add("curve.stations",
               {{"curve", curve}, {"spacing", number(spacing)}, {"anchor", number(anchor)}, {"spread", spread}});
}

/** Runs graphs with those ops. */
struct RoadBench : BuildingBench {
  RoadBench()
  {
    table = &line_table();
    options.tier = RunTier::Strict;
  }
  explicit RoadBench(const std::vector<const DefMaker *> &defs) : RoadBench()
  {
    use_defs(*this, defs);
  }
  const Path &path(int output) const
  {
    return static_cast<const Path &>(*r.outputs[output].object());
  }
};

/** A line (the output 0) with its stations (1). */
struct LineBench : RoadBench {
  LineBench()
  {
    DefMaker d(*table, "d1");
    const std::string curve = add_line(d, {});
    d.out("curve", curve);
    d.out("coll", add_line_stations(d, curve, 10));
    use_defs(*this, {&d});
  }
  void give(const Turns &points, double spacing = 10, bool even = false, double anchor = 0)
  {
    Value spread;
    spread.i = even ? 1 : 0;
    set("d1", 1, turn_list(points));
    set("d1", 2, spread);
    set("d1", 2, number(spacing), Kind::Input, 1);
    set("d1", 2, number(anchor), Kind::Input, 2);
  }
  const Path &of(const Turns &points, double spacing = 10, bool even = false, double anchor = 0)
  {
    give(points, spacing, even, anchor);
    run_ok();
    return path(0);
  }
  const Collection &stations() const
  {
    return coll(1);
  }
  bool refuses(const Turns &points, const char *part)
  {
    give(points);
    return fails(ErrorCode::OpFailed, part);
  }
};

/** `a b/in b/out c`. */
inline std::string keys_text(const Path &path)
{
  std::string out;
  for (int i = 0; i < path.size(); i++) {
    out += (i > 0 ? " " : "") + std::string(path.key(i));
  }
  return out;
}

/* ---- The line in a second way ---- */

/** A place on a line, and its direction as an angle. */
struct Spot {
  double x = 0, y = 0, angle = 0;
};
/** Goes on from @p s with a curvature that changes evenly from @p k0 to @p k1 over @p length: Gauss's rule
 * with five places in each of eight parts, whose error is below 1e-12 of the length for turns of up to 150 degrees. */
inline Spot walk(Spot s, double length, double k0, double k1, double whole)
{
  if (!(length > 0)) {
    return s;
  }
  const double change = (k1 - k0) / whole;
  const auto angle = [&](double t) { return s.angle + t * (k0 + t * change / 2); };
  static const double root = 2 * std::sqrt(10.0 / 7), heavy = 13 * std::sqrt(70.0);
  static const double places[5] = {-std::sqrt(5 + root) / 3, -std::sqrt(5 - root) / 3, 0, std::sqrt(5 - root) / 3,
                                   std::sqrt(5 + root) / 3};
  static const double weights[5] = {(322 - heavy) / 900, (322 + heavy) / 900, 128.0 / 225, (322 + heavy) / 900,
                                    (322 - heavy) / 900};
  constexpr int kParts = 8;
  const double half = length / kParts / 2;
  double x = 0, y = 0;
  for (int part = 0; part < kParts; part++) {
    for (int i = 0; i < 5; i++) {
      const double a = angle((2 * part + 1 + places[i]) * half);
      x += weights[i] * std::cos(a);
      y += weights[i] * std::sin(a);
    }
  }
  return {s.x + x * half, s.y + y * half, angle(length)};
}

/** What curve.alignment should make of some points, or why it should refuse them. */
struct SecondLine {
  struct Piece {
    Spot start;
    double at, length, k0, k1;
  };
  std::vector<Piece> pieces;
  double length = 0;
  /** Whether two bends touch. Up to a step can be missing between them then. */
  bool touches = false;
  /** Parts of the messages that are right. Empty if the line can be made. */
  std::vector<std::string> refused;

  explicit SecondLine(const Turns &p)
  {
    const int last = int(p.size()) - 1;
    std::vector<double> room(p.size(), 0), turn(p.size(), 0), leg, angle;
    for (int i = 0; i < last; i++) {
      leg.push_back(std::hypot(p[i + 1].x - p[i].x, p[i + 1].y - p[i].y));
      angle.push_back(std::atan2(p[i + 1].y - p[i].y, p[i + 1].x - p[i].x));
    }
    for (int i = 1; i < last; i++) {
      turn[i] = std::remainder(angle[i] - angle[i - 1], 2 * std::acos(-1.0));
      const double t = std::fabs(turn[i]), arc = t * p[i].radius - p[i].transition;
      if (t > 150.0 / 180 * std::acos(-1.0)) {
        refused.push_back("can't turn by more than 150");
      }
      else if (p[i].radius < 10) {
        refused.push_back("has to be at least 10 m");
      }
      else if (arc < 0) {
        refused.push_back("allows at most");
      }
      else {
        const double k = 1 / p[i].radius, ls = p[i].transition;
        const Spot end = walk(walk(walk({}, ls, 0, k, ls), arc, k, k, arc), ls, k, 0, ls);
        room[i] = std::hypot(end.x, end.y) / (2 * std::cos(t / 2));
      }
    }
    for (int i = 0; i < last && refused.empty(); i++) {
      if (leg[i] - room[i] - room[i + 1] < -shape::kStep) {
        refused.push_back("m of the line from \"" + p[i].key + "\"");
      }
    }
    if (!refused.empty()) {
      return;
    }
    for (int i = 0; i < last; i++) {
      const double c = std::cos(angle[i]), s = std::sin(angle[i]), gap = leg[i] - room[i] - room[i + 1];
      if (i > 0) {
        const double side = turn[i] < 0 ? -1 : 1, k = side / p[i].radius, ls = p[i].transition;
        const double cb = std::cos(angle[i - 1]), sb = std::sin(angle[i - 1]);
        Spot at = {p[i].x - cb * room[i], p[i].y - sb * room[i], angle[i - 1]};
        const double arc = std::fabs(turn[i]) * p[i].radius - ls;
        at = add(at, ls, 0, k);
        at = add(at, arc, k, k);
        at = add(at, ls, k, 0);
      }
      if (gap >= shape::kStep) {
        add({p[i].x + c * room[i], p[i].y + s * room[i], angle[i]}, gap, 0, 0);
      }
      else {
        touches = true;
      }
    }
  }
  Spot at(double distance) const
  {
    size_t i = 0;
    while (i + 1 < pieces.size() && pieces[i + 1].at <= distance) {
      i++;
    }
    const Piece &p = pieces[i];
    return walk(p.start, distance - p.at, p.k0, p.k1, p.length);
  }
  /** How far the product may be from this, in metres. */
  double tolerance() const
  {
    return touches ? 4 * shape::kStep : 1e-7;
  }

private:
  Spot add(const Spot &from, double size, double k0, double k1)
  {
    if (size > 0) {
      pieces.push_back({from, length, size, k0, k1});
      length += size;
    }
    return walk(from, size, k0, k1, size);
  }
};

/** Whether the stations of a line are where the second way has them, with the same direction, level and at @p height. */
inline bool same_places(const SecondLine &line, const Collection &stations, double height = 0)
{
  bool good = true;
  for (int row = 0; good && row < stations.size(); row++) {
    const Frame f = station_frame(stations, row);
    const Spot want = line.at(stations.find("distance")->number(row));
    const shape::Direction x = {f.turn[0] * f.turn[0] - f.turn[3] * f.turn[3], 2 * f.turn[0] * f.turn[3]};
    const double size = std::hypot(x.x, x.y), tolerance = line.tolerance();
    good =
        std::hypot(f.at[0] - want.x, f.at[1] - want.y) < tolerance && f.at[2] == height && f.turn[1] == 0 &&
        f.turn[2] == 0 &&
        std::hypot(x.x / size - std::cos(want.angle), x.y / size - std::sin(want.angle)) < (line.touches ? 1e-4 : 1e-8);
    if (!good) {
      fprintf(stderr, "station %d is at %.9g %.9g, wanted %.9g %.9g, angle %.9g\n", row, f.at[0], f.at[1], want.x,
              want.y, want.angle);
    }
  }
  return good;
}

} // namespace ubertopo::test
