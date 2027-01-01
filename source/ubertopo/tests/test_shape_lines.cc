/* shape/: the heights of a road's line (curve.profile, curve.raise), the line as the curves of a road (road_line.h), and what other ops
 * do with bends (docs/plans/2026-12-25-terrain-and-road/ops.md, "The road's line"). test_shape_bends.cc has the bends.
 *
 *   test_shape_lines           all tests
 *   test_shape_lines --hashes  prints what kHashes has to be */

#include "support/proc_barriers_proof.h"
#include "support/shape_lines.h"
#include "support/shape_sweeps.h"

#include "ubertopo/gen/road/road_build.h"
#include "ubertopo/shape/path/road_line.h"

#include "litestl/math/detmath.h"

#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

using shape::HeightLine;
using shape::HeightRow;
using shape::RoadLine;

/* The two bends touch: the leg from b to c is as long as they need. The first one has transitions. */
const Turns &s_curve()
{
  static const Turns points = [] {
    const double leg = shape::bend_room({150, 40, 0.75}) + shape::bend_room({90, 0, -1.25});
    double s, c;
    litestl::math::detmath::sincos(0.75, &s, &c);
    const double x = leg * c, y = leg * s;
    litestl::math::detmath::sincos(-0.5, &s, &c);
    return Turns{{"a", -200, 0}, {"b", 0, 0, 150, 40}, {"c", x, y, 90, 0}, {"d", x + 200 * c, y + 200 * s}};
  }();
  return points;
}

/** A line with a profile (the output 0), its stations (1), and the line without one (2). */
struct ProfileBench : RoadBench {
  explicit ProfileBench(const Turns &points)
  {
    DefMaker d(*table, "d1");
    const std::string flat = add_line(d, points), curve = add_heights(d, flat, {});
    d.out("curve", curve);
    d.out("coll", add_line_stations(d, curve, 7));
    d.out("curve", flat);
    use_defs(*this, {&d});
  }
  const Path &of(const HeightsAt &heights)
  {
    set("d1", 2, height_list(heights));
    run_ok();
    return path(0);
  }
  bool refuses(const HeightsAt &heights, const char *part)
  {
    set("d1", 2, height_list(heights));
    return fails(ErrorCode::OpFailed, part);
  }
};
double length_of(const Turns &points)
{
  LineBench b;
  return Measured(b.of(points)).length();
}

/* ---- curve.profile ---- */

/* The height at a distance in a second way: the four Hermite polynomials, with slopes from the parabola through three
 * rows (Newton's form). */
double height_at(const HeightsAt &rows, double s)
{
  const int last = int(rows.size()) - 1;
  const auto slope = [&](int i, int j) {
    return (rows[size_t(j)].height - rows[size_t(i)].height) / (rows[size_t(j)].distance - rows[size_t(i)].distance);
  };
  const auto grade = [&](int i) {
    if (i == 0 || i == last) {
      return i == 0 ? slope(0, 1) : slope(last - 1, last);
    }
    const double bent =
        (slope(i, i + 1) - slope(i - 1, i)) / (rows[size_t(i) + 1].distance - rows[size_t(i) - 1].distance);
    return slope(i - 1, i) + bent * (rows[size_t(i)].distance - rows[size_t(i) - 1].distance);
  };
  int i = 0;
  while (i + 1 < last && rows[size_t(i) + 1].distance <= s) {
    i++;
  }
  const double size = rows[size_t(i) + 1].distance - rows[size_t(i)].distance,
               t = (s - rows[size_t(i)].distance) / size;
  return rows[size_t(i)].height * (1 + 2 * t) * (1 - t) * (1 - t) + grade(i) * size * t * (1 - t) * (1 - t) +
         rows[size_t(i) + 1].height * t * t * (3 - 2 * t) + grade(i + 1) * size * t * t * (t - 1);
}

HeightsAt heights_for(double length)
{
  return {{0, 40}, {60, 43}, {95, 41.5}, {180, 47}, {260, 45}, {300.5, 44}, {420, 50}, {length, 48}};
}

