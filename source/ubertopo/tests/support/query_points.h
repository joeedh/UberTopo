#pragma once

/* For the tests of the ops that ask where points lie (docs/plans/2026-12-27-vegetation-stand/ops.md, "Queries"): a table
 * with all ops of the product and points with given places, a graph with one query, and a second way to the distance from
 * a line, by looking at places on it that are close to each other. */

#include "road_corridor.h"
#include "shape_bench.h"

#include <functional>

namespace ubertopo::test {

/** line_table() with the op `place.rows`, which makes a table from places. */
inline const OpTable &query_table()
{
  static const OpTable table = [] {
    OpTable t = line_table();
    string why;
    ListDef place;
    place.name = "place";
    place.key = "key";
    place.fields.append(FieldDef{"key", kInt, Value()});
    place.fields.append(FieldDef{"at", kVec3, Value()});
    const TypeId places = t.add_list(place, why);
    UT_CHECK(places >= 0 && add_list_rows(t, places, why) >= 0);
    return t;
  }();
  return table;
}

/** A place in plan. */
struct Place2 {
  double x = 0, y = 0;
};
using Places = std::vector<Place2>;
using Corners = std::vector<CornerEntry>;

/** Nodes that make a table of them. The key of each is its number in @p order, or its place if that is empty. They are all
 * at the height @p z. */
inline std::string add_places(DefMaker &d, const Places &places, double z = 0, const std::vector<int> &order = {})
{
  const TypeId type = query_table().find_type("place");
  ListBuilder b(query_table().type(type)->list);
  for (size_t i = 0; i < places.size(); i++) {
    const size_t from = order.empty() ? i : size_t(order[i]);
    const Value v[2] = {whole(int64_t(from) + 1), vector_value(places[from].x, places[from].y, z)};
    b.append(v);
  }
  const std::string rows = d.add("place.rows", {{"items", list_value(type, b.finish())}});
  return set_column(d, rows, "frame", d.add("column.frame", {{"at", get_column(d, rows, "at")}}));
}

inline std::string add_area(DefMaker &d, const Corners &corners)
{
  const TypeId type = query_table().find_type(shape::kCornerType);
  ListBuilder b(query_table().type(type)->list);
  for (const CornerEntry &c : corners) {
    const Value v[4] = {text_value(c.key.c_str()), number(c.x), number(c.y), whole(c.ring)};
    b.append(v);
  }
  return d.add("profile.make", {{"corners", list_value(type, b.finish())}});
}
inline Corners box(double x0, double y0, double x1, double y1, int ring = 0)
{
  const std::string r = std::to_string(ring);
  return {{"a" + r, x0, y0, ring}, {"b" + r, x1, y0, ring}, {"c" + r, x1, y1, ring}, {"d" + r, x0, y1, ring}};
}
inline Corners with(Corners a, const Corners &hole)
{
  a.insert(a.end(), hole.begin(), hole.end());
  return a;
}
/** A star around (x, y), turned by @p turn, with or without a hole in its middle. */
inline Corners star(double x, double y, double radius, int corners, double turn, bool hole)
{
  Corners out;
  for (int i = 0; i < corners; i++) {
    const double a = turn + i * 6.283185307179586 / corners, r = i % 2 ? radius * 0.6 : radius;
    out.push_back({"s" + std::to_string(i), x + r * std::cos(a), y + r * std::sin(a)});
  }
  for (int i = 0; hole && i < 5; i++) {
    const double a = turn * 2 + i * 6.283185307179586 / 5;
    out.push_back({"h" + std::to_string(i), x + radius * 0.4 * std::cos(a), y + radius * 0.4 * std::sin(a), 1});
  }
  return out;
}

/** Runs a graph whose output 0 is what a query gives. */
struct QueryBench : RoadBench {
  /** @p add_query adds the nodes, and returns the output of the query. */
  explicit QueryBench(const std::function<std::string(DefMaker &)> &add_query)
  {
    table = &query_table();
    DefMaker d(*table, "d1");
    d.out("column", add_query(d));
    use_defs(*this, {&d});
  }
  const Cells &cells() const
  {
    return static_cast<const ColumnValues &>(*r.outputs[0].object()).cells();
  }
  std::vector<double> numbers()
  {
    run_ok();
    std::vector<double> out;
    for (int i = 0; i < cells().size(); i++) {
      out.push_back(cells().number(i));
    }
    return out;
  }
  std::vector<bool> flags()
  {
    run_ok();
    std::vector<bool> out;
    for (int i = 0; i < cells().size(); i++) {
      out.push_back(cells().boolean(i));
    }
    return out;
  }
};

/** The numbers from 0 to @p count - 1 in a random order. */
inline std::vector<int> mixed_order(int count, litestl::test::SplitMix64 &random)
{
  std::vector<int> out;
  for (int i = 0; i < count; i++) {
    out.push_back(i);
  }
  for (int i = count - 1; i > 0; i--) {
    std::swap(out[size_t(i)], out[size_t(random.below(uint64_t(i) + 1))]);
  }
  return out;
}

/** Many places on a line, and the place at each distance along it. */
struct DenseLine {
  std::function<Place2(double)> at;
  double from = 0, gap = 0;
  Places places;

  DenseLine(std::function<Place2(double)> line, double lo, double hi, double most_gap) : at(std::move(line)), from(lo)
  {
    const int count = std::max(int(std::ceil((hi - lo) / most_gap)), 1);
    gap = (hi - lo) / count;
    for (int i = 0; i <= count; i++) {
      places.push_back(at(lo + gap * i));
    }
  }
  /** The distance from the nearest place, to about 1e-6 m. It looks closer round each place that may be the nearest: two
   * neighbours are at most @p stretch times the gap apart. */
  double distance(Place2 p, double stretch = 1) const
  {
    double least = INFINITY;
    for (const Place2 &q : places) {
      least = std::min(least, (q.x - p.x) * (q.x - p.x) + (q.y - p.y) * (q.y - p.y));
    }
    const double most = std::sqrt(least) + gap * stretch;
    const auto from_place = [&](double s) {
      const Place2 q = at(s);
      return std::hypot(q.x - p.x, q.y - p.y);
    };
    double best = std::sqrt(least);
    const int last = int(places.size()) - 1;
    const auto square = [&](int i) {
      const double x = places[size_t(i)].x - p.x, y = places[size_t(i)].y - p.y;
      return x * x + y * y;
    };
    double before = INFINITY, here = square(0);
    for (int i = 0; i <= last; i++) {
      const double after = i < last ? square(i + 1) : INFINITY;
      if (here <= most * most && here <= before && here <= after) {
        double lo = from + gap * std::max(i - 1, 0), hi = from + gap * std::min(i + 1, last);
        for (int round = 0; round < 40; round++) {
          const double a = lo + (hi - lo) / 3, b = hi - (hi - lo) / 3;
          (from_place(a) < from_place(b) ? hi : lo) = from_place(a) < from_place(b) ? b : a;
        }
        best = std::min(best, from_place((lo + hi) / 2));
      }
      before = here;
      here = after;
    }
    return best;
  }
};

} // namespace ubertopo::test
