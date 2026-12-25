/* shape/: the measures of shape.faces, shape.set_faces, shape.empty, switch.shape, the changes that ShapeMaker makes,
 * and the saved form of a shape (docs/plans/2026-12-24-simple-building/). */

#include "support/proc_sizes.h"
#include "support/shape_build.h"
#include "support/shape_saved.h"

#include <cmath>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;
using shape::FaceLoops, shape::FaceValues, shape::ShapeMaker, shape::StepPoint;

namespace {

/* ---- shape.faces ---- */

/* `0,0,0 x 1,0,0 z 0,0,1 length 10 height 3 area 30` */
std::string measures_text(const Collection &faces, int row)
{
  string out;
  for (const char *name : {"length", "height", "area"}) {
    append(out, " ");
    append(out, name);
    append(out, " ");
    append_float(out, faces.find(name)->number(row));
  }
  return frame_text(frame_in(*faces.find("frame"), row)) + out.c_str();
}

/* The shape of a building, one that change_with() made of it, and the faces of both. */
struct Faces : BuildingBench {
  explicit Faces(const Building &b)
  {
    DefMaker d(*table, "d1");
    const std::string shape = add_building(d, b), changed = d.add("test.change", {{"shape", shape}});
    d.out("shape", shape);
    d.out("coll", d.add("shape.faces", {{"shape", shape}}));
    d.out("shape", changed);
    d.out("coll", d.add("shape.faces", {{"shape", changed}}));
    use_defs(*this, {&d});
    change_with([](ShapeMaker &, const Shape &) {});
  }
  void change_with(ShapeChange change)
  {
    BuildingBench::change_with(4, std::move(change));
  }
  std::string measures(const char *face)
  {
    return measures_text(coll(1), find_face(shape(0), face));
  }
};

void test_measures()
{
  Faces b({kCourtyard, {{0, 3}, {1, 2.5}}, 0.5, 1});
  b.run_ok();
  UT_CHECK(is_text(b.measures("wall a 0"), "0,0,0.5 x 1,0,0 z 0,0,1 length 16 height 3 area 48"));
  UT_CHECK(is_text(b.measures("wall b 1"), "16,0,3.5 x 0,1,0 z 0,0,1 length 12 height 2.5 area 30"));
  UT_CHECK(is_text(b.measures("wall c 0"), "16,12,0.5 x -1,0,0 z 0,0,1 length 16 height 3 area 48"));
  /* from the courtyard */
  UT_CHECK(is_text(b.measures("wall p 0"), "5,4,0.5 x 0,1,0 z 0,0,1 length 4 height 3 area 12"));
  UT_CHECK(is_text(b.measures("parapet a 1"), "0,0,6 x 1,0,0 z 0,0,1 length 16 height 1 area 16"));
  /* level faces are seen from above, and the area is without the hole */
  UT_CHECK(is_text(b.measures("floor 1"), "0,0,3.5 x 1,0,0 z 0,1,0 length 16 height 12 area 168"));
  UT_CHECK(is_text(b.measures("roof 1"), "0,0,6 x 1,0,0 z 0,1,0 length 16 height 12 area 168"));
  UT_CHECK(is_text(names_text(b.coll(1)),
                   "area back class corner fills frame front height length material number storey thickness"));
  UT_CHECK(b.coll(1).ids().get() == b.shape(0).faces().ids().get());
}

bool near(double a, double b)
{
  return std::fabs(a - b) < 1e-9;
}

/* Faces that aren't rectangles or aren't upright. */
void test_other_faces()
{
  Faces b({kRectangle, {{0, 3}}});
  b.change_with([](ShapeMaker &m, const Shape &) {
    add_sheet(m, "gable", {at(10, 0, 3), at(5, 0, 5), at(0, 0, 3), at(0, 0, 0), at(10, 0, 0)});
    add_sheet(m, "slope", {at(0, 20, 0), at(10, 20, 0), at(10, 23, 4), at(0, 23, 4)});
    add_sheet(m, "below", {at(0, 20, 0), at(0, 23, 4), at(10, 23, 4), at(10, 20, 0)});
    add_sheet(m, "ceiling", {at(0, 30, 0), at(0, 32, 0), at(5, 32, 0), at(5, 30, 0)});
  });
  b.run_ok();
  const Collection &faces = b.coll(3);
  const auto row = [&](const char *name) { return find_face(b.shape(2), (std::string(name) + " 0").c_str()); };
  UT_CHECK(is_text(measures_text(faces, row("gable")), "0,0,0 x 1,0,0 z 0,0,1 length 10 height 5 area 40"));
  UT_CHECK(is_text(measures_text(faces, row("ceiling")), "0,32,0 x 1,0,0 z 0,-1,0 length 5 height 2 area 10"));
  const struct {
    const char *name;
    double corner, x;
  } slopes[] = {{"slope", 0, 1}, {"below", 10, -1}};
  for (const auto &s : slopes) {
    const int r = row(s.name);
    const FrameMatrix m = matrix_of(frame_in(*faces.find("frame"), r));
    UT_CHECK(near(m.m[0][3], s.corner) && near(m.m[1][3], 20) && near(m.m[2][3], 0));
    UT_CHECK(near(m.m[0][0], s.x) && near(m.m[1][2], 0.6) && near(m.m[2][2], 0.8));
    UT_CHECK(near(faces.find("length")->number(r), 10) && near(faces.find("height")->number(r), 5) &&
             near(faces.find("area")->number(r), 50));
  }

  b.change_with([](ShapeMaker &m, const Shape &) { add_sheet(m, "line", {at(0, 9, 0), at(5, 9, 0), at(9, 9, 0)}); });
  UT_CHECK(b.fails(ErrorCode::OpFailed, "shape.faces: the face \"line\" (row 6) has no area"));
}

/* The largest shape there can be: the sums of the area must not overflow. */
void test_largest()
{
  const double far = 8192;
  Faces b({{{"a", -far, -far}, {"b", far, -far}, {"c", far, far}, {"d", -far, far}}, {{0, 2 * far}}, -far});
  b.run_ok();
  const std::string size = " length 16384 height 16384 area 268435456";
  UT_CHECK(is_text(b.measures("wall a 0"), ("-8192,-8192,-8192 x 1,0,0 z 0,0,1" + size).c_str()));
  UT_CHECK(is_text(b.measures("roof 0"), ("-8192,-8192,8192 x 1,0,0 z 0,1,0" + size).c_str()));
}

/* ---- shape.set_faces ---- */

/* A graph that writes to some faces of an L with two storeys. @p write gets the table and returns the changed one. */
struct SetFaces : BuildingBench {
  explicit SetFaces(const std::function<std::string(DefMaker &, const std::string &)> &write)
  {
    DefMaker d(*table, "d1");
    const std::string shape = add_building(d, {kEll, equal_storeys(2, 3)});
    const std::string faces = d.add("shape.faces", {{"shape", shape}});
    d.out("shape", shape);
    d.out("shape", d.add("shape.set_faces", {{"shape", shape}, {"faces", write(d, faces)}}));
    use_defs(*this, {&d});
  }
};
std::string text_column(DefMaker &d, const std::string &items, const char *text)
{
  return d.add("column.text", {{"rows", items}, {"text", text_value(text)}});
}

/* How many rows differ in @p column. */
int changed_rows(const Shape &a, const Shape &b, const char *column)
{
  int count = 0;
  const Cells &x = *a.faces().find(column), &y = *b.faces().find(column);
  for (int i = 0; i < x.size(); i++) {
    count += x.type() == CellType::String ? x.text(i) != y.text(i) : x.as_float(i) != y.as_float(i);
  }
  return count;
}

void test_set_faces()
{
  /* the walls of corner c get a material and a thickness, and a column of their own */
  SetFaces b([](DefMaker &d, const std::string &faces) {
    std::string walls = add_filter(d, faces, "corner", "c");
    walls = set_column(d, walls, "material", text_column(d, walls, "brick"));
    walls = set_column(d, walls, "thickness", get_column(d, walls, "height"));
    walls = set_column(d, walls, "note", text_column(d, walls, "sunny"));
    walls = set_column(d, walls, "index", get_column(d, walls, "number"));
    return set_column(d, walls, "place", get_column(d, walls, "frame"));
  });
  b.run_ok();
  const Shape &x = b.shape(0), &y = b.shape(1);
  UT_CHECK(is_text(counts_text(y.faces(), "material"), "13  2 brick") && changed_rows(x, y, "material") == 2);
  UT_CHECK(y.material(find_face(y, "wall c 1")) == "brick" && y.thickness(find_face(y, "wall c 0")) == 3);
  UT_CHECK(changed_rows(x, y, "thickness") == 2 && changed_rows(x, y, "number") == 0);
  /* the empty values of columns that are new */
  UT_CHECK(is_text(counts_text(y.faces(), "note"), "13  2 sunny"));
  UT_CHECK(is_text(names_text(y.faces()),
                   "back class corner fills front index material note number place storey thickness"));
  const int floor = find_face(y, "floor 1");
  UT_CHECK(y.faces().find("index")->whole(floor) == 0);
  UT_CHECK(is_text(frame_text(frame_in(*y.faces().find("place"), floor)), "0,0,0 x 1,0,0 z 0,0,1"));
  /* what stays is the same object */
  UT_CHECK(x.places().get() == y.places().get() && x.loops().get() == y.loops().get());
  UT_CHECK(x.point_ids().get() == y.point_ids().get() && x.faces().ids().get() == y.faces().ids().get());
  for (const char *name : {"class", "corner", "storey", "number", "front", "back", "fills"}) {
    UT_CHECK(x.faces().find(name) == y.faces().find(name));
  }

  /* the whole table with its measures changes nothing */
  SetFaces same([](DefMaker &, const std::string &faces) { return faces; });
  same.run_ok();
  UT_CHECK(same.r.outputs[0].hash() == same.r.outputs[1].hash());
  /* a class of the graph's own */
  SetFaces shop([](DefMaker &d, const std::string &faces) {
    const std::string walls = add_filter(d, faces, "corner", "a");
    return set_column(d, walls, "class", text_column(d, walls, "shop"));
  });
  shop.run_ok();
  UT_CHECK(is_text(counts_text(shop.shape(1).faces(), "class"), "2 floor 1 roof 2 shop 10 wall"));
}

void test_set_faces_refusals()
{
  const auto refuses = [](const std::function<std::string(DefMaker &, const std::string &)> &write, const char *part) {
    return SetFaces(write).fails(ErrorCode::OpFailed, part);
  };
  const auto with_column = [&](const char *name, const char *from, const char *part) {
    return refuses(
        [&](DefMaker &d, const std::string &faces) {
          return set_column(d, faces, name, get_column(d, faces, from));
        },
        part);
  };
  UT_CHECK(with_column("front", "back",
                       "shape.set_faces: the column \"front\" differs from the shape's for the face \"floor\" "
                       "of storey 0 (row 0); front, back and fills can't be changed"));
  UT_CHECK(with_column("back", "storey", "the column \"back\" differs from the shape's for the face \"floor\""));
  UT_CHECK(with_column("back", "class",
                       "the column \"back\" has values of the type string, but the shape has ref there"));
  UT_CHECK(with_column("thickness", "number",
                       "\"thickness\" has values of the type int, but the shape has float there"));
  UT_CHECK(with_column("class", "number", "\"class\" has values of the type int, but the shape has string there"));
  UT_CHECK(refuses(
      [](DefMaker &d, const std::string &faces) {
        const std::string upper = d.add("column.compare", {{"a", get_column(d, faces, "number")}, {"op", "equal"}});
        return set_column(d, faces, "fills", upper);
      },
      "the column \"fills\" differs from the shape's for the face \"floor\" of storey 0 (row 0)"));
  UT_CHECK(refuses([](DefMaker &d, const std::string &) { return d.add("series", {{"count", whole(2)}}); },
                   "shape.set_faces: row 0 (id "));
}

/* ---- shape.empty and switch.shape ---- */

void test_empty()
{
  DefMaker d(build_table(), "d1");
  const std::string empty = d.add("shape.empty", {});
  const std::string shape = add_building(d, {kRectangle, {{0, 3}}});
  d.out("shape", empty);
  d.out("coll", d.add("shape.faces", {{"shape", empty}}));
  d.out("shape", d.add("switch.shape", {{"choice", flag_value(true)}, {"no", empty}, {"yes", shape}}));
  d.out("shape", d.add("switch.shape", {{"choice", flag_value(false)}, {"no", empty}, {"yes", shape}}));
  BuildingBench b(d);
  b.run_ok();
  UT_CHECK(b.shape(0).faces().size() == 0 && b.shape(0).places()->size() == 0 && b.shape(0).loops()->faces() == 0);
  UT_CHECK(is_text(names_text(b.shape(0).faces()), "back class corner fills front material number storey thickness"));
  UT_CHECK(b.coll(1).size() == 0 && b.shape(2).faces().size() == 6 && b.shape(3).faces().size() == 0);
  SavedForm(shape::kShapeType).check(b.shape(0), 1);
}

/* ---- ShapeMaker ---- */

/* Whether @p b has the points and faces of @p a first, with the ids they have there. */
bool same_ids_first(const Shape &a, const Shape &b)
{
  bool same = true;
  const std::pair<const IdArrayPtr *, const IdArrayPtr *> lists[] = {{&a.point_ids(), &b.point_ids()},
                                                                     {&a.faces().ids(), &b.faces().ids()}};
  for (const auto &[x, y] : lists) {
    for (int i = 0; i < (*x)->size(); i++) {
      same = same && (**x)[i] == (**y)[i];
    }
  }
  return same;
}

void test_maker()
{
  /* a shape with a column of the graph's own */
  SetFaces b([](DefMaker &d, const std::string &faces) {
    return set_column(d, faces, "note", text_column(d, faces, "old"));
  });
  b.run_ok();
  const Shape &from = b.shape(1);
  const auto made = [&](const std::function<void(ShapeMaker &)> &change) {
    ShapeMaker maker(from);
    change(maker);
    string why;
    ObjectPtr out = maker.finish(why);
    if (!out) {
      fprintf(stderr, "%s\n", why.c_str());
      UT_CHECK(false);
      exit(1);
    }
    return out;
  };
  const auto as_shape = [](const ObjectPtr &v) -> const Shape & { return static_cast<const Shape &>(*v); };
  const SavedForm form(shape::kShapeType);

  /* no change: the same objects */
  const ObjectPtr same = made([](ShapeMaker &) {});
  UT_CHECK(form.hash(*same) == form.hash(from));
  UT_CHECK(as_shape(same).places().get() == from.places().get() && as_shape(same).loops().get() == from.loops().get());
  UT_CHECK(as_shape(same).faces().find("class") == from.faces().find("class"));

  /* a value of one face: the other columns stay */
  const int wall = find_face(from, "wall b 1");
  const ObjectPtr valued = made([&](ShapeMaker &m) {
    FaceValues v = m.values(wall);
    UT_CHECK(view(v.name) == "wall" && view(v.corner) == "b" && v.number == 1 && !v.fills);
    v.material = "wood";
    m.set_values(wall, v);
    UT_CHECK(view(m.values(wall).material) == "wood");
  });
  UT_CHECK(changed_rows(from, as_shape(valued), "material") == 1 && as_shape(valued).material(wall) == "wood");
  UT_CHECK(as_shape(valued).faces().find("class") == from.faces().find("class") &&
           as_shape(valued).faces().find("note") == from.faces().find("note"));

  /* a hole with a pane in it. Its points weld with each other, and the new row has no note */
  const ObjectPtr holed = made([&](ShapeMaker &m) {
    const std::initializer_list<StepPoint> pane = {at(10, 1, 4), at(10, 2, 4), at(10, 2, 5), at(10, 1, 5)};
    FaceLoops loops = m.loops(wall);
    UT_CHECK(loops.size() == 1 && loops[0].size() == 4);
    loops.append(loop_of(m, {at(10, 1, 4), at(10, 1, 5), at(10, 2, 5), at(10, 2, 4)}));
    m.set_loops(wall, loops);
    FaceValues v = m.values(wall);
    v.name = "pane";
    v.fills = true;
    UT_CHECK(m.add_face(test_id("pane"), test_id("pane"), v, one_loop(m, pane)) == from.faces().size());
  });
  const Shape &h = as_shape(holed);
  UT_CHECK(h.places()->size() == from.places()->size() + 4 && h.loops()->loops_of(wall) == 2);
  UT_CHECK(same_ids_first(from, h) && h.faces().find("note")->text(from.faces().size()).empty());
  UT_CHECK(is_text(counts_text(h.faces(), "note"), "1  15 old") && h.spaces().ids().get() == from.spaces().ids().get());

  /* a face that gives its points up: the roof only keeps three corners, but the walls use the others */
  const int roof = find_face(from, "roof 1");
  const ObjectPtr smaller = made([&](ShapeMaker &m) {
    m.set_loops(roof, one_loop(m, {at(20, 0, 0), at(21, 0, 0), at(21, 1, 0)}));
    m.set_loops(roof, one_loop(m, {at(30, 0, 0), at(31, 0, 0), at(31, 1, 0)}));
  });
  UT_CHECK(as_shape(smaller).places()->size() == from.places()->size() + 3); /* not the first three */

  /* a space goes, and its faces get another one */
  const PersistentId upper = from.side(find_face(from, "wall a 1"), 1);
  const PersistentId lower = from.side(find_face(from, "wall a 0"), 1);
  const ObjectPtr merged = made([&](ShapeMaker &m) {
    for (int face = 0; face < m.faces(); face++) {
      FaceValues v = m.values(face);
      v.side[0] = v.side[0] == upper ? lower : v.side[0];
      v.side[1] = v.side[1] == upper ? lower : v.side[1];
      m.set_values(face, v);
    }
    m.remove_space(upper);
  });
  UT_CHECK(as_shape(merged).spaces().size() == 1 && (*as_shape(merged).spaces().ids())[0] == lower);

  /* what it refuses */
  const auto refuses = [&](const std::function<void(ShapeMaker &)> &change, const char *part) {
    ShapeMaker maker(from);
    change(maker);
    string why;
    const bool good = !maker.finish(why) && std::string(why.c_str()).find(part) != std::string::npos;
    if (!good) {
      fprintf(stderr, "  got: %s\n  wanted: %s\n", why.c_str(), part);
    }
    return good;
  };
  UT_CHECK(refuses([&](ShapeMaker &m) { m.remove_space(upper); },
                   "the face \"floor\" of storey 1 (row 7) has in front a space that the shape doesn't have"));
  UT_CHECK(refuses([&](ShapeMaker &m) { m.set_loops(wall, FaceLoops()); },
                   "the face \"wall\" at the corner \"b\" of storey 1 (row 9) has no loop"));
  UT_CHECK(refuses([&](ShapeMaker &m) { add_sheet(m, "two", {at(0, 0, 0), at(1, 0, 0)}); },
                   "the face \"two\" (row 15) has a loop with fewer than three points"));
  UT_CHECK(refuses([&](ShapeMaker &m) { add_sheet(m, "far", {at(0, 0, 0), at(1, 0, 0), at(0, 8193, 0)}); },
                   "more than 8192 m from the origin"));
}

/* ---- The saved form, renaming and sizes ---- */

void test_saved()
{
  Faces b({kCourtyard, {{0, 3}}, 0, 1});
  b.change_with([](ShapeMaker &m, const Shape &) {
    add_sheet(m, "slope", {at(0, 20, 0), at(10, 20, 0), at(9, 23, 4)});
  });
  b.run_ok();
  const Shape &s = b.shape(2);
  const SavedForm form(shape::kShapeType);
  UT_CHECK(form.fns.complete() && form.check(s, 1) > 0);
  form.check_rename(s);

  /* only the ids are new after a rename */
  IdMap map;
  map.set((*s.faces().ids())[0], test_id("new"));
  string why;
  const ObjectPtr renamed = form.fns.rename(s, map, why);
  const Shape &r = static_cast<const Shape &>(*renamed);
  UT_CHECK(r.places().get() == s.places().get() && r.loops().get() == s.loops().get());
  UT_CHECK((*r.faces().ids())[0] == test_id("new") && r.spaces().ids()->hash() == s.spaces().ids()->hash());

  /* shapes that no op makes */
  const auto with_table = [&](Collection faces, Collection spaces) {
    return Shape(s.point_ids(), s.places(), s.loops(), std::move(faces), std::move(spaces));
  };
  Collection faces = s.faces(), spaces = s.spaces();
  faces.remove("fills");
  UT_CHECK(form.refuses(with_table(faces, spaces),
                        "the table of faces has no column \"fills\" with values of the type bool"));
  faces.set("fills", CellsPtr(s.faces().find("class")));
  UT_CHECK(form.refuses(with_table(faces, spaces), "no column \"fills\" with values of the type bool"));
  spaces.remove("number");
  UT_CHECK(form.refuses(with_table(s.faces(), spaces), "the table of spaces has no column \"number\""));
  UT_CHECK(form.refuses(with_table(s.faces(), Collection(Rows())), "the table of spaces has no column"));
  UT_CHECK(form.refuses(with_table(s.faces().some_rows({0, 1, 2}), s.spaces()), "another number of faces"));
  /* the space's id is another one */
  IdMap other;
  other.set((*s.spaces().ids())[0], test_id("space"));
  const ObjectPtr moved = coll_fns().rename(s.spaces(), other, why);
  UT_CHECK(form.refuses(with_table(s.faces(), static_cast<const Collection &>(*moved)),
                        "the face \"floor\" of storey 0 (row 0) has in front a space that the shape doesn't have"));

  const auto with_points = [&](const std::function<void(Vector<PersistentId, 1> &, Vector<StepPoint, 1> &)> &change) {
    Vector<PersistentId, 1> ids = s.point_ids()->all();
    Vector<StepPoint, 1> points;
    for (int i = 0; i < s.places()->size(); i++) {
      points.append((*s.places())[i]);
    }
    change(ids, points);
    shape::PlacesPtr places(litestl::alloc::New<shape::Places>("proc object", std::move(points)));
    return Shape(make_ids(std::move(ids)), std::move(places), s.loops(), s.faces(), s.spaces());
  };
  UT_CHECK(form.refuses(with_points([](auto &, auto &points) { points[1] = points[0]; }),
                        "two points of a shape are at one place"));
  UT_CHECK(form.refuses(with_points([](auto &, auto &points) { points[1].x = (1 << 26) + 1; }), "more than 8192 m"));
  UT_CHECK(form.refuses(with_points([](auto &ids, auto &) { ids[1] = ids[0]; }),
                        "two elements of a shape have one id"));
  UT_CHECK(form.refuses(with_points([&](auto &ids, auto &) { ids[1] = (*s.faces().ids())[0]; }), "have one id"));
  UT_CHECK(form.refuses(with_points([](auto &ids, auto &) { ids[1] = PersistentId(); }), "has no id"));
  UT_CHECK(form.refuses(with_points([](auto &ids, auto &points) {
                          ids.append(test_id("more"));
                          points.append(at(1, 2, 3));
                        }),
                        "a point that no face uses"));
  UT_CHECK(form.refuses(with_points([](auto &ids, auto &points) {
                          ids.resize(ids.size() - 1);
                          points.resize(points.size() - 1);
                        }),
                        "a loop has a point that isn't there"));
}

void test_size()
{
  const auto size = [](int storeys, const char *what) {
    DefMaker d(build_table(), "d1");
    d.out("shape", add_building(d, {kCourtyard, equal_storeys(storeys, 3)}));
    BuildingBench b(d);
    b.run_ok();
    const Shape &s = b.shape(0);
    const Size whole{estimate_with_parts(SavedForm(shape::kShapeType).fns, s), 0};
    UT_CHECK(whole.counted > s.faces().size() * 150);
    return good_size(what, measure(b));
  };
  UT_CHECK(size(1, "a shape of 10 faces with its outline"));
  UT_CHECK(size(200, "a shape of 1801 faces with its outline"));
}

void test_table()
{
  OpTable bare;
  string why;
  UT_CHECK(!shape::add_shape_ops(bare, why) &&
           view(why) == "the ops on shapes need the types coll, profile and proto in the table first");
  for (const char *name : {"extrude", "shape.faces", "shape.set_faces", "shape.empty", "body.finish", "switch.shape",
                           "switch.body", "proto.make.body"})
  {
    const OpDef *op = build_table().op(build_table().find_op(name));
    UT_CHECK(op && op->tier == OpTier::Exact);
  }
}

} // namespace

int main()
{
  test_measures();
  test_other_faces();
  test_largest();
  test_set_faces();
  test_set_faces_refusals();
  test_empty();
  test_maker();
  test_saved();
  test_size();
  test_table();
  return ut_test_end();
}