void test_profile()
{
  const double length = length_of(s_curve());
  const HeightsAt rows = heights_for(length);
  ProfileBench b(s_curve());
  HeightsAt mixed = {rows[3], rows[7], rows[0], rows[5], rows[1], rows[2], rows[6], rows[4]};
  /* an end may be off by less than half a millimetre */
  mixed[1].distance += 0.0004;
  mixed[2].distance -= 0.0004;
  const std::string hash = hash_text(b.of(mixed).heights().cells()->hash());
  const Path &path = b.of(rows);
  UT_CHECK(hash_text(path.heights().cells()->hash()) == hash);
  UT_CHECK(path.has_bends() && path.heights().size() == 8 && is_text(keys_text(path), "a b/in b/out c/out d"));
  const Path &flat = b.path(2);
  UT_CHECK(flat.heights().empty() && flat.points().find("x")->hash() == path.points().find("x")->hash());
  const HeightLine &line = path.heights();
  for (size_t i = 0; i < rows.size(); i++) {
    UT_CHECK(line.at(i + 1 < rows.size() ? rows[i].distance : length) == rows[i].height);
  }
  double last = line.at(0), last_grade = line.row(0).grade;
  constexpr double kGap = 0.01;
  for (double s = kGap; s < length; s += kGap) {
    const double z = line.at(s), grade = (z - last) / kGap;
    UT_CHECK(std::fabs(z - height_at(rows, s)) < 1e-10);
    /* no corners: the second derivative of these rows is below 0.02 for each metre */
    UT_CHECK(std::fabs(grade - last_grade) < 0.02 * kGap);
    last = z;
    last_grade = grade;
  }
  /* the points and the stations have these heights */
  const Measured along(path);
  for (int i = 0; i < path.size(); i++) {
    UT_CHECK(path.z(i) == line.at(along.start(i)));
  }
  const Collection &stations = b.coll(1);
  UT_CHECK(stations.size() == int(length / 7) + 1);
  for (int row = 0; row < stations.size(); row++) {
    const Frame f = station_frame(stations, row);
    UT_CHECK(std::fabs(f.at[2] - height_at(rows, stations.find("distance")->number(row))) < 1e-10);
    UT_CHECK(f.turn[1] == 0 && f.turn[2] == 0);
  }

  /* a changed height changes two gaps on each side, and nothing else by a bit */
  const HeightLine before = line;
  HeightsAt other = rows;
  other[3].height += 1;
  const HeightLine after = b.of(other).heights();
  for (double s = 0; s < length; s += 0.37) {
    UT_CHECK((before.at(s) != after.at(s)) == (s > rows[1].distance && s < rows[5].distance));
  }

  /* a second profile replaces the first */
  DefMaker d(line_table(), "d1");
  const std::string once = add_heights(d, add_line(d, s_curve()), other);
  d.out("curve", add_heights(d, once, rows));
  RoadBench twice({&d});
  twice.run_ok();
  UT_CHECK(hash_text(twice.path(0).heights().cells()->hash()) == hash);
}

