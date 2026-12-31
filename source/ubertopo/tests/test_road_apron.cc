/* gen/road/mouth: the ops terrain.level_mouth and corridor.apron (docs/plans/2026-12-30-drive-joins-road.md, stage 2),
 * without coredcc.
 *
 *   test_road_apron           all tests, with the roads of lie_sample(), which are chosen by hand
 *   test_road_apron --whole   all tests with all roads
 *   test_road_apron --hashes  prints what kHashes has to be
 *   test_road_apron --lie     prints how each piece lies in its ground, in millimetres */

#include "support/road_apron_lie.h"
#include "support/road_join.h"
#include "support/shape_saved.h"
#include "support/small_roads.h"

#include "ubertopo/topo/for_each_pulled.h"

#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

/** The case with less ground around it, for what only looks at the mouth. */
ApronCase nearby(ApronCase c)
{
  c.half = 70;
  return c;
}

/** Checks both ops for all drives of a case in the second way. @p b has run. */
bool good(const char *what, const ApronBench &b, const ApronCase &c, int rows)
{
  std::string wrong;
  for (int i = 0; i < int(c.mouth.drives.size()); i++) {
    wrong += wrong_net(b, rows, c.thickness, i);
    wrong += wrong_ground(b, i == 0 ? b.beds() : b.ground(i - 1), c.below, i);
  }
  if (!wrong.empty()) {
    fprintf(stderr, "%s: %s\n", what, wrong.c_str());
  }
  return wrong.empty();
}
bool good(const char *what, const ApronCase &c, int rows)
{
  ApronBench b(c);
  b.run_ok(); /* the body of the piece has the full check */
  return good(what, b, c, rows);
}

/* ---- The results ---- */

/** The roads that test_lie() doesn't have. */
void test_results(bool whole)
{
  if (whole) {
    UT_CHECK(good("outside a bend", bent_apron(12, false, -0.1), 10));
  }

  ApronCase several = straight_apron(0.05);
  several.mouth.drives.push_back(drive_of({{"gate", 30, -40}, {"road", 30, 0}}));
  several.mouth.drives.push_back(drive_of({{"gate", 25, 40}, {"road", 22, 0}}));
  UT_CHECK(good("three drives", whole ? several : nearby(several), 10));

  ApronCase coarse = straight_apron(0.05);
  coarse.spacing = 5;
  coarse.below = 0.25;
  coarse.thickness = 0.7;
  coarse.mouth.drives[0].width = 2.5;
  coarse.mouth.drives[0].apron_length = 3.2;
  UT_CHECK(good("samples 5 m apart", whole ? coarse : nearby(coarse), 7));

  /* 40 rows at most */
  ApronCase longer = straight_apron(0.02);
  longer.mouth.drives[0].line.points = {{"gate", 0, 90}, {"road", 0, 0}};
  longer.mouth.drives[0].apron_length = 40;
  UT_CHECK(good("40 m long", longer, 40));
}

/** A level road and a level drive, whose numbers can be worked out by hand. */
void test_by_hand()
{
  ApronCase c = straight_apron(0);
  c.material = "gravel";
  ApronBench b(c);
  b.run_ok();
  const Path &line = b.line();
  const Mouth &mouth = b.mouth();
  /* The road's middle is 0.12 m above ground at 100 m, and the lanes fall to its edge. */
  UT_CHECK(std::fabs(line.y(line.size() - 1) - mouth.middle().y - 5) < 1e-9);
  UT_CHECK(std::fabs(line.z(line.size() - 1) - 100.1) < 1e-3);
  UT_CHECK(mouth.middle().z < 100.12 && mouth.middle().z > 99.9);
  const Shape &piece = b.piece();
  UT_CHECK(is_text(counts_text(piece.faces(), "class"), "220 bottom 62 side 220 top"));
  UT_CHECK(is_text(counts_text(piece.faces(), "material"), "502 gravel"));
  UT_CHECK(piece.spaces().size() == 1);
  /* the first row is level, and 0.4 m thick */
  const double y = line.y(line.size() - 1);
  int at_drive = 0;
  for (const bool top : {true, false}) {
    for (int i = 0; i < piece.places()->size(); i++) {
      const shape::StepPoint &p = (*piece.places())[i];
      at_drive += std::fabs(p.y * shape::kStep - y) < 1e-3 &&
                  std::fabs(p.z * shape::kStep - line.z(line.size() - 1) + (top ? 0 : 0.4)) < 1e-3;
    }
  }
  UT_CHECK(at_drive == 42);
}

/* ---- The drawn ground ---- */

