#pragma once

/* For the tests of sections and of sweep, revolve, shape.mirror and body.set_columns: a table with their ops, and nodes
 * and a bench for them. */

#include "shape_openings.h"
#include "shape_paths.h"

#include "ubertopo/shape/profile/section.h"
#include "ubertopo/shape/sweep/sweep_ops.h"

namespace ubertopo::test {

/** path_table() with those ops, and feedback for sections. */
inline const OpTable &sweep_table()
{
  static const OpTable table = [] {
    OpTable t = path_table();
    string why;
    UT_CHECK(shape::add_sweep_ops(t, why) && t.add_feedback(t.find_type(shape::kSectionType), why) >= 0);
    UT_CHECK(why.size() == 0);
    return t;
  }();
  return table;
}

struct SectionPoint {
  std::string key;
  double x, y;
  std::string name = "side"; /**< The class. */
};
using SectionPoints = std::vector<SectionPoint>;

inline Value section_list(const SectionPoints &corners, const OpTable &table = sweep_table())
{
  const TypeId type = table.find_type(shape::kSectionCornerType);
  ListBuilder b(table.type(type)->list);
  for (const SectionPoint &c : corners) {
    const Value v[4] = {text_value(c.key.c_str()), number(c.x), number(c.y), text_value(c.name.c_str())};
    b.append(v);
  }
  return list_value(type, b.finish());
}

inline std::string add_section(DefMaker &d, const SectionPoints &corners, bool closed,
                               const OpTable &table = sweep_table())
{
  return d.add("section.make", {{"corners", section_list(corners, table)}, {"closed", flag_value(closed)}});
}
inline std::string add_mirror(DefMaker &d, const std::string &shape, const char *plane)
{
  Value v;
  v.type = sweep_table().find_type(shape::kMirrorPlaneType);
  v.i = plane == std::string("yz") ? 0 : plane == std::string("zx") ? 1 : 2;
  return d.add("shape.mirror", {{"shape", shape}, {"plane", v}});
}

/** A section along a path. */
struct Swept {
  SectionPoints section;
  PathPoints path;
  bool closed = true; /**< The section. */
  bool loop = false;  /**< The path. */
};
inline std::string add_sweep(DefMaker &d, const Swept &s, const char *material = "")
{
  const std::string section = add_section(d, s.section, s.closed);
  const std::string curve = add_path(d, s.path, s.loop);
  return d.add("sweep", {{"section", section}, {"curve", curve}, {"material", text_value(material)}});
}
inline std::string add_revolve(DefMaker &d, const SectionPoints &section, int segments, bool closed = false)
{
  const std::string made = add_section(d, section, closed);
  return d.add("revolve", {{"section", made}, {"segments", whole(segments)}});
}

/** Runs graphs with the ops above. */
struct PartBench : BuildingBench {
  PartBench()
  {
    table = &sweep_table();
  }
  explicit PartBench(const std::vector<const DefMaker *> &defs) : PartBench()
  {
    use_defs(*this, defs);
  }
  /** What @p make makes: its shape (the output 0), the body after the full check (1), and how many faces are bent. */
  explicit PartBench(const std::function<std::string(DefMaker &)> &make) : PartBench()
  {
    DefMaker d(*table, "d1");
    const std::string shape = make(d), body = add_finish(d, shape, true);
    d.out("shape", shape);
    d.out("body", body);
    d.out("int", other_output(body, "bent"));
    use_defs(*this, {&d});
  }
};

/** One sweep with its body after the full check, whose section and path may change from run to run. */
struct SweepBench : PartBench {
  SweepBench() : PartBench([](DefMaker &d) { return add_sweep(d, {}); })
  {
  }
  void give(const Swept &s)
  {
    set("d1", 1, section_list(s.section));
    set("d1", 1, flag_value(s.closed), Kind::Input, 1);
    set("d1", 2, waypoint_list(s.path));
    set("d1", 2, flag_value(s.loop), Kind::Input, 1);
  }
  const Shape &of(const Swept &s)
  {
    give(s);
    run_ok();
    return shape(0);
  }
  bool refuses(const Swept &s, const char *part)
  {
    give(s);
    return fails(ErrorCode::OpFailed, part);
  }
};

/** `3 cap 4 side, 8 points`: the faces by their class, the points, and the spaces if there isn't one. */
inline std::string size_text(const Shape &s)
{
  std::string out = counts_text(s.faces(), "class") + ", " + std::to_string(s.point_ids()->all().size()) + " points";
  const int spaces = s.spaces().size();
  return spaces == 1 ? out : out + ", " + std::to_string(spaces) + " spaces";
}
/** The text in the column @p name. */
inline std::string cell_text(const Shape &s, int face, const char *name)
{
  const Cells *cells = s.faces().find(name);
  return cells && cells->type() == CellType::String ? std::string(cells->text(face)) : "?";
}
/** The face with these values: the section's corner, the path's corner, and the number. */
inline int face_of(const Shape &s, const char *side, const char *corner, int number = 0, const char *half = nullptr)
{
  for (int i = 0; i < s.faces().size(); i++) {
    if (cell_text(s, i, shape::kSideColumn) == side && s.corner(i) == corner && s.number(i) == number &&
        (!half || cell_text(s, i, "half") == half))
    {
      return i;
    }
  }
  fprintf(stderr, "no face %s %s %d\n", side, corner, number);
  UT_CHECK(false);
  exit(1);
}

/** How many corners a face without holes has. */
inline int corners_of(const Shape &s, int face)
{
  const std::string points = points_text(s, face, 0);
  return 1 + int(std::count(points.begin(), points.end(), ' '));
}

/** Whether no two faces share an id or a draw key, and no two points or spaces. */
inline bool all_differ(const Shape &s)
{
  std::set<PersistentId> ids;
  std::set<Hash128> draw_keys;
  size_t rows = 0;
  for (const Collection *items : {&s.faces(), &s.spaces()}) {
    for (int i = 0; i < items->size(); i++, rows++) {
      ids.insert((*items->ids())[i]);
      draw_keys.insert((*items->draw_keys())[i]);
    }
  }
  const bool good = ids.size() == rows && draw_keys.size() == rows;
  std::set<PersistentId> points;
  for (int i = 0; i < int(s.point_ids()->all().size()); i++) {
    points.insert((*s.point_ids())[i]);
  }
  return good && points.size() == s.point_ids()->all().size();
}

/* ---- Sections and paths ---- */

/** A rectangle, whose sides have the names of what they look at from the path. */
inline SectionPoints block(double width, double height)
{
  const double x = width / 2;
  return {{"a", x, 0, "left"}, {"b", x, height, "top"}, {"c", -x, height, "right"}, {"d", -x, 0, "bottom"}};
}
/** Up by 2 m over 20 m, then left and level for 10 m. */
inline const PathPoints kUpAndLeft = {{"p", 0, 0, 0}, {"q", 20, 0, 2}, {"r", 20, 10, 2}};
/** A noise wall with a ridge along its middle. */
inline SectionPoints noise_wall(double height)
{
  return {{"b", -0.1, 0, "bottom"},
          {"r", 0.1, 0, "wall"},
          {"s", 0.1, height, "top"},
          {"t", 0, height + 0.1, "top"},
          {"l", -0.1, height, "wall"}};
}
/** A sheet that stands on the path. */
inline SectionPoints sheet(double height)
{
  return {{"low", 0, 0, "sheet"}, {"high", 0, height, ""}};
}

} // namespace ubertopo::test