void test_profile_refused()
{
  const Turns straight = {{"a", 0, 0}, {"b", 300, 0}};
  ProfileBench b(straight);
  UT_CHECK(b.of({{0, 5}, {300, 80}}).heights().size() == 2); /* 25% */
  UT_CHECK(b.refuses({{0, 5}, {300, 80.1}}, "is too steep: the grade is 25.1% at the distance 0 m, and can't be more"));
  UT_CHECK(b.refuses({{0, 5}, {300, 80.1}}, "curve.profile: row 0 (id "));
  /* steeper between two rows than at them, down */
  UT_CHECK(b.refuses({{0, 5}, {100, 5}, {150, -6.5}, {250, -6.5}, {300, -6.5}}, "curve.profile: row 1 (id "));
  UT_CHECK(b.refuses({{0, 5}, {100, 5}, {150, -6.5}, {250, -6.5}, {300, -6.5}}, "% at the distance 12"));
  UT_CHECK(b.refuses({}, "curve.profile: a profile needs at least two rows"));
  UT_CHECK(b.refuses({{0, 5}}, "a profile needs at least two rows"));
  UT_CHECK(
      b.refuses({{1, 5}, {300, 5}}, "is at the distance 1 m and is the first one, but the heights have to begin at 0"));
  UT_CHECK(b.refuses(
      {{0, 5}, {299.9, 5}},
      "is at the distance 299.9 m and is the last one, but the heights have to end with the curve, at 300 m"));
  UT_CHECK(b.refuses({{0, 5}, {301, 5}}, "row 1 (id "));
  UT_CHECK(b.refuses({{0, 5}, {300, 5}, {80, 5}, {80, 6}}, "is at the distance 80 m, less than 1 cm behind row 2"));
  UT_CHECK(b.refuses({{0, 1e9}, {300, 1e9}}, "a height of the profile is more than 67108864 m from 0"));

  /* a closed path */
  DefMaker d(line_table(), "d1");
  const Value corners = waypoint_list({{"a", 0, 0}, {"b", 100, 0}, {"c", 0, 100}}, line_table());
  const std::string loop = d.add("curve.polyline", {{"points", corners}, {"closed", flag_value(true)}});
  d.out("curve", add_heights(d, loop, {{0, 0}, {341.421, 0}}));
  RoadBench closed({&d});
  UT_CHECK(closed.fails(ErrorCode::OpFailed, "curve.profile: the curve is closed, and only one with a beginning"));
}

/* ---- curve.raise ---- */

/* 600 m along x: the raised line (the output 0) and the one before (1). */
struct RaiseBench : RoadBench {
  RaiseBench(const SpansOf &spans, double ramp, const HeightsAt &heights = {{0, 5}, {600, 5}})
  {
    DefMaker d(*table, "d1");
    const std::string curve = add_heights(d, add_line(d, {{"a", 0, 0}, {"b", 600, 0}}), heights);
    const std::string rows = add_keyed_rows<SpanOf>(
        d, spans, {{"from", &SpanOf::from}, {"to", &SpanOf::to}, {"height", &SpanOf::height}});
    d.out("curve", add_raise(d, curve, rows, ramp));
    d.out("curve", curve);
    use_defs(*this, {&d});
  }
  bool is_same() const
  {
    return r.outputs[0].content_hash() == r.outputs[1].content_hash();
  }
};
bool refuses_raise(const SpansOf &spans, double ramp, const char *part)
{
  return RaiseBench(spans, ramp).fails(ErrorCode::OpFailed, part);
}

/* Checks a raised line at every 5 cm: high enough in the spans, the same one farther than a ramp from all of them, and
 * nowhere lower than before, jumping or steeper than 25%. Gives its greatest height. */
double check_raised(const RaiseBench &b, const SpansOf &spans, double ramp)
{
  const HeightLine &after = b.path(0).heights(), &before = b.path(1).heights();
  double most = 0;
  bool good = true;
  for (int i = 0; i <= 12000; i++) {
    const double s = i * 0.05, z = after.at(s), old = before.at(s);
    double off = HUGE_VAL;
    for (const SpanOf &span : spans) {
      const double here = std::max({span.from - s, s - span.to, 0.0});
      off = std::min(off, here);
      good = good && (here > 0 || z > span.height - 2e-5);
    }
    good = good && z > old - 1e-9 && (off < ramp || std::fabs(z - old) < 1e-6);
    good = good && (i == 0 || std::fabs(z - after.at(s - 0.05)) < 0.05 * 0.2501);
    most = std::max(most, z);
  }
  UT_CHECK(good);
  return most;
}