/** Prints all numbers if @p print, and else only what is wrong. */
void test_lie(bool whole, bool print)
{
  const std::vector<std::string> sample = lie_sample(), &both_ways = checked_both_ways();
  const auto is_in = [](const std::vector<std::string> &names, const std::string &name) {
    return std::find(names.begin(), names.end(), name) != names.end();
  };
  size_t in_sample = 0;
  for (const LieGroup &group : lie_groups()) {
    for (const LieCase &l : group.cases) {
      const std::string name = std::string(group.name) + ", " + l.name;
      in_sample += is_in(sample, name);
      if (!whole && !is_in(sample, name)) {
        continue;
      }
      const ApronCase c = whole ? l.c : nearby(l.c);
      ApronBench b(c);
      b.run_ok();
      if (is_in(both_ways, name)) {
        UT_CHECK(good(name.c_str(), b, c, 10));
      }
      const DrawnGround ground(drawn(b.tile()));
      const ApronLie lie = lie_of(b, ground);
      const JoinSeen join = join_of(b.mouth(), b.line(), DrawnGround(drawn(b.piece_body())), ground);
      const bool is_good = lies_well(group, lie) && wrong_join(join).empty();
      if (print || !is_good) {
        fprintf(print ? stdout : stderr,
                "%s: through the piece %.1f and the drive %.1f, above the ground %.0f, step beside it %.0f, ground "
                "above its edge %.0f, gap %.1f, seam %.1f, step %.2f%s %s\n",
                name.c_str(), lie.through * 1000, lie.through_drive * 1000, lie.deepest * 1000,
                lie.step * 1000, lie.step_up * 1000, lie.gap * 1000, lie.seam * 1000, join.step * 1000,
                lie.hole ? ", a hole" : "", wrong_join(join).c_str());
      }
      UT_CHECK(is_good);
    }
  }
  UT_CHECK(in_sample == sample.size()); /* every name is the one of a road */
}
/* Without the op a road that climbs lies in front of ground that comes through the piece. */
void test_without_the_op()
{
  ApronCase c = straight_apron(0.1);
  c.shaped = false;
  ApronBench b(c);
  b.run_ok();
  UT_CHECK(lie_of(b, DrawnGround(drawn(b.tile()))).through > 0.05);
}

/* ---- Ids ---- */

template <typename Ids> bool same_ids(const Ids &a, const Ids &b)
{
  bool same = a.size() == b.size();
  for (int i = 0; same && i < int(a.size()); i++) {
    same = a[i] == b[i];
  }
  return same;
}
bool same_names(const Shape &a, const Shape &b)
{
  return same_ids(a.faces().ids()->all(), b.faces().ids()->all()) &&
         same_ids(a.point_ids()->all(), b.point_ids()->all()) &&
         a.faces().draw_keys()->hash() == b.faces().draw_keys()->hash();
}

void test_ids()
{
  ApronBench level(nearby(straight_apron(0)));
  level.run_ok();
  /* another grade, another bend, and another direction */
  ApronCase turned = straight_apron(0);
  turned.mouth.road.turns = {{"a", -200, -20}, {"b", 200, 20}};
  for (const ApronCase &c : {straight_apron(-0.2), bent_apron(20, true, 0.1), turned}) {
    ApronBench b(nearby(c));
    b.run_ok();
    UT_CHECK(same_names(level.piece(), b.piece()));
  }
  /* a wider drive has more columns, and keeps the names of the first ones */
  ApronCase wide = straight_apron(0);
  wide.mouth.drives[0].width = 6;
  ApronBench b(nearby(wide));
  b.run_ok();
  UT_CHECK(!same_names(level.piece(), b.piece()));
  int kept = 0;
  for (const PersistentId &id : level.piece().faces().ids()->all()) {
    kept += b.piece().faces().ids()->all().index_of(id) >= 0;
  }
  UT_CHECK(kept == level.piece().faces().size());
}

/* ---- Gaps ---- */

/** A road 1.2 m above level ground with one gap. The drive meets it at the distance 200 m, and is 5 m wide. */
ApronCase with_gap(double from, double to)
{
  ApronCase c = straight_apron(0);
  c.road_above = 1.2;
  c.drive_above = 0.9;
  c.shaped = false;
  c.gaps = GapsOf{{"ford", from, to}};
  return c;
}
void test_gaps()
{
  ApronCase whole = with_gap(0, 0);
  whole.gaps.reset();
  ApronBench without(whole);
  without.run_ok();
  for (const double from : {150.0, 205.0}) {
    ApronBench b(with_gap(from, from + 10));
    b.run_ok(); /* the body of the piece has the full check */
    UT_CHECK(b.corridor().gaps().size() == 1);
    UT_CHECK(is_text(counts_text(b.piece().faces(), "class"), counts_text(without.piece().faces(), "class").c_str()));
  }
  for (const auto &[from, to] : {std::pair{188.0, 198.0}, {195.0, 205.0}, {199.0, 200.5}, {202.0, 230.0}}) {
    ApronBench b(with_gap(from, to));
    UT_CHECK(b.fails(ErrorCode::OpFailed, "corridor.apron: the drive meets the road from 197.5 m to 202.5 m along its "
                                          "line, but the gap \"ford\" leaves the road out from "));
  }
}

