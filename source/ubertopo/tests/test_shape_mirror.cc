/* shape/: the op shape.mirror, by hand and with random shapes (docs/plans/2026-12-24-barriers-and-power-lines/ops.md).
 *
 *   test_shape_mirror                  all tests, with 200 random shapes
 *   test_shape_mirror --cases N [SEED] N random shapes from another start
 *   test_shape_mirror --hashes         prints the hashes that every compiler has to give, after a change
 *   test_shape_mirror --dump DIR       writes a cross arm as JSON into the folder DIR (support/shape_dump.h) */

#include "support/shape_dump.h"
#include "support/shape_random_sections.h"

#include "ubertopo/proc/text/text.h"

#include <cmath>
#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;
using shape::StepPoint;

namespace {

using Make = std::function<std::string(DefMaker &)>;

/** What @p make makes (the output 0), its mirror images (1) and their body after the full check (2). */
struct MirrorBench : PartBench {
  MirrorBench(const Make &make, const std::vector<const char *> &planes)
  {
    DefMaker d(*table, "d1");
    const std::string half = make(d);
    std::string shape = half;
    for (const char *plane : planes) {
      shape = add_mirror(d, shape, plane);
    }
    d.out("shape", half);
    d.out("shape", shape);
    d.out("body", add_finish(d, shape, true));
    use_defs(*this, {&d});
  }
};

/* The outline has two corners at x = 0. */
Make building(const Outline &outline, const Storeys &storeys, double base = 0)
{
  return [=](DefMaker &d) { return add_building(d, {outline, storeys, base}); };
}
const Outline kHalfArm = {{"a", 0, -0.06}, {"b", 1.2, -0.04}, {"c", 1.2, 0.04}, {"d", 0, 0.06}};
const Outline kQuarter = {{"a", 0, 0}, {"b", 1, 0}, {"c", 1, 2}, {"d", 0, 2}};

/* How many faces have each text in the column `half`. */
std::string halves_text(const Shape &s)
{
  return counts_text(s.faces(), "half");
}
int count_in_plane(const Shape &s, int axis)
{
  int count = 0;
  for (int face = 0; face < s.faces().size(); face++) {
    bool flat = true;
    for (int i = 0; i < s.loops()->loops_of(face); i++) {
      std::string points = points_text(s, face, i, true) + " ";
      for (size_t from = 0, to; (to = points.find(' ', from)) != std::string::npos; from = to + 1) {
        int p[3] = {};
        sscanf(points.c_str() + from, "%d,%d,%d", &p[0], &p[1], &p[2]);
        flat = flat && p[axis] == 0;
      }
    }
    count += flat;
  }
  return count;
}

/* ---- By hand ---- */

void test_cross_arm()
{
  MirrorBench b(building(kHalfArm, {{0, 0.12}}), {"yz"});
  b.run_ok();
  const Shape &half = b.shape(0), &arm = b.shape(1);
  UT_CHECK(is_text(size_text(half), "1 floor 1 roof 4 wall, 8 points"));
  UT_CHECK(is_text(size_text(arm), "2 floor 2 roof 6 wall, 12 points") && all_differ(arm));
  UT_CHECK(is_text(halves_text(arm), "5  5 yz"));
  UT_CHECK(near(volume_of(arm), 2.4 * 0.1 * 0.12, 1e-4) && near(volume_of(arm), 2 * volume_of(half), 1e-12));
  UT_CHECK(b.body(2).k.regions.live_count() == 2);
  /* what the half has keeps its ids and draw keys, but for the face in the plane */
  UT_CHECK(is_text(kept_text(half, arm), "5 faces, 8 points"));
  UT_CHECK((*arm.spaces().ids())[0] == (*half.spaces().ids())[0]);
  /* the image of a wall runs the other way round, and says which wall it was */
  const int wall = find_face(half, "wall a 0");
  UT_CHECK(is_text(points_text(half, wall, 0, true), "0,-492,0 9830,-328,0 9830,-328,983 0,-492,983"));
  int images = 0;
  for (int face = 0; face < arm.faces().size(); face++) {
    if (face_name(arm, face) == "wall a 0" && cell_text(arm, face, "half") == "yz") {
      images++;
      UT_CHECK(is_text(points_text(arm, face, 0, true), "0,-492,0 0,-492,983 -9830,-328,983 -9830,-328,0"));
      UT_CHECK(face_area(arm, face)[1] < 0 && arm.side(face, 1) == (*arm.spaces().ids())[0]);
    }
  }
  UT_CHECK(images == 1);
}

/* A quarter becomes a whole, and the four parts can be told apart. */
void test_twice()
{
  MirrorBench b(building(kQuarter, {{0, 3}}), {"yz", "zx"});
  b.run_ok();
  const Shape &s = b.shape(1);
  UT_CHECK(is_text(size_text(s), "4 floor 4 roof 8 wall, 18 points") && all_differ(s));
  UT_CHECK(is_text(halves_text(s), "4  4 yz 4 yz zx 4 zx") && volume_of(s) == 2 * 4 * 3);
  /* downwards: the storey on the plane becomes one with its image, and the one above gets another */
  MirrorBench down(building(kQuarter, equal_storeys(2, 3)), {"xy"});
  down.run_ok();
  const Shape &t = down.shape(1);
  UT_CHECK(is_text(size_text(t), "2 floor 2 roof 16 wall, 20 points, 3 spaces") && all_differ(t));
  UT_CHECK(volume_of(t) == 2 * 2 * 6 && down.body(2).k.regions.live_count() == 4);
}

/* A shape that lies on the other side of the plane, and one that touches it only with an edge or a corner. */
void test_places()
{
  Outline left = kHalfArm;
  for (OutlineCorner &c : left) {
    c.x = -c.x;
  }
  std::reverse(left.begin(), left.end());
  MirrorBench b(building(left, {{0, 0.12}}), {"yz"});
  b.run_ok();
  UT_CHECK(is_text(size_text(b.shape(1)), "2 floor 2 roof 6 wall, 12 points"));
  MirrorBench edge(building({{"a", 0, 0}, {"b", 2, -1}, {"c", 2, 1}}, {{0, 3}}), {"yz"});
  edge.run_ok();
  UT_CHECK(is_text(size_text(edge.shape(1)), "2 floor 2 roof 6 wall, 10 points, 2 spaces") &&
           all_differ(edge.shape(1)));
  UT_CHECK(edge.body(2).k.regions.live_count() == 3);
  /* a cone that stands on its tip */
  const SectionPoints cone = {{"a", 0, 0}, {"b", 1, 2}, {"c", 0, 2}};
  MirrorBench tip([&](DefMaker &d) { return add_revolve(d, cone, 12); }, {"xy"});
  tip.run_ok();
  UT_CHECK(is_text(size_text(tip.shape(1)), "26 side, 25 points, 2 spaces"));
}

/* A sheet has no space. Its fronts are at the left of the path, and those of the image at its right. */
void test_sheet()
{
  const Make gate = [](DefMaker &d) {
    return add_sweep(d, {sheet(2), {{"p", 0, 0}, {"q", 10, 0}, {"r", 10, 5}}, false});
  };
  MirrorBench b(gate, {"yz"});
  b.run_ok();
  const Shape &s = b.shape(1);
  UT_CHECK(is_text(size_text(s), "4 sheet, 10 points, 0 spaces") && is_text(halves_text(s), "2  2 yz"));
  const std::array<double, 3> right = face_area(s, face_of(s, "low", "p", 0, "")),
                              left = face_area(s, face_of(s, "low", "p", 0, "yz"));
  UT_CHECK(near(right[1], 20, 1e-9) && near(left[1], 20, 1e-9) && right[0] == 0 && left[0] == 0);
  const std::array<double, 3> end = face_area(s, face_of(s, "low", "q", 0, "yz"));
  UT_CHECK(near(end[0], 10, 1e-9) && near(end[1], 0, 1e-9));
}

/* Columns that a graph has added are there in both halves, and the row of a wall says where it is. */
void test_columns()
{
  const Make arm = [](DefMaker &d) {
    const std::string shape = add_building(d, {kHalfArm, {{0, 0.12}}});
    std::string rows = d.add("shape.faces", {{"shape", shape}});
    rows = set_column(d, rows, "note", get_column(d, rows, "height"));
    return d.add("shape.set_faces", {{"shape", shape}, {"faces", rows}});
  };
  MirrorBench b(arm, {"yz"});
  b.run_ok();
  const Shape &half = b.shape(0), &s = b.shape(1);
  UT_CHECK(is_text(names_text(s.faces()), "back class corner fills front half material note number storey thickness"));
  for (int face = 0; face < s.faces().size(); face++) {
    const int old = find_face(half, face_name(s, face).c_str());
    UT_CHECK(s.faces().find("note") && s.faces().find("note")->number(face) == half.faces().find("note")->number(old));
  }
}

/* ---- Refusals ---- */

void test_refusals()
{
  const auto refuses = [](const Make &make, const std::vector<const char *> &planes, const char *part) {
    return MirrorBench(make, planes).fails(ErrorCode::OpFailed, part);
  };
  UT_CHECK(
      refuses([](DefMaker &d) { return d.add("shape.empty", {}); }, {"yz"}, "shape.mirror: the shape has no faces"));
  Outline moved = kQuarter;
  for (OutlineCorner &c : moved) {
    c.x -= 0.25;
  }
  UT_CHECK(refuses(
      building(moved, {{0, 3}}), {"yz"},
      "shape.mirror: the shape is on both sides of the plane yz: the face \"floor\" of storey 0 (row 0) reaches to x "
      "= -0.25, and the face \"floor\" of storey 0 (row 0) reaches to x = 0.75"));
  UT_CHECK(
      refuses(building(kQuarter, {{0, 3}}, -1), {"xy"},
              "the shape is on both sides of the plane xy: the face \"floor\" of storey 0 (row 0) reaches to z = -1, "
              "and the face \"wall\" at the corner \"a\" of storey 0 (row 1) reaches to z = 2"));
  for (OutlineCorner &c : moved) {
    c.y += 0.5;
  }
  UT_CHECK(refuses(building(moved, {{0, 3}}), {"zx"},
                   "shape.mirror: the shape doesn't touch the plane zx: its nearest point is at y = 0.5"));
  /* once more at the same plane: now it is on both sides */
  UT_CHECK(refuses(building(kQuarter, {{0, 3}}), {"yz", "yz"}, "the shape is on both sides of the plane yz"));
  const auto fence = [](bool level) {
    return [=](DefMaker &d) {
      return add_sweep(
          d,
          {{{"a", level ? -1.0 : 0, 0}, {"b", level ? 1.0 : 0, level ? 0 : 1.0}}, {{"p", 0, 0}, {"q", 0, 9}}, false});
    };
  };
  UT_CHECK(refuses(fence(false), {"yz"}, "shape.mirror: all faces of the shape lie in the plane yz"));
  UT_CHECK(refuses(fence(true), {"xy"}, "all faces of the shape lie in the plane xy"));
  /* a graph's own column with that name */
  const Make named = [](DefMaker &d) {
    const std::string shape = add_building(d, {kHalfArm, {{0, 0.12}}});
    std::string rows = d.add("shape.faces", {{"shape", shape}});
    rows = set_column(d, rows, "half", get_column(d, rows, "height"));
    return d.add("shape.set_faces", {{"shape", shape}, {"faces", rows}});
  };
  UT_CHECK(refuses(named, {"yz"},
                   "shape.mirror: the faces have the column \"half\" with values of the type float, but this op writes "
                   "strings there"));

  /* faces that no op of a graph makes like that */
  const auto changed = [&](const char *plane, ShapeChange change, const char *part) {
    MirrorBench b([](DefMaker &d) { return d.add("test.change", {{"shape", d.add("shape.empty", {})}}); }, {plane});
    b.change_with(2, std::move(change));
    return b.fails(ErrorCode::OpFailed, part);
  };
  UT_CHECK(changed(
      "yz",
      [](shape::ShapeMaker &m, const Shape &) {
        const PersistentId space = test_id("space");
        m.add_space(space, {}, {"room"});
        add_sheet(m, "wall", {at(0, 0, 0), at(0, 1, 0), at(0, 1, 1), at(0, 0, 1)}, space, {});
        add_sheet(m, "wing", {at(0, 0, 0), at(-1, 0, 0), at(-1, 0, 1), at(0, 0, 1)}, {}, {});
      },
      "shape.mirror: the face \"wall\" (row 0) lies in the plane yz and has a space on the side where the shape has "
      "nothing"));
  UT_CHECK(changed(
      "yz",
      [](shape::ShapeMaker &m, const Shape &) {
        add_sheet(m, "sail", {at(0, 0, 0), at(1, -4, 1.5), at(0, 0, 3), at(1, 4, 1.5)});
      },
      "shape.mirror: the face \"sail\" (row 0) is bent, and the fold inside it lies in the plane yz, where its mirror "
      "image would touch it"));
}

/* ---- Ids ---- */

void test_ids()
{
  const Make arm = building(kHalfArm, {{0, 0.12}});
  MirrorBench a(arm, {"yz"});
  a.run_ok();
  Outline wide = kHalfArm;
  wide[1].x = wide[2].x = 1.5;
  MirrorBench b(building(wide, {{0, 0.12}}), {"yz"});
  b.run_ok();
  UT_CHECK(is_text(kept_text(a.shape(1), b.shape(1)), "10 faces, 12 points"));

  DefMaker d(sweep_table(), "d1");
  const std::string shape = add_mirror(d, arm(d), "yz");
  d.out("shape", shape);
  PartBench depths;
  use_two_depths(depths, d, {"shape"});
  depths.run_ok();
  UT_CHECK(is_text(kept_text(depths.shape(0), depths.shape(1)), "0 faces, 0 points"));
  UT_CHECK(same_but_ids(depths.shape(0).spaces(), depths.shape(1).spaces()));
  UT_CHECK(depths.shape(0).faces().draw_keys()->hash() == depths.shape(1).faces().draw_keys()->hash());
}

/* ---- Random shapes ---- */

struct RandomShape {
  Make make;
  int axis;
  std::string kind;
};
/* A sweep that starts in an upright plane or stands on the level one, or a turned section. */
RandomShape random_shape(ShapeRandom &r)
{
  if (r.chance(0.25)) {
    SectionPoints section = {{"first", 0, 0}};
    const int count = 1 + r.below(5);
    double y = r.chance(0.5) ? 0 : r.in(0.05, 1);
    for (int i = 0; i < count; i++) {
      section.push_back({"c" + std::to_string(i), r.in(0.05, 2), y});
      y += r.chance(0.2) ? 0 : r.in(0.02, 1);
    }
    section.push_back({"last", 0, y});
    const int segments = 3 + r.below(20);
    const bool below = r.chance(0.5);
    if (below) {
      for (SectionPoint &c : section) {
        c.y = -c.y;
      }
    }
    return {[=](DefMaker &d) { return add_revolve(d, section, segments); }, 2, "revolved"};
  }
  Swept s;
  std::string kind;
  s.section = random_section(r, s.closed, kind);
  if (r.chance(0.5)) {
    /* on the level plane */
    const int count = 2 + r.below(4);
    double heading = r.in(0, 6), x = 0, y = 0;
    for (int i = 0; i < count; i++) {
      s.path.push_back({"p" + std::to_string(i), x, y, 0});
      x += 6 * std::cos(heading);
      y += 6 * std::sin(heading);
      heading += r.in(-1, 1);
    }
    return {[=](DefMaker &d) { return add_sweep(d, s); }, 2, kind + ", level"};
  }
  /* away from an upright plane, and sometimes back to it */
  const int axis = r.below(2), count = 2 + r.below(4);
  const double side = r.chance(0.5) ? 1 : -1;
  s.path.push_back({"start", 0, 0, 0});
  s.path.push_back({"next", 3, 0, r.in(-0.5, 0.5)});
  for (int i = 0; i < count - 2; i++) {
    s.path.push_back({"p" + std::to_string(i), r.in(3, 8), (i + 1) * 5.0, r.in(-1, 1)});
  }
  if (count > 2 && r.chance(0.5)) {
    s.path.push_back({"before", 3, count * 5.0, r.in(-1, 1)});
    s.path.push_back({"end", 0, count * 5.0, r.in(-1, 1)});
  }
  for (PathPoint &p : s.path) {
    p.x *= side;
    if (axis == 1) {
      std::swap(p.x, p.y);
    }
  }
  return {[=](DefMaker &d) { return add_sweep(d, s); }, axis, kind + ", upright"};
}

void test_random(int count, uint64_t from)
{
  constexpr const char *kPlanes[] = {"yz", "zx", "xy"};
  int made = 0, joined = 0, wrong = 0;
  std::map<std::string, int> refused;
  for (int i = 0; i < count; i++) {
    ShapeRandom r(from + uint64_t(i));
    const RandomShape random = random_shape(r);
    MirrorBench b(random.make, {kPlanes[random.axis]});
    bool good = b.attempt();
    if (good) {
      const Shape &half = b.shape(0), &s = b.shape(1);
      const int flat = count_in_plane(half, random.axis);
      made++;
      joined += flat > 0;
      good =
          all_differ(s) && s.faces().size() == 2 * (half.faces().size() - flat) && count_in_plane(s, random.axis) == 0;
      if (half.spaces().size() == 1) {
        good = good && s.spaces().size() == (flat > 0 ? 1 : 2) &&
               std::fabs(volume_of(s) - 2 * volume_of(half)) <= 1e-9 * (1 + volume_of(s));
      }
    }
    else {
      const std::string message = b.r.error.describe().c_str();
      const size_t at = message.find(": ", message.find(')'));
      const std::string reason = message.substr(at + 2, 38);
      refused[reason.compare(0, 12, "section.make") == 0 ? "section.make" : reason]++;
      good = message.find("body.finish") == std::string::npos;
    }
    if (!good) {
      fprintf(stderr, "  case %llu, %s: %s\n", (unsigned long long)(from + uint64_t(i)), random.kind.c_str(),
              b.r.error.describe().c_str());
      wrong++;
    }
  }
  UT_CHECK(wrong == 0 && made > count / 2);
  printf("  %d shapes: %d mirrored (%d with a face in the plane), %d wrong\n", count, made, joined, wrong);
  for (const auto &[text, number] : refused) {
    printf("    refused, %s...: %d\n", text.c_str(), number);
  }
}

/* ---- Pictures and hashes ---- */

bool dump(const char *folder)
{
  MirrorBench b(building(kHalfArm, {{0, 0.12}}), {"yz"});
  b.run_ok();
  return dump_shape(b.shape(1), (std::string(folder) + "/cross_arm.json").c_str());
}

const char *const kHashes[] = {
    "3960c7e2cc66eddafc6eaddf12022cb6",
    "8f967c1d5cd9844a24ef72b9a9e09c1b",
};

/* A quarter on a slope, with triangles. */
std::vector<std::string> all_hashes()
{
  const PathPoints path = {{"p", 0, 0, 0}, {"q", 7, 0, 0.7}, {"r", 11, 6.4, 1.1}};
  MirrorBench b([&](DefMaker &d) { return add_sweep(d, {noise_wall(2.7), path}); }, {"yz"});
  b.run_ok();
  std::vector<std::string> out;
  for (const int output : {1, 2}) {
    string text;
    append_hash(text, b.r.outputs[output].hash());
    out.push_back(text.c_str());
  }
  return out;
}
void test_hashes()
{
  const std::vector<std::string> got = all_hashes();
  UT_CHECK(got.size() == std::size(kHashes));
  for (size_t i = 0; i < got.size() && i < std::size(kHashes); i++) {
    UT_CHECK(is_text(got[i], kHashes[i]));
  }
}

} // namespace

int main(int argc, char **argv)
{
  if (argc >= 3 && !strcmp(argv[1], "--cases")) {
    test_random(atoi(argv[2]), argc > 3 ? strtoull(argv[3], nullptr, 10) : 1);
    return ut_test_end();
  }
  if (argc == 2 && !strcmp(argv[1], "--hashes")) {
    for (const std::string &h : all_hashes()) {
      printf("    \"%s\",\n", h.c_str());
    }
    return ut_test_end();
  }
  if (argc == 3 && !strcmp(argv[1], "--dump")) {
    UT_CHECK(dump(argv[2]));
    return ut_test_end();
  }
  test_cross_arm();
  test_twice();
  test_places();
  test_sheet();
  test_columns();
  test_refusals();
  test_ids();
  test_random(200, 1);
  test_hashes();
  return ut_test_end();
}
