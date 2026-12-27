#pragma once

/* For the tests of shapes and bodies: a table with the real type `body` (shape_bench.h has the test type of that name),
 * the storeys of a building, functions that read a shape, and an op that changes one as a test says. */

#include "proc_graph_maker.h"
#include "proc_placements.h"

#include "ubertopo/proc/nodes/columns/column_choice.h"
#include "ubertopo/proc/nodes/place/layout.h"
#include "ubertopo/shape/body/body.h"
#include "ubertopo/shape/faces/shape_maker.h"
#include "ubertopo/shape/profile/profile.h"
#include "ubertopo/shape/units.h"

#include <functional>

namespace ubertopo::test {

using shape::Body;
using shape::Profile;
using shape::Shape;

using ShapeChange = std::function<void(shape::ShapeMaker &, const Shape &)>;
/** What the op `test.change` does to its shape (BuildingBench::change_with()), and its call while it runs. */
struct ChangeOp {
  ShapeChange change;
  OpCall *call = nullptr;
};
inline ChangeOp &change_op()
{
  static ChangeOp op;
  return op;
}
/** An id for something new in a shape. In `test.change` it comes from the call, as the run wants it. */
template <typename... Fields> PersistentId test_id(const Fields &...what)
{
  OpCall *call = change_op().call;
  return call ? call->make_id(what...) : ident::derive(ident::tag::TestOnly, what...);
}

/** The place of a point in metres. */
inline shape::StepPoint at(double x, double y, double z)
{
  return shape::StepPoint{int32_t(shape::to_steps(x)), int32_t(shape::to_steps(y)), int32_t(shape::to_steps(z))};
}
/** Points for a loop, new ones or those that are there. */
inline Vector<int> loop_of(shape::ShapeMaker &maker, std::initializer_list<shape::StepPoint> points)
{
  Vector<int> out;
  for (const shape::StepPoint &p : points) {
    out.append(maker.point(test_id("point", p.x, p.y, p.z), p));
  }
  return out;
}
inline shape::FaceLoops one_loop(shape::ShapeMaker &maker, std::initializer_list<shape::StepPoint> points)
{
  shape::FaceLoops out;
  out.append(loop_of(maker, points));
  return out;
}
/** Adds a face with the class @p name, which stands for its id too. The spaces are those in front and behind. */
inline int add_sheet(shape::ShapeMaker &maker, const char *name, std::initializer_list<shape::StepPoint> points,
                     PersistentId front = {}, PersistentId back = {})
{
  shape::FaceValues v;
  v.name = name;
  v.side[0] = front;
  v.side[1] = back;
  const PersistentId draw_key = ident::derive(ident::tag::TestOnly, name);
  return maker.add_face(test_id(name), draw_key, std::move(v), one_loop(maker, points));
}

/** What a host has that takes everything of the simple building, with feedback for shapes and bodies, the list `storey`
 * with `storey.rows`, and `test.change`. */
inline const OpTable &build_table()
{
  static const OpTable table = [] {
    OpTable t;
    string why;
    UT_CHECK(add_number_ops(t, why) && add_compare_op(t, why) && add_collection_ops(t, why) && add_frame_ops(t, why) &&
             add_prototype_ops(t, why) && add_placement_ops(t, why) && add_logic(t, why) && add_select(t, why) &&
             add_column_text(t, why) && add_layout_grid(t, why) && shape::add_profile_ops(t, why) &&
             shape::add_shape_ops(t, why));
    UT_CHECK(why.size() == 0);
    const TypeId shape = t.find_type(shape::kShapeType);
    UT_CHECK(t.add_switch(t.find_type(kCollType), why) >= 0 && t.add_feedback(shape, why) >= 0 &&
             t.add_feedback(t.find_type(shape::kBodyType), why) >= 0);
    ListDef storey;
    storey.name = "storey";
    storey.key = "key"; /* text, as the number 0 would be no key */
    storey.fields.append(FieldDef{"key", kString, Value()});
    storey.fields.append(FieldDef{"number", kInt, Value()});
    storey.fields.append(FieldDef{"height", kFloat, Value()});
    const TypeId storeys = t.add_list(storey, why);
    UT_CHECK(storeys >= 0 && add_list_rows(t, storeys, why) >= 0);
    OpDef change;
    change.name = "test.change";
    change.inputs.append(InputDef{"shape", shape, false, Value()});
    change.outputs.append(OutputDef{"shape", shape});
    change.params.append(ParamDef{"round", kInt, false, Value()});
    change.tier = OpTier::Exact;
    change.fn = [](OpCall &call) {
      const Shape &from = call.object<Shape>(0);
      shape::ShapeMaker maker(from);
      change_op().call = &call;
      change_op().change(maker, from);
      change_op().call = nullptr;
      string why;
      ObjectPtr made = maker.finish(why);
      made ? call.give(0, std::move(made)) : call.fail(why);
    };
    UT_CHECK(t.add_op(std::move(change), why) >= 0);
    return t;
  }();
  return table;
}

struct OutlineCorner {
  std::string key;
  double x, y;
  int64_t ring = 0;
};
using Outline = std::vector<OutlineCorner>;
struct StoreyEntry {
  int64_t number;
  double height;
};
using Storeys = std::vector<StoreyEntry>;

inline Value outline_list(const Outline &corners)
{
  const TypeId type = build_table().find_type(shape::kCornerType);
  ListBuilder b(build_table().type(type)->list);
  for (const OutlineCorner &c : corners) {
    const Value v[4] = {text_value(c.key.c_str()), number(c.x), number(c.y), whole(c.ring)};
    b.append(v);
  }
  return list_value(type, b.finish());
}
inline Value storey_list(const Storeys &storeys)
{
  const TypeId type = build_table().find_type("storey");
  ListBuilder b(build_table().type(type)->list);
  for (const StoreyEntry &s : storeys) {
    const Value v[3] = {text_value(std::to_string(s.number).c_str()), whole(s.number), number(s.height)};
    b.append(v);
  }
  return list_value(type, b.finish());
}
/** @p count storeys with numbers from @p first. */
inline Storeys equal_storeys(int count, double height, int first = 0)
{
  Storeys out;
  for (int i = 0; i < count; i++) {
    out.push_back({first + i, height});
  }
  return out;
}

struct Building {
  Outline outline;
  Storeys storeys;
  double base = 0, parapet = 0;
};
/** Nodes that make its shape. */
inline std::string add_building(DefMaker &d, const Building &b)
{
  const std::string outline = d.add("profile.make", {{"corners", outline_list(b.outline)}});
  const std::string storeys = d.add("storey.rows", {{"items", storey_list(b.storeys)}});
  return d.add("extrude", {{"profile", outline}, {"storeys", storeys}, {"base", number(b.base)},
                           {"parapet", number(b.parapet)}});
}
inline std::string add_finish(DefMaker &d, const std::string &shape, bool full = false)
{
  Value check;
  check.i = full ? 1 : 0;
  return d.add("body.finish", {{"shape", shape}, {"check", check}});
}

struct BuildingBench : CollBench {
  BuildingBench()
  {
    table = &build_table();
  }
  explicit BuildingBench(const DefMaker &root) : BuildingBench()
  {
    use_defs(*this, {&root});
  }
  template <typename T> const T &value(int output, const char *type) const
  {
    UT_CHECK(r.outputs[output].type() == table->find_type(type));
    return static_cast<const T &>(*r.outputs[output].object());
  }
  const Shape &shape(int output) const
  {
    return value<Shape>(output, shape::kShapeType);
  }
  const Body &body(int output) const
  {
    return value<Body>(output, shape::kBodyType);
  }
  int64_t whole_number(int output) const
  {
    return r.outputs[output].value().i;
  }
  /** Gives another change to `test.change`, the node @p node of the definition d1. */
  void change_with(int64_t node, ShapeChange change)
  {
    change_op().change = std::move(change);
    set("d1", node, whole(++changes_));
  }

private:
  int changes_ = 0;
};

/** The shape of a building and its body, after the full check. */
struct Built : BuildingBench {
  explicit Built(const Building &b)
  {
    DefMaker d(*table, "d1");
    const std::string shape = add_building(d, b), body = add_finish(d, shape, true);
    d.out("shape", shape);
    d.out("body", body);
    d.out("int", other_output(body, "bent"));
    use_defs(*this, {&d});
    run_ok();
  }
  const Shape &made() const
  {
    return shape(0);
  }
};

inline const Outline kRectangle = {{"a", 0, 0}, {"b", 10, 0}, {"c", 10, 6}, {"d", 0, 6}};
/** 10 by 8 m, without a corner of 6 by 5 m: 50 square metres, and 36 m around. */
inline const Outline kEll = {{"a", 0, 0}, {"b", 10, 0}, {"c", 10, 3}, {"d", 4, 3}, {"e", 4, 8}, {"f", 0, 8}};
/** 16 by 12 m, with a courtyard of 6 by 4 m. */
inline const Outline kCourtyard = {{"a", 0, 0},    {"b", 16, 0},   {"c", 16, 12}, {"d", 0, 12},
                                   {"p", 5, 4, 1}, {"q", 5, 8, 1}, {"r", 11, 8, 1}, {"s", 11, 4, 1}};

/* ---- Reading a shape ---- */

/** The text of @p column in each row, how often each is there: `3 floor 12 wall`. */
inline std::string counts_text(const Collection &items, const char *column)
{
  std::map<std::string, int> counts;
  const Cells &cells = *items.find(column);
  for (int i = 0; i < cells.size(); i++) {
    counts[std::string(cells.text(i))]++;
  }
  std::string out;
  for (const auto &[name, count] : counts) {
    out += (out.empty() ? "" : " ") + std::to_string(count) + " " + name;
  }
  return out;
}

/** `wall a 1`: the class, the corner and the number of the storey, without what is empty. */
inline std::string face_name(const Shape &s, int face)
{
  std::string out(s.face_class(face));
  out += s.corner(face).empty() ? "" : " " + std::string(s.corner(face));
  return out + " " + std::to_string(s.number(face));
}
/** The id or the draw key of each face by that name. */
inline std::map<std::string, PersistentId> faces_by_name(const Shape &s, bool draw_keys)
{
  std::map<std::string, PersistentId> out;
  for (int i = 0; i < s.faces().size(); i++) {
    UT_CHECK(out.emplace(face_name(s, i), draw_keys ? (*s.faces().draw_keys())[i] : (*s.faces().ids())[i]).second);
  }
  return out;
}
inline int find_face(const Shape &s, const char *name)
{
  for (int i = 0; i < s.faces().size(); i++) {
    if (face_name(s, i) == name) {
      return i;
    }
  }
  fprintf(stderr, "no face %s\n", name);
  UT_CHECK(false);
  exit(1);
}

} // namespace ubertopo::test
