#pragma once

/* For the tests of roof.pitched: buildings with a roof, and with openings that are cut before it or after it. */

#include "shape_openings.h"

namespace ubertopo::test {

/** The items of the enum roof_kind. */
enum Roof { kGable, kHip, kShed };

inline Value roof_kind(Roof kind)
{
  Value v;
  v.type = build_table().find_type("roof_kind");
  v.i = kind;
  return v;
}
inline std::string add_roof(DefMaker &d, const std::string &shape, Roof kind, double pitch)
{
  return d.add("roof.pitched", {{"shape", shape}, {"kind", roof_kind(kind)}, {"pitch", number(pitch)}});
}

struct RoofPlan {
  Building building;
  Roof kind = kGable;
  double pitch = 1;
  std::vector<CutStep> before = {}, after = {};
  /** Whether the outline goes through frame.fit. */
  bool fit = false;
  bool roof = true;
};

/** Nodes that make it. @p block gets the shape before the roof. */
inline std::string add_house(DefMaker &d, const RoofPlan &p, std::string *block = nullptr)
{
  std::string outline = d.add("profile.make", {{"corners", outline_list(p.building.outline)}});
  outline = p.fit ? d.add("frame.fit", {{"profile", outline}}) : outline;
  const std::string storeys = d.add("storey.rows", {{"items", storey_list(p.building.storeys)}});
  std::string shape = d.add("extrude", {{"profile", outline},
                                        {"storeys", storeys},
                                        {"base", number(p.building.base)},
                                        {"parapet", number(p.building.parapet)}});
  opening_tables().clear();
  const auto cut = [&](const std::vector<CutStep> &steps) {
    for (const CutStep &step : steps) {
      opening_tables().push_back(step.table);
      shape = add_cut(d, shape, int(opening_tables().size()) - 1, step.depth);
    }
  };
  cut(p.before);
  if (block) {
    *block = shape;
  }
  shape = p.roof ? add_roof(d, shape, p.kind, p.pitch) : shape;
  cut(p.after);
  return shape;
}

/** The outputs are the finished shape, its body after the full check, the number of bent faces, and the shape before
 * the roof. */
struct RoofBench : BuildingBench {
  /** Without @p finish the shape is the only output. */
  explicit RoofBench(const RoofPlan &p, bool finish = true)
  {
    table = &openings_table();
    DefMaker d(*table, "d1");
    std::string block;
    const std::string shape = add_house(d, p, &block);
    d.out("shape", shape);
    if (finish) {
      const std::string body = add_finish(d, shape, true);
      d.out("body", body);
      d.out("int", other_output(body, "bent"));
      d.out("shape", block);
    }
    use_defs(*this, {&d});
  }
  const Shape &made() const
  {
    return shape(0);
  }
  const Shape &block() const
  {
    return shape(3);
  }
  int64_t bent() const
  {
    return whole_number(2);
  }
  int regions() const
  {
    return int(body(1).k.regions.live_count());
  }
};
/** One that has run. */
struct RoofBuilt : RoofBench {
  explicit RoofBuilt(const RoofPlan &p) : RoofBench(p)
  {
    run_ok();
  }
};

/** The row of the space with the class @p name, or -1. */
inline int find_space(const Shape &s, std::string_view name)
{
  for (int i = 0; i < s.spaces().size(); i++) {
    if (s.space_cells(shape::SpaceColumn::Class)->text(i) == name) {
      return i;
    }
  }
  return -1;
}

/** What the faces around one space enclose. */
inline double space_volume(const Shape &s, int space)
{
  const PersistentId id = (*s.spaces().ids())[space];
  double out = 0;
  for (int face = 0; face < s.faces().size(); face++) {
    const std::array<double, 3> n = face_area(s, face);
    const shape::StepPoint &p = (*s.places())[s.loops()->points(s.loops()->first_loop(face))[0]];
    const double volume = (p.x * n[0] + p.y * n[1] + p.z * n[2]) * shape::kStep / 3;
    out += s.side(face, 1) == id ? volume : 0;
    out -= s.side(face, 0) == id ? volume : 0;
  }
  return out;
}

} // namespace ubertopo::test
