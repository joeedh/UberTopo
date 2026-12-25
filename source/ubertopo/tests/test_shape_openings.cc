/* shape/: face.openings, against numbers worked out by hand (docs/plans/2026-12-24-simple-building/ops.md). Random
 * buildings are in test_shape_openings_random.cc.
 *
 *   test_shape_openings             all tests
 *   test_shape_openings --dump DIR  writes four buildings as JSON into the folder DIR (support/shape_dump.h)
 *   test_shape_openings --times     what the op and body.finish take
 *   test_shape_openings --hashes    the hashes of kHashes */

#include "support/proc_op_times.h"
#include "support/proc_sizes.h"
#include "support/shape_dump.h"
#include "support/shape_openings.h"
#include "support/shape_saved.h"

#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;
using shape::StepPoint;

namespace {

/* ---- One opening ---- */

/* A door in the wall at the corner a, which looks to -y: 1 m wide, 1.5 m high, and its pane is 0.25 m behind. */
void test_one()
{
  const Built plain({kRectangle, equal_storeys(1, 3)});
  const CutBuilt b({{kRectangle, equal_storeys(1, 3)}, {{{{{"wall a 0", 2, 1, 1, 1.5, "door", false, "oak"}}}, 0.25}}});
  const Shape &s = b.made();
  UT_CHECK(is_text(counts_text(s.faces(), "class"), "1 door 1 floor 4 reveal 1 roof 4 wall"));
  UT_CHECK(s.places()->size() == 16 && s.spaces().size() == 1 && b.regions() == 2 && b.bent() == 0);
  const int wall = find_face(s, "wall a 0"), door = 6;
  UT_CHECK(is_text(points_text(s, wall, 0), "0,0,0 10,0,0 10,0,3 0,0,3") && s.loops()->loops_of(wall) == 2);
  UT_CHECK(is_text(points_text(s, wall, 1), "1.5,0,1 1.5,0,2.5 2.5,0,2.5 2.5,0,1"));
  UT_CHECK(is_text(points_text(s, door, 0), "1.5,0.25,1 2.5,0.25,1 2.5,0.25,2.5 1.5,0.25,2.5"));
  UT_CHECK(is_text(points_text(s, door + 1, 0), "1.5,0,1 2.5,0,1 2.5,0.25,1 1.5,0.25,1"));
  UT_CHECK(is_text(points_text(s, door + 2, 0), "2.5,0,1 2.5,0,2.5 2.5,0.25,2.5 2.5,0.25,1"));
  UT_CHECK(is_text(points_text(s, door + 3, 0), "2.5,0,2.5 1.5,0,2.5 1.5,0.25,2.5 2.5,0.25,2.5"));
  UT_CHECK(is_text(points_text(s, door + 4, 0), "1.5,0,2.5 1.5,0,1 1.5,0.25,1 1.5,0.25,2.5"));
  UT_CHECK(near(volume_of(s), 180 - 1.5 * 0.25, 1e-9) && near(area_of(s, "wall"), 32 * 3 - 1.5, 1e-9));
  UT_CHECK(near(area_of(s, "door"), 1.5, 1e-9) && near(area_of(s, "reveal"), 5 * 0.25, 1e-9));

  /* the columns: those of the wall, but for the class, the material and what fills a hole */
  UT_CHECK(is_text(names_text(s.faces()), "back class corner fills front material number storey thickness"));
  UT_CHECK(is_text(cells_text(*s.faces().find("class")),
                   "string floor wall wall wall wall roof door reveal reveal reveal reveal"));
  UT_CHECK(is_text(cells_text(*s.faces().find("fills")),
                   "bool false false false false false false true false false false false"));
  for (int face = door; face < 11; face++) {
    UT_CHECK(s.material(face) == (face == door ? "oak" : "") && s.corner(face) == "a" && s.number(face) == 0);
    UT_CHECK(s.side(face, 0) == PersistentId() && s.side(face, 1) == (*s.spaces().ids())[0]);
    UT_CHECK((*s.faces().find("storey")->refs())[face] == (*s.faces().find("storey")->refs())[wall]);
  }

  /* what is new has draw keys from the opening's */
  const Hash128 wall_key = (*s.faces().draw_keys())[wall];
  const Hash128 opening = ident::derive(ident::tag::ProcDraw, "opening", wall_key, 0);
  UT_CHECK((*s.faces().draw_keys())[door] == ident::derive(ident::tag::ProcDraw, "pane", opening));
  const char *const sides[] = {"bottom", "right", "top", "left"};
  for (int i = 0; i < 4; i++) {
    const Hash128 want = ident::derive(ident::tag::ProcDraw, "reveal", opening, sides[i]);
    UT_CHECK((*s.faces().draw_keys())[door + 1 + i] == want);
  }
  for (int i = 0; i < 6; i++) {
    UT_CHECK((*s.faces().draw_keys())[i] == (*plain.made().faces().draw_keys())[i]);
  }
}

/* The wall that starts at b goes 8 m to the left and 6 m up, so its outside is at (0.6, 0.8). */
void test_slanted()
{
  const Outline outline = {{"a", 0, 0}, {"b", 10, 0}, {"c", 2, 6}, {"d", 0, 6}};
  const CutBuilt b({{outline, equal_storeys(1, 3)}, {{{{{"wall b 0", 5, 1, 2, 1, ""}}}, 0.5}}});
  const Shape &s = b.made();
  /* 4 and 6 m along the wall are (6.8, 2.4) and (5.2, 3.6), and the pane is (-0.3, -0.4) further in */
  const auto text = [](const char *between, std::initializer_list<StepPoint> points) {
    std::string out;
    for (const StepPoint &p : points) {
      out += (out.empty() ? "" : between) + std::to_string(p.x) + "," + std::to_string(p.y) + "," + std::to_string(p.z);
    }
    return out;
  };
  const int wall = find_face(s, "wall b 0"), pane = find_face(s, "pane b 0");
  UT_CHECK(is_text(points_text(s, wall, 1, true),
                   text(" ", {at(6.8, 2.4, 1), at(6.8, 2.4, 2), at(5.2, 3.6, 2), at(5.2, 3.6, 1)}).c_str()));
  UT_CHECK(is_text(points_text(s, pane, 0, true),
                   text(" ", {at(6.5, 2, 1), at(4.9, 3.2, 1), at(4.9, 3.2, 2), at(6.5, 2, 2)}).c_str()));
  UT_CHECK(b.bent() == 1 && near(volume_of(s), 3 * 36 - 2 * 0.5, 0.01));
}

/* ---- Many buildings ---- */

struct Case {
  const char *name;
  CutPlan plan;
  const char *faces;
  int regions;
  double volume, tolerance = 1e-9;
};

/* All of them pass the full check. */
void test_buildings()
{
  const Building one{kRectangle, equal_storeys(1, 3)};
  const Outline sharp = {{"a", 0, 0}, {"b", 10, 0}, {"c", 10, 2}};
  const Outline blunt = {{"a", 0, 0}, {"b", 10, 0}, {"c", 14, 4}, {"d", 0, 4}};
  const std::vector<Case> cases = {
      {"without openings", {one, {{{}, 0.25}}}, "1 floor 1 roof 4 wall", 2, 180},
      {"in the plane of the wall", {one, {{{{{"wall a 0", 2, 1, 1, 1.5, ""}}}, 0}}}, "1 floor 1 pane 1 roof 4 wall", 2,
       180},
      {"on all sides",
       {one,
        {{{{{"wall a 0", 2, 1, 1, 1, ""}, {"wall b 0", 2, 1, 1, 1, ""}, {"wall c 0", 2, 1, 1, 1, ""},
            {"wall d 0", 2, 1, 1, 1, ""}}},
          0.5}}},
       "1 floor 4 pane 16 reveal 1 roof 4 wall", 2, 178},
      {"the largest and the smallest",
       {one, {{{{{"wall a 0", 5, 0.02, 9.96, 2.96, ""}, {"wall c 0", 5, 1, 0.01, 0.01, ""}}}, 0.0625}}},
       "1 floor 2 pane 8 reveal 1 roof 4 wall", 2, 180 - 9.96 * 2.96 / 16, 1e-3},
      {"2 cm apart, beside and above each other",
       {one,
        {{{{{"wall a 0", 2, 1, 1, 0.5, ""}, {"wall a 0", 3.02, 1, 1, 0.5, ""}, {"wall a 0", 2, 1.52, 1, 0.5, ""}}},
          0.25}}},
       "1 floor 3 pane 12 reveal 1 roof 4 wall", 2, 180 - 1.5 * 0.25, 1e-3},
      {"in the parapet",
       {{kRectangle, equal_storeys(1, 3), 0, 1}, {{{{{"parapet a 0", 5, 0.25, 1, 0.5, ""}}}, 0.25}}},
       "1 floor 1 pane 4 parapet 4 reveal 1 roof 4 wall", 2, 180},
      {"in a courtyard, inside and outside",
       {{kCourtyard, equal_storeys(1, 3)},
        {{{{{"wall a 0", 8, 1, 1, 1, ""}, {"wall p 0", 2, 1, 1, 1, ""}, {"wall s 0", 3, 1, 1, 1, ""}}}, 0.5}}},
       "1 floor 3 pane 12 reveal 1 roof 8 wall", 2, 168 * 3 - 1.5},
      /* the arm of the L is 3 m wide, and between the two panes are 2 mm */
      {"face to face in a narrow part",
       {{kEll, equal_storeys(1, 3)}, {{{{{"wall a 0", 7, 1, 1, 1, ""}, {"wall c 0", 3, 1, 1, 1, ""}}}, 1.499}}},
       "1 floor 2 pane 8 reveal 1 roof 6 wall", 2, 150 - 2 * 1.499, 1e-3},
      {"almost through the building", {one, {{{{{"wall a 0", 5, 1, 1, 1, ""}}}, 5.99}}},
       "1 floor 1 pane 4 reveal 1 roof 4 wall", 2, 180 - 5.99, 1e-3},
      /* the other side is 0.2 m away for each metre along the wall */
      {"in a sharp corner", {{sharp, equal_storeys(1, 3)}, {{{{{"wall a 0", 2, 1, 2, 1, ""}}}, 0.19}}},
       "1 floor 1 pane 4 reveal 1 roof 3 wall", 2, 30 - 0.38, 1e-3},
      {"in a blunt corner",
       {{blunt, equal_storeys(1, 3)}, {{{{{"wall a 0", 9, 1, 1, 1, ""}, {"wall b 0", 0.75, 1, 1, 1, ""}}}, 0.5}}},
       "1 floor 2 pane 8 reveal 1 roof 4 wall", 2, 144 - 1, 1e-3},
      /* at the corner that points inwards the reveals go away from each other */
      {"at the inner corner of the L",
       {{kEll, equal_storeys(1, 3)}, {{{{{"wall c 0", 5.48, 1, 1, 1, ""}, {"wall d 0", 0.52, 1, 1, 1, ""}}}, 1}}},
       "1 floor 2 pane 8 reveal 1 roof 6 wall", 2, 150 - 2, 1e-3},
      {"above each other in two storeys",
       {{kRectangle, {{0, 3.1}, {1, 3.1}}},
        {{{{{"wall a 0", 5, 0.02, 1, 3.06, ""}, {"wall a 1", 5, 0.02, 1, 3.06, ""}}}, 0.25}}},
       "2 floor 2 pane 8 reveal 1 roof 8 wall", 3, 60 * 6.2 - 2 * 3.06 * 0.25, 0.02},
      {"two calls on one wall, with other depths",
       {one, {{{{{"wall a 0", 2, 1, 1, 1, ""}}}, 0.25}, {{{{"wall a 0", 4, 1, 1, 1, "door"}}}, 1}}},
       "1 door 1 floor 1 pane 8 reveal 1 roof 4 wall", 2, 180 - 1.25},
      /* the lower reveal of the first call is beside the second opening, but not along x or y */
      {"beside the reveals of a first call in a blunt corner",
       {{blunt, equal_storeys(1, 3)},
        {{{{{"wall b 0", 1.25, 1, 0.5, 1, ""}}}, 1.2}, {{{{"wall a 0", 9.45, 0.5, 1, 1, ""}}}, 0.9}}},
       "1 floor 2 pane 8 reveal 1 roof 4 wall", 2, 144 - 0.6 - 0.9, 1e-3},
      {"a pane in a pane",
       {one, {{{{{"wall a 0", 2, 1, 2, 1, ""}}}, 0.25}, {{{{"pane a 0", 1, 0.25, 0.5, 0.5, "hatch"}}}, 0.5}}},
       "1 floor 1 hatch 1 pane 8 reveal 1 roof 4 wall", 2, 180 - 0.5 - 0.125},
      {"without a pane", {one, {{{{{"wall a 0", 2, 1, 1, 1, "door", true}}}, 0.25}}}, "1 floor 4 reveal 1 roof 4 wall",
       1, 0},
      {"a hole only", {one, {{{{{"wall a 0", 2, 1, 1, 1, "", true}}}, 0}}}, "1 floor 1 roof 4 wall", 1, 0},
      {"with and without a pane, below another storey",
       {{kRectangle, equal_storeys(2, 3)},
        {{{{{"wall a 0", 2, 1, 1, 1, "", true}, {"wall a 0", 4, 1, 1, 1, ""}, {"wall a 1", 2, 1, 1, 1, ""}}}, 0.5}}},
       "2 floor 2 pane 12 reveal 1 roof 8 wall", 2, 180 - 0.5},
      /* the second call has the outside on both sides of the wall */
      {"windows in a storey that is open already",
       {one, {{{{{"wall a 0", 2, 1, 1, 1, "", true}}}, 0.25}, {{{{"wall b 0", 2, 1, 1, 1, ""}}}, 0.5}}},
       "1 floor 1 pane 8 reveal 1 roof 4 wall", 1, 0},
  };
  for (const Case &c : cases) {
    const int before = failures();
    const CutBuilt b(c.plan);
    UT_CHECK(is_text(counts_text(b.made().faces(), "class"), c.faces));
    UT_CHECK(b.regions() == c.regions && b.made().spaces().size() == c.regions - 1);
    UT_CHECK(near(volume_of(b.made()), c.volume, c.tolerance));
    if (failures() != before) {
      fprintf(stderr, "  in the building: %s\n", c.name);
    }
  }
}

/* An open storey takes nothing from the others, whichever row comes first. */
void test_open()
{
  const Building building{kCourtyard, equal_storeys(3, 3)};
  std::vector<OpeningEntry> rows = {{"wall a 1", 2, 1, 1, 1, "", true},
                                    {"wall p 1", 2, 1, 1, 1, "", true},
                                    {"wall b 1", 2, 1, 1, 1, ""},
                                    {"wall c 2", 2, 1, 1, 1, ""}};
  const CutBuilt b({building, {{{rows}, 0.25}}});
  const Shape &s = b.made();
  UT_CHECK(is_text(cells_text(*s.spaces().find("number")), "int 0 2"));
  UT_CHECK((*s.spaces().ids())[0] == (*b.block().spaces().ids())[0]);
  UT_CHECK((*s.spaces().ids())[1] == (*b.block().spaces().ids())[2]);
  const auto sides = [&](const char *face) {
    std::string out;
    for (const int i : {0, 1}) {
      const PersistentId id = s.side(find_face(s, face), i);
      out += id == PersistentId() ? "-" : id == (*s.spaces().ids())[0] ? "0" : "2";
    }
    return out;
  };
  UT_CHECK(sides("floor 0") == "0-" && sides("floor 1") == "-0" && sides("floor 2") == "2-");
  UT_CHECK(sides("wall a 0") == "-0" && sides("wall a 1") == "--" && sides("pane b 1") == "--");
  UT_CHECK(sides("wall c 2") == "-2" && sides("pane c 2") == "-2" && sides("roof 2") == "-2");
  UT_CHECK(near(volume_of(s), 2 * 168 * 3 - 0.25, 1e-9));
}

CellsPtr cells_of(const Collection &c, std::string_view name)
{
  for (const Collection::Column &column : c.columns()) {
    if (view(column.name) == name) {
      return column.cells;
    }
  }
  return CellsPtr();
}

/* Tables without the optional columns, and with others besides. */
void test_columns()
{
  OpeningTable bare{{{"wall a 0", 2, 1, 1, 1, "door", true, "oak"}}, false};
  const CutBuilt b({{kRectangle, equal_storeys(1, 3)}, {{bare, 0.25}}});
  UT_CHECK(is_text(counts_text(b.made().faces(), "class"), "1 floor 1 pane 4 reveal 1 roof 4 wall"));
  UT_CHECK(b.made().material(6).empty());
  /* whole numbers are numbers too */
  OpeningTable whole_numbers = bare;
  whole_numbers.change = [](Collection &rows) {
    CellsBuilder x(CellType::Int, 1);
    x.add_int(2);
    string why;
    rows.set("x", x.finish(why));
    rows.set("note", cells_of(rows, "wall"));
  };
  const CutBuilt c({{kRectangle, equal_storeys(1, 3)}, {{whole_numbers, 0.25}}});
  UT_CHECK(points_text(c.made(), 6, 0) == points_text(b.made(), 6, 0));
}

/* ---- With shape.faces and layout.grid ---- */

struct Facade : BuildingBench {
  Facade(const Building &b, Ground ground, double depth = 0.15)
  {
    DefMaker d(*table, "d1");
    const std::string shape = add_facade(d, b, ground, depth), body = add_finish(d, shape, true);
    d.out("shape", shape);
    d.out("body", body);
    use_defs(*this, {&d});
    run_ok();
  }
};

void test_grid()
{
  /* a wall of 10 m has 3 windows, and one of 6 m has 2 */
  const Facade house({kRectangle, equal_storeys(3, 3), 0, 1}, Ground::Door);
  const Shape &s = house.shape(0);
  UT_CHECK(is_text(counts_text(s.faces(), "class"), "1 door 3 floor 29 pane 4 parapet 120 reveal 1 roof 12 wall"));
  const double depth = shape::to_steps(0.15) * shape::kStep;
  UT_CHECK(near(volume_of(s), 540 - (29 * 1.2 * 1.4 + 2.1) * depth, 0.01));
  UT_CHECK(near(area_of(s, "door"), 2.1, 1e-3) && near(area_of(s, "pane"), 29 * 1.2 * 1.4, 0.02));
  /* the door stands 2 cm above the floor, in the middle of the wall */
  int door = 0;
  for (int i = 0; i < s.faces().size(); i++) {
    door = s.face_class(i) == "door" ? i : door;
  }
  const StepPoint low = (*s.places())[s.loops()->points(s.loops()->first_loop(door))[0]];
  UT_CHECK(low == at(4.5, 0.15, 0.02) && s.corner(door) == "a" && s.number(door) == 0);

  /* turned by an angle, with a courtyard, and with an open storey */
  UT_CHECK(is_text(counts_text(Facade({turned(kEll, 0.44), equal_storeys(3, 3)}, Ground::Windows).shape(0).faces(),
                               "class"),
                   "3 floor 27 pane 108 reveal 1 roof 18 wall"));
  UT_CHECK(is_text(counts_text(Facade({kCourtyard, equal_storeys(2, 3)}, Ground::Windows).shape(0).faces(), "class"),
                   "2 floor 52 pane 208 reveal 1 roof 16 wall"));
  const Facade open({kRectangle, equal_storeys(3, 3)}, Ground::Open);
  UT_CHECK(is_text(counts_text(open.shape(0).faces(), "class"), "3 floor 20 pane 120 reveal 1 roof 12 wall"));
  UT_CHECK(open.shape(0).spaces().size() == 2 && open.body(1).k.regions.live_count() == 3);
}

/* 5 bays of 2 m in 10 m and 3 in 6 m, in a building at many angles: the grid of a shape makes some of its walls a
 * little shorter. */
void test_turned_bays()
{
  int short_walls = 0;
  for (int i = 0; i < 200; i++) {
    DefMaker d(build_table(), "d1");
    const std::string shape = add_building(d, {turned(kRectangle, 0.0313 * i), equal_storeys(1, 3)});
    const std::string walls = add_filter(d, d.add("shape.faces", {{"shape", shape}}), "class", "wall");
    d.out("coll", d.add("layout.grid", {{"walls", walls},
                                        {"spacing", number(2)},
                                        {"margin", number(0)},
                                        {"width", number(1.2)},
                                        {"height", number(1.4)},
                                        {"sill", number(0.9)}}));
    d.out("coll", walls);
    BuildingBench b(d);
    b.run_ok();
    UT_CHECK(b.coll(0).size() == 2 * (5 + 3));
    for (int row = 0; row < b.coll(1).size(); row++) {
      const double length = b.coll(1).find("length")->as_float(row);
      short_walls += length < (length > 8 ? 10 : 6) - 1e-5; /* the rule before missed a bay here */
    }
  }
  printf("  %d of 800 turned walls are shorter than their bays, and all of them have every bay\n", short_walls);
  UT_CHECK(short_walls > 100);
}

/* ---- Which ids and draw keys stay ---- */

/* Two windows in each wall of three storeys. */
CutPlan windows(const Building &building, double x, double depth)
{
  CutPlan out{building, {{{}, depth}}};
  for (const StoreyEntry &storey : building.storeys) {
    for (const OutlineCorner &corner : building.outline) {
      for (const int i : {0, 1}) {
        out.cuts[0].table.rows.push_back(
            {"wall " + corner.key + " " + std::to_string(storey.number), x + 2 * i, 1, 1, 1, ""});
      }
    }
  }
  return out;
}

void test_ids()
{
  const Building building{kRectangle, equal_storeys(3, 3)};
  const CutPlan before = windows(building, 2, 0.25);
  const CutBuilt a(before);
  UT_CHECK(a.made().faces().size() == 16 + 24 * 5 && a.made().places()->size() == 16 + 24 * 8);
  UT_CHECK(is_text(kept_text(a.block(), a.made()), "16 faces, 16 points"));
  const auto expect = [&](const CutPlan &after, const char *want, int faces) {
    const CutBuilt b(after);
    return is_text(kept_text(a.made(), b.made()), want) && b.made().faces().size() == faces;
  };
  constexpr const char *kAll = "136 faces, 208 points";
  UT_CHECK(expect(windows(building, 2.5, 0.25), kAll, 136));
  UT_CHECK(expect(windows(building, 2, 0.5), kAll, 136));
  UT_CHECK(expect(windows({kRectangle, equal_storeys(4, 3)}, 2, 0.25), kAll, 136 + 5 + 40));
  UT_CHECK(expect(windows({kRectangle, equal_storeys(4, 3, -1), -3}, 2, 0.25), kAll, 136 + 5 + 40));
  Building wider = building;
  wider.outline[1].x = wider.outline[2].x = 12;
  UT_CHECK(expect(windows(wider, 2, 0.25), kAll, 136));
  CutPlan after = before;
  after.cuts[0].table.rows.insert(after.cuts[0].table.rows.begin() + 2, {"wall a 0", 6, 1, 1, 1, ""});
  UT_CHECK(expect(after, kAll, 141));
  after = before;
  after.cuts[0].table.rows.erase(after.cuts[0].table.rows.begin() + 1);
  UT_CHECK(expect(after, "131 faces, 200 points", 131));
  after = before;
  for (OpeningEntry &e : after.cuts[0].table.rows) {
    e.open = true;
  }
  UT_CHECK(expect(after, "112 faces, 208 points", 112));

  /* all are different ones */
  std::set<PersistentId> all;
  size_t count = 0;
  for (const IdArray *ids : {a.made().point_ids().get(), a.made().faces().ids().get(), a.made().spaces().ids().get()}) {
    all.insert(ids->all().begin(), ids->all().end());
    count += size_t(ids->size());
  }
  UT_CHECK(all.size() == count);
  std::set<Hash128> keys(a.made().faces().draw_keys()->all().begin(), a.made().faces().draw_keys()->all().end());
  UT_CHECK(keys.size() == size_t(a.made().faces().size()));
}

/* ---- What it refuses ---- */

/* The message after the name of the op, without the ids and without where the input comes from. */
std::string message_of(BuildingBench &b)
{
  if (b.attempt()) {
    return "nothing";
  }
  std::string out = b.r.error.describe().c_str();
  const size_t start = out.find("face.openings: ");
  out = start == std::string::npos ? out : out.substr(start + 15);
  for (size_t at; (at = out.find(" (id ")) != std::string::npos;) {
    out.erase(at, out.find(')', at) + 1 - at);
  }
  return out.substr(0, out.find("; input "));
}

void test_refusals()
{
  const auto refuses = [](const CutPlan &plan, const char *want) {
    CutBench b(plan);
    return is_text(message_of(b), want);
  };
  const Building one{kRectangle, equal_storeys(1, 3), 0, 1}, two{kRectangle, equal_storeys(2, 3)};
  const auto cut = [&](std::vector<OpeningEntry> rows, double depth = 0.25) {
    return CutPlan{one, {{{std::move(rows)}, depth}}};
  };
  const OpeningEntry good = {"wall a 0", 5, 1, 1, 1, ""};
#define WALL_A "the face \"wall\" at the corner \"a\" of storey 0 (row 1)"

  /* sizes */
  UT_CHECK(refuses(cut({good}, -0.5), "the depth is -0.5 m, but it has to be at least 0.01 m, or 0 for panes in the "
                                      "plane of the wall"));
  UT_CHECK(refuses(cut({}, 0.005), "the depth is 0.005 m, but it has to be at least 0.01 m, or 0 for panes in the "
                                   "plane of the wall"));
  UT_CHECK(refuses(cut({good, {"wall a 0", 2, 1, 0.005, 1, ""}}),
                   "the opening in row 1 of " WALL_A " has the width 0.005, but it has to be at least 0.01 m"));
  UT_CHECK(refuses(cut({{"wall a 0", 2, 1, 1, -1, ""}}),
                   "the opening in row 0 of " WALL_A " has the height -1, but it has to be at least 0.01 m"));

  /* walls */
  UT_CHECK(refuses(cut({good, {"wall z 0", 2, 1, 1, 1, ""}}),
                   "row 1 of the openings has a wall that isn't a face of the shape"));
  UT_CHECK(refuses(cut({{"floor 0", 2, 1, 1, 1, ""}}),
                   "the opening in row 0 is in the face \"floor\" of storey 0 (row 0), which isn't an upright "
                   "rectangle"));

  /* the edges */
  const struct {
    double x, y, width, height;
    const char *what;
  } edges[] = {
      {0.51, 1, 1, 1, "is too close to the left edge: 0.01 m, but it has to be at least 0.02 m away"},
      {0.25, 1, 1, 1, "reaches over the left edge: 0.25 m beyond it, but it has to stay 0.02 m inside"},
      {9.5, 1, 1, 1, "is too close to the right edge: 0 m, but it has to be at least 0.02 m away"},
      {12, 1, 1, 1, "reaches over the right edge: 2.5 m beyond it, but it has to stay 0.02 m inside"},
      {5, 0.01, 1, 1, "is too close to the bottom edge: 0.01 m, but it has to be at least 0.02 m away"},
      {5, -1, 1, 1, "reaches over the bottom edge: 1 m beyond it, but it has to stay 0.02 m inside"},
      {5, 1, 1, 1.985, "is too close to the top edge: 0.015 m, but it has to be at least 0.02 m away"},
      {5, 1, 1, 3, "reaches over the top edge: 1 m beyond it, but it has to stay 0.02 m inside"},
  };
  for (const auto &e : edges) {
    UT_CHECK(refuses(cut({{"wall a 0", e.x, e.y, e.width, e.height, ""}}),
                     (std::string("the opening in row 0 of " WALL_A " ") + e.what).c_str()));
  }

  /* other holes of the wall */
  UT_CHECK(refuses(cut({good, {"wall a 0", 5.5, 1.5, 1, 1, ""}}),
                   "the opening in row 1 of " WALL_A " overlaps the one in row 0; there have to be 0.02 m between "
                   "them"));
  UT_CHECK(refuses(cut({{"wall a 0", 6.01, 1, 1, 1, ""}, good}),
                   "the opening in row 1 of " WALL_A " is only 0.01 m from the one in row 0; there have to be 0.02 m "
                   "between them"));
  /* one opening in another */
  UT_CHECK(refuses(cut({good, {"wall a 0", 5, 1.25, 0.5, 0.5, ""}}),
                   "the opening in row 1 of " WALL_A " overlaps the one in row 0; there have to be 0.02 m between "
                   "them"));
  CutPlan twice = cut({good});
  twice.cuts.push_back({{{{"wall a 0", 5, 2.01, 1, 0.5, ""}}}, 0.25});
  UT_CHECK(refuses(twice, "the opening in row 0 of " WALL_A " is only 0.01 m from a hole that the wall has already; "
                          "there have to be 0.02 m between them"));

  /* reveals and panes that meet something */
  constexpr const char *kThrough = "the opening in row 0 of " WALL_A " has a pane or reveals that meet the face "
                                   "\"wall\" at the corner \"c\" of storey 0 (row 3), with the depth 6 m";
  UT_CHECK(refuses(cut({good}, 6), kThrough));
  UT_CHECK(refuses(cut({good}, 60), "the opening in row 0 of " WALL_A " has a pane or reveals that meet the face "
                                    "\"wall\" at the corner \"c\" of storey 0 (row 3), with the depth 60 m"));
  UT_CHECK(refuses(cut({{"wall a 0", 9.45, 1, 1, 1, ""}, {"wall b 0", 0.55, 1, 1, 1, ""}}),
                   "the opening in row 1 of the face \"wall\" at the corner \"b\" of storey 0 (row 2) has a pane or "
                   "reveals that meet those of the opening in row 0 of " WALL_A ", with the depth 0.25 m"));
  /* a wall across a narrow part, both ways */
  CutPlan ell = cut({{"wall a 0", 7, 1, 1, 1, ""}, {"wall c 0", 3, 1, 1, 1, ""}}, 1.5);
  ell.building.outline = kEll;
  UT_CHECK(refuses(ell, "the opening in row 1 of the face \"wall\" at the corner \"c\" of storey 0 (row 3) has a pane "
                        "or reveals that meet those of the opening in row 0 of " WALL_A ", with the depth 1.5 m"));
  ell.cuts[0].table.rows.pop_back();
  ell.cuts[0].depth = 3.25;
  UT_CHECK(refuses(ell, "the opening in row 0 of " WALL_A " has a pane or reveals that meet the face \"wall\" at the "
                        "corner \"c\" of storey 0 (row 3), with the depth 3.25 m"));
  /* a sharp corner */
  CutPlan sharp = cut({{"wall a 0", 1, 1, 1, 1, ""}}, 0.25);
  sharp.building.outline = {{"a", 0, 0}, {"b", 10, 0}, {"c", 10, 2}};
  UT_CHECK(refuses(sharp, "the opening in row 0 of " WALL_A " has a pane or reveals that meet the face \"wall\" at the "
                          "corner \"c\" of storey 0 (row 3), with the depth 0.25 m"));
  /* a courtyard: from outside through its wall, and from the court out */
  CutPlan court = cut({{"wall a 0", 8, 1, 1, 1, ""}}, 4);
  court.building.outline = kCourtyard;
  UT_CHECK(refuses(court, "the opening in row 0 of " WALL_A " has a pane or reveals that meet the face \"wall\" at the "
                          "corner \"s\" of storey 0 (row 8), with the depth 4 m"));
  /* two parapets */
  UT_CHECK(refuses(cut({{"parapet a 0", 5, 0.25, 1, 0.5, ""}}, 6),
                   "the opening in row 0 of the face \"parapet\" at the corner \"a\" of storey 0 (row 6) has a pane or "
                   "reveals that meet the face \"parapet\" at the corner \"c\" of storey 0 (row 8), with the depth "
                   "6 m"));
  /* the pane of a first call */
  twice = cut({good}, 4);
  twice.cuts.push_back({{{{"wall c 0", 5, 1, 1, 1, ""}}}, 3});
  UT_CHECK(refuses(twice, "the opening in row 0 of the face \"wall\" at the corner \"c\" of storey 0 (row 3) has a "
                          "pane or reveals that meet the face \"pane\" at the corner \"a\" of storey 0 (row 10), with "
                          "the depth 3 m"));
  /* walls whose storey is open, so that they have the outside on both sides */
  twice = cut({good});
  twice.cuts[0].table.rows[0].open = true;
  twice.cuts.push_back({{{{"wall a 0", 2, 1, 1, 1, ""}}}, 6});
  UT_CHECK(refuses(twice, kThrough));
  twice.cuts[1] = {{{{"wall b 0", 0.6, 1, 1, 1, ""}}}, 6};
  UT_CHECK(refuses(twice, "the opening in row 0 of the face \"wall\" at the corner \"b\" of storey 0 (row 2) has a "
                          "pane or reveals that meet the face \"reveal\" at the corner \"a\" of storey 0 (row 10), with "
                          "the depth 6 m"));
  /* only the lower storey has the fault */
  CutPlan lower{two, {{{}, 3}}};
  lower.cuts[0].table.rows = {
      {"wall a 1", 5, 1, 1, 1, ""}, {"wall a 0", 5, 1, 1, 1, ""}, {"wall c 0", 5, 1, 1, 1, ""}};
  UT_CHECK(refuses(lower, "the opening in row 2 of the face \"wall\" at the corner \"c\" of storey 0 (row 3) has a "
                          "pane or reveals that meet those of the opening in row 1 of " WALL_A ", with the depth 3 m"));
  UT_CHECK(refuses(cut({good}, 9000),
                   "the opening in row 0 of " WALL_A " has a pane more than 8192 m from the origin, with the depth "
                   "9000 m"));
#undef WALL_A

  /* tables without the columns, or with others there */
  const auto table = [&](const char *drop, const char *instead, const char *want) {
    OpeningTable rows{{good}};
    rows.change = [&](Collection &c) {
      const CellsPtr cells = instead ? cells_of(c, instead) : CellsPtr();
      c.remove(drop);
      if (cells) {
        c.set(drop, cells);
      }
    };
    CutBench b({one, {{rows, 0.25}}});
    return b.fails(ErrorCode::OpFailed, want);
  };
  for (const char *name : {"wall", "x", "y", "width", "height"}) {
    UT_CHECK(table(name, nullptr, (std::string("face.openings: openings has no column \"") + name + "\"").c_str()));
    UT_CHECK(table(name, "class", (std::string("face.openings: the column \"") + name + "\" has values").c_str()));
  }
  UT_CHECK(table("class", "x", "face.openings: the column \"class\" has values"));
  UT_CHECK(table("material", "open", "face.openings: the column \"material\" has values"));
  UT_CHECK(table("open", "class", "face.openings: the column \"open\" has values"));

  /* too many ids for the run */
  CutBench many(windows(two, 2, 0.25));
  many.options.limits.max_ids = 150;
  UT_CHECK(many.fails(ErrorCode::OpFailed, "face.openings: "));
}

/* ---- The saved form, renaming, sizes ---- */

void test_saved()
{
  CutPlan plan = windows({kRectangle, equal_storeys(2, 3), 0, 1}, 1, 0.25);
  plan.cuts[0].table.rows.resize(5);
  plan.cuts[0].table.rows[1].open = true;
  plan.cuts[0].table.rows[2].material = "oak";
  const CutBuilt b(plan);
  const SavedForm form(shape::kShapeType);
  form.check(b.made(), 61);
  form.check_rename(b.made());
  SavedForm(shape::kBodyType).check_rename(b.body(1));
  UT_CHECK(good_size("a shape with openings", measure(const_cast<CutBuilt &>(b))));
}

/* The same group in the root and in another group. */
void test_depths()
{
  DefMaker d1(build_table(), "d1"), d2(build_table(), "d2"), root(build_table(), "d3");
  d1.out("shape", add_facade(d1, {kEll, equal_storeys(2, 3)}, Ground::Door));
  d2.out("shape", d2.group("d1", 1)[0]);
  root.out("shape", root.group("d1", 1)[0]);
  root.out("shape", root.group("d2", 1)[0]);
  BuildingBench b;
  use_defs(b, {&d1, &d2, &root});
  b.run_ok();
  const Shape &x = b.shape(0), &y = b.shape(1);
  UT_CHECK(x.places()->hash() == y.places()->hash() && x.loops()->hash() == y.loops()->hash());
  UT_CHECK(x.faces().draw_keys()->hash() == y.faces().draw_keys()->hash());
  UT_CHECK(is_text(kept_text(x, y), "0 faces, 0 points"));
}

/* ---- Every compiler ---- */

const char *const kHashes[] = {
    "8c57bc4bf2e9ac5dc4e3f1f74791474c",
};

/* A turned building without a sine, with windows, a door and an open storey. */
std::vector<std::string> all_hashes()
{
  Outline outline = kCourtyard;
  for (OutlineCorner &c : outline) {
    const double x = c.x, y = c.y;
    c.x = 0.6 * x - 0.8 * y + 0.7;
    c.y = 0.8 * x + 0.6 * y - 1.3;
  }
  CutPlan plan = windows({outline, {{0, 3.3}, {1, 2.9}}, 0.1, 0.9}, 1.1, 0.15);
  plan.cuts[0].table.rows[3].open = true;
  plan.cuts.push_back({{{{"wall c 1", 7.7, 0.02, 0.95, 2.05, "door"}}}, 0.07});
  const CutBuilt b(plan);
  std::vector<std::string> out;
  string text;
  append_hash(text, b.r.outputs[0].hash());
  out.push_back(text.c_str());
  return out;
}

void test_hashes()
{
  const std::vector<std::string> got = all_hashes();
  UT_CHECK(got.size() == std::size(kHashes) && is_text(got[0], kHashes[0]));
}

/* ---- Pictures and times ---- */

bool dump(const char *folder)
{
  const struct {
    const char *file;
    Building building;
    Ground ground;
  } files[] = {{"house.json", {kRectangle, equal_storeys(3, 3), 0, 1}, Ground::Door},
               {"l_turned.json", {turned(kEll, 25 * 3.141592653589793 / 180), equal_storeys(3, 3)}, Ground::Windows},
               {"courtyard.json", {kCourtyard, equal_storeys(5, 3)}, Ground::Windows},
               {"open_storey.json", {kRectangle, equal_storeys(3, 3)}, Ground::Open}};
  bool good = true;
  for (const auto &f : files) {
    const Facade b(f.building, f.ground);
    good = dump_shape(b.shape(0), (std::string(folder) + "/" + f.file).c_str()) && good;
  }
  return good;
}

void print_times()
{
  for (const auto &[name, outline] : {std::pair("rectangle", kRectangle), std::pair("courtyard", kCourtyard)}) {
    for (const int storeys : {3, 30}) {
      const Building building{outline, equal_storeys(storeys, 3)};
      const std::string what = std::string(name) + ", " + std::to_string(storeys);
      OpTimer cut("face.openings", build_table());
      DefMaker d(cut.table(), "d1");
      const std::string shape = add_building(d, building);
      const std::string grid = add_grid(d, shape, Ground::Windows);
      const std::string made = d.add("timed", {{"shape", shape}, {"openings", grid}, {"depth", number(0.15)}});
      d.out("shape", made);
      cut.print(d, made, what.c_str());
      for (const bool full : {false, true}) {
        OpTimer finish("body.finish", build_table());
        DefMaker e(finish.table(), "d1");
        Value check;
        check.i = full;
        const std::string facade = add_facade(e, building, Ground::Windows);
        const std::string body = e.add("timed", {{"shape", facade}, {"check", check}});
        e.out("body", body);
        finish.print(e, body, (what + (full ? ", full" : "")).c_str());
      }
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
    for (const std::string &h : all_hashes()) {
      printf("    \"%s\",\n", h.c_str());
    }
    return ut_test_end();
  }
  test_one();
  test_slanted();
  test_buildings();
  test_open();
  test_columns();
  test_grid();
  test_turned_bays();
  test_ids();
  test_refusals();
  test_saved();
  test_depths();
  test_hashes();
  return ut_test_end();
}