void test_raise()
{
  /* a level line, which gets exactly the height */
  const SpansOf one = {{"river", 250, 300, 8}};
  RaiseBench b(one, 60);
  b.run_ok();
  UT_CHECK(std::fabs(check_raised(b, one, 60) - 8) < 1e-4);
  const Path &path = b.path(0);
  UT_CHECK(is_text(keys_text(path), "a b") && path.heights().at(220) > 5.5 && path.heights().at(220) < 8);

  /* overlapping ramps count once, spans may have any order, and one with less height changes nothing */
  const SpansOf two = {{"b", 340, 370, 7}, {"a", 250, 300, 8}, {"low", 100, 500, 4}};
  RaiseBench close(two, 60);
  close.run_ok();
  UT_CHECK(check_raised(close, {two[0], two[1]}, 60) < 8 + 1e-4);

  /* spans at both ends of the line, on a slope with other rows */
  const SpansOf ends = {{"begin", -5, 20, 12}, {"end", 580, 640, 21}, {"middle", 300, 320, 18}};
  RaiseBench slope(ends, 80, {{0, 10}, {200, 12}, {310, 16}, {600, 20}});
  slope.run_ok();
  check_raised(slope, ends, 80);

  /* The line is high enough, or there is no span. Then it is the same one. */
  RaiseBench high({{"river", 250, 300, 5}, {"low", 400, 410, -3}}, 60), none({}, 60);
  high.run_ok();
  none.run_ok();
  UT_CHECK(high.is_same() && none.is_same() && !b.is_same());
}

void test_raise_refused()
{
  const SpansOf one = {{"river", 250, 300, 8}};
  UT_CHECK(refuses_raise(one, 12, "curve.raise: row 0 (id "));
  UT_CHECK(refuses_raise(one, 12, ") needs the height 8 m from 250 m to 300 m, and beside it the ramp gets too steep: "));
  UT_CHECK(refuses_raise(one, 12, "and can't be more than 25%. A longer ramp is less steep"));
  UT_CHECK(refuses_raise(one, 0.5, "curve.raise: the ramp is 0.5 m long, and only 1 to 10000 m are possible"));
  UT_CHECK(refuses_raise({one[0], {"b", 320, 310, 5}}, 60, "row 1 (id "));
  UT_CHECK(refuses_raise({{"b", 320, 310, 5}}, 60, "goes from 320 m to 310 m, and can't end before it begins"));
  UT_CHECK(refuses_raise({{"b", 601, 610, 5}}, 60, "goes from 601 m to 610 m, but the curve goes from 0 to 600 m"));

  /* a closed curve, and one with a corner in its heights */
  const auto fails = [&](const PathPoints &points, bool closed, const char *part) {
    DefMaker d(line_table(), "d1");
    const std::string line = d.add(
        "curve.polyline", {{"points", waypoint_list(points, line_table())}, {"closed", flag_value(closed)}});
    const std::string rows = add_keyed_rows<SpanOf>(
        d, {{"river", 50, 60, 8}}, {{"from", &SpanOf::from}, {"to", &SpanOf::to}, {"height", &SpanOf::height}});
    d.out("curve", add_raise(d, line, rows));
    return RoadBench({&d}).fails(ErrorCode::OpFailed, part);
  };
  UT_CHECK(fails({{"a", 0, 0}, {"b", 100, 0}, {"c", 0, 100}}, true, "curve.raise: the curve is closed, and only one"));
  UT_CHECK(fails({{"a", 0, 0, 1}, {"b", 100, 0, 1}, {"c", 200, 0, 9}}, false, "curve.raise: "));
}

/* ---- Saved ---- */

