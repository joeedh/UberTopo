#pragma once

/* For the tests of the ops that scatter things over ground (docs/plans/2026-12-27-vegetation-stand/ops.md): points with
 * given places for a graph, columns as numbers, and how two of them go together. */

#include "has_part.h"
#include "proc_building.h"
#include "proc_placements.h"

#include "ubertopo/proc/nodes/columns/text_ops.h"
#include "ubertopo/proc/nodes/scatter/scatter_ops.h"

namespace ubertopo::test {

/** Adds the ops of proc/ to @p t, which has those of building_table(). */
inline void add_scatter_to(OpTable &t)
{
  string why;
  UT_CHECK(add_placement_ops(t, why) && add_column_by_text(t, why) && add_column_join_text(t, why) &&
           add_field_noise(t, why) && add_random_value(t, why) && add_random_turn(t, why) && add_prune_spacing(t, why));
  ListDef point;
  point.name = "point";
  point.key = "key";
  point.fields.append(FieldDef{"key", kInt, Value()});
  point.fields.append(FieldDef{"at", kVec3, Value()});
  point.fields.append(FieldDef{"text", kString, Value()});
  const TypeId points = t.add_list(point, why);
  UT_CHECK(points >= 0 && add_list_rows(t, points, why) >= 0);
}

inline const OpTable &scatter_table()
{
  static const OpTable table = [] {
    OpTable t = building_table();
    add_scatter_to(t);
    return t;
  }();
  return table;
}

struct Point {
  double x = 0, y = 0;
  std::string text;
};
/** Their keys count from 1. */
inline Value point_list(const std::vector<Point> &points, const OpTable &t = scatter_table())
{
  const TypeId type = t.find_type("point");
  ListBuilder b(t.type(type)->list);
  int64_t key = 0;
  for (const Point &p : points) {
    const Value v[3] = {whole(++key), vector_value(p.x, p.y, 0), text_value(p.text.c_str())};
    b.append(v);
  }
  return list_value(type, b.finish());
}
/** Adds nodes that make a table of them, with the columns `frame` and `text`. */
inline std::string add_points(DefMaker &d, const std::vector<Point> &points, const OpTable &t = scatter_table())
{
  const std::string rows = d.add("point.rows", {{"items", point_list(points, t)}});
  const std::string frames = d.add("column.frame", {{"at", get_column(d, rows, "at")}});
  return set_column(d, rows, "frame", frames);
}

struct ScatterBench : CollBench {
  explicit ScatterBench(const OpTable &t = scatter_table())
  {
    table = &t;
  }
  explicit ScatterBench(const DefMaker &root, const OpTable &t = scatter_table()) : ScatterBench(t)
  {
    use_defs(*this, {&root});
  }
};

inline std::vector<double> floats_of(const Cells &cells)
{
  UT_CHECK(cells.type() == CellType::Float);
  std::vector<double> out;
  for (int i = 0; i < cells.size(); i++) {
    out.push_back(cells.number(i));
  }
  return out;
}

/** From -1 to 1. For n pairs that have nothing to do with each other it is about 1 / sqrt(n). */
inline double correlation(const std::vector<double> &a, const std::vector<double> &b)
{
  UT_CHECK(a.size() == b.size() && !a.empty());
  double ma = 0, mb = 0;
  for (size_t i = 0; i < a.size(); i++) {
    ma += a[i] / double(a.size());
    mb += b[i] / double(b.size());
  }
  double aa = 0, bb = 0, ab = 0;
  for (size_t i = 0; i < a.size(); i++) {
    aa += (a[i] - ma) * (a[i] - ma);
    bb += (b[i] - mb) * (b[i] - mb);
    ab += (a[i] - ma) * (b[i] - mb);
  }
  return ab / std::sqrt(aa * bb);
}

/** How unevenly numbers from 0 up to 1 are spread over @p bins equal parts: chi squared, about `bins - 1` for even
 * ones, and hardly ever twice that for 16 or more bins. */
inline double unevenness(const std::vector<double> &values, int bins)
{
  std::vector<double> counts(bins, 0.0);
  for (const double v : values) {
    UT_CHECK(v >= 0 && v < 1);
    counts[size_t(v * bins)]++;
  }
  const double even = double(values.size()) / bins;
  double sum = 0;
  for (const double c : counts) {
    sum += (c - even) * (c - even) / even;
  }
  return sum;
}

} // namespace ubertopo::test
