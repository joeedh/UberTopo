/* shape/: the type `section`, and the ops section.make and sweep (docs/plans/2026-12-24-barriers-and-power-lines/
 * ops.md). test_shape_sweep_random.cc has random sections and paths.
 *
 *   test_shape_sweep             all tests
 *   test_shape_sweep --hashes    prints the hashes that every compiler has to give, after a change
 *   test_shape_sweep --times     measures; nothing is compared with a limit
 *   test_shape_sweep --dump DIR  writes a wall and a fence as JSON into the folder DIR (support/shape_dump.h) */

#include "support/proc_op_times.h"
#include "support/proc_sizes.h"
#include "support/shape_dump.h"
#include "support/shape_roofs.h"
#include "support/shape_saved.h"
#include "support/shape_sweeps.h"

#include "ubertopo/proc/text/text.h"

#include <cmath>
#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;
using shape::Section;

namespace {

/* ---- Sections ---- */

/** One section, the output 0. */
struct SectionBench : PartBench {
  SectionBench()
  {
    DefMaker d(*table, "d1");
    d.out("section", add_section(d, {}, true));
    use_defs(*this, {&d});
  }
  void give(const SectionPoints &corners, bool closed)
  {
    set("d1", 1, section_list(corners));
    set("d1", 1, flag_value(closed), Kind::Input, 1);
  }
  const Section &of(const SectionPoints &corners, bool closed)
  {
    give(corners, closed);
    run_ok();
    return value<Section>(0, shape::kSectionType);
  }
  bool refuses(const SectionPoints &corners, bool closed, const char *part)
  {
    give(corners, closed);
    return fails(ErrorCode::OpFailed, part);
  }
};

/* `a 0,0 wall b 1,0 top open` */
std::string section_text(const Section &s)
{
  string out;
  for (int i = 0; i < s.size(); i++) {
    append(out, s.key(i));
    append(out, " ");
    append_float(out, s.x(i));
    append(out, ",");
    append_float(out, s.y(i));
    append(out, " ");
    append(out, s.name(i));
    append(out, " ");
  }
  append(out, s.closed() ? "closed" : "open");
  return out.c_str();
}

void test_section()
{
  SectionBench b;
  const Section &closed = b.of(block(0.5, 3), true);
  UT_CHECK(is_text(section_text(closed), "a 0.25,0 left b 0.25,3 top c -0.25,3 right d -0.25,0 bottom closed"));
  UT_CHECK(closed.sides() == 4 && closed.end(3) == 0);
  const Section &open = b.of(sheet(2), false);
  UT_CHECK(is_text(section_text(open), "low 0,0 sheet high 0,2  open") && open.sides() == 1 && open.end(0) == 1);
  /* both directions are right, no -0, and 1 cm also where rounding makes a little less of it */
  SectionPoints back = block(0.5, 3);
  std::reverse(back.begin(), back.end());
  UT_CHECK(
      is_text(section_text(b.of(back, true)), "d -0.25,0 bottom c -0.25,3 right b 0.25,3 top a 0.25,0 left closed"));
  UT_CHECK(!std::signbit(b.of({{"a", -0.0, 5}, {"b", 0, 5.01}}, false).x(0)) && 5.01 - 5.0 < 0.01);
  /* an open one may have its ends anywhere beside the rest */
  b.of({{"a", 0, 0}, {"b", 1, 0}, {"c", 1, 1}, {"d", 0, 0.01}}, false);

  /* linked corners come first */
  DefMaker d(sweep_table(), "d1");
  const std::string first =
      d.add("section_corner.add", {{"key", text_value("first")}, {"x", number(-1)}, {"y", number(1)}});
  d.out("section", d.add("section.make", {{"before", first}, {"corners", section_list({{"a", 0, 0}, {"b", 1, 0}})}}));
  PartBench linked({&d});
  linked.run_ok();
  UT_CHECK(
      is_text(section_text(linked.value<Section>(0, shape::kSectionType)), "first -1,1  a 0,0 side b 1,0 side closed"));
}

void test_section_refusals()
{
  SectionBench b;
  UT_CHECK(b.refuses({{"a", 0, 0}, {"b", 1, 0}}, true, "section.make: a closed section needs at least three corners"));
  UT_CHECK(b.refuses({{"a", 0, 0}}, false, "section.make: a section needs at least two corners"));
  UT_CHECK(b.refuses({{"a", 0, 0}, {"", 1, 0}}, false, "section.make: a corner has an empty key"));
  UT_CHECK(b.refuses({{"a", 0, 0}, {"b", 1, 0}, {"a", 1, 1}}, false, "entries 0 and 2 have the key \"a\""));
  UT_CHECK(b.refuses({{"a", 0, 0}, {"b", 1e8, 0}}, false, "section.make: the corner \"b\" is more than 67108864 m"));
  UT_CHECK(b.refuses({{"a", 0, 0}, {"b", 1, 0}, {"c", 1, 0.009}}, false,
                     "section.make: the side from \"b\" to \"c\" is 0.009 m long, which is less than 1 cm"));
  for (const bool closed : {false, true}) {
    UT_CHECK(b.refuses({{"a", 0, 0}, {"b", 1, 1}, {"c", 1, 0}, {"d", 0, 1}}, closed,
                       "section.make: the side from \"a\" to \"b\" and the side from \"c\" to \"d\" cross or touch"));
  }
  SectionPoints many;
  for (int i = 0; i < 257; i++) {
    many.push_back({"c" + std::to_string(i), double(i), 0});
  }
  UT_CHECK(b.refuses(many, false, "section.make: it has more than 256 corners"));
  many.pop_back();
  UT_CHECK(b.of(many, false).size() == 256);
}

void test_section_saved()
{
  SectionBench b;
  const SavedForm form(shape::kSectionType, sweep_table());
  UT_CHECK(form.fns.complete());
  for (const bool closed : {false, true}) {
    const Section &s = b.of(noise_wall(3), closed);
    form.check(s, 1);
    form.check_rename(s);
    UT_CHECK(good_size("a section", measure(b)));
  }
}

/* ---- sweep, by hand ---- */

/* Level, with a turn to the left. The numbers are multiples of the step, so all is exact. */
void test_level()
{
  SweepBench b;
  const PathPoints path = {{"p", 0, 0}, {"q", 20, 0}, {"r", 20, 10}};
  const Shape &s = b.of({block(0.25, 3), path});
  UT_CHECK(is_text(size_text(s), "2 bottom 2 cap 2 left 2 right 2 top, 12 points") && b.whole_number(2) == 0);
  UT_CHECK(near(volume_of(s), 0.25 * 3 * 30, 1e-9));
  UT_CHECK(near(area_of(s, "top"), 0.25 * 30, 1e-9) && near(area_of(s, "bottom"), 0.25 * 30, 1e-9));
  UT_CHECK(near(area_of(s, "left"), 3 * (19.875 + 9.875), 1e-9));
  UT_CHECK(near(area_of(s, "right"), 3 * (20.125 + 10.125), 1e-9) && near(area_of(s, "cap"), 2 * 0.75, 1e-9));
  UT_CHECK(is_text(points_text(s, face_of(s, "a", "p", 0), 0), "0,0.125,0 0,0.125,3 19.875,0.125,3 19.875,0.125,0"));
  UT_CHECK(all_differ(s));
  UT_CHECK(b.body(1).k.regions.live_count() == 2);
  for (int face = 0; face < s.faces().size(); face++) {
    UT_CHECK(s.side(face, 0) == PersistentId() && s.side(face, 1) == (*s.spaces().ids())[0]);
  }
  /* the columns of a side and of a cap */
  const int side = face_of(s, "c", "q", 2), cap = face_of(s, "", "r", 1);
  UT_CHECK(s.face_class(side) == "right" && s.face_class(cap) == "cap");

  /* the other direction of the section makes the same faces from the same points */
  SectionPoints back = block(0.25, 3);
  std::reverse(back.begin(), back.end());
  SweepBench other;
  const Shape &t = other.of({back, path});
  UT_CHECK(near(volume_of(t), 0.25 * 3 * 30, 1e-9) && is_text(size_text(t), size_text(s).c_str()));
}

/* A slope that ends at a turn bends the top and the bottom. Between them, the height is 3 m everywhere. */
void test_slope()
{
  SweepBench b;
  const Shape &s = b.of({block(0.25, 3), kUpAndLeft});
  UT_CHECK(is_text(size_text(s), "3 bottom 2 cap 2 left 2 right 3 top, 12 points") && b.whole_number(2) == 0);
  UT_CHECK(near(volume_of(s), 0.25 * 3 * 30, 1e-9) && all_differ(s));
  for (int face = 0; face < s.faces().size(); face++) {
    const int corners = corners_of(s, face);
    const bool bent = s.corner(face) == "p" && (s.face_class(face) == "top" || s.face_class(face) == "bottom");
    UT_CHECK(corners == (bent ? 3 : 4));
  }
  /* the slope alone bends nothing */
  const Shape &straight = b.of({block(0.25, 3), {{"p", 0, 0, 0}, {"q", 20, 0, 2}, {"r", 40, 0, 2}}});
  UT_CHECK(is_text(size_text(straight), "2 bottom 2 cap 2 left 2 right 2 top, 12 points"));
  UT_CHECK(near(volume_of(straight), 0.25 * 3 * 40, 1e-9) && b.whole_number(2) == 0);
}

void test_loop()
{
  SweepBench b;
  const PathPoints yard = {{"p", 0, 0}, {"q", 20, 0}, {"r", 20, 15}, {"s", 0, 15}};
  /* a wall: outside and inside, and one space */
  const Shape &wall = b.of({block(0.25, 2), yard, true, true});
  UT_CHECK(is_text(size_text(wall), "4 bottom 4 left 4 right 4 top, 16 points") && all_differ(wall));
  UT_CHECK(near(volume_of(wall), 0.25 * 2 * 70, 1e-9));
  UT_CHECK(near(area_of(wall, "left"), 2 * (70 - 8 * 0.125), 1e-9));
  /* a sheet has no space, and its fronts are on the left */
  const Shape &fence = b.of({sheet(2), yard, false, true});
  UT_CHECK(is_text(size_text(fence), "4 sheet, 8 points, 0 spaces"));
  UT_CHECK(near(area_of(fence, "sheet"), 2 * 70, 1e-9) && b.body(1).k.regions.live_count() == 1);
  const std::array<double, 3> area = face_area(fence, face_of(fence, "low", "p"));
  UT_CHECK(area[0] == 0 && near(area[1], 40, 1e-9) && area[2] == 0);
  /* and an open one ends without caps */
  UT_CHECK(is_text(size_text(b.of({sheet(2), yard, false, false})), "3 sheet, 8 points, 0 spaces"));
}

/* 1.8 m high all around, over a terrain that isn't flat, and a coping that hangs over on both sides. */
void test_undercut()
{
  SweepBench b;
  const SectionPoints coping = {{"a", 0.125, 0},    {"b", 0.125, 2}, {"c", 0.25, 2},   {"d", 0.25, 2.25},
                                {"e", -0.25, 2.25}, {"f", -0.25, 2}, {"g", -0.125, 2}, {"h", -0.125, 0}};
  const Shape &s = b.of({coping, {{"p", 0, 0}, {"q", 16, 0, 1}, {"r", 20, 12, 0.5}, {"s", 0, 15}}, true, true});
  UT_CHECK(all_differ(s) && int(s.point_ids()->all().size()) == 32 && b.whole_number(2) == 0);

  /* a coping that gets wider from the wall on: on a slope that ends at a sharp turn, its sides bend into each other */
  const SectionPoints wide = {{"a", 0.1, 0},      {"b", 0.25, 0.03},  {"c", 0.25, 0.08},
                              {"d", -0.25, 0.08}, {"e", -0.25, 0.03}, {"f", -0.1, 0}};
  const auto path = [](double rise, double turn) {
    return PathPoints{{"p", 0, 0}, {"q", 2, 0, rise}, {"r", 2 + 5 * std::cos(turn), 5 * std::sin(turn), rise}};
  };
  UT_CHECK(
      b.refuses({wide, path(-0.6, 2.4)},
                "sweep: in the run from \"p\" to \"q\", the slope and the turns at its ends bend the sides of the "
                "section so that those from \"a\" and from \"c\" cross; a smaller slope helps, or a smaller turn, or "
                "more space between these sides"));
  b.of({wide, path(-0.1, 2.4)});
  b.of({wide, path(-0.6, 1)});
}

/* ---- Refusals ---- */

void test_refusals()
{
  SweepBench b;
  const SectionPoints wall = block(0.25, 3);
  const auto refuses = [&](const PathPoints &path, const char *part, bool loop = false) {
    return b.refuses({wall, path, true, loop}, part);
  };
  /* turns */
  UT_CHECK(refuses({{"p", 0, 0}, {"q", 10, 0}, {"r", 0, 1}},
                   "sweep: the path turns by 174.3 degrees at the corner \"q\", but 150 is the most"));
  UT_CHECK(refuses({{"p", 0, 0}, {"q", 10, 0}, {"r", 0, 0}}, "the path turns by 180 degrees at the corner \"q\""));
  UT_CHECK(refuses({{"p", 0, 0}, {"q", 10, 0}, {"r", 10, 1}, {"s", 10, 2}},
                   "the path turns by 168.7 degrees at the corner \"p\"", true));
  b.of({wall, {{"p", 0, 0}, {"q", 10, 0}, {"r", 10 - 5 * std::sqrt(3.0), 5}}});

  /* runs between turns: 0.25 m are lost on the inner side */
  UT_CHECK(refuses({{"p", 0, 0}, {"q", 10, 0}, {"r", 10, 0.2}, {"s", 0, 0.2}},
                   "sweep: the run from \"q\" to \"r\" is too short for the turns at its ends: 0.125 m to its left, "
                   "where the section ends, the mitres cross"));
  UT_CHECK(refuses({{"p", 0, 0}, {"q", 10, 0}, {"r", 10, -0.255}, {"s", 0, -0.255}},
                   "0.125 m to its right, where the section ends, less than 1 cm of it is left"));
  b.of({wall, {{"p", 0, 0}, {"q", 10, 0}, {"r", 10, 0.2}, {"s", 20, 0.2}}});
  b.of({wall, {{"p", 0, 0}, {"q", 10, 0}, {"r", 10, 0.27}, {"s", 0, 0.27}}});
  /* only one corner of the section reaches so far */
  const SectionPoints foot = {{"a", 0.125, 0}, {"b", 0.125, 3}, {"c", -0.125, 3}, {"d", -1, 0}};
  b.of({foot, {{"p", 0, 0}, {"q", 10, 0}, {"r", 10, 1.9}, {"s", 0, 1.9}}});
  UT_CHECK(b.refuses({foot, {{"p", 0, 0}, {"q", 10, 0}, {"r", 10, -1.9}, {"s", 0, -1.9}}},
                     "is too short for the turns at its ends: 1 m to its right, where the section ends, the mitres "
                     "cross"));
  /* a closed path at its start: the run from s to p */
  UT_CHECK(refuses({{"p", 0, 0}, {"q", 10, 0}, {"r", 10, 0.2}, {"s", 0, 0.2}},
                   "the run from \"q\" to \"r\" is too short", true));
  UT_CHECK(refuses({{"p", 0, 0}, {"q", 10, 0}, {"r", 10, 5}, {"s", 0.2, 5}, {"t", 0.2, 0.2}, {"u", 0, 0.2}},
                   "the run from \"u\" to \"p\" is too short for the turns at its ends: 0.125 m to its left", true));

  /* runs that aren't neighbours */
  const PathPoints crossing = {{"p", 0, 0}, {"q", 10, 0}, {"r", 10, 5}, {"s", 5, 5}, {"t", 5, -5}};
  constexpr const char *kMeet =
      "sweep: the run from \"p\" to \"q\" and the run from \"s\" to \"t\" meet, seen from above, or are less than 1 mm "
      "apart. The section reaches from -0.125 m to 0.125 m beside the path. A path that passes over itself needs two "
      "sweeps";
  UT_CHECK(refuses(crossing, kMeet));
  PathPoints over = crossing;
  over[3].z = over[4].z = 10;
  UT_CHECK(refuses(over, kMeet));
  PathPoints close = crossing;
  close[4].y = 0.1255;
  UT_CHECK(refuses(close, kMeet));
  close[4].y = 0.127;
  b.of({wall, close});
  /* a path that ends where it starts, but isn't closed */
  UT_CHECK(refuses({{"p", 0, 0}, {"q", 10, 0}, {"r", 10, 5}, {"s", 0, 0}}, "the run from \"p\" to \"q\" and the run"));

  /* the grid */
  UT_CHECK(
      refuses({{"p", 0, 0}, {"q", 8192, 0}, {"r", 8192, 10}},
              "sweep: at the path's corner \"q\", the section's corner \"c\" is more than 8192 m from the origin"));
  UT_CHECK(refuses({{"p", 0, 0, 8190}, {"q", 10, 0}}, "at the path's corner \"p\", the section's corner \"b\""));
}

/* ---- Ids and draw keys ---- */

void test_ids()
{
  SweepBench before, after;
  const Swept first{block(0.25, 3), {{"p", 0, 0}, {"q", 20, 0, 1}, {"r", 20, 10, 1}, {"s", 40, 10, 1}}};
  const Shape &a = before.of(first);
  const auto kept = [&](const Swept &s, const char *want) { return is_text(kept_text(a, after.of(s)), want); };
  const std::string all = kept_text(a, a);
  UT_CHECK(is_text(all, "16 faces, 16 points"));
  UT_CHECK(kept(first, all.c_str()));
  /* another place and another material change none of them, as long as the same sides are split */
  Swept s = first;
  s.path[2].y = s.path[3].y = 12;
  UT_CHECK(kept(s, all.c_str()));
  /* the same with the corners of both lists in another order: the closed section may start anywhere */
  s = first;
  std::rotate(s.section.begin(), s.section.begin() + 1, s.section.end());
  UT_CHECK(kept(s, all.c_str()));
  /* a corner more: only its own sides are new. The one on the slope is split */
  s = first;
  s.section.insert(s.section.begin() + 2, {"ridge", 0, 3.125, "top"});
  UT_CHECK(kept(s, all.c_str()));
  UT_CHECK(is_text(size_text(after.shape(0)), "4 bottom 2 cap 3 left 3 right 8 top, 20 points"));
  s = first;
  s.path.push_back({"t", 60, 10, 1});
  UT_CHECK(is_text(size_text(after.of(s)), "5 bottom 2 cap 4 left 4 right 5 top, 20 points"));
}

/* The same group in the root and in another group. */
void test_depths()
{
  DefMaker d(sweep_table(), "d1");
  const std::string shape = add_sweep(d, {block(0.25, 3), kUpAndLeft}, "concrete");
  d.out("shape", shape);
  d.out("body", add_finish(d, shape));
  PartBench b;
  use_two_depths(b, d, {"shape", "body"});
  b.run_ok();
  UT_CHECK(same_but_ids(b.shape(0).spaces(), b.shape(2).spaces()));
  UT_CHECK(is_text(kept_text(b.shape(0), b.shape(2)), "0 faces, 0 points"));
  UT_CHECK(b.shape(0).faces().draw_keys()->hash() == b.shape(2).faces().draw_keys()->hash());
  UT_CHECK(b.shape(2).material(0) == "concrete");
}

/* ---- With the other ops ---- */

/* What a graph does with a face's row, and the ops for upright rectangles. */
void test_other_ops()
{
  /* other values for all faces of a class, and heights and areas as columns */
  PartBench b([](DefMaker &d) {
    const std::string shape = add_sweep(d, {noise_wall(3), kUpAndLeft});
    const std::string rows = add_filter(d, d.add("shape.faces", {{"shape", shape}}), "class", "top");
    const std::string text = d.add("column.text", {{"rows", rows}, {"text", text_value("coping")}});
    return d.add("shape.set_faces", {{"shape", shape}, {"faces", set_column(d, rows, "class", text)}});
  });
  b.run_ok();
  UT_CHECK(is_text(size_text(b.shape(0)), "3 bottom 2 cap 6 coping 4 wall, 15 points"));
  UT_CHECK(is_text(cell_text(b.shape(0), 0, shape::kSideColumn), "b"));

  /* a pitched roof has no place on it, and the message says why */
  const auto refuses = [](const Swept &swept, const char *part) {
    PartBench roofed([&](DefMaker &d) { return add_roof(d, add_sweep(d, swept), kGable, 1); });
    return roofed.fails(ErrorCode::OpFailed, part);
  };
  UT_CHECK(refuses({noise_wall(3), kUpAndLeft}, "roof.pitched: no face has the class \"roof\""));
  SectionPoints named = noise_wall(3);
  named[2].name = "roof";
  UT_CHECK(refuses({named, kUpAndLeft},
                   "roof.pitched: the shape has a pitched roof already, with the face \"roof\" at the corner "
                   "\"p\" of the side \"s\""));
}

/* Openings in the upright sides of a wall with a flat top, which gets niches, and in a sheet, which gets dents. On a
 * slope the sides aren't rectangles. */
void test_openings()
{
  const auto cut = [](const Swept &swept) {
    return PartBench([&](DefMaker &d) {
      const std::string shape = add_sweep(d, swept);
      return d.add("face.openings",
                   {{"shape", shape}, {"openings", add_grid(d, shape, Ground::Windows)}, {"depth", number(0.1)}});
    });
  };
  SectionPoints wall = block(0.5, 3);
  wall[0].name = "wall";
  PartBench niches = cut({wall, {{"p", 0, 0}, {"q", 10, 0}, {"r", 10, 6}}});
  niches.run_ok();
  UT_CHECK(is_text(size_text(niches.shape(0)), "2 bottom 2 cap 4 pane 16 reveal 2 right 2 top 2 wall, 44 points"));
  SectionPoints fence = sheet(3);
  fence[0].name = "wall";
  PartBench dents = cut({fence, {{"p", 0, 0}, {"q", 10, 0}, {"r", 10, 6}}, false});
  dents.run_ok();
  UT_CHECK(is_text(size_text(dents.shape(0)), "5 pane 20 reveal 2 wall, 46 points, 0 spaces"));
  UT_CHECK(cut({wall, kUpAndLeft})
               .fails(ErrorCode::OpFailed,
                      "is in the face \"wall\" at the corner \"p\" of the side \"a\" (row 0), which "
                      "isn't an upright rectangle"));
}

/* ---- A body in the world ---- */

/* A wall whose body is placed far from the origin: its corners are where they should be. */
void test_placed()
{
  DefMaker d(sweep_table(), "d1");
  const std::string body = add_finish(d, add_sweep(d, {block(0.25, 3), kUpAndLeft}), true);
  const std::string part = d.add("proto.make.body", {{"content", body}});
  const std::string frame = d.add("frame.make", {{"at", vector_value(431250.5, -98765.25, 12)}});
  d.out("coll", d.add("place.set", {{"prototype", part}, {"frame", frame}}));
  PartBench b({&d});
  b.run_ok();
  const Placements items = placements_of(b.coll(0));
  const Prototype &made = as_prototype(*b.coll(0).find("prototype")->prototypes()[0]);
  const Body &wall = static_cast<const Body &>(*made.content().object());
  int found = 0;
  wall.k.verts.for_each_live([&](uint32_t v) {
    const auto p = wall.k.pos(topo::VertRef(v));
    const double local[3] = {double(p[0].raw) * shape::kStep, double(p[1].raw) * shape::kStep,
                             double(p[2].raw) * shape::kStep};
    double placed[3];
    items.matrix(0).point(local, placed);
    const double want[3] = {431250.5 + 20.125, -98765.25 - 0.125, 12 + 5};
    found += is_near(placed, want, 1e-9);
  });
  UT_CHECK(found == 1 && wall.k.verts.live_count() == 12);
}

/* ---- Pictures ---- */

bool dump(const char *folder)
{
  const struct {
    const char *file;
    Swept swept;
  } files[] = {{"noise_wall.json",
                {{{"a", -0.1, 0, "bottom"},
                  {"b", 0.1, 0, "wall"},
                  {"c", 0.1, 2.9, "coping"},
                  {"d", 0.18, 2.9, "coping"},
                  {"e", 0.18, 3, "coping"},
                  {"f", 0, 3.08, "coping"},
                  {"g", -0.18, 3, "coping"},
                  {"h", -0.18, 2.9, "coping"},
                  {"i", -0.1, 2.9, "wall"}},
                 {{"p", 0, 0}, {"q", 12, 0}, {"r", 22, 6, 1.2}, {"s", 26, 18, 1.2}}}},
               {"fence.json",
                {{{"low", 0, 0, "sheet"}, {"high", 0, 2, ""}},
                 {{"p", 0, 0}, {"q", 20, 0}, {"r", 23, 15}, {"s", 0, 15}},
                 false,
                 true}}};
  bool good = true;
  for (const auto &f : files) {
    SweepBench b;
    good = dump_shape(b.of(f.swept), (std::string(folder) + "/" + f.file).c_str()) && good;
  }
  return good;
}

/* ---- Times ---- */

/* @p runs runs that turn left and right by 23 degrees and rise and fall. The runs are sorted along x, so along y each
 * one is compared with all others. */
PathPoints zigzag(int runs, bool along_y)
{
  PathPoints out;
  for (int i = 0; i <= runs; i++) {
    const double along = i * 7.5, beside = i % 2 * 1.5;
    out.push_back({"p" + std::to_string(i), along_y ? beside : along, along_y ? along : beside, i % 3 * 0.25});
  }
  return out;
}
void print_times()
{
  const auto print = [](int runs, bool wall, bool along_y, const char *what) {
    OpTimer sweep("sweep", sweep_table());
    DefMaker d(sweep.table(), "d1");
    const std::string section = add_section(d, wall ? noise_wall(3) : sheet(2), wall);
    const std::string made = d.add("timed", {{"section", section}, {"curve", add_path(d, zigzag(runs, along_y))}});
    d.out("shape", made);
    sweep.print(d, made, (std::to_string(runs) + what).c_str());
  };
  for (const int runs : {10, 1000}) {
    print(runs, false, false, " runs, a sheet");
    print(runs, false, true, " runs, a sheet along y");
    print(runs, true, false, " runs, a wall");
  }
}

/* ---- Every compiler ---- */

const char *const kHashes[] = {
    "0c71326edcf002d8fdf1ed3868862434",
    "b852d210c9ceaf1a9da3928b6544ab41",
    "d6ce5c1b03012948b9773c0267b80002",
};

/* A section, a sweep around a skew yard on a slope, and its body, with ids that a group made. */
std::vector<std::string> all_hashes()
{
  PathPoints path = turned_path({{"p", 0, 0}, {"q", 20, 0, 1.1}, {"r", 23, 15.3, 0.7}, {"s", 1.7, 14}}, 0.6, 0.8, 0.7);
  SectionBench section;
  section.of(noise_wall(2.7), true);
  SweepBench b;
  b.of({noise_wall(2.7), path, true, true});
  std::vector<std::string> out;
  for (const Hash128 &hash : {section.r.outputs[0].hash(), b.r.outputs[0].hash(), b.r.outputs[1].hash()}) {
    string text;
    append_hash(text, hash);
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
  test_section();
  test_section_refusals();
  test_section_saved();
  test_level();
  test_slope();
  test_loop();
  test_undercut();
  test_refusals();
  test_ids();
  test_depths();
  test_other_ops();
  test_openings();
  test_placed();
  test_hashes();
  return ut_test_end();
}