void test_saved()
{
  const SavedForm form(shape::kCurveType, line_table());
  ProfileBench b(s_curve());
  const Path path = b.of(heights_for(length_of(s_curve())));
  UT_CHECK(form.check(path, 11) > 0);
  form.check_rename(path);
  const Path flat = b.path(2);
  UT_CHECK(form.bytes(path).size() > form.bytes(flat).size() + 8 * 24 && !(form.hash(path) == form.hash(flat)));

  /* changed rows of the profile, which are the last bytes: three doubles each */
  const std::string all = form.bytes(path);
  const auto refuses = [&](int row, int number, double value, const char *part) {
    std::string bytes = all;
    std::memcpy(&bytes[bytes.size() - size_t((8 - row) * 24) + size_t(number) * 8], &value, sizeof(value));
    string why;
    const bool good = !form.read(bytes, why) && std::string(why.c_str()).find(part) != std::string::npos;
    if (!good) {
      fprintf(stderr, "  got: %s\n  wanted: %s\n", why.c_str(), part);
    }
    return good;
  };
  UT_CHECK(refuses(0, 0, 0.5, "the heights of the profile don't begin and end with the path"));
  UT_CHECK(refuses(7, 0, 900, "the heights of the profile don't begin and end with the path"));
  UT_CHECK(refuses(2, 0, 50, "less than 1 cm apart along the path, or not in their order"));
  UT_CHECK(refuses(3, 1, 140, "and can't be more than 25%"));
  UT_CHECK(refuses(3, 2, -0.3, "the grade is 30% at the distance 180 m, and can't be more than 25%"));
  UT_CHECK(refuses(0, 1, 41, "the heights of the points aren't those of the profile"));
  UT_CHECK(refuses(0, 2, -0.0, "one form"));
  UT_CHECK(refuses(4, 1, INFINITY, "a number that isn't finite"));

  /* and bytes that end too early */
  string why;
  std::string bytes = all.substr(0, all.size() - 24);
  UT_CHECK(!form.read(bytes, why) && std::string(why.c_str()).find("than its rows need") != std::string::npos);
}

/* ---- The road's line ---- */

curves::Vec<2> place_on(const RoadLine &line, double at, curves::Vec<2> *direction = nullptr)
{
  curves::Vec<2> out[2];
  line.plan.evaluator()->eval(at, 1, out);
  if (direction) {
    *direction = out[1];
  }
  return out[0];
}

/* The parts of a road can be built from it: the reference line, its heights and a lane on both sides. */
bool makes_road(const RoadLine &line)
{
  curves::attr::PoolStore store;
  curves::register_pools(store);
  const curves::attr::PoolRef plan =
      store.intern<curves::Cesaro2Pool>(pool_id(curves::cesaro2_kind()), curves::Cesaro2(line.plan));
  const double end = line.heights.hi();
  curves::RoadSection section;
  section.left.append({curves::Fn1D::constant(3.5 * 0x1p13, 0, end), curves::Fn1D::constant(-0x1p-5, 0, end)});
  section.right.append(section.left[0]);
  curves::RoadBuild road;
  const char *why = curves::build_road(store, curves::store_interner(store), plan, line.heights, section, road);
  if (why) {
    fprintf(stderr, "%s\n", why);
  }
  return !why;
}

