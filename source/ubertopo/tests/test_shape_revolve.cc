/* shape/: the op revolve, by hand and with random sections (docs/plans/2026-12-24-barriers-and-power-lines/ops.md).
 *
 *   test_shape_revolve                  all tests, with 200 random sections
 *   test_shape_revolve --cases N [SEED] N random sections from another start
 *   test_shape_revolve --hashes         prints the hashes that every compiler has to give, after a change
 *   test_shape_revolve --times          measures; nothing is compared with a limit
 *   test_shape_revolve --dump DIR       writes a pole and an insulator as JSON into the folder DIR
 *                                       (support/shape_dump.h) */

#include "support/proc_op_times.h"
#include "support/shape_dump.h"
#include "support/shape_random.h"
#include "support/shape_roofs.h"
#include "support/shape_sweeps.h"

#include "ubertopo/proc/text.h"

#include <cmath>
#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;
using shape::StepPoint;

namespace {

/** One section turned about the z axis, with its body after the full check. */
struct RevolveBench : PartBench {
  RevolveBench() : PartBench([](DefMaker &d) { return add_revolve(d, {}, 12); })
  {
  }
  void give(const SectionPoints &section, int64_t segments, bool closed = false)
  {
    set("d1", 1, section_list(section));
    set("d1", 1, flag_value(closed), Kind::Input, 1);
    set("d1", 2, whole(segments), Kind::Input, 1);
  }
  const Shape &of(const SectionPoints &section, int64_t segments)
  {
    give(section, segments);
    run_ok();
    return shape(0);
  }
  bool refuses(const SectionPoints &section, int64_t segments, const char *part, bool closed = false)
  {
    give(section, segments, closed);
    return fails(ErrorCode::OpFailed, part);
  }
};

const SectionPoints kCylinder = {{"a", 0, 0, "bottom"}, {"b", 0.5, 0, "side"}, {"c", 0.5, 2, "top"}, {"d", 0, 2, ""}};
/* The pole and the insulator of tests/dcc/proc_generators.h. */
const SectionPoints kPole = {{"a", 0, 0, "bottom"}, {"b", 0.15, 0, "pole"}, {"c", 0.09, 9, "top"}, {"d", 0, 9, ""}};
const SectionPoints kInsulator = {{"a", 0, 0, "bottom"},          {"b", 0.03, 0, "insulator"},
                                  {"c", 0.03, 0.05, "insulator"}, {"d", 0.07, 0.06, "insulator"},
                                  {"e", 0.03, 0.09, "insulator"}, {"f", 0.06, 0.1, "insulator"},
                                  {"g", 0.02, 0.14, "top"},       {"h", 0, 0.14, ""}};

/* The area of a polygon with that many corners on a circle with the radius 1. */
double polygon(int segments)
{
  return 0.5 * segments * std::sin(6.283185307179586 / segments);
}
/* Each side makes a frustum. Going up beside the axis adds, and going down takes away. */
double expected_volume(const SectionPoints &section, int segments)
{
  double sum = 0;
  for (size_t i = 0; i + 1 < section.size(); i++) {
    const SectionPoint &a = section[i], &b = section[i + 1];
    sum += (b.y - a.y) * (a.x * a.x + a.x * b.x + b.x * b.x) / 3;
  }
  return std::fabs(sum) * polygon(segments);
}
double surface_of(const Shape &s)
{
  double sum = 0;
  for (int face = 0; face < s.faces().size(); face++) {
    const std::array<double, 3> a = face_area(s, face);
    sum += std::sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]);
  }
  return sum;
}

using Steps = std::set<std::array<int32_t, 3>>;
Steps places_of(const Shape &s)
{
  Steps out;
  for (int i = 0; i < s.point_ids()->size(); i++) {
    const StepPoint &p = (*s.places())[i];
    out.insert({p.x, p.y, p.z});
  }
  return out;
}
/* Whether the points are the same ones after x and y have changed places or signs. */
bool is_symmetric(const Shape &s, bool eighths)
{
  const Steps all = places_of(s);
  Steps a, b, c;
  for (const auto &p : all) {
    a.insert({-p[0], p[1], p[2]});
    b.insert({p[0], -p[1], p[2]});
    c.insert({p[1], p[0], p[2]});
  }
  return a == all && b == all && (!eighths || c == all);
}

/* ---- By hand ---- */

