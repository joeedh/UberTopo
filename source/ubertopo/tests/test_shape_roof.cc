/* shape/: roof.pitched, against numbers worked out by hand (docs/plans/2026-12-24-simple-building/ops.md). Random
 * buildings are in test_shape_roof_random.cc.
 *
 *   test_shape_roof             all tests
 *   test_shape_roof --dump DIR  writes four buildings as JSON into the folder DIR (support/shape_dump.h)
 *   test_shape_roof --times     what the op takes
 *   test_shape_roof --hashes    the hash of kHash */

#include "support/proc_op_times.h"
#include "support/proc_sizes.h"
#include "support/shape_dump.h"
#include "support/shape_roofs.h"
#include "support/shape_saved.h"

#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;
using shape::kStep;

namespace {

/* With this pitch, a roof over 6 m is 4 m high, and its slopes are 5 m long. */
constexpr double kSteep = 4.0 / 3;

Outline rectangle(double width, double depth, double x = 0, double y = 0)
{
  return {{"a", x, y}, {"b", x + width, y}, {"c", x + width, y + depth}, {"d", x, y + depth}};
}

/* The outer loop of the face with that class and corner, in metres or in steps. */
std::string outline_of(const Shape &s, std::string_view name, std::string_view corner, bool steps = false)
{
  for (int face = 0; face < s.faces().size(); face++) {
    if (s.face_class(face) == name && s.corner(face) == corner) {
      return points_text(s, face, 0, steps);
    }
  }
  return "no such face";
}
/* The corners of the faces with that class. */
std::string corners_with(const Shape &s, std::string_view name)
{
  std::string out;
  for (int face = 0; face < s.faces().size(); face++) {
    out += s.face_class(face) == name ? std::string(s.corner(face)) : "";
  }
  return out;
}

/* ---- The three kinds ---- */

struct Case {
  const char *name;
  RoofPlan plan;
  const char *faces;
  int points;
  /* in square and in cubic metres */
  double slopes, gables, attic;
  double tolerance = 1e-9;
};

/* All of them pass the full check, and no face is bent. */
void test_kinds()
{
  const Building one{kRectangle, equal_storeys(1, 3)};
  constexpr const char *kGableFaces = "2 floor 2 gable 2 roof 4 wall", *kHipFaces = "2 floor 4 roof 4 wall";
  const std::vector<Case> cases = {
      {"gable", {one, kGable, kSteep}, kGableFaces, 10, 2 * 50, 2 * 12, 120},
      /* the ridge is 4 m long: two trapezoids of 35 square metres, and two triangles of 15 */
      {"hip", {one, kHip, kSteep}, kHipFaces, 10, 100, 0, 96},
      /* 4.5 m high, with a slope of 7.5 m: two triangles of 13.5 square metres, and the high side */
      {"shed", {one, kShed, 0.75}, "2 floor 3 gable 1 roof 4 wall", 10, 75, 27 + 45, 135},
      {"pyramid", {{rectangle(6, 6), equal_storeys(1, 3)}, kHip, kSteep}, kHipFaces, 9, 60, 0, 48},
      {"gable on a square", {{rectangle(6, 6), equal_storeys(1, 3)}, kGable, kSteep}, kGableFaces, 10, 60, 24, 72},
      {"gable, ridge along y",
       {{rectangle(6, 10), equal_storeys(1, 3)}, kGable, kSteep},
       kGableFaces,
       10,
       100,
       24,
       120},
      {"hip, ridge along y", {{rectangle(6, 10), equal_storeys(1, 3)}, kHip, kSteep}, kHipFaces, 10, 100, 0, 96},
      {"shed, ridge along y",
       {{rectangle(6, 10), equal_storeys(1, 3)}, kShed, 0.75},
       "2 floor 3 gable 1 roof 4 wall",
       10,
       75,
       72,
       135},
      {"three storeys, far from the origin",
       {{rectangle(10, 6, -700, 80), equal_storeys(3, 3), -20}, kGable, kSteep},
       "4 floor 2 gable 2 roof 12 wall",
       18,
       100,
       24,
       120},
      {"as high as the grid goes", {{kRectangle, {{0, 3}}, 8185}, kGable, kSteep}, kGableFaces, 10, 100, 24, 120, 1e-3},
      {"as low as the op allows", {one, kGable, 0.0034}, kGableFaces, 10, 60.0003468, 6 * 0.0102, 60 * 0.0051, 4e-3},
  };
  for (const Case &c : cases) {
    const int before = failures();
    const RoofBuilt b(c.plan);
    const Shape &s = b.made();
    const int storeys = int(c.plan.building.storeys.size()), attic = find_space(s, "attic");
    UT_CHECK(is_text(counts_text(s.faces(), "class"), c.faces) && s.places()->size() == c.points);
    UT_CHECK(b.bent() == 0 && b.regions() == storeys + 2 && s.spaces().size() == storeys + 1 && attic == storeys);
    UT_CHECK(near(area_of(s, "roof"), c.slopes, c.tolerance) && near(area_of(s, "gable"), c.gables, c.tolerance));
    UT_CHECK(near(space_volume(s, attic), c.attic, c.tolerance));
    UT_CHECK(near(volume_of(s) - space_volume(s, attic), volume_of(b.block()), c.tolerance));
    if (failures() != before) {
      fprintf(stderr, "  in the building: %s\n", c.name);
    }
  }
}

/* The corners of every new face, from the eave's start. */
void test_points()
{
  const Building one{kRectangle, equal_storeys(1, 3)};
  const RoofBuilt gable({one, kGable, kSteep}), hip({one, kHip, kSteep}), shed({one, kShed, 0.75});
  UT_CHECK(is_text(outline_of(gable.made(), "roof", "a"), "0,0,3 10,0,3 10,3,7 0,3,7"));
  UT_CHECK(is_text(outline_of(gable.made(), "gable", "b"), "10,0,3 10,6,3 10,3,7"));
  UT_CHECK(is_text(outline_of(gable.made(), "roof", "c"), "10,6,3 0,6,3 0,3,7 10,3,7"));
  UT_CHECK(is_text(outline_of(gable.made(), "gable", "d"), "0,6,3 0,0,3 0,3,7"));
  UT_CHECK(is_text(outline_of(hip.made(), "roof", "a"), "0,0,3 10,0,3 7,3,7 3,3,7"));
  UT_CHECK(is_text(outline_of(hip.made(), "roof", "b"), "10,0,3 10,6,3 7,3,7"));
  UT_CHECK(is_text(outline_of(hip.made(), "roof", "c"), "10,6,3 0,6,3 3,3,7 7,3,7"));
  UT_CHECK(is_text(outline_of(hip.made(), "roof", "d"), "0,6,3 0,0,3 3,3,7"));
  UT_CHECK(is_text(outline_of(shed.made(), "roof", "a"), "0,0,3 10,0,3 10,6,7.5 0,6,7.5"));
  UT_CHECK(is_text(outline_of(shed.made(), "gable", "b"), "10,0,3 10,6,3 10,6,7.5"));
  UT_CHECK(is_text(outline_of(shed.made(), "gable", "c"), "10,6,3 0,6,3 0,6,7.5 10,6,7.5"));
  UT_CHECK(is_text(outline_of(shed.made(), "gable", "d"), "0,6,3 0,0,3 0,6,7.5"));
  const RoofBuilt pyramid({{rectangle(6, 6), equal_storeys(1, 3)}, kHip, kSteep});
  UT_CHECK(is_text(outline_of(pyramid.made(), "roof", "c"), "6,6,3 0,6,3 3,3,7"));
  /* the ridge along y: the eave of the shed roof is the side with the smaller x */
  const RoofBuilt across({{rectangle(6, 10), equal_storeys(1, 3)}, kShed, 0.75});
  UT_CHECK(is_text(outline_of(across.made(), "roof", "d"), "0,10,3 0,0,3 6,0,7.5 6,10,7.5"));
  /* the outline may begin anywhere */
  Outline other = kRectangle;
  std::rotate(other.begin(), other.begin() + 3, other.end());
  const RoofBuilt turned_list({{other, equal_storeys(1, 3)}, kHip, kSteep});
  UT_CHECK(is_text(outline_of(turned_list.made(), "roof", "a"), "0,0,3 10,0,3 7,3,7 3,3,7"));
}

/* Sizes in steps. Between the eaves is an odd number of them, so the ridge can't be in the middle, but every face is
 * still flat. */
RoofPlan in_steps(int width, int depth, Roof kind, double pitch = 1)
{
  return {{rectangle(width * kStep, depth * kStep), equal_storeys(1, 1)}, kind, pitch};
}
void test_steps()
{
  const RoofBuilt gable(in_steps(40961, 24577, kGable)), hip(in_steps(40961, 24577, kHip));
  UT_CHECK(
      is_text(outline_of(gable.made(), "roof", "a", true), "0,0,8192 40961,0,8192 40961,12288,20481 0,12288,20481"));
  UT_CHECK(is_text(outline_of(hip.made(), "roof", "c", true),
                   "40961,24577,8192 0,24577,8192 12288,12288,20481 28673,12288,20481"));
  UT_CHECK(gable.bent() == 0 && hip.bent() == 0);
  for (const Roof kind : {kGable, kHip, kShed}) {
    for (const double pitch : {0.1, 0.777, 3.3}) {
      const RoofBuilt b(in_steps(40961, 24577, kind, pitch)), across(in_steps(24577, 40960, kind, pitch));
      UT_CHECK(b.bent() == 0 && across.bent() == 0);
    }
  }
  /* 82 steps are the first length of at least 1 cm */
  UT_CHECK(RoofBuilt(in_steps(49152 + 82, 49152, kHip)).made().places()->size() == 10);
  UT_CHECK(RoofBuilt(in_steps(49152 + 81, 49152, kHip)).made().places()->size() == 9);
  UT_CHECK(RoofBuilt(in_steps(49151, 49152 + 85, kHip)).made().places()->size() == 10);
  UT_CHECK(RoofBuilt(in_steps(49151, 49152 + 60, kHip)).made().places()->size() == 9);
}

/* Which way the ridge runs if the sides are equal, or nearly so. */
void test_equal_sides()
{
  for (const Roof kind : {kGable, kShed}) {
    const char *const along_x = kind == kGable ? "bd" : "bcd", *const along_y = kind == kGable ? "ac" : "abc";
    for (const int more : {-2, -1, 0, 1, 50}) {
      UT_CHECK(is_text(corners_with(RoofBuilt(in_steps(8192 + more, 8192, kind)).made(), "gable"), along_x));
    }
    UT_CHECK(is_text(corners_with(RoofBuilt(in_steps(8189, 8192, kind)).made(), "gable"), along_y));
  }
  /* A square whose sides end in the middle between two steps, turned and brought back: noise decides how each side is
   * rounded, but not where the ridge is. */
  int unequal = 0;
  for (int i = 0; i < 100; i++) {
    const double size = (49152 + 0.5) * kStep;
    RoofPlan plan{{turned(rectangle(size, size, 3, -2), 0.0628 * i), equal_storeys(1, 3)}, kGable, 1};
    plan.fit = true;
    const RoofBuilt b(plan);
    UT_CHECK(is_text(corners_with(b.made(), "gable"), "bd") && b.bent() == 0);
    const shape::StepPoint far = (*b.made().places())[b.made().loops()->points(0)[2]];
    unequal += far.x != far.y;
  }
  UT_CHECK(unequal > 0);
}

/* ---- The columns ---- */

/* A roof on a shape whose faces have materials, and a column of the graph. */
void test_columns()
{
  DefMaker d(openings_table(), "d1");
  const std::string block = add_building(d, {kRectangle, {{7, 3}, {8, 3}}});
  const std::string changed = d.add("test.change", {{"shape", block}});
  const std::string faces = d.add("shape.faces", {{"shape", changed}});
  const std::string noted = set_column(d, faces, "note", get_column(d, faces, "class"));
  const std::string shape = d.add("shape.set_faces", {{"shape", changed}, {"faces", noted}});
  d.out("shape", add_roof(d, shape, kGable, kSteep));
  BuildingBench b;
  b.table = &openings_table();
  use_defs(b, {&d});
  b.change_with(4, [](shape::ShapeMaker &maker, const Shape &from) {
    for (int face = 0; face < maker.faces(); face++) {
      shape::FaceValues v = maker.values(face);
      v.material = (v.name + "-" + v.corner).c_str();
      v.thickness = v.name == string("roof") ? 0.25 : 0.5;
      maker.set_values(face, v);
    }
  });
  b.run_ok();
  const Shape &s = b.shape(0);
  std::string rows;
  for (int i = 5; i < s.faces().size(); i++) {
    rows += face_name(s, i) + ": " + std::string(s.material(i)) + (s.thickness(i) == 0.25 ? " thin" : "") + "\n";
  }
  UT_CHECK(is_text(rows, "floor 8: floor-\nwall a 8: wall-a\nwall b 8: wall-b\nwall c 8: wall-c\nwall d 8: wall-d\n"
                         "floor 8: roof- thin\nroof a 8: roof- thin\ngable b 8: wall-b\nroof c 8: roof- thin\n"
                         "gable d 8: wall-d\n"));
  UT_CHECK(is_text(cells_text(*s.faces().find("note")),
                   "string floor wall wall wall wall floor wall wall wall wall roof    "));
  const IdArray *spaces = s.spaces().ids().get();
  UT_CHECK(is_text(cells_text(*s.faces().find("front"), spaces), "ref 0 - - - - 1 - - - - 2 - - - -"));
  UT_CHECK(is_text(cells_text(*s.faces().find("back"), spaces), "ref - 0 0 0 0 0 1 1 1 1 1 2 2 2 2"));
  UT_CHECK(is_text(cells_text(*s.spaces().find("class")), "string storey storey attic"));
  UT_CHECK(is_text(cells_text(*s.spaces().find("number")), "int 7 8 8"));
  const IdArray &storey = *s.faces().find("storey")->refs();
  UT_CHECK(storey[11] == storey[5] && storey[12] == storey[5] && storey[10] == storey[5]);
  UT_CHECK((*s.spaces().find("storey")->refs())[2] == storey[5]);
  for (int i = 0; i < s.faces().size(); i++) {
    UT_CHECK(!s.face_cells(shape::FaceColumn::Fills)->boolean(i));
  }
  /* the draw keys follow from the corner alone */
  const auto key = [&](const char *what, const char *corner) {
    return ident::derive(ident::tag::ProcDraw, what, shape::corner_draw_key(corner));
  };
  const IdArray &keys = *s.faces().draw_keys();
  UT_CHECK(keys[11] == key("slope", "a") && keys[12] == key("gable", "b") && keys[13] == key("slope", "c"));
  UT_CHECK(keys[10] == ident::derive(ident::tag::ProcDraw, "roof"));
  UT_CHECK((*s.spaces().draw_keys())[2] == ident::derive(ident::tag::ProcDraw, "attic"));
}

/* ---- With openings ---- */

void test_openings()
{
  /* up to 2 cm below the eaves on all sides, before the roof and after it */
  const std::vector<CutStep> windows = {{{{{"wall a 0", 5, 0.02, 9.96, 2.96, ""},
                                           {"wall b 0", 3, 0.02, 3, 2.96, ""},
                                           {"wall d 0", 3, 0.02, 3, 2.96, "door"}}},
                                         0.25}};
  for (const Roof kind : {kGable, kHip, kShed}) {
    RoofPlan plan{{kRectangle, equal_storeys(1, 3)}, kind, 1};
    plan.before = windows;
    const RoofBuilt first(plan);
    std::swap(plan.before, plan.after);
    const RoofBuilt last(plan);
    UT_CHECK(first.bent() == 0 && last.bent() == 0 && first.regions() == 3 && last.regions() == 3);
    UT_CHECK(counts_text(first.made().faces(), "class") == counts_text(last.made().faces(), "class"));
    UT_CHECK(near(volume_of(first.made()), volume_of(last.made()), 1e-9));
  }

  /* the highest storey is open: its space is the outside, and the attic stays a room */
  RoofPlan open{{kRectangle, equal_storeys(2, 3)}, kHip, 1};
  open.before = {{{{{"wall a 1", 5, 0.02, 9, 2.96, "", true}}}, 0.25}};
  RoofPlan after = open;
  std::swap(after.before, after.after);
  for (const RoofPlan &plan : {open, after}) {
    const RoofBuilt b(plan);
    const Shape &s = b.made();
    const int attic = find_space(s, "attic");
    UT_CHECK(b.regions() == 3 && s.spaces().size() == 2 && attic == 1 && b.bent() == 0);
    UT_CHECK(near(space_volume(s, attic), 3 * 6 / 6.0 * (2 * 10 + 4), 1e-9));
    int floors = 0;
    for (int face = 0; face < s.faces().size(); face++) {
      floors += s.side(face, 0) == (*s.spaces().ids())[attic] && s.side(face, 1) == PersistentId();
    }
    UT_CHECK(floors == 1);
  }

  /* The high side of a shed roof is a rectangle, 4.5 m high. 0.6 m behind it, the slope is 4.05 m above the floor. */
  RoofPlan shed{{kRectangle, equal_storeys(1, 3)}, kShed, 0.75};
  shed.after = {{{{{"gable c 0", 5, 1, 1, 3, ""}, {"gable c 0", 8, 0.02, 1, 1, "door"}}}, 0.6}};
  const RoofBuilt lit(shed);
  UT_CHECK(is_text(counts_text(lit.made().faces(), "class"), "1 door 2 floor 3 gable 1 pane 8 reveal 1 roof 4 wall"));
  UT_CHECK(near(volume_of(lit.made()), 180 + 135 - 4 * 0.6, 1e-3) && lit.bent() == 0);
  shed.after[0].depth = 1;
  UT_CHECK(RoofBench(shed).fails(ErrorCode::OpFailed, "of the face \"gable\" at the corner \"c\" of storey 0 (row 8) "
                                                      "has a pane or reveals that meet the face \"roof\" at the corner "
                                                      "\"a\" of storey 0 (row 6)"));
  /* an open one joins the attic to the outside */
  shed.after[0].depth = 0.25;
  shed.after[0].table.rows[0].open = true;
  const RoofBuilt loft(shed);
  UT_CHECK(find_space(loft.made(), "attic") < 0 && loft.regions() == 2 && near(volume_of(loft.made()), 180, 1e-9));
  /* the other upright ends aren't rectangles */
  shed.after = {{{{{"gable b 0", 5, 1, 0.5, 0.5, ""}}}, 0.25}};
  UT_CHECK(RoofBench(shed).fails(ErrorCode::OpFailed, "is in the face \"gable\" at the corner \"b\" of storey 0 (row "
                                                      "7), which isn't an upright rectangle"));
}

/* Windows from layout.grid, on all faces with the class wall: the same ones before the roof and after it. */
struct Facade : BuildingBench {
  Facade(const Building &building, Roof kind, double pitch, bool roof_first)
  {
    DefMaker d(*table, "d1");
    std::string shape = add_building(d, building);
    shape = roof_first ? add_roof(d, shape, kind, pitch) : shape;
    shape = d.add("face.openings",
                  {{"shape", shape}, {"openings", add_grid(d, shape, Ground::Door)}, {"depth", number(0.15)}});
    shape = roof_first ? shape : add_roof(d, shape, kind, pitch);
    const std::string body = add_finish(d, shape, true);
    d.out("shape", shape);
    d.out("body", body);
    d.out("int", other_output(body, "bent"));
    use_defs(*this, {&d});
    run_ok();
  }
};
void test_grid()
{
  for (const auto &[kind, faces] : {std::pair(kGable, "1 door 4 floor 2 gable 29 pane 120 reveal 2 roof 12 wall"),
                                    std::pair(kHip, "1 door 4 floor 29 pane 120 reveal 4 roof 12 wall"),
                                    std::pair(kShed, "1 door 4 floor 3 gable 29 pane 120 reveal 1 roof 12 wall")})
  {
    const Building house{kRectangle, equal_storeys(3, 3)};
    const Facade first(house, kind, 0.8, true), last(house, kind, 0.8, false);
    std::set<PersistentId> keys[2];
    for (const Facade *b : {&first, &last}) {
      UT_CHECK(is_text(counts_text(b->shape(0).faces(), "class"), faces));
      UT_CHECK(b->whole_number(2) == 0 && b->body(1).k.regions.live_count() == 5);
      const Vector<PersistentId, 1> &all = b->shape(0).faces().draw_keys()->all();
      keys[b == &last].insert(all.begin(), all.end());
    }
    UT_CHECK(keys[0] == keys[1] && int(keys[0].size()) == first.shape(0).faces().size());
  }
}

/* ---- Which ids and draw keys stay ---- */

void test_ids()
{
  RoofPlan plan{{kRectangle, equal_storeys(3, 3)}, kGable, 0.5};
  const RoofPlan before = plan;
  const RoofBuilt a(before);
  constexpr const char *kAll = "20 faces, 18 points";
  UT_CHECK(is_text(kept_text(a.block(), a.made()), "16 faces, 16 points"));
  UT_CHECK((*a.made().spaces().ids())[0] == (*a.block().spaces().ids())[0]);
  const auto expect = [&](const char *want) {
    const RoofBuilt b(plan);
    plan = before;
    const auto attic = [](const Shape &s) { return (*s.spaces().ids())[find_space(s, "attic")]; };
    return is_text(kept_text(a.made(), b.made()), want) && attic(a.made()) == attic(b.made());
  };
  plan.pitch = 1.25;
  UT_CHECK(expect(kAll));
  plan.building.storeys.push_back({3, 3});
  UT_CHECK(expect(kAll));
  plan.building.storeys.insert(plan.building.storeys.begin(), {-1, 2.5});
  UT_CHECK(expect(kAll));
  plan.building.outline = rectangle(12, 7);
  UT_CHECK(expect(kAll));
  std::rotate(plan.building.outline.begin(), plan.building.outline.begin() + 1, plan.building.outline.end());
  UT_CHECK(expect(kAll));
  /* another kind keeps the faces that are the same ones: the hip roof has no gables, and the shed roof one slope */
  plan.kind = kHip;
  UT_CHECK(expect("18 faces, 18 points"));
  plan.kind = kShed;
  UT_CHECK(expect("19 faces, 16 points"));
  /* the ridge in the other direction: slopes and gables change places */
  plan.building.outline = rectangle(10, 12);
  UT_CHECK(expect("16 faces, 16 points"));

  std::set<PersistentId> all;
  size_t count = 0;
  for (const IdArray *ids : {a.made().point_ids().get(), a.made().faces().ids().get(), a.made().spaces().ids().get()}) {
    all.insert(ids->all().begin(), ids->all().end());
    count += size_t(ids->size());
  }
  UT_CHECK(all.size() == count);
}

/* The same group in the root and in another group. */
void test_depths()
{
  DefMaker d1(build_table(), "d1"), d2(build_table(), "d2"), root(build_table(), "d3");
  d1.out("shape", add_roof(d1, add_building(d1, {kRectangle, equal_storeys(2, 3)}), kHip, 0.6));
  d2.out("shape", d2.group("d1", 1)[0]);
  root.out("shape", root.group("d1", 1)[0]);
  root.out("shape", root.group("d2", 1)[0]);
  BuildingBench b;
  use_defs(b, {&d1, &d2, &root});
  b.run_ok();
  const Shape &x = b.shape(0), &y = b.shape(1);
  UT_CHECK(x.places()->hash() == y.places()->hash() && x.loops()->hash() == y.loops()->hash());
  UT_CHECK(x.faces().draw_keys()->hash() == y.faces().draw_keys()->hash());
  UT_CHECK(x.spaces().draw_keys()->hash() == y.spaces().draw_keys()->hash());
  UT_CHECK(is_text(kept_text(x, y), "0 faces, 0 points"));
}

/* ---- What it refuses, and other classes ---- */

/* Gives the faces with the class @p from another one. */
std::string add_rename(DefMaker &d, const std::string &shape, const char *from, const char *to)
{
  const std::string rows = add_filter(d, d.add("shape.faces", {{"shape", shape}}), "class", from);
  const std::string text = d.add("column.text", {{"rows", rows}, {"text", text_value(to)}});
  return d.add("shape.set_faces", {{"shape", shape}, {"faces", set_column(d, rows, "class", text)}});
}

void test_classes()
{
  const Building two{kRectangle, equal_storeys(2, 3)};
  /* what the graph makes of the building before the roof, or null, and after it */
  using Step = std::function<std::string(DefMaker &, const std::string &)>;
  const auto bench = [&](const Step &before, const Step &after = nullptr) {
    DefMaker d(build_table(), "d1");
    std::string shape = add_building(d, two);
    shape = before ? before(d, shape) : shape;
    shape = add_roof(d, shape, kShed, 0.5);
    shape = after ? after(d, shape) : shape;
    d.out("shape", shape);
    d.out("body", add_finish(d, shape, true));
    return BuildingBench(d);
  };
  const auto refuses = [](BuildingBench b, const char *part) { return b.fails(ErrorCode::OpFailed, part); };
  const auto rename = [](const char *from, const char *to) {
    return [=](DefMaker &d, const std::string &shape) { return add_rename(d, shape, from, to); };
  };
  const auto again = [](DefMaker &d, const std::string &shape) { return add_roof(d, shape, kGable, 1); };

  UT_CHECK(refuses(bench(rename("roof", "tiles")),
                   "roof.pitched: no face has the class \"roof\"; if the roof has got another class, change it after "
                   "this op, or give the class back with shape.set_faces"));
  UT_CHECK(refuses(bench(rename("floor", "roof")),
                   "roof.pitched: there are two roofs, the face \"roof\" of storey 0 (row 0) and the face \"roof\" of "
                   "storey 1 (row 10); give one of them another class with shape.set_faces"));
  /* the walls and the floors may have any class */
  BuildingBench other = bench([&](DefMaker &d, const std::string &shape) {
    return add_rename(d, add_rename(d, shape, "wall", "brick"), "floor", "plate");
  });
  other.run_ok();
  UT_CHECK(is_text(counts_text(other.shape(0).faces(), "class"), "8 brick 1 floor 3 gable 2 plate 1 roof"));

  /* a second roof, also if the first one has other classes now */
  constexpr const char *kSecond = "roof.pitched: the shape has a pitched roof already, with the face \"";
  UT_CHECK(refuses(bench(nullptr, again), kSecond));
  UT_CHECK(
      refuses(bench(nullptr, again), "\"roof\" at the corner \"a\" of storey 1 (row 11); leave out one of the two"));
  const auto renamed = [&](const char *floor) {
    return bench(nullptr, [&, floor](DefMaker &d, const std::string &shape) {
      return again(d, add_rename(d, add_rename(d, shape, "roof", "tiles"), "floor", floor));
    });
  };
  UT_CHECK(refuses(renamed("floor"), kSecond) && refuses(renamed("roof"), kSecond));

  /* shapes that a test changes by hand: its node has the number 4 */
  const auto changed = [&](const std::function<void(shape::ShapeMaker &)> &change, const char *part) {
    BuildingBench b =
        bench([](DefMaker &d, const std::string &shape) { return d.add("test.change", {{"shape", shape}}); });
    b.change_with(4, [&](shape::ShapeMaker &maker, const Shape &) { change(maker); });
    return b.fails(ErrorCode::OpFailed, part);
  };
  const auto name = [](shape::ShapeMaker &maker, int face, const char *to) {
    shape::FaceValues v = maker.values(face);
    v.name = to;
    maker.set_values(face, v);
  };
  UT_CHECK(changed(
      [&](shape::ShapeMaker &maker) {
        name(maker, 10, "top");
        name(maker, 6, "roof");
      },
      "roof.pitched: the face \"roof\" at the corner \"a\" of storey 1 (row 6) isn't level; give it another "
      "class with shape.set_faces"));
  UT_CHECK(changed(
      [&](shape::ShapeMaker &maker) {
        name(maker, 10, "top");
        name(maker, 5, "roof");
      },
      "roof.pitched: the face \"wall\" at the corner \"a\" of storey 1 (row 6) reaches above the face "
      "\"roof\" of storey 1 (row 5); a pitched roof needs extrude without a parapet, and the class "
      "\"roof\" on the highest face"));
  UT_CHECK(changed(
      [&](shape::ShapeMaker &maker) {
        maker.set_loops(8, one_loop(maker, {at(10, 6, 3), at(0, 6, 3), at(0, 6, 5), at(10, 6, 5)}));
      },
      "roof.pitched: the face \"roof\" of storey 1 (row 10) has an edge without a wall below it"));

  DefMaker d(build_table(), "d1");
  d.out("shape", add_roof(d, d.add("shape.empty", {}), kGable, 1));
  UT_CHECK(BuildingBench(d).fails(ErrorCode::OpFailed, "roof.pitched: no face has the class \"roof\""));
}

void test_refusals()
{
  const Building one{kRectangle, equal_storeys(1, 3)};
  const auto refuses = [](const RoofPlan &plan, const char *part) {
    return RoofBench(plan).fails(ErrorCode::OpFailed, part);
  };
  /* outlines */
  constexpr const char *kStay = "but a pitched roof needs a rectangle; leave this op out, and the roof stays flat";
  const auto outline = [&](const Outline &corners, const std::string &part) {
    return refuses({{corners, equal_storeys(1, 3)}, kHip, 1}, part.c_str());
  };
  UT_CHECK(outline(kEll, std::string("roof.pitched: the face \"roof\" of storey 0 (row 7) has 6 corners, ") + kStay));
  UT_CHECK(outline(kCourtyard, std::string("the face \"roof\" of storey 0 (row 9) has a courtyard, ") + kStay));
  /* a corner in the middle of a side */
  Outline five = kRectangle;
  five.insert(five.begin() + 1, {"ab", 5, 0});
  UT_CHECK(outline(five, std::string("(row 6) has 5 corners, ") + kStay));
  UT_CHECK(outline({{"a", 0, 0}, {"b", 10, 0}, {"c", 5, 5}}, std::string("(row 4) has 3 corners, ") + kStay));
  constexpr const char *kSlanted = "roof.pitched: the face \"roof\" of storey 0 (row 5) isn't a rectangle along the "
                                   "axes, as a pitched roof needs it; frame.fit before extrude turns a rectangle, and "
                                   "without this op the roof stays flat";
  UT_CHECK(outline(turned(kRectangle, 0.3), kSlanted));
  UT_CHECK(outline({{"a", 0, 0}, {"b", 10, 0}, {"c", 10, 6}, {"d", 0, 6.001}}, kSlanted));
  UT_CHECK(outline({{"a", 0, 0}, {"b", 10, 0}, {"c", 8, 6}, {"d", 0, 6}}, kSlanted));
  UT_CHECK(outline({{"a", 0, 0}, {"b", 10, 0}, {"c", 12, 6}, {"d", 2, 6}}, kSlanted));
  /* a parapet */
  UT_CHECK(refuses({{kRectangle, equal_storeys(1, 3), 0, 0.5}, kGable, 1},
                   "roof.pitched: the face \"parapet\" at the corner \"a\" of storey 0 (row 6) reaches above the face "
                   "\"roof\" of storey 0 (row 5); a pitched roof needs extrude without a parapet"));
  /* the pitch */
  UT_CHECK(refuses({one, kGable, 0},
                   "roof.pitched: the pitch 0 isn't above 0; it is the rise over the run, and without "
                   "this op the roof stays flat"));
  UT_CHECK(refuses({one, kShed, -0.5}, "the pitch -0.5 isn't above 0"));
  UT_CHECK(
      refuses({one, kGable, 0.003},
              "roof.pitched: the pitch 0.003 puts the ridge less than 0.01 m above the eaves; give a steeper one"));
  UT_CHECK(refuses({one, kHip, 1e-300}, "less than 0.01 m above the eaves"));
  UT_CHECK(refuses({one, kGable, 3000},
                   "roof.pitched: the pitch 3000 puts the ridge more than 8192 m above 0; give a flatter one"));
  UT_CHECK(refuses({one, kShed, 1e308}, "more than 8192 m above 0"));
  UT_CHECK(refuses({{kRectangle, {{0, 3}}, 8185.001}, kGable, kSteep}, "more than 8192 m above 0"));
  /* a shed roof rises over the whole width */
  RoofBuilt({one, kShed, 0.003});

  /* extrude and face.openings make 67 rows, and the roof 9 more */
  RoofPlan windows{one, kGable, 1};
  windows.before = {{{{{"wall a 0", 2, 1, 1, 1, ""},
                       {"wall a 0", 4, 1, 1, 1, ""},
                       {"wall a 0", 6, 1, 1, 1, ""},
                       {"wall a 0", 8, 1, 1, 1, ""}}},
                     0.25}};
  RoofBench many(windows);
  many.options.limits.max_ids = 75;
  UT_CHECK(many.fails(ErrorCode::OpFailed, "roof.pitched: more than 75 rows"));
}

/* ---- A placed building ---- */

/* A rectangle somewhere in the world becomes a house with a gable roof at the origin, and its placement puts it back.
 */
void test_placed()
{
  const double angle = 2.1, east = -51250.678, north = 88765.432, c = std::cos(angle), s = std::sin(angle);
  const auto world = [&](double x, double y) { return std::pair(c * x - s * y + east, s * x + c * y + north); };
  Outline outline = kRectangle;
  for (OutlineCorner &p : outline) {
    std::tie(p.x, p.y) = world(p.x, p.y);
  }
  DefMaker d(build_table(), "d1");
  const std::string fitted =
      d.add("frame.fit", {{"profile", d.add("profile.make", {{"corners", outline_list(outline)}})}});
  const std::string storeys = d.add("storey.rows", {{"items", storey_list(equal_storeys(1, 3))}});
  const std::string shape = add_roof(d, d.add("extrude", {{"profile", fitted}, {"storeys", storeys}}), kGable, kSteep);
  const std::string part = d.add("proto.make.body", {{"content", add_finish(d, shape, true)}});
  d.out("coll", d.add("place.set", {{"prototype", part}, {"frame", other_output(fitted, "frame")}}));
  BuildingBench b(d);
  b.run_ok();
  const Placements items = placements_of(b.coll(0));
  const Prototype &made = as_prototype(*b.coll(0).find("prototype")->prototypes()[0]);
  const Body &house = static_cast<const Body &>(*made.content().object());
  UT_CHECK(items.size() == 1 && house.k.verts.live_count() == 10);
  int found = 0;
  house.k.verts.for_each_live([&](uint32_t v) {
    const auto p = house.k.pos(topo::VertRef(v));
    const double local[3] = {double(p[0].raw) * kStep, double(p[1].raw) * kStep, double(p[2].raw) * kStep};
    double placed[3];
    items.matrix(0).point(local, placed);
    for (const double x : {0.0, 10.0}) {
      const auto [e, n] = world(x, 3);
      const double want[3] = {e, n, 7};
      found += is_near(placed, want, kStep);
    }
  });
  UT_CHECK(found == 2);
}

/* ---- The saved form, renaming, sizes ---- */

void test_saved()
{
  RoofPlan plan{{kRectangle, equal_storeys(2, 3)}, kHip, 0.7};
  plan.before = {{{{{"wall a 0", 2, 1, 1, 1, "door", false, "oak"}, {"wall b 1", 2, 1, 1, 1, "", true}}}, 0.25}};
  const RoofBuilt b(plan);
  const SavedForm form(shape::kShapeType);
  form.check(b.made(), 29);
  form.check_rename(b.made());
  SavedForm(shape::kBodyType).check_rename(b.body(1));
  UT_CHECK(good_size("a shape with a roof", measure(const_cast<RoofBuilt &>(b))));
}

/* ---- Every compiler ---- */

constexpr const char *kHash = "0a8f7996f11e3c6c597b724c1c0fec7c";

/* A slanted rectangle without a sine, with a roof of each kind. */
std::string all_hashes()
{
  Outline outline = rectangle(11.3, 7.1);
  for (OutlineCorner &c : outline) {
    const double x = c.x, y = c.y;
    c.x = 0.6 * x - 0.8 * y + 0.7;
    c.y = 0.8 * x + 0.6 * y - 1.3;
  }
  Hasher128 h(ident::tag::TestOnly);
  for (const Roof kind : {kGable, kHip, kShed}) {
    RoofPlan plan{{outline, {{0, 3.3}, {1, 2.9}}, 0.1}, kind, 0.7};
    plan.fit = true;
    plan.before = {{{{{"wall a 0", 2, 1, 1.1, 1.3, ""}, {"wall c 1", 7.7, 0.02, 0.95, 2.05, "door"}}}, 0.15}};
    const RoofBuilt b(plan);
    h.h128(b.r.outputs[0].hash());
    h.h128(b.r.outputs[1].hash());
  }
  string text;
  append_hash(text, h.finish());
  return text.c_str();
}

/* ---- Pictures and times ---- */

bool dump(const char *folder)
{
  const struct {
    const char *file;
    Building building;
    Roof kind;
    double pitch;
  } files[] = {{"gable.json", {kRectangle, equal_storeys(2, 3)}, kGable, 0.9},
               {"hip.json", {rectangle(12, 8), equal_storeys(3, 3)}, kHip, 0.7},
               {"shed.json", {kRectangle, equal_storeys(2, 3)}, kShed, 0.3},
               {"pyramid.json", {rectangle(8, 8), equal_storeys(2, 3)}, kHip, 0.8}};
  bool good = true;
  for (const auto &f : files) {
    const Facade b(f.building, f.kind, f.pitch, false);
    good = dump_shape(b.shape(0), (std::string(folder) + "/" + f.file).c_str()) && good;
  }
  return good;
}

void print_times()
{
  for (const int storeys : {3, 30}) {
    for (const auto &[kind, name] : {std::pair(kGable, "gable"), std::pair(kHip, "hip"), std::pair(kShed, "shed")}) {
      OpTimer roof("roof.pitched", build_table());
      DefMaker d(roof.table(), "d1");
      const std::string facade = add_facade(d, {kRectangle, equal_storeys(storeys, 3)}, Ground::Windows);
      const std::string made = d.add("timed", {{"shape", facade}, {"kind", roof_kind(kind)}, {"pitch", number(0.75)}});
      d.out("shape", made);
      roof.print(d, made, (std::string(name) + ", " + std::to_string(storeys)).c_str());
    }
  }
}

} // namespace

int main(int argc, char **argv)
{
  if (argc == 3 && !strcmp(argv[1], "--dump")) {
    UT_CHECK(dump(argv[2]));
    return ut_test_end();
  }
  if (argc == 2 && !strcmp(argv[1], "--times")) {
    print_times();
    return ut_test_end();
  }
  if (argc == 2 && !strcmp(argv[1], "--hashes")) {
    printf("%s\n", all_hashes().c_str());
    return ut_test_end();
  }
  test_kinds();
  test_points();
  test_steps();
  test_equal_sides();
  test_columns();
  test_openings();
  test_grid();
  test_ids();
  test_depths();
  test_classes();
  test_refusals();
  test_placed();
  test_saved();
  UT_CHECK(is_text(all_hashes(), kHash));
  return ut_test_end();
}