void test_road_line()
{
  constexpr double kBeyond = 60, kSteps = 0x1p13;
  /* the second line begins and ends in a bend, the first without a transition */
  const double room = shape::bend_room({40, 0, 1}), other = shape::bend_room({60, 15, -0.5});
  const double leg = room + 30 + other;
  const Turns bent = {{"a", -room, 0},
                      {"b", 0, 0, 40, 0},
                      {"c", leg * std::cos(1), leg * std::sin(1), 60, 15},
                      {"d", leg * std::cos(1) + other * std::cos(0.5), leg * std::sin(1) + other * std::sin(0.5)}};
  for (const Turns &points : {s_curve(), bent}) {
    const SecondLine second(points);
    const double length = length_of(points);
    ProfileBench b(points);
    const Path &path = b.of({{0, 30}, {length / 3, 36}, {length, 33}});
    RoadLine metres, line;
    string why;
    UT_CHECK(shape::make_road_line(path, kBeyond, 1, metres, why) &&
             shape::make_road_line(path, kBeyond, kSteps, line, why) && why.size() == 0);
    UT_CHECK(makes_road(line));
    UT_CHECK(line.begin == kBeyond * kSteps && line.end == (kBeyond + length) * kSteps);
    UT_CHECK(line.plan.length() == line.heights.hi() && line.heights.lo() == 0);
    UT_CHECK(std::fabs(line.plan.length() / kSteps - length - 2 * kBeyond) < 1e-9);
    for (double s = 0; s <= length; s += 3.1) {
      const Spot want = second.at(s);
      curves::Vec<2> direction;
      const curves::Vec<2> at = place_on(metres, kBeyond + s, &direction);
      UT_CHECK(std::hypot(at[0] - want.x, at[1] - want.y) < second.tolerance());
      UT_CHECK(std::hypot(direction[0] - std::cos(want.angle), direction[1] - std::sin(want.angle)) < 1e-4);
      UT_CHECK(std::fabs(metres.heights.eval(kBeyond + s) - path.heights().at(s)) < 1e-11);
      /* the same line in steps */
      const curves::Vec<2> scaled = place_on(line, (kBeyond + s) * kSteps);
      UT_CHECK(scaled[0] == at[0] * kSteps && scaled[1] == at[1] * kSteps);
      UT_CHECK(line.heights.eval((kBeyond + s) * kSteps) == metres.heights.eval(kBeyond + s) * kSteps);
    }

    /* beyond the ends: from the end on, with a curvature that falls to 0 over 24 m, and then straight */
    const double first = points[0].x == s_curve()[0].x ? 0 : 1.0 / 40;
    const Spot begin = second.at(0), back = {begin.x, begin.y, begin.angle + std::acos(-1.0)};
    for (const double s : {1.0, 12.0, 24.0, 47.0, 60.0}) {
      const Spot in_fade = walk(back, std::min(s, 24.0), -first, 0, 24), want = walk(in_fade, s - 24, 0, 0, 1);
      const curves::Vec<2> at = place_on(metres, kBeyond - s);
      UT_CHECK(std::hypot(at[0] - want.x, at[1] - want.y) < second.tolerance());
      const Spot end = second.at(length), after = walk(end, s, 0, 0, 1);
      const curves::Vec<2> to = place_on(metres, kBeyond + length + s);
      UT_CHECK(std::hypot(to[0] - after.x, to[1] - after.y) < 2 * second.tolerance());
      const HeightRow row = path.heights().row(0), top = path.heights().row(2);
      UT_CHECK(std::fabs(metres.heights.eval(kBeyond - s) - row.height + s * row.grade) < 1e-10);
      UT_CHECK(std::fabs(metres.heights.eval(kBeyond + length + s) - top.height - s * top.grade) < 1e-10);
    }
    /* no corners where the parts meet */
    for (int i = 1; i < line.heights.pieces.size(); i++) {
      UT_CHECK(line.heights.continuity_at(i) >= 0);
      const double at = line.heights.breaks[i];
      UT_CHECK(std::fabs(line.heights.eval(at, 1, curves::Side::Below) - line.heights.eval(at, 1)) < 1e-12);
    }

    /* the middle of each bend lies on the line that halves the angle at its point */
    UT_CHECK(line.bends.size() == 2 && view(line.bends[0].key) == "b" && view(line.bends[1].key) == "c");
    for (int i = 0; i < 2; i++) {
      const Turn &p = points[size_t(i) + 1], &q = points[size_t(i)], &r = points[size_t(i) + 2];
      const curves::Vec<2> at = place_on(metres, metres.bends[i].middle);
      UT_CHECK(line.bends[i].middle == metres.bends[i].middle * kSteps);
      const double in = std::hypot(p.x - q.x, p.y - q.y), out = std::hypot(r.x - p.x, r.y - p.y);
      const double x = (r.x - p.x) / out - (p.x - q.x) / in, y = (r.y - p.y) / out - (p.y - q.y) / in;
      UT_CHECK(std::fabs((at[0] - p.x) * y - (at[1] - p.y) * x) < 2 * second.tolerance() * std::hypot(x, y));
      UT_CHECK((at[0] - p.x) * x + (at[1] - p.y) * y > 0);
    }
  }

  /* straight lines, with one grade and without room beyond them */
  RoadBench b;
  DefMaker d(line_table(), "d1");
  const auto polyline = [&](const PathPoints &points, bool closed = false) {
    return d.add("curve.polyline", {{"points", waypoint_list(points, line_table())}, {"closed", flag_value(closed)}});
  };
  d.out("curve", polyline({{"a", 0, 0, 1}, {"b", 30, 40, 6}, {"c", 60, 80, 11}}));
  d.out("curve", polyline({{"a", 0, 0, 1}, {"b", 30, 40, 7}, {"c", 60, 80, 11}}));
  d.out("curve", polyline({{"a", 0, 0}, {"b", 30, 40}, {"c", 60, 90}}));
  d.out("curve", polyline({{"a", 0, 0}, {"b", 30, 40}, {"c", 60, 0}}, true));
  use_defs(b, {&d});
  b.run_ok();
  RoadLine line;
  string why;
  UT_CHECK(shape::make_road_line(b.path(0), 0, 1, line, why) && line.bends.size() == 0 && line.begin == 0);
  UT_CHECK(line.plan.length() == 100 && std::fabs(line.heights.eval(50) - 6) < 1e-14 &&
           std::fabs(place_on(line, 100)[1] - 80) < 1e-12);
  const auto refuses = [&](int output, const char *wanted) {
    why = "";
    return !shape::make_road_line(b.path(output), 10, 1, line, why) && is_text(why.c_str(), wanted);
  };
  UT_CHECK(refuses(1, "the line has a corner in its heights, and no profile, at the point \"b\""));
  UT_CHECK(refuses(2, "the line has a corner in plan, and not a bend, at the point \"b\""));
  UT_CHECK(refuses(3, "the line is closed, and has neither a beginning nor an end"));
}