void test_by_hand()
{
  RevolveBench b;
  const Shape &cylinder = b.of(kCylinder, 8);
  UT_CHECK(is_text(size_text(cylinder), "1 bottom 8 side 1 top, 16 points") && all_differ(cylinder));
  UT_CHECK(near(volume_of(cylinder), 2 * std::sqrt(0.5), 1e-3) && b.whole_number(2) == 0);
  UT_CHECK(near(area_of(cylinder, "bottom"), std::sqrt(0.5), 1e-3));
  UT_CHECK(is_symmetric(cylinder, true) && b.body(1).k.regions.live_count() == 2);
  UT_CHECK(is_text(points_text(cylinder, 1, 0, true), "4096,0,0 2896,2896,0 2896,2896,16384 4096,0,16384"));
  UT_CHECK(is_text(points_text(cylinder, 0, 0, true).substr(0, 12), "2896,-2896,0"));
  /* the end's front looks down, and the columns say which side and which segment it is */
  UT_CHECK(face_area(cylinder, 0)[2] < 0 && face_area(cylinder, 9)[2] > 0);
  UT_CHECK(is_text(cell_text(cylinder, 3, shape::kSideColumn), "b") && cylinder.number(3) == 2);
  UT_CHECK(is_text(cell_text(cylinder, 9, shape::kSideColumn), "c") && cylinder.number(9) == 0);
  for (int face = 0; face < cylinder.faces().size(); face++) {
    UT_CHECK(cylinder.side(face, 0) == PersistentId() && cylinder.side(face, 1) == (*cylinder.spaces().ids())[0]);
  }

  /* a tip instead of an end; three segments are the fewest */
  const Shape &cone = b.of({{"a", 0, 0}, {"b", 1, 0}, {"c", 0, 3}}, 3);
  UT_CHECK(is_text(size_text(cone), "4 side, 4 points") && near(volume_of(cone), polygon(3), 1e-3));
  const Shape &spindle = b.of({{"a", 0, -1}, {"b", 1, 0}, {"c", 0, 1}}, 256);
  UT_CHECK(is_text(size_text(spindle), "512 side, 258 points") && is_symmetric(spindle, true));
  UT_CHECK(near(volume_of(spindle), polygon(256) * 2 / 3, 1e-3));

  /* inwards at one height, and a hollow below */
  const Shape &step = b.of({{"a", 0, 0}, {"b", 1, 0}, {"c", 1, 1}, {"d", 0.5, 1}, {"e", 0.5, 2}, {"f", 0, 2}}, 12);
  UT_CHECK(is_text(size_text(step), "38 side, 48 points") && near(volume_of(step), 3 * 1.25, 2e-3));
  UT_CHECK(b.whole_number(2) == 0 && is_symmetric(step, false));
  const Shape &hollow = b.of({{"a", 0, 0.5}, {"b", 1, 0}, {"c", 1, 1}, {"d", 0, 1}}, 12);
  UT_CHECK(near(volume_of(hollow), 3 * (1 - 0.5 / 3), 2e-3));
}

/* A section from the top to the bottom makes the same solid. */
void test_direction()
{
  RevolveBench b, c;
  for (const SectionPoints &section : {kCylinder, kPole, kInsulator}) {
    SectionPoints back;
    for (int i = int(section.size()) - 1; i >= 0; i--) {
      back.push_back(section[i]);
      back.back().name = i > 0 ? section[i - 1].name : "";
    }
    const Shape &up = b.of(section, 16), &down = c.of(back, 16);
    UT_CHECK(volume_of(up) > 0 && near(volume_of(up), volume_of(down), 1e-12));
    UT_CHECK(is_text(size_text(up), size_text(down).c_str()) && places_of(up) == places_of(down));
  }
}

/* The parts of a power line. */
void test_parts()
{
  RevolveBench b;
  const Shape &pole = b.of(kPole, 12);
  UT_CHECK(is_text(size_text(pole), "1 bottom 12 pole 1 top, 24 points"));
  UT_CHECK(near(volume_of(pole), 3 * 9 * (0.15 * 0.15 + 0.15 * 0.09 + 0.09 * 0.09) / 3, 1e-3));
  const Shape &insulator = b.of(kInsulator, 16);
  UT_CHECK(is_text(size_text(insulator), "1 bottom 80 insulator 1 top, 96 points") && is_symmetric(insulator, true));
}