/* ---- Errors ---- */

bool refuses(const ApronCase &c, const char *part)
{
  /* what the last bench has made and this one needs too, such as the ground, is made only once */
  static ApronBench last(straight_apron(0.1));
  ApronBench b(c);
  std::swap(b.cache, last.cache);
  const bool refused = b.fails(ErrorCode::OpFailed, part);
  std::swap(b.cache, last.cache);
  return refused;
}
template <typename Change> ApronCase changed(const Change &change)
{
  ApronCase c = straight_apron(0.1);
  change(c);
  return c;
}
/** Whether both ops refuse this line for the drive. The body has to end at (0, 11.5), at 100.1 m. */
bool both_refuse(const CurveOf &line, const char *part)
{
  ApronCase c = straight_apron(0.1);
  c.other_line = line;
  const bool first = refuses(c, (std::string("terrain.level_mouth: ") + part).c_str());
  c.shaped = false;
  return refuses(c, (std::string("corridor.apron: ") + part).c_str()) && first;
}
bool both_refuse(const PathPoints &points, const char *part)
{
  CurveOf line;
  line.points = points;
  return both_refuse(line, part);
}

void test_wrong_lines()
{
  CurveOf closed;
  closed.points = {{"a", 0, 40, 100}, {"b", 0, 11.5, 100}, {"c", 20, 30, 100}};
  closed.closed = true;
  UT_CHECK(both_refuse(closed, "the drive's line is closed; take the output drive of road.mouth"));
  CurveOf bent;
  bent.turns = {{"a", 20, 60}, {"b", 0, 40, 10}, {"c", 0, 11.5}};
  UT_CHECK(both_refuse(bent, "the drive's line has bends"));
  CurveOf profile;
  profile.turns = {{"a", 0, 40}, {"b", 0, 11.5}};
  profile.heights = {{0, 100}, {28.5, 100}};
  UT_CHECK(both_refuse(profile, "the drive's line has a profile"));

  UT_CHECK(both_refuse(PathPoints{{"a", 0, 40, 100}, {"b", 0, 6.5, 100}},
                       "the drive's line ends at the edge of the road, and it has to end 5 m before it"));
  UT_CHECK(both_refuse(PathPoints{{"a", 0, 40, 100}, {"b", 0, 5.5, 100}},
                       "the drive's line ends 1 m behind the edge of the road"));
  UT_CHECK(both_refuse(PathPoints{{"a", 0, 40, 100}, {"b", 0, 13.5, 100}},
                       "the drive's line ends 7 m before the edge of the road"));
  UT_CHECK(both_refuse(PathPoints{{"a", 0.5, 40, 100}, {"b", 0.5, 11.5, 100}},
                       "the drive's line ends 0.5 m beside the middle of the mouth"));
  UT_CHECK(both_refuse(PathPoints{{"a", 0, 40, 100}, {"b", 5, 15, 100}, {"c", 0, 11.5, 100}},
                       "the last piece of the drive's line has another direction than the mouth"));
  UT_CHECK(both_refuse(PathPoints{{"a", 0, 4, 100}, {"b", 0, 11.5, 100}},
                       "the last piece of the drive's line has another direction than the mouth"));
  /* not laid on the ground, and laid on other ground */
  UT_CHECK(both_refuse(PathPoints{{"a", 0, 40, 0}, {"b", 0, 11.5, 0}},
                       "the piece between the drive and the road would have to climb 100.24 m within 5 m at one side"));
  UT_CHECK(both_refuse(PathPoints{{"a", 0, 40, 102.5}, {"b", 0, 11.5, 102.5}},
                       "the piece between the drive and the road would have to go down 2.76 m within 5 m at one side"));
  UT_CHECK(both_refuse(PathPoints{{"a", 0, 40, 100}, {"b", 0, 12, 100}, {"c", 0, 11.5, 100.6}},
                       "the last piece of the drive's line is steeper than 45 degrees"));
}