/* ---- Other ops ---- */

void test_sweep()
{
  const SectionPoints wall = {{"a", -0.2, 0}, {"b", 0.2, 0}, {"c", 0.2, 2}, {"d", -0.2, 2}};
  const auto sweep_along = [&](const std::function<std::string(DefMaker &)> &curve, const char *part) {
    DefMaker d(line_table(), "d1");
    const TypeId type = line_table().find_type(shape::kSectionCornerType);
    ListBuilder corners(line_table().type(type)->list);
    for (const SectionPoint &c : wall) {
      const Value v[4] = {text_value(c.key.c_str()), number(c.x), number(c.y), text_value(c.name.c_str())};
      corners.append(v);
    }
    const std::string section = d.add("section.make", {{"corners", list_value(type, corners.finish())}});
    d.out("shape", d.add("sweep", {{"section", section}, {"curve", curve(d)}}));
    RoadBench b({&d});
    return b.fails(ErrorCode::OpFailed, part);
  };
  UT_CHECK(
      sweep_along([](DefMaker &d) { return add_line(d, s_curve()); },
                  "sweep: the path has a bend, \"b\", and only a path of straight runs can have a shape along it"));
  UT_CHECK(sweep_along(
      [](DefMaker &d) {
        return add_heights(d, add_line(d, {{"a", 0, 0}, {"b", 100, 0}}), {{0, 0}, {50, 4}, {100, 0}});
      },
      "sweep: the path has a profile, and only a path without one"));
}

/* Posts 6 m to the left of a line, each 1.5 m higher than the line is there. */
void test_posts()
{
  const double length = length_of(s_curve());
  DefMaker d(line_table(), "d1");
  const std::string curve = add_heights(d, add_line(d, s_curve()), heights_for(length));
  const std::string stations = add_line_stations(d, curve, 12);
  const std::string beside = d.add("frame.make", {{"at", vector_value(0, 6, 0)}});
  const std::string turned = d.add("place.turn", {{"items", stations}, {"by", beside}});
  const std::string number_column = get_column(d, turned, "distance");
  const std::string none = d.add("column.math", {{"a", number_column}, {"number", number(0)}, {"op", "mul"}});
  const std::string up = d.add("column.math", {{"a", none}, {"number", number(1.5)}, {"op", "add"}});
  d.out("coll", d.add("place.offset", {{"items", turned}, {"heights", up}}));
  RoadBench b({&d});
  b.run_ok();
  const SecondLine second(s_curve());
  const Collection &posts = b.coll(0);
  UT_CHECK(posts.size() == int(length / 12) + 1);
  for (int row = 0; row < posts.size(); row++) {
    const double distance = posts.find("distance")->number(row);
    const Frame f = station_frame(posts, row);
    const Spot want = second.at(distance);
    UT_CHECK(std::hypot(f.at[0] - want.x + 6 * std::sin(want.angle), f.at[1] - want.y - 6 * std::cos(want.angle)) <
             1e-3);
    UT_CHECK(std::fabs(f.at[2] - 1.5 - height_at(heights_for(length), distance)) < 1e-10);
  }
}

