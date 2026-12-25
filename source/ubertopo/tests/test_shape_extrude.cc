/* shape/: the type `shape` as the op `extrude` makes it, and the body that body.finish makes of it, against numbers
 * worked out by hand (docs/plans/2026-12-24-simple-building/ops.md).
 *
 *   test_shape_extrude             all tests
 *   test_shape_extrude --dump DIR  writes three buildings as JSON into the folder DIR (support/shape_dump.h) */

#include "support/shape_build.h"
#include "support/shape_dump.h"

#include "ubertopo/topo/validate.h"

#include <algorithm>
#include <cmath>
#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;
using shape::kStep, shape::to_steps;

namespace {

/* ---- Areas and volumes ---- */

struct Size {
  double floor_area = 0, wall_area = 0, volume = 0;
};

/* The area of all floors with the roof, that of the upright faces, and the volume that the faces state on their back
 * sides, less what they state in front. */
Size measure_shape(const Shape &s)
{
  Size out;
  const shape::Loops &loops = *s.loops();
  for (int face = 0; face < loops.faces(); face++) {
    double n[3] = {}, volume = 0;
    for (int loop = loops.first_loop(face); loop < loops.first_loop(face + 1); loop++) {
      const auto point = [&](int i, int c) {
        const shape::StepPoint &p = (*s.places())[loops.points(loop)[i % loops.size(loop)]];
        return (c == 0 ? p.x : c == 1 ? p.y : p.z) * kStep;
      };
      for (int i = 0; i < loops.size(loop); i++) {
        for (int c = 0; c < 3; c++) {
          const int d = (c + 1) % 3, e = (c + 2) % 3;
          n[c] += (point(i, d) * point(i + 1, e) - point(i, e) * point(i + 1, d)) / 2;
        }
      }
      if (loop == loops.first_loop(face)) {
        volume = 1;
      }
    }
    const shape::StepPoint &p = (*s.places())[loops.points(loops.first_loop(face))[0]];
    volume *= (p.x * n[0] + p.y * n[1] + p.z * n[2]) * kStep / 3;
    out.volume += s.side(face, 1) == PersistentId() ? 0 : volume;
    out.volume -= s.side(face, 0) == PersistentId() ? 0 : volume;
    const double area = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    (n[2] != 0 ? out.floor_area : out.wall_area) += area;
  }
  return out;
}

bool near(double a, double b, double most)
{
  if (!(std::fabs(a - b) <= most)) {
    fprintf(stderr, "  %.9g, but wanted %.9g\n", a, b);
    return false;
  }
  return true;
}

/* One body with a room for each storey, all of them empty. The full check of body.finish has passed. */
void check_body(const Built &b, int storeys)
{
  const topo::Complex<geom::Lattice> &k = b.body(1).k;
  UT_CHECK(b.whole_number(2) == 0 && k.frozen());
  UT_CHECK(topo::validate(k, topo::ValidateLevel::Global).ok());
  UT_CHECK(int(k.regions.live_count()) == storeys + 1);
  k.regions.for_each_live(
      [&](uint32_t r) { UT_CHECK(topo::occupancy(k, topo::RegionRef(r)) == topo::Occupancy::Empty); });
  UT_CHECK(int(k.faces.live_count()) == b.made().faces().size());
  UT_CHECK(int(k.verts.live_count()) == b.made().places()->size());
}

struct Case {
  const char *name;
  Building building;
  int storeys;
  const char *faces;
  int points;
  double plan, around, height, tolerance;
};

Outline turned(Outline corners, double angle)
{
  const double c = std::cos(angle), s = std::sin(angle);
  for (OutlineCorner &p : corners) {
    const double x = p.x, y = p.y;
    p.x = c * x - s * y;
    p.y = s * x + c * y;
  }
  return corners;
}

void test_buildings()
{
  const std::vector<Case> cases = {
      {"rectangle", {kRectangle, equal_storeys(1, 3)}, 1, "1 floor 1 roof 4 wall", 8, 60, 32, 3, 0},
      {"rectangle, 2 storeys", {kRectangle, equal_storeys(2, 3)}, 2, "2 floor 1 roof 8 wall", 12, 60, 32, 6, 0},
      {"other heights", {kRectangle, {{0, 4}, {1, 3}, {2, 2.5}}}, 3, "3 floor 1 roof 12 wall", 16, 60, 32, 9.5, 0},
      {"with a base", {kRectangle, equal_storeys(2, 3), -1.5}, 2, "2 floor 1 roof 8 wall", 12, 60, 32, 6, 0},
      {"with a parapet", {kRectangle, equal_storeys(2, 3), 0, 0.5}, 2, "2 floor 4 parapet 1 roof 8 wall", 16, 60, 32, 6,
       0},
      {"L", {kEll, equal_storeys(3, 3), 0, 1}, 3, "3 floor 6 parapet 1 roof 18 wall", 30, 50, 36, 9, 0},
      {"courtyard", {kCourtyard, equal_storeys(5, 3)}, 5, "5 floor 1 roof 40 wall", 48, 168, 76, 15, 0},
      {"courtyard, parapet", {kCourtyard, equal_storeys(2, 3), 0, 1}, 2, "2 floor 8 parapet 1 roof 16 wall", 32, 168,
       76, 6, 0},
      {"60 storeys", {kEll, equal_storeys(60, 3)}, 60, "60 floor 1 roof 360 wall", 366, 50, 36, 180, 0},
      {"turned L", {turned(kEll, 0.7), equal_storeys(4, 3)}, 4, "4 floor 1 roof 24 wall", 30, 50, 36, 12, 0.02},
      {"turned courtyard", {turned(kCourtyard, 2.2), equal_storeys(3, 3)}, 3, "3 floor 1 roof 24 wall", 32, 168, 76, 9,
       0.02},
  };
  for (const Case &c : cases) {
    const int before = failures();
    const Built b(c.building);
    const Shape &s = b.made();
    UT_CHECK(is_text(counts_text(s.faces(), "class"), c.faces));
    UT_CHECK(s.places()->size() == c.points && s.spaces().size() == c.storeys);
    UT_CHECK(is_text(counts_text(s.spaces(), "class"), (std::to_string(c.storeys) + " storey").c_str()));
    const Size size = measure_shape(s);
    UT_CHECK(near(size.floor_area, c.plan * (c.storeys + 1), c.tolerance * (c.storeys + 1)));
    UT_CHECK(near(size.wall_area, c.around * (c.height + c.building.parapet), c.tolerance * c.height));
    UT_CHECK(near(size.volume, c.plan * c.height, c.tolerance * c.height + 1e-9));
    check_body(b, c.storeys);
    if (failures() != before) {
      fprintf(stderr, "  in the building: %s\n", c.name);
    }
  }
}

/* ---- Every row ---- */

/* One storey with a parapet: which rows there are, and what is in them. */
void test_rows()
{
  const Built b({kRectangle, {{7, 3}, {8, 2.5}}, 0.25, 0.5});
  const Shape &s = b.made();
  std::string names;
  for (int i = 0; i < s.faces().size(); i++) {
    names += (i > 0 ? ", " : "") + face_name(s, i);
  }
  UT_CHECK(is_text(names, "floor 7, wall a 7, wall b 7, wall c 7, wall d 7, floor 8, wall a 8, wall b 8, wall c 8, "
                          "wall d 8, roof 8, parapet a 8, parapet b 8, parapet c 8, parapet d 8"));
  UT_CHECK(is_text(names_text(s.faces()), "back class corner fills front material number storey thickness"));
  UT_CHECK(is_text(names_text(s.spaces()), "class number storey"));
  const IdArray *spaces = s.spaces().ids().get();
  UT_CHECK(is_text(cells_text(*s.faces().find("front"), spaces), "ref 0 - - - - 1 - - - - - - - - -"));
  UT_CHECK(is_text(cells_text(*s.faces().find("back"), spaces), "ref - 0 0 0 0 0 1 1 1 1 1 - - - -"));
  UT_CHECK(is_text(cells_text(*s.spaces().find("number")), "int 7 8"));
  UT_CHECK(s.spaces().find("storey")->refs()->all()[0] == s.faces().find("storey")->refs()->all()[1]);
  /* the corners of one wall: counter-clockwise from outside, from the lower left */
  constexpr double kLevels[] = {0.25, 3.25, 5.75, 6.25};
  int32_t z[4];
  std::transform(std::begin(kLevels), std::end(kLevels), z, [](double v) { return int32_t(to_steps(v)); });
  const shape::Loops &loops = *s.loops();
  const auto point = [&](int face, int i) { return (*s.places())[loops.points(loops.first_loop(face))[i]]; };
  const int wall = find_face(s, "wall b 7"), parapet = find_face(s, "parapet b 8");
  const int32_t x = int32_t(to_steps(10)), y = int32_t(to_steps(6));
  UT_CHECK(point(wall, 0) == (shape::StepPoint{x, 0, z[0]}) && point(wall, 1) == (shape::StepPoint{x, y, z[0]}) &&
           point(wall, 2) == (shape::StepPoint{x, y, z[1]}) && point(wall, 3) == (shape::StepPoint{x, 0, z[1]}));
  UT_CHECK(point(parapet, 0) == (shape::StepPoint{x, 0, z[2]}) && point(parapet, 2) == (shape::StepPoint{x, y, z[3]}));
}

/* Each sum of heights is rounded by itself, so an error doesn't grow from storey to storey. */
void test_levels()
{
  const Built b({kRectangle, equal_storeys(60, 3.1)});
  double height = 0;
  for (int i = 0; i < 60; i++) {
    const shape::Loops &loops = *b.made().loops();
    const int floor = find_face(b.made(), ("floor " + std::to_string(i)).c_str());
    UT_CHECK((*b.made().places())[loops.points(loops.first_loop(floor))[0]].z == to_steps(height));
    height += 3.1;
  }
}

/* ---- Which ids and draw keys stay ---- */

struct Difference {
  int same = 0, changed = 0, gone = 0, added = 0;
  std::string text() const
  {
    return std::to_string(same) + " same, " + std::to_string(changed) + " changed, " + std::to_string(gone) +
           " gone, " + std::to_string(added) + " new";
  }
};
Difference compare(const Shape &a, const Shape &b, bool draw_keys)
{
  const std::map<std::string, PersistentId> x = faces_by_name(a, draw_keys), y = faces_by_name(b, draw_keys);
  Difference d;
  for (const auto &[name, id] : x) {
    const auto at = y.find(name);
    (at == y.end() ? d.gone : at->second == id ? d.same : d.changed)++;
  }
  for (const auto &[name, id] : y) {
    d.added += x.count(name) == 0;
  }
  return d;
}

/* How many points of @p a have their id and place in @p b too. */
int same_points(const Shape &a, const Shape &b, bool places)
{
  int count = 0;
  for (int i = 0; i < a.places()->size(); i++) {
    const int at = b.point_ids()->all().index_of((*a.point_ids())[i]);
    count += at >= 0 && (!places || (*a.places())[i] == (*b.places())[at]);
  }
  return count;
}

void test_ids()
{
  const Building before{kEll, equal_storeys(3, 3), 0, 1};
  Building after = before;
  const Built a(before);
  const auto expect = [&](const char *want, int points, int still) {
    const Built b(after);
    for (const bool draw_keys : {false, true}) {
      UT_CHECK(is_text(compare(a.made(), b.made(), draw_keys).text(), want));
    }
    UT_CHECK(same_points(a.made(), b.made(), false) == points && same_points(a.made(), b.made(), true) == still);
    after = before;
    return b.made().faces().size();
  };
  /* The roof and the parapet have the number of the upper storey, so their names here differ, but nothing else. */
  after.storeys.push_back({3, 3});
  UT_CHECK(expect("21 same, 0 changed, 7 gone, 14 new", 30, 18) == 35);
  {
    after.storeys.push_back({3, 3});
    const Built b(after);
    after = before;
    const auto id = [](const Shape &s, const char *face, bool key) {
      return (key ? *s.faces().draw_keys() : *s.faces().ids())[find_face(s, face)];
    };
    for (const bool key : {false, true}) {
      UT_CHECK(id(a.made(), "roof 2", key) == id(b.made(), "roof 3", key));
      UT_CHECK(id(a.made(), "parapet c 2", key) == id(b.made(), "parapet c 3", key));
    }
  }
  /* a basement: the storeys above keep everything, but for the points between it and the ground floor */
  after.storeys.insert(after.storeys.begin(), {-1, 2.5});
  after.base = -2.5;
  UT_CHECK(expect("28 same, 0 changed, 0 gone, 7 new", 30, 30) == 35);
  /* a corner that moves, and with it its points: one on each of the levels */
  after.outline[1].x = 11;
  after.outline[2].x = 11;
  UT_CHECK(expect("28 same, 0 changed, 0 gone, 0 new", 30, 20) == 28);
  /* another height moves all points above it */
  after.storeys[0].height = 4;
  UT_CHECK(expect("28 same, 0 changed, 0 gone, 0 new", 30, 6) == 28);
  /* one more corner: a wall in each storey and a parapet */
  after.outline.insert(after.outline.begin() + 1, {"ab", 5, -1});
  UT_CHECK(expect("28 same, 0 changed, 0 gone, 4 new", 30, 30) == 32);
  /* another first corner */
  std::rotate(after.outline.begin(), after.outline.begin() + 2, after.outline.end());
  UT_CHECK(expect("28 same, 0 changed, 0 gone, 0 new", 30, 30) == 28);

  /* all ids are different ones, those of points and spaces too */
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
  const std::string shape = add_building(d1, {kCourtyard, equal_storeys(3, 3), 0, 1});
  d1.out("shape", shape);
  d1.out("body", add_finish(d1, shape));
  const auto forward = [](DefMaker &to, const char *label) {
    const std::vector<std::string> from = to.group(label, 2);
    to.out("shape", from[0]);
    to.out("body", from[1]);
  };
  forward(d2, "d1");
  forward(root, "d1");
  forward(root, "d2");
  BuildingBench b;
  use_defs(b, {&d1, &d2, &root});
  b.run_ok();
  const Shape &x = b.shape(0), &y = b.shape(2);
  UT_CHECK(x.places()->hash() == y.places()->hash() && x.loops()->hash() == y.loops()->hash());
  UT_CHECK(is_text(compare(x, y, true).text(), "36 same, 0 changed, 0 gone, 0 new"));
  UT_CHECK(is_text(compare(x, y, false).text(), "0 same, 36 changed, 0 gone, 0 new"));
  UT_CHECK(same_points(x, y, false) == 0);
  UT_CHECK(x.spaces().draw_keys()->hash() == y.spaces().draw_keys()->hash());
  /* renaming the body gave the same as building it from the renamed shape */
  const Body &p = b.body(1), &q = b.body(3);
  UT_CHECK(p.k.faces.live_count() == 36 && q.k.faces.live_count() == 36);
  UT_CHECK(p.classes.size() == 4 && q.classes.size() == 4);
  q.k.faces.for_each_live(
      [&](uint32_t f) { UT_CHECK(y.faces().ids()->all().index_of(q.k.face_id(topo::FaceRef(f))) >= 0); });
}

/* ---- What it refuses ---- */

void test_refusals()
{
  const auto refuses = [](const Building &building, const char *part) {
    DefMaker d(build_table(), "d1");
    d.out("shape", add_building(d, building));
    BuildingBench b(d);
    return b.fails(ErrorCode::OpFailed, part);
  };
  UT_CHECK(refuses({kRectangle, {}}, "extrude: there are no storeys"));
  UT_CHECK(refuses({kRectangle, {{0, 3}, {5, 0.009}}},
                   "storey 5 (row 1) has the height 0.009, but it has to be at least 0.01 m"));
  UT_CHECK(refuses({kRectangle, {{0, -3}}}, "storey 0 (row 0) has the height -3"));
  UT_CHECK(refuses({kRectangle, {{0, 3}}, 0, 0.005}, "the parapet is 0.005 m high"));
  UT_CHECK(refuses({kRectangle, {{0, 3}}, 0, -1}, "the parapet is -1 m high"));
  UT_CHECK(refuses({kRectangle, {{0, 3}}, 8192}, "a level is at 8195 m, but a shape ends 8192 m above and below 0"));
  UT_CHECK(refuses({kRectangle, {{0, 3}}, -9000}, "a level is at -9000 m"));
  UT_CHECK(refuses({kRectangle, {{0, 1e300}}}, "a level is at 1e+300 m"));
  UT_CHECK(refuses({kRectangle, {{0, 3}}, 8189, 1}, "the parapet ends more than 8192 m above 0"));
  Outline far = kRectangle;
  far[1].x = far[2].x = 9000;
  UT_CHECK(refuses({far, {{0, 3}}},
                   "the corner \"b\" is more than 8192 m from the origin; frame.fit moves an outline there"));

  /* tables without the columns, or with others there */
  const auto table = [](const char *drop, const char *part) {
    DefMaker d(build_table(), "d1");
    const std::string outline = d.add("profile.rect", {});
    std::string storeys = d.add("series", {{"count", whole(2)}});
    if (std::string(drop) != "height") {
      storeys = set_column(d, storeys, "height", get_column(d, storeys, "number"));
    }
    if (std::string(drop) == "number") {
      const std::string text = d.add("column.text", {{"rows", storeys}, {"text", text_value("one")}});
      storeys = set_column(d, storeys, "number", text);
    }
    d.out("shape", d.add("extrude", {{"profile", outline}, {"storeys", storeys}}));
    BuildingBench b(d);
    return b.fails(ErrorCode::OpFailed, part);
  };
  UT_CHECK(table("height", "\"height\""));
  UT_CHECK(table("number", "\"number\""));
  /* the numbers of the storeys are their heights: the first is 0 */
  UT_CHECK(table("nothing", "storey 0 (row 0) has the height 0"));

  /* too many ids for the run */
  DefMaker d(build_table(), "d1");
  d.out("shape", add_building(d, {kRectangle, equal_storeys(60, 3)}));
  BuildingBench b(d);
  b.options.limits.max_ids = 500;
  UT_CHECK(b.fails(ErrorCode::OpFailed, "extrude: "));
}

/* ---- Pictures ---- */

bool dump(const char *folder)
{
  const struct {
    const char *file;
    Building building;
  } files[] = {{"l_house.json", {kEll, equal_storeys(3, 3), 0, 1}},
               {"courtyard.json", {kCourtyard, equal_storeys(5, 3)}},
               {"rectangle.json", {kRectangle, equal_storeys(2, 3)}}};
  bool good = true;
  for (const auto &f : files) {
    good = dump_shape(Built(f.building).made(), (std::string(folder) + "/" + f.file).c_str()) && good;
  }
  return good;
}

} // namespace

int main(int argc, char **argv)
{
  if (argc == 3 && !strcmp(argv[1], "--dump")) {
    UT_CHECK(dump(argv[2]));
    return ut_test_end();
  }
  test_buildings();
  test_rows();
  test_levels();
  test_ids();
  test_depths();
  test_refusals();
  return ut_test_end();
}