void test_refusals()
{
  RevolveBench b;
  UT_CHECK(b.refuses(kCylinder, 12,
                     "revolve: the section is closed, but it has to be a line from the axis to the axis; section.make "
                     "makes one with closed = false",
                     true));
  UT_CHECK(b.refuses(kCylinder, 2, "revolve: there are 2 segments, but it takes from 3 to 256"));
  UT_CHECK(b.refuses(kCylinder, 257, "there are 257 segments"));
  UT_CHECK(b.refuses(kCylinder, -9000000000, "there are -9000000000 segments"));
  UT_CHECK(b.refuses({{"a", 0, 0}, {"b", 0, 1}}, 12, "revolve: the section has no corner beside the axis"));
  UT_CHECK(b.refuses({{"a", 0.1, 0}, {"b", 1, 0}, {"c", 0, 1}}, 12,
                     "revolve: the corner \"a\" is at x = 0.1, but the section has to start on the axis, at 0"));
  UT_CHECK(b.refuses({{"a", 0, 0}, {"b", 1, 0}, {"c", 0.1, 1}}, 12,
                     "the corner \"c\" is at x = 0.1, but the section has to end on the axis, at 0"));
  constexpr const char *kBeside = "but between its ends the section has to be beside the axis, above 0";
  UT_CHECK(b.refuses({{"a", 0, 0}, {"b", 1, 0}, {"c", 0, 1}, {"d", 1, 1}, {"e", 0, 2}}, 12, kBeside));
  UT_CHECK(b.refuses({{"a", 0, 0}, {"b", -1, 0}, {"c", 0, 1}}, 12, "the corner \"b\" is at x = -1, but between"));
  /* neighbours in a ring have to be 8 steps apart */
  UT_CHECK(
      b.refuses({{"a", 0, 0}, {"b", 0.03, 0}, {"c", 0, 1}}, 256,
                "the corner \"b\" is at x = 0.03, which is too close to the axis for 256 segments: it has to be at "
                "least 0.03979"));
  b.of({{"a", 0, 0}, {"b", 0.03979, 0}, {"c", 0, 1}}, 256);
  UT_CHECK(b.refuses({{"a", 0, 0}, {"b", 1, 0}, {"c", 0, 9000}}, 12,
                     "revolve: the corner \"c\" is more than 8192 m from the origin"));
  UT_CHECK(b.refuses({{"a", 0, 0}, {"b", 9000, 0}, {"c", 0, 1}}, 12, "the corner \"b\" is more than 8192 m"));
}

/* Openings in the sides of a square column, and the refusals for shapes without upright rectangles and roofs. */
void test_other_ops()
{
  const auto cut = [](double top) {
    return PartBench([top](DefMaker &d) {
      const SectionPoints section = {{"a", 0, 0, "end"}, {"b", 4, 0, "wall"}, {"c", top, 3, "end"}, {"d", 0, 3, ""}};
      const std::string shape = add_revolve(d, section, 4);
      return d.add("face.openings",
                   {{"shape", shape}, {"openings", add_grid(d, shape, Ground::Windows)}, {"depth", number(0.1)}});
    });
  };
  PartBench niches = cut(4);
  niches.run_ok();
  UT_CHECK(is_text(size_text(niches.shape(0)), "2 end 4 pane 16 reveal 4 wall, 40 points"));
  UT_CHECK(cut(3).fails(ErrorCode::OpFailed,
                        "in the face \"wall\" of the side \"b\" (row 1), which isn't an upright rectangle"));
  PartBench roofed([](DefMaker &d) { return add_roof(d, add_revolve(d, kPole, 12), kGable, 1); });
  UT_CHECK(roofed.fails(ErrorCode::OpFailed, "roof.pitched: no face has the class \"roof\""));
}

void test_ids()
{
  RevolveBench b, c;
  const Shape &a = b.of(kCylinder, 8);
  UT_CHECK(is_text(kept_text(a, c.of(kCylinder, 8)), "10 faces, 16 points"));
  /* another size */
  SectionPoints wide = kCylinder;
  wide[1].x = wide[2].x = 0.7;
  UT_CHECK(is_text(kept_text(a, c.of(wide, 8)), "10 faces, 16 points"));
  /* a corner more leaves the other sides */
  wide = kCylinder;
  wide.insert(wide.begin() + 2, {"m", 0.6, 1});
  UT_CHECK(is_text(kept_text(a, c.of(wide, 8)), "10 faces, 16 points"));
  /* more segments: the first ones keep their names, though they are elsewhere */
  UT_CHECK(is_text(kept_text(a, c.of(kCylinder, 12)), "10 faces, 16 points"));

  DefMaker d(sweep_table(), "d1");
  const std::string shape = add_revolve(d, kCylinder, 8);
  d.out("shape", shape);
  PartBench depths;
  use_two_depths(depths, d, {"shape"});
  depths.run_ok();
  UT_CHECK(is_text(kept_text(depths.shape(0), depths.shape(1)), "0 faces, 0 points"));
  UT_CHECK(same_but_ids(depths.shape(0).spaces(), depths.shape(1).spaces()));
  UT_CHECK(depths.shape(0).faces().draw_keys()->hash() == depths.shape(1).faces().draw_keys()->hash());
}