/* The power line of plan 6 along a line with bends: poles, arms and wires. */
void test_power_line()
{
  const std::string old = read_file("power_line.graph.txt");
  std::string text = old;
  const auto swap = [&](const std::string &from, const std::string &to) {
    const size_t at = text.find(from);
    UT_CHECK(at != std::string::npos);
    text.replace(at, from.size(), to);
  };
  swap("op curve.polyline 1\n", "op curve.alignment 1\n");
  swap("  node 51 curve.polyline\n    before = none\n    closed = value\n",
       "  node 51 curve.alignment\n    before = none\n");
  Bench before, b;
  before.table = b.table = &product_table();
  before.use(old);
  Error error;
  UT_CHECK(read_values(read_file("power_line.values.txt"), before.program, *before.table, before.layout,
                       hash_graph_text(old), Limits(), before.values, error));
  b.options.tier = RunTier::Strict;
  b.use(text);
  for (int def = 0; def < int(before.program.defs.size()); def++) {
    Vector<ValueSlot> slots;
    value_slots(before.program, *before.table, def, slots);
    for (int i = 0; i < int(slots.size()); i++) {
      const int64_t node = before.program.defs[def].nodes[slots[i].at].id;
      const std::string label(view(before.program.defs[def].label));
      if (label != "d8" || node != kPathNode) {
        b.set(label.c_str(), node, before.values.defs[def][i], slots[i].kind, slots[i].key);
      }
    }
  }
  b.set("d8", kPathNode, turn_list(s_curve(), product_table()));
  b.run_ok();
  const auto rows = [&](int output) -> const Collection & {
    return static_cast<const Collection &>(*b.r.outputs[output].object());
  };
  const int poles = rows(kPoleRows).size();
  UT_CHECK(poles > 5 && rows(kArmRows).size() == poles && rows(kConductorRows).size() == 3 * (poles - 1));
  UT_CHECK(rows(kEarthRows).size() == poles - 1 && same_places(SecondLine(s_curve()), rows(kStationRows)));
}

/* ---- Every compiler ---- */

const char *const kHashes[] = {
    "1392ce84f940e2ce829de5452c9860a7",
    "04ab617363aa30f8cc49e009e3fd84fc",
};
std::vector<std::string> all_hashes()
{
  ProfileBench b(s_curve());
  const double length = length_of(s_curve());
  const Path &path = b.of(heights_for(length));
  const SavedForm form(shape::kCurveType, line_table());
  Hasher128 h(ident::tag::TestOnly), line_hash(ident::tag::TestOnly);
  h.str(form.bytes(path)).h128(b.r.outputs[1].content_hash());
  RoadLine line;
  string why;
  UT_CHECK(shape::make_road_line(path, 300, 0x1p13, line, why));
  line.plan.hash_into(line_hash);
  line.heights.hash_into(line_hash);
  return {hash_text(h.finish()), hash_text(line_hash.finish())};
}

} // namespace

int main(int argc, char **argv)
{
  const std::vector<std::string> got = all_hashes();
  if (argc == 2 && !strcmp(argv[1], "--hashes")) {
    for (const std::string &h : got) {
      printf("    \"%s\",\n", h.c_str());
    }
    return 0;
  }
  test_profile();
  test_profile_refused();
  test_raise();
  test_raise_refused();
  test_saved();
  test_road_line();
  test_sweep();
  test_posts();
  test_power_line();
  for (size_t i = 0; i < std::size(kHashes); i++) {
    UT_CHECK(is_text(got[i], kHashes[i]));
  }
  return ut_test_end();
}