void test_errors()
{
  UT_CHECK(refuses(changed([](ApronCase &c) { c.below = -0.1; }), "only 0 to 10 m are possible"));
  UT_CHECK(refuses(changed([](ApronCase &c) { c.below = 10.5; }), "the depth of the ground below the piece is 10.5 m"));
  UT_CHECK(refuses(changed([](ApronCase &c) { c.thickness = 0.01; }), "only 0.05 to 10 m are possible"));
  UT_CHECK(refuses(changed([](ApronCase &c) { c.thickness = 11; }), "the thickness is 11 m"));
  UT_CHECK(refuses(changed([](ApronCase &c) {
                     c.mouth.drives[0].line.points = {{"gate", 98, 40}, {"road", 98, 0}};
                   }),
                   "reaches 0.5 m beyond the edge of the tile"));

  /* a corridor of other lanes, or of another line */
  UT_CHECK(refuses(changed([](ApronCase &c) { c.other_lanes = plain_lanes(); }),
                   "the edge of the lane \"left\" is up to 3 m away from where the mouth has it. The corridor has to "
                   "be made with the lanes that road.mouth gives"));
  UT_CHECK(refuses(changed([](ApronCase &c) {
                     LanesOf lanes = plain_lanes();
                     lanes[0].key = "bus";
                     c.other_lanes = lanes;
                   }),
                   "the corridor has no lane \"left\" on its left side"));
  UT_CHECK(refuses(changed([](ApronCase &c) { c.other_height = 0.02; }), "is up to 0.02 m higher than the mouth"));
  UT_CHECK(refuses(changed([](ApronCase &c) { c.other_height = -0.3; }), "is up to 0.3 m lower than the mouth"));
  /* less than 5 mm is a rounding error */
  ApronCase nearly = straight_apron(0.1);
  nearly.other_height = 0.003;
  ApronBench b(nearly);
  b.run_ok();
}

/* ---- Threads and hashes ---- */

std::string hashes_of(const ApronCase &c)
{
  ApronBench b(c);
  b.run_ok();
  std::string out;
  for (int i = 0; i < int(c.mouth.drives.size()); i++) {
    out += hash_text(SavedForm("terrain", line_table()).hash(b.ground(i))) + "\n";
    out += hash_text(SavedForm("shape", line_table()).hash(b.piece(i))) + "\n";
  }
  return out;
}

/** Returns the hashes of exact_aprons(). */
std::string test_threads(bool whole)
{
  std::vector<ApronCase> cases = exact_aprons();
  const size_t exact_count = cases.size();
  if (whole) {
    cases.push_back(bent_apron(10, true, 0.1));
  }
  const int count = int(cases.size());
  std::vector<std::string> wanted, inside(cases.size() * (whole ? 3 : 1));
  {
    const litestl::task::ScopedBandCount one(1);
    for (const ApronCase &c : cases) {
      wanted.push_back(hashes_of(c));
    }
  }
  for (const int threads : whole ? std::vector<int>{2, 12} : std::vector<int>{12}) {
    const litestl::task::ScopedBandCount bands(threads);
    for (int i = 0; i < count; i++) {
      UT_CHECK(is_text(hashes_of(cases[size_t(i)]), wanted[size_t(i)].c_str()));
    }
  }
  topo::for_each_pulled(int(inside.size()), [&](int i) { inside[size_t(i)] = hashes_of(cases[size_t(i % count)]); });
  for (int i = 0; i < int(inside.size()); i++) {
    UT_CHECK(is_text(inside[size_t(i)], wanted[size_t(i % count)].c_str()));
  }
  std::string exact;
  for (size_t i = 0; i < exact_count; i++) {
    exact += wanted[i];
  }
  return exact;
}

/* Of exact_aprons(): for each drive the ground and the piece. */
const char *const kHashes[] = {
    "0cc75633e0f70ad71c94b068d8d5423f",
    "a02ed982074fba941af43ede65e45643",
    "51fdb111b8d60573234c30d385b77937",
    "03be13814d28bc0d9031ac441df58adf",
    "c9e0d179e30ded6c43af634582beeaa5",
    "7c9bdd52f5d2d7a89062165155f9257c",
};

} // namespace

int main(int argc, char **argv)
{
  if (argc == 2 && !strcmp(argv[1], "--lie")) {
    test_lie(true, true);
    return ut_test_end();
  }
  if (argc == 2 && !strcmp(argv[1], "--hashes")) {
    for (const ApronCase &c : exact_aprons()) {
      printf("%s", hashes_of(c).c_str());
    }
    return 0;
  }
  const bool whole = argc == 2 && !strcmp(argv[1], "--whole");
  test_results(whole);
  test_by_hand();
  test_lie(whole, false);
  test_without_the_op();
  test_ids();
  test_gaps();
  test_wrong_lines();
  test_errors();
  const std::string got = test_threads(whole);
  std::string wanted;
  for (const char *hash : kHashes) {
    wanted += std::string(hash) + "\n";
  }
  UT_CHECK(is_text(got, wanted.c_str()));
  return ut_test_end();
}