/* ---- Random sections ---- */

/* A section of 3 to 10 corners that goes up or in and out, with corners inwards at one height, or up and down. */
SectionPoints random_section(ShapeRandom &r)
{
  const int count = 1 + r.below(8);
  SectionPoints out = {{"first", 0, r.in(-1, 1)}};
  double y = r.chance(0.5) ? out[0].y : r.in(-1, 1);
  for (int i = 0; i < count; i++) {
    out.push_back({"c" + std::to_string(i), r.chance(0.1) ? r.in(0.003, 0.05) : r.in(0.05, 2), y});
    y += r.chance(0.3) ? 0 : r.chance(0.1) ? r.in(-0.3, 0) : r.in(0.01, 1);
  }
  out.push_back({"last", 0, r.chance(0.5) ? out.back().y : y + r.in(-0.2, 0.5)});
  if (r.chance(0.5)) {
    std::reverse(out.begin(), out.end());
  }
  return out;
}

void test_random(int count, uint64_t from)
{
  RevolveBench b;
  int made = 0, bent = 0, no_section = 0, refused = 0, wrong = 0;
  for (int i = 0; i < count; i++) {
    ShapeRandom r(from + uint64_t(i));
    const SectionPoints section = random_section(r);
    const int segments = r.chance(0.3) ? 8 * (1 + r.below(6)) : 3 + r.below(62);
    b.give(section, segments);
    bool good = b.attempt();
    if (good) {
      const Shape &s = b.shape(0);
      made++;
      bent += b.whole_number(2) > 0;
      const double volume = volume_of(s), want = expected_volume(section, segments);
      good = all_differ(s) && std::fabs(volume - want) <= surface_of(s) * shape::kStep;
      good = good && (segments % 4 != 0 || is_symmetric(s, segments % 8 == 0));
    }
    else {
      const std::string message = b.r.error.describe().c_str();
      const bool by_section = message.find("section.make: ") != std::string::npos;
      by_section ? no_section++ : refused++;
      good = by_section || message.find("which is too close to the axis for") != std::string::npos;
    }
    if (!good) {
      fprintf(stderr, "  case %llu, %d segments: %s\n", (unsigned long long)(from + uint64_t(i)), segments,
              b.r.error.describe().c_str());
      wrong++;
    }
  }
  UT_CHECK(wrong == 0 && made > count / 3);
  printf("  %d sections: %d turned (%d with faces that aren't exactly flat), %d refused, %d no section, %d wrong\n",
         count, made, bent, refused, no_section, wrong);
}

/* ---- Pictures, times, hashes ---- */

bool dump(const char *folder)
{
  RevolveBench b;
  const std::string to = std::string(folder) + "/";
  const bool pole = dump_shape(b.of(kPole, 12), (to + "pole.json").c_str());
  return dump_shape(b.of(kInsulator, 16), (to + "insulator.json").c_str()) && pole;
}

void print_times()
{
  for (const int segments : {12, 64}) {
    OpTimer revolve("revolve", sweep_table());
    DefMaker d(revolve.table(), "d1");
    const std::string section = add_section(d, kInsulator, false);
    const std::string made = d.add("timed", {{"section", section}, {"segments", whole(segments)}});
    d.out("shape", made);
    revolve.print(d, made, ("8 corners, " + std::to_string(segments) + " segments").c_str());
  }
}

const char *const kHashes[] = {
    "aed6c215ae5e111c29d0bb79475f907b",
    "61e403972e9ce2a1abde261aaed16b48",
};

/* With segments whose angles need sines and cosines from all parts of a turn. */
std::vector<std::string> all_hashes()
{
  std::vector<std::string> out;
  for (const int segments : {16, 37}) {
    RevolveBench b;
    b.of(kInsulator, segments);
    string text;
    append_hash(text, b.r.outputs[0].hash());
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
  if (argc == 2 && !strcmp(argv[1], "--times")) {
    print_times();
    return ut_test_end();
  }
  if (argc == 3 && !strcmp(argv[1], "--dump")) {
    UT_CHECK(dump(argv[2]));
    return ut_test_end();
  }
  test_by_hand();
  test_direction();
  test_parts();
  test_refusals();
  test_ids();
  test_other_ops();
  test_random(200, 1);
  test_hashes();
  return ut_test_end();
}
