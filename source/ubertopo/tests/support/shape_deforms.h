#pragma once

/* For the tests of shape.twist and shape.bend: both ops have the same inputs and outputs. */

#include "shape_bands.h"
#include "shape_joins.h"

namespace ubertopo::test {

using Vec = std::array<double, 3>;

/** The inputs of both ops. An axis without a direction isn't linked. */
struct Deform {
  double degrees = 0, extent = 0;
  int64_t bands = 0;
  Vec at = {0, 0, 0}, x = {1, 0, 0}, z = {0, 0, 0};
};

inline Value vec(const Vec &v)
{
  return vector_value(v[0], v[1], v[2]);
}
inline std::string add_deform(DefMaker &d, const char *op, const std::string &shape, const Deform &t)
{
  std::map<std::string, From> given = {
      {"shape", shape}, {"angle", number(t.degrees)}, {"extent", number(t.extent)}, {"bands", whole(t.bands)}};
  if (t.z != Vec{0, 0, 0}) {
    given.emplace("axis", d.add("frame.make", {{"at", vec(t.at)}, {"x", vec(t.x)}, {"z", vec(t.z)}}));
  }
  return d.add(op, given);
}

inline const OpTable &deform_table()
{
  static const OpTable table = [] {
    OpTable t = join_table();
    string why;
    UT_CHECK(shape::add_deform_ops(t, why));
    return t;
  }();
  return table;
}

/** A shape (the output 0), the changed one (1), its frame `end` (2), and its body after the full check (3). */
struct DeformBench : BuildingBench {
  DeformBench(const char *op, const Make &make, const Deform &t, bool finish = false)
  {
    table = &deform_table();
    DefMaker d(*table, "d1");
    const std::string from = make(d), changed = add_deform(d, op, from, t);
    node_ = std::stoll(changed.substr(changed.find_first_of("0123456789")));
    d.out("shape", from);
    d.out("shape", changed);
    d.out("frame", other_output(changed, "end"));
    if (finish) {
      d.out("body", add_finish(d, changed, true));
    }
    use_defs(*this, {&d});
  }
  /** Other numbers with the same nodes, and so the same ids. The axis stays. */
  void change(const Deform &t)
  {
    set("d1", node_, number(t.degrees), Kind::Input, 2);
    set("d1", node_, number(t.extent), Kind::Input, 3);
    set("d1", node_, whole(t.bands), Kind::Input, 4);
  }
  const Shape &made() const
  {
    return shape(1);
  }
  const Frame &end() const
  {
    return static_cast<const FrameValue &>(*r.outputs[2].object()).frame;
  }

private:
  int64_t node_ = 0;
};

inline Make building(const Outline &outline, const Storeys &storeys)
{
  return [=](DefMaker &d) { return add_building(d, {outline, storeys}); };
}
inline Make facade(const Outline &outline, const Storeys &storeys, Ground ground = Ground::Windows)
{
  return [=](DefMaker &d) { return add_facade(d, {outline, storeys}, ground); };
}
/** A box with its middle at x = @p off and y = 0. */
inline Outline plan(double width, double depth, double off = 0)
{
  return {{"a", off - width / 2, -depth / 2},
          {"b", off + width / 2, -depth / 2},
          {"c", off + width / 2, depth / 2},
          {"d", off - width / 2, depth / 2}};
}
inline int bands_in(const Shape &s)
{
  std::set<int64_t> all;
  for (int face = 0; face < s.faces().size(); face++) {
    all.insert(band_of(s, face));
  }
  return int(all.size());
}
inline bool same_places(const Shape &a, const Shape &b)
{
  bool same = a.places()->size() == b.places()->size();
  for (int i = 0; same && i < a.places()->size(); i++) {
    const shape::StepPoint &p = (*a.places())[i], &q = (*b.places())[i];
    same = p.x == q.x && p.y == q.y && p.z == q.z;
  }
  return same;
}

/** A plate of 1 m whose back has bumps, so its two sides get other diagonals. */
inline Outline bumpy(double thick)
{
  Outline out = {{"a", 0, 0}, {"b", 1, 0}, {"c", 1, thick}};
  for (int i = 2; i >= 0; i--) {
    const std::string n = std::to_string(i);
    out.push_back({"p" + n, 0.25 * i + 0.3, thick});
    out.push_back({"q" + n, 0.25 * i + 0.3, thick + 0.02});
    out.push_back({"r" + n, 0.25 * i + 0.2, thick + 0.02});
    out.push_back({"s" + n, 0.25 * i + 0.2, thick});
  }
  out.push_back({"d", 0, thick});
  return out;
}

} // namespace ubertopo::test
