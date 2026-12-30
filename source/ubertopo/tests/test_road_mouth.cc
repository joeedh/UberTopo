/* gen/road/mouth: the type `mouth` and the op road.mouth (docs/plans/2026-12-30-drive-joins-road.md), without coredcc.
 *
 *   test_road_mouth           all tests
 *   test_road_mouth --hashes  prints what kHashes has to be */

#include "support/road_mouth.h"
#include "support/shape_saved.h"
#include "support/small_roads.h"

#include "ubertopo/topo/for_each_pulled.h"

#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;
using road::kLeft;
using road::kRight;

namespace {

/** Checks all mouths of a case in the second way. */
bool good(const char *what, const MouthCase &c)
{
  MouthBench b(c);
  b.run_ok();
  const std::string wrong = check_mouths(b, c);
  if (!wrong.empty()) {
    fprintf(stderr, "%s: %s\n", what, wrong.c_str());
  }
  return wrong.empty();
}
bool near_to(double a, double b)
{
  return std::fabs(a - b) < 1e-9;
}
bool has_rows(const road::Lane &lane, const std::vector<WidthAt> &rows)
{
  bool same = lane.widths.size() == rows.size();
  for (int i = 0; same && i < int(rows.size()); i++) {
    const WidthAt &want = rows[size_t(i)];
    same = near_to(lane.widths[i].distance, want.distance) && near_to(lane.widths[i].width, want.width);
  }
  return same;
}
/** All values of a case, as a text. */
std::string hashes_of(const MouthCase &c)
{
  MouthBench b(c);
  b.run_ok();
  std::string out;
  for (const auto &output : b.r.outputs) {
    const char *type = b.table->type(output.type())->name.c_str();
    out += hash_text(SavedForm(type, line_table()).hash(*output.object())) + "\n";
  }
  return out;
}

/* ---- Numbers worked out by hand ---- */

/* The road runs to the east at y = 0 and climbs by 10%. The drive comes from the north to x = 12, at 162 m. */
void test_by_hand()
{
  const MouthCase c = plain_mouth();
  MouthBench b(c);
  b.run_ok();
  const Mouth &m = b.mouth();
  UT_CHECK(m.side == kLeft && view(m.lane) == "left" && m.width == 5 && m.apron_length == 5);
  UT_CHECK(near_to(m.toward_x, 0) && near_to(m.toward_y, -1));
  UT_CHECK(m.edge.size() == 21);
  /* the drive's right side, seen towards the road, is in the west */
  for (int i = 0; i <= 20; i++) {
    const road::MouthPoint &p = m.edge[i];
    const double x = 9.5 + i * 0.25;
    UT_CHECK(near_to(p.x, x) && near_to(p.y, 6.5) && near_to(p.z, 100 + (x + 150) * 0.1 - 6.5 * 0.02));
    UT_CHECK(near_to(p.rise_x, 0.1) && near_to(p.rise_y, -0.02));
  }
  const auto &left = b.lanes().side[kLeft];
  UT_CHECK(has_rows(left[0], {{0, 3.5}, {155.5, 3.5}, {159.5, 6.5}, {164.5, 6.5}, {168.5, 3.5}}));
  UT_CHECK(has_rows(left[1], {{0, 2}, {155.5, 2}, {159.5, 0.1}, {164.5, 0.1}, {168.5, 2}}));
  UT_CHECK(has_rows(b.lanes().side[kRight][0], {{0, 3.5}}) && has_rows(b.lanes().side[kRight][1], {{0, 2}}));
  UT_CHECK(near_to(b.line().y(1), 6.5) && near_to(b.line().z(1), 114.65));
  UT_CHECK(near_to(b.body_line().y(1), 11.5) && near_to(b.body_line().z(1), 115.15));
  UT_CHECK(good("by hand", c));
}

void test_columns()
{
  for (const auto &[width, columns] : std::vector<std::pair<double, int>>{
           {0.5, 2}, {0.51, 4}, {1, 4}, {5, 20}, {5 + 1e-12, 20}, {5.01, 22}, {100, 400}})
  {
    UT_CHECK(road::mouth_columns(width) == columns);
  }
}

/* ---- The second way ---- */

void test_places()
{
  MouthCase c = plain_mouth();
  /* from the right, and against the direction of the road */
  c.drives[0].line.points = {{"gate", 12, -40, 118}, {"road", 12, 0, 114}};
  UT_CHECK(good("from the right", c));
  std::swap(c.road.turns[0].x, c.road.turns[1].x);
  UT_CHECK(good("the other way", c));
  /* the drive's line ends far before the road, or behind it */
  for (const double y : {25, 3, -30}) {
    c = plain_mouth();
    c.drives[0].line.points[1].y = y;
    UT_CHECK(good("another end", c));
  }
  /* slants, up to nearly 45 degrees */
  for (const double x : {-42, -20, 20, 42}) {
    c = plain_mouth();
    c.drives[0].line.points[0].x += x * 0.94;
    c.drives[0].apron_length = 6;
    UT_CHECK(good("a slant", c));
  }
  c = plain_mouth();
  c.drives[0].radius_after = 11.5;
  UT_CHECK(good("two radii", c));
  c.drives[0].depth = 0;
  UT_CHECK(good("no depth", c));
  c.drives[0].lane = "left edge";
  UT_CHECK(good("the shoulder", c));
  c.road.heights.clear();
  UT_CHECK(good("no heights", c));
}

void test_bends()
{
  for (const double radius : {10, 12, 25, 80}) {
    for (const bool inside : {true, false}) {
      MouthCase c = mouth_in_bend(radius, inside);
      UT_CHECK(good("a bend", c));
      c.drives[0].width = 8;
      UT_CHECK(good("a wide drive in a bend", c));
    }
    for (const double lean : {-35, 20}) {
      MouthCase c = mouth_in_bend(radius, false, lean);
      c.drives[0].apron_length = 6;
      UT_CHECK(good("a slant in a bend", c));
    }
  }
  /* on the inside of the smallest bend the lane is wide for much longer than the drive is */
  MouthBench tight(mouth_in_bend(10, true));
  tight.run_ok();
  const auto &rows = tight.lanes().side[kLeft][0].widths;
  UT_CHECK(rows.size() == 5 && rows[3].distance - rows[2].distance > 10);
}

void test_random()
{
  SplitMix64 random(20261230);
  int made = 0;
  constexpr int kCount = 120;
  for (int i = 0; i < kCount; i++) {
    const MouthCase c = random_mouth(random);
    MouthBench b(c);
    if (!b.attempt()) {
      UT_CHECK(b.r.error.code == ErrorCode::OpFailed);
      continue;
    }
    made++;
    const std::string wrong = check_mouths(b, c);
    if (!wrong.empty()) {
      fprintf(stderr, "random mouth %d: %s\n", i, wrong.c_str());
      UT_CHECK(false);
    }
  }
  printf("  %d of %d random drives join their road\n", made, kCount);
  UT_CHECK(made >= kCount * 3 / 4);
}

/* ---- Several drives ---- */

void test_several()
{
  MouthCase c = plain_mouth();
  c.drives.push_back(drive_of({{"gate", 40, -40}, {"road", 40, 0}}));
  c.drives.push_back(drive_of({{"gate", -60, 40}, {"road", -50, 0}}));
  c.drives.push_back(drive_of({{"gate", 25, 40}, {"road", 25, 0}}));
  UT_CHECK(good("four drives", c));
  /* the first and the last one are a width and two radii apart, so the lane has its own width at one place */
  MouthBench b(c);
  b.run_ok();
  const road::Lane &lane = b.lanes(3).side[kLeft][0];
  UT_CHECK(near_to(width_at(lane, 168.5), 3.5) && width_at(lane, 168) > 3.51 && width_at(lane, 169) > 3.51);
  /* in another order the lanes are the same, but for rounding */
  std::swap(c.drives[0], c.drives[3]);
  MouthBench other(c);
  other.run_ok();
  const road::Lane &again = other.lanes(3).side[kLeft][0];
  for (double at = 0; at < 300; at += 0.5) {
    UT_CHECK(std::fabs(width_at(lane, at) - width_at(again, at)) < 1e-6);
  }
  c = plain_mouth();
  c.drives.push_back(drive_of({{"gate", 24.9, 40}, {"road", 24.9, 0}}));
  UT_CHECK(MouthBench(c).fails(ErrorCode::OpFailed, "The middles of two drives have to be at least a width and two radii "
                                                    "apart"));
}

/* corridor.fit takes the lanes, and has the edge of the mouth where road.mouth says. */
void test_fit()
{
  RoadCase c = straight(12);
  c.heights = {{0, 10}, {300, 16}};
  DefMaker d(line_table(), "d1");
  const RoadNodes road = add_road(d, c);
  DriveOf drive = drive_of({{"gate", 30, 70, 11}, {"road", 20, 20, 12}});
  const std::vector<std::string> mouths = add_mouths(d, road.curve, road.lanes, {drive});
  const std::string fit = add_fit(d, road.terrain, road.curve, mouths[0], c.fit);
  d.out("corridor", fit);
  d.out("mouth", other_output(mouths[0], "mouth"));
  RoadBench b({&d});
  b.run_ok();
  const Corridor &corridor = static_cast<const Corridor &>(*b.r.outputs[0].object());
  const Mouth &mouth = static_cast<const Mouth &>(*b.r.outputs[1].object());
  /* the borders go from the right to the left: two slopes, two lanes on each side, and the line itself */
  UT_CHECK(corridor.borders.size() == 7);
  const road::Border &edge = corridor.borders[4];
  constexpr double kSteps = 8192;
  for (const road::MouthPoint &p : mouth.edge) {
    const double s = corridor.begin + (p.x + 150) * kSteps;
    UT_CHECK(std::fabs(edge.offset.eval(s) / kSteps - (p.y - 20)) < 1e-3);
    UT_CHECK(std::fabs(edge.height.eval(s) / kSteps - p.z) < 1e-3);
  }
}

/* ---- What is refused ---- */

using Change = std::function<void(MouthCase &)>;
bool refuses(const Change &change, const char *part)
{
  MouthCase c = plain_mouth();
  change(c);
  return MouthBench(c).fails(ErrorCode::OpFailed, part);
}
Change with(double DriveOf::*member, double value)
{
  return [=](MouthCase &c) { c.drives[0].*member = value; };
}

void test_numbers_refused()
{
  UT_CHECK(refuses(with(&DriveOf::width, 0.4), "road.mouth: the width of the drive is 0.4 m, and only 0.5 to 100 m are"));
  UT_CHECK(refuses(with(&DriveOf::width, 101), "the width of the drive is 101 m"));
  UT_CHECK(refuses(with(&DriveOf::radius, 0.25), "road.mouth: the radius is 0.25 m, and only 0.5 to 1000 m are"));
  UT_CHECK(refuses(with(&DriveOf::radius, 1001), "the radius is 1001 m"));
  UT_CHECK(refuses(with(&DriveOf::radius_after, 0.25), "the radius_after, if it isn't 0, is 0.25 m"));
  UT_CHECK(refuses(with(&DriveOf::radius_after, -1), "the radius_after, if it isn't 0, is -1 m"));
  UT_CHECK(refuses(with(&DriveOf::depth, -1), "road.mouth: the depth is -1 m, and only 0 to 100 m are"));
  UT_CHECK(refuses(with(&DriveOf::apron_length, 0.4), "road.mouth: the apron_length is 0.4 m, and only 0.5 to 100 m"));
  UT_CHECK(refuses(with(&DriveOf::apron_length, 101), "the apron_length is 101 m"));
  UT_CHECK(refuses(
      [](MouthCase &c) {
        c.drives[0].line.points[0].y = 300;
        c.drives[0].depth = 97;
      },
      "the lane \"left\" would be 100.5 m wide, and at most 100 m are possible; take a smaller depth"));
}

void test_lines_refused()
{
  UT_CHECK(refuses(
      [](MouthCase &c) {
        c.drives[0].line.points.push_back({"c", 60, 40});
        c.drives[0].line.closed = true;
      },
      "road.mouth: the drive's line is closed"));
  UT_CHECK(refuses(
      [](MouthCase &c) {
        c.drives[0].line.points.clear();
        c.drives[0].line.turns = {{"a", 50, 60}, {"b", 12, 40, 15}, {"c", 12, 0}};
      },
      "road.mouth: the drive's line has bends"));
  UT_CHECK(refuses(
      [](MouthCase &c) {
        c.road.points = {{"a", 0, 0}, {"b", 50, 0}, {"c", 0, -50}};
        c.road.closed = true;
      },
      "road.mouth: the road can't be used: the line is closed"));
  UT_CHECK(refuses([](MouthCase &c) { c.road.points = {{"a", -50, 0}, {"b", 0, 0}, {"c", 50, 20}}; },
                   "road.mouth: the road can't be used: the line has a corner in plan, and not a bend, at the point \"b\""));
  UT_CHECK(refuses([](MouthCase &c) { c.drives[0].line.points[1].y = 60; },
                   "the last straight piece of the drive, from \"gate\" to \"road\", doesn't lead to the road's line"));
  UT_CHECK(refuses([](MouthCase &c) { c.drives[0].line.points[0].x = 60; },
                   "meets the road's line at an angle of 39.8 degrees, and at least 45 are needed"));
  UT_CHECK(refuses(
      [](MouthCase &c) {
        for (PathPoint &p : c.drives[0].line.points) {
          p.x = 148;
        }
      },
      "the mouth goes from 291.5 m to 304.5 m along the road's line, and that goes only from 0 to 300 m"));
  /* the drive crosses the bend, but passes the inner edge at the side */
  MouthCase c = mouth_in_bend(10, true, 35);
  UT_CHECK(MouthBench(c).fails(ErrorCode::OpFailed, "the drive doesn't meet the edge of the lane \"left\" properly near the "
                                                    "distance"));
}

/* The limits that the messages name are the real ones. */
void test_apron_refused()
{
  UT_CHECK(refuses([](MouthCase &c) { c.drives[0].line.points[0].y = 6.9; },
                   "is too short: it has to begin at least 0.11 m further from the road"));
  UT_CHECK(refuses(with(&DriveOf::apron_length, 50), "has only 33.5 m up to the edge of the wider lane, so with an "
                                                     "apron_length of 50 m the drive would end before it; at most 33.49 m"));
  MouthCase c = plain_mouth();
  c.drives[0].apron_length = 33.49;
  UT_CHECK(good("the longest apron", c));
  /* one corner of the drive is 2.5 * 30 / 40 = 1.875 m nearer to the road than its middle */
  const auto slanted = [](double length) {
    return [length](MouthCase &c) {
      c.drives[0].line.points[0].x = 42;
      c.drives[0].apron_length = length;
    };
  };
  UT_CHECK(refuses(slanted(1), "the apron_length of 1 m leaves less than 0.5 m at one side of the drive"));
  UT_CHECK(refuses(slanted(2.37), "at least 2.38 m are needed"));
  c = plain_mouth();
  slanted(2.38)(c);
  UT_CHECK(good("the shortest apron", c));
}

void test_lanes_refused()
{
  const auto lane = [](const char *name) { return [=](MouthCase &c) { c.drives[0].lane = name; }; };
  UT_CHECK(refuses(lane("right"), "the drive comes from the left side of the road, and the lane \"right\" is on the other "
                                  "one; the lanes there are \"left\", \"left edge\""));
  UT_CHECK(refuses(lane("bus"), "the lane \"bus\" isn't there; the lanes there are"));
  UT_CHECK(refuses([](MouthCase &c) { c.lanes[0].lane_class = "path"; },
                   "no lane there has the class \"lane\"; name the one that gets wider with the input lane"));
  UT_CHECK(refuses([](MouthCase &c) { c.lanes.erase(c.lanes.begin(), c.lanes.begin() + 2); }, "that side has no lanes"));
  /* the mouth goes from 155.5 m to 168.5 m */
  const auto changes = [](int lane, double from, double to) {
    return [=](MouthCase &c) {
      const double width = c.lanes[size_t(lane)].widths[0].width;
      c.lanes[size_t(lane)].widths = {{from, width}, {to, width + 1}};
    };
  };
  for (const int lane : {0, 1}) {
    UT_CHECK(refuses(changes(lane, 160, 162), "changes its width between 160 m and 162 m along the road's line, and the "
                                              "mouth goes from 155.5 m to 168.5 m"));
    UT_CHECK(refuses(changes(lane, 100, 156), "changes its width between 100 m and 156 m"));
    UT_CHECK(refuses(changes(lane, 168, 200), "changes its width between 168 m and 200 m"));
    for (const auto &[from, to] : {std::pair(100.0, 155.5), std::pair(100.0, 155.495), std::pair(168.505, 200.0)}) {
      MouthCase c = plain_mouth();
      changes(lane, from, to)(c);
      UT_CHECK(good("a change beside the mouth", c));
    }
  }
  /* changes on the other side don't matter */
  MouthCase c = plain_mouth();
  changes(2, 160, 162)(c);
  UT_CHECK(good("a change on the other side", c));
}

/* ---- The saved form ---- */

void test_saved()
{
  const SavedForm form(road::kMouthType, line_table());
  MouthBench b(plain_mouth());
  b.run_ok();
  const Mouth &mouth = b.mouth();
  UT_CHECK(form.check(mouth, 1) > 100);
  string why;
  IdList ids;
  form.fns.ids(mouth, ids);
  const ObjectPtr renamed = form.fns.rename(mouth, IdMap(), why);
  UT_CHECK(ids.elements.size() == 0 && ids.mentions.size() == 0);
  UT_CHECK(renamed && form.hash(*renamed) == form.hash(mouth));
  /* what no op makes */
  const auto refuses = [&](const std::function<void(Mouth &)> &change, const char *part) {
    Mouth other = mouth;
    change(other);
    return form.refuses(other, part);
  };
  UT_CHECK(refuses([](Mouth &m) { m.side = 2; }, "neither side"));
  UT_CHECK(refuses([](Mouth &m) { m.lane = ""; }, "at which lane"));
  UT_CHECK(refuses([](Mouth &m) { m.width = 0.1; }, "the width of a mouth"));
  UT_CHECK(refuses([](Mouth &m) { m.apron_length = 0; }, "the length of its apron"));
  UT_CHECK(refuses([](Mouth &m) { m.toward_y = -1.1; }, "the length 1"));
  UT_CHECK(refuses([](Mouth &m) { m.edge.pop_back(); }, "number of points"));
  UT_CHECK(refuses([](Mouth &m) { m.edge[4].x += 0.01; }, "equal distances"));
  UT_CHECK(refuses([](Mouth &m) { m.edge[4].y += 0.6; }, "0.5 m apart"));
  UT_CHECK(refuses([](Mouth &m) { m.edge[4].z = std::nan(""); }, ""));
  UT_CHECK(refuses([](Mouth &m) { m.edge[4].rise_y = -0.0; }, "one form"));

  const int64_t before = allocated_bytes();
  const ObjectPtr again = form.read(form.bytes(mouth), why);
  const Size size = {form.fns.bytes(*again), allocated_bytes() - before};
  UT_CHECK(good_size("a mouth", size));
}

/* A road with a bend and a transition, and a drive with a slant. No number of it comes from libm. */
MouthCase bent()
{
  MouthCase c;
  c.road.turns = {{"a", -100, 0}, {"b", 0, 0, 30, 10}, {"c", 10, 100}};
  c.drives = {drive_of({{"far", -60, 60, 99}, {"gate", -40, 35, 101}, {"road", -7, 9, 103}})};
  c.drives[0].radius_after = 5.5;
  c.drives[0].apron_length = 5;
  return c;
}

void test_threads()
{
  MouthCase several = plain_mouth();
  several.drives.push_back(drive_of({{"gate", 40, -40}, {"road", 40, 0}}));
  const std::vector<MouthCase> cases = {several, bent(), mouth_in_bend(12, true), mouth_in_bend(10, false, 20)};
  const int count = int(cases.size());
  std::vector<std::string> wanted, inside(cases.size() * 4);
  {
    const litestl::task::ScopedBandCount one(1);
    for (const MouthCase &c : cases) {
      wanted.push_back(hashes_of(c));
    }
  }
  for (const int threads : {2, 12}) {
    const litestl::task::ScopedBandCount bands(threads);
    for (int i = 0; i < count; i++) {
      UT_CHECK(is_text(hashes_of(cases[size_t(i)]), wanted[size_t(i)].c_str()));
    }
  }
  topo::for_each_pulled(int(inside.size()), [&](int i) { inside[size_t(i)] = hashes_of(cases[size_t(i % count)]); });
  for (int i = 0; i < int(inside.size()); i++) {
    UT_CHECK(is_text(inside[size_t(i)], wanted[size_t(i % count)].c_str()));
  }
}

/* The mouths of plain_mouth() and bent(). */
const char *const kHashes[] = {
    "688ec94268a392fbd6a24a57b4171077",
    "af91cfd1c0f38a794437aa44ed6cdc81",
};
std::vector<std::string> hashes_now()
{
  std::vector<std::string> out;
  for (const MouthCase &c : {plain_mouth(), bent()}) {
    MouthBench b(c);
    b.run_ok();
    out.push_back(hash_text(SavedForm(road::kMouthType, line_table()).hash(b.mouth())));
  }
  return out;
}

} // namespace

int main(int argc, char **argv)
{
  const std::vector<std::string> got = hashes_now();
  if (argc == 2 && !strcmp(argv[1], "--hashes")) {
    for (const std::string &hash : got) {
      printf("    \"%s\",\n", hash.c_str());
    }
    return 0;
  }
  test_by_hand();
  test_columns();
  test_places();
  test_bends();
  test_random();
  test_several();
  test_fit();
  test_numbers_refused();
  test_lines_refused();
  test_apron_refused();
  test_lanes_refused();
  UT_CHECK(good("a bend with a transition", bent()));
  test_saved();
  test_threads();
  for (int i = 0; i < 2; i++) {
    UT_CHECK(is_text(got[size_t(i)], kHashes[i]));
  }
  return ut_test_end();
}
