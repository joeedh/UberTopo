#pragma once

/* For the tests of face.openings: tables of openings that a test writes, buildings that are cut with them, and
 * functions that measure a shape. */

#include "shape_build.h"

#include "ubertopo/shape/faces/openings.h"

#include <cmath>

namespace ubertopo::test {

/** A row for `test.openings`. */
struct OpeningEntry {
  /** The wall by its face_name(), such as `wall a 0`, or, if `face` isn't -1, by its row. An unknown name gives no
   * wall. */
  std::string wall;
  double x, y, width, height;
  std::string name;
  bool open = false;
  std::string material;
  int face = -1;
};
struct OpeningTable {
  std::vector<OpeningEntry> rows;
  /** With the columns `class`, `material` and `open`. */
  bool kinds = true;
  /** Changes the table before the op gives it. */
  std::function<void(Collection &)> change;
};
/** What the op `test.openings` gives, by its parameter `table`. */
inline std::vector<OpeningTable> &opening_tables()
{
  static std::vector<OpeningTable> tables;
  return tables;
}

/** The ids and draw keys come from the wall's and from the number of the row among those of the wall, as in
 * layout.grid. */
inline Collection opening_rows(OpCall &call, const Shape &s, const OpeningTable &table)
{
  const int count = int(table.rows.size());
  Rows rows(count);
  CellsBuilder wall(CellType::Ref, count), x(CellType::Float, count), y(CellType::Float, count),
      width(CellType::Float, count), height(CellType::Float, count), name(CellType::String, count),
      material(CellType::String, count), open(CellType::Bool, count);
  std::map<std::string, int> faces;
  for (int i = 0; i < s.faces().size(); i++) {
    faces.emplace(face_name(s, i), i);
  }
  std::map<int, int> count_of;
  for (const OpeningEntry &e : table.rows) {
    const auto found = faces.find(e.wall);
    const int face = e.face >= 0 ? e.face : found != faces.end() ? found->second : -1;
    const PersistentId id = face >= 0 ? (*s.faces().ids())[face] : test_id("no wall");
    const Hash128 key = face >= 0 ? (*s.faces().draw_keys())[face] : Hash128();
    const int number = count_of[face]++;
    rows.add(call.make_id("opening", id, number), ident::derive(ident::tag::ProcDraw, "opening", key, number));
    wall.add_ref(face >= 0 ? id : PersistentId());
    x.add_float(e.x);
    y.add_float(e.y);
    width.add_float(e.width);
    height.add_float(e.height);
    name.add_text(e.name);
    material.add_text(e.material);
    open.add_bool(e.open);
  }
  string why;
  Collection out(std::move(rows));
  out.set("wall", wall.finish(why));
  out.set("x", x.finish(why));
  out.set("y", y.finish(why));
  out.set("width", width.finish(why));
  out.set("height", height.finish(why));
  if (table.kinds) {
    out.set("class", name.finish(why));
    out.set("material", material.finish(why));
    out.set("open", open.finish(why));
  }
  if (table.change) {
    table.change(out);
  }
  return out;
}

/** build_table() with `test.openings`, and `test.cut`, which is face.openings without its checks of distances. */
inline const OpTable &openings_table()
{
  static const OpTable table = [] {
    OpTable t = build_table();
    string why;
    const TypeId shape = t.find_type(shape::kShapeType);
    OpDef rows;
    rows.name = "test.openings";
    rows.inputs.append(InputDef{"shape", shape, false, Value()});
    rows.outputs.append(OutputDef{"openings", t.find_type(kCollType)});
    rows.params.append(ParamDef{"table", kInt, false, Value()});
    rows.params.append(ParamDef{"round", kInt, false, Value()});
    rows.tier = OpTier::Exact;
    rows.fn = [](OpCall &call) {
      call.give(0, make_object(opening_rows(call, call.object<Shape>(0), opening_tables()[call.param(0).i])));
    };
    OpDef cut = *t.op(t.find_op("face.openings"));
    cut.name = "test.cut";
    cut.fn = shape::face_openings_unchecked;
    UT_CHECK(t.add_op(std::move(rows), why) >= 0 && t.add_op(std::move(cut), why) >= 0);
    return t;
  }();
  return table;
}

/** Nodes that cut a shape with a table of opening_tables(). */
inline std::string add_cut(DefMaker &d, const std::string &shape, int table, double depth, bool checked = true)
{
  const std::string rows = d.add("test.openings", {{"shape", shape}, {"table", whole(table)}, {"round", whole(0)}});
  return d.add(checked ? "face.openings" : "test.cut",
               {{"shape", shape}, {"openings", rows}, {"depth", number(depth)}});
}

struct CutStep {
  OpeningTable table;
  double depth;
};
struct CutPlan {
  Building building;
  std::vector<CutStep> cuts;
};

/** The outputs are the finished shape, its body, the number of bent faces, and the shape before the cuts. */
struct CutBench : BuildingBench {
  explicit CutBench(const CutPlan &plan, bool full = true, bool checked = true)
  {
    table = &openings_table();
    opening_tables().clear();
    DefMaker d(*table, "d1");
    const std::string block = add_building(d, plan.building);
    std::string shape = block;
    for (const CutStep &cut : plan.cuts) {
      opening_tables().push_back(cut.table);
      shape = add_cut(d, shape, int(opening_tables().size()) - 1, cut.depth, checked);
    }
    const std::string body = add_finish(d, shape, full);
    d.out("shape", shape);
    d.out("body", body);
    d.out("int", other_output(body, "bent"));
    d.out("shape", block);
    use_defs(*this, {&d});
  }
};
/** One that has run, with the full check. */
struct CutBuilt : CutBench {
  explicit CutBuilt(const CutPlan &plan) : CutBench(plan)
  {
    run_ok();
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

inline Outline turned(Outline corners, double angle)
{
  const double c = std::cos(angle), s = std::sin(angle);
  for (OutlineCorner &p : corners) {
    const double x = p.x, y = p.y;
    p.x = c * x - s * y;
    p.y = s * x + c * y;
  }
  return corners;
}

/** What the ground floor has besides windows. */
enum class Ground {
  Windows,
  /** A door in the middle of the wall at the corner a, 2 cm above the floor. */
  Door,
  /** On all sides wide openings without panes. */
  Open,
};
/** Openings from layout.grid in all rows of shape.faces that have the class wall, all in one table. */
inline std::string add_grid(DefMaker &d, const std::string &shape, Ground ground)
{
  const std::string faces = d.add("shape.faces", {{"shape", shape}});
  const std::string grid = d.add("layout.grid", {{"walls", add_filter(d, faces, "class", "wall")},
                                                 {"spacing", number(2.5)},
                                                 {"margin", number(0.5)},
                                                 {"width", number(1.2)},
                                                 {"height", number(1.4)},
                                                 {"sill", number(0.9)}});
  if (ground == Ground::Windows) {
    return grid;
  }
  const std::string joined =
      d.add("attr.join", {{"items", grid}, {"from", faces}, {"by", "wall"}, {"prefix", "wall_"}});
  const auto equal = [&](const char *column, double v) {
    return d.add("column.compare", {{"a", get_column(d, joined, column)}, {"op", "equal"}, {"number", number(v)}});
  };
  std::string choice = equal("wall_number", 0);
  if (ground == Ground::Door) {
    const std::string side =
        d.add("column.is", {{"a", get_column(d, joined, "wall_corner")}, {"text", text_value("a")}});
    choice = d.add("logic", {{"a", choice}, {"b", side}, {"kind", "and"}});
    choice = d.add("logic", {{"a", choice}, {"b", equal("number", 1)}, {"kind", "and"}});
  }
  std::string out = grid;
  const auto choose = [&](const char *column, double v) {
    const std::string values =
        d.add("select", {{"choice", choice}, {"no", get_column(d, grid, column)}, {"yes_number", number(v)}});
    out = set_column(d, out, column, values);
  };
  choose("y", 0.02);
  choose("width", ground == Ground::Door ? 1 : 1.8);
  choose("height", ground == Ground::Door ? 2.1 : 2.6);
  if (ground == Ground::Open) {
    return set_column(d, out, "open", choice);
  }
  return set_column(
      d, out, "class",
      d.add("select", {{"choice", choice}, {"no_text", text_value("")}, {"yes_text", text_value("door")}}));
}
/** Nodes that make a building and cut openings from add_grid(). */
inline std::string add_facade(DefMaker &d, const Building &building, Ground ground, double depth = 0.15)
{
  const std::string shape = add_building(d, building);
  return d.add("face.openings", {{"shape", shape}, {"openings", add_grid(d, shape, ground)}, {"depth", number(depth)}});
}

/* ---- Comparing shapes ---- */

/** The corners of a loop, as `1.5,0,1 2.5,0,1` in metres, or in steps. */
inline std::string points_text(const Shape &s, int face, int loop, bool steps = false)
{
  const shape::Loops &loops = *s.loops();
  const int at = loops.first_loop(face) + loop;
  string out;
  for (int i = 0; i < loops.size(at); i++) {
    const shape::StepPoint &p = (*s.places())[loops.points(at)[i]];
    append(out, i > 0 ? " " : "");
    for (const int32_t v : {p.x, p.y, p.z}) {
      append(out, out.size() > 0 && out[out.size() - 1] != ' ' ? "," : "");
      append_float(out, steps ? double(v) : v * shape::kStep);
    }
  }
  return out.c_str();
}

/** How many faces and points of @p a are in @p b too, with the same id and draw key. */
inline std::string kept_text(const Shape &a, const Shape &b)
{
  int faces = 0, points = 0;
  for (int i = 0; i < a.faces().size(); i++) {
    const int at = b.faces().ids()->all().index_of((*a.faces().ids())[i]);
    faces += at >= 0 && (*a.faces().draw_keys())[i] == (*b.faces().draw_keys())[at] && a.corner(i) == b.corner(at);
  }
  for (const PersistentId &id : a.point_ids()->all()) {
    points += b.point_ids()->all().index_of(id) >= 0;
  }
  return std::to_string(faces) + " faces, " + std::to_string(points) + " points";
}

/* ---- Areas and volumes ---- */

/** The area of a face without its holes, times its normal, in square metres. */
inline std::array<double, 3> face_area(const Shape &s, int face)
{
  std::array<double, 3> n = {};
  const shape::Loops &loops = *s.loops();
  for (int loop = loops.first_loop(face); loop < loops.first_loop(face + 1); loop++) {
    const auto point = [&](int i, int c) {
      const shape::StepPoint &p = (*s.places())[loops.points(loop)[i % loops.size(loop)]];
      return (c == 0 ? p.x : c == 1 ? p.y : p.z) * shape::kStep;
    };
    for (int i = 0; i < loops.size(loop); i++) {
      for (int c = 0; c < 3; c++) {
        const int d = (c + 1) % 3, e = (c + 2) % 3;
        n[c] += (point(i, d) * point(i + 1, e) - point(i, e) * point(i + 1, d)) / 2;
      }
    }
  }
  return n;
}
/** The area of all faces with that class. */
inline double area_of(const Shape &s, std::string_view name)
{
  double out = 0;
  for (int face = 0; face < s.faces().size(); face++) {
    if (s.face_class(face) == name) {
      const std::array<double, 3> n = face_area(s, face);
      out += std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    }
  }
  return out;
}
/** What the faces enclose on their back sides, less what they enclose in front. */
inline double volume_of(const Shape &s)
{
  double out = 0;
  for (int face = 0; face < s.faces().size(); face++) {
    const std::array<double, 3> n = face_area(s, face);
    const shape::StepPoint &p = (*s.places())[s.loops()->points(s.loops()->first_loop(face))[0]];
    const double volume = (p.x * n[0] + p.y * n[1] + p.z * n[2]) * shape::kStep / 3;
    out += s.side(face, 1) == PersistentId() ? 0 : volume;
    out -= s.side(face, 0) == PersistentId() ? 0 : volume;
  }
  return out;
}

inline bool near(double a, double b, double most)
{
  if (!(std::fabs(a - b) <= most)) {
    fprintf(stderr, "  %.9g, but wanted %.9g\n", a, b);
    return false;
  }
  return true;
}

} // namespace ubertopo::test
