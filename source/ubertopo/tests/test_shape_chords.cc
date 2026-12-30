/* shape/: curve.chords, a line with bends and a profile as one of straight pieces, and rails along it (docs/plans/
 * 2026-12-30-sweep-arcs.md). test_proc_road_barrier.cc has a whole road with a crash barrier.
 *
 *   test_shape_chords           all tests
 *   test_shape_chords --hashes  prints what kHashes has to be */

#include "support/shape_lines.h"
#include "support/shape_sweeps.h"
#include "support/terrain_ground.h"

#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

const double kPi = std::acos(-1.0);

/** line_table() with `test.corner`, which puts two short straight runs with a corner between them before a line. */
const OpTable &chord_table()
{
  static const OpTable table = [] {
    OpTable t = line_table();
    const TypeId curve = t.find_type(shape::kCurveType);
    OpDef op;
    op.name = "test.corner";
    op.inputs.append(InputDef{"curve", curve, false, Value()});
    op.outputs.append(OutputDef{"curve", curve});
    op.tier = OpTier::Exact;
    op.fn = [](OpCall &call) {
      const Path &path = call.object<Path>(0);
      Vector<shape::Waypoint> points;
      points.append({make_string("k0"), call.make_id("k0"), path.x(0) - 0.5, path.y(0) + 0.3, 0});
      points.append({make_string("k1"), call.make_id("k1"), path.x(0) - 0.2, path.y(0), 0});
      for (const shape::Waypoint &p : shape::waypoints_of(path)) {
        points.append(p);
      }
      string why;
      ObjectPtr made = shape::make_path(std::move(points), false, why);
      made ? call.give(0, std::move(made)) : call.fail(why);
    };
    string why;
    UT_CHECK(t.add_op(std::move(op), why) >= 0);
    return t;
  }();
  return table;
}

/** What curve.chords is asked for. */
struct Ask {
  double deviation = 0.02, angle = 5, from = 0, to = 0;
};
std::string add_chords(DefMaker &d, const std::string &curve, const Ask &a)
{
  return d.add("curve.chords", {{"curve", curve},
                                {"deviation", number(a.deviation)},
                                {"angle", number(a.angle)},
                                {"from", number(a.from)},
                                {"to", number(a.to)}});
}

/** The beam of a crash barrier. Its side towards the road is @p x to the left of the line. */
SectionPoints beam(double x)
{
  return {{"b0", x - 0.08, 0.44, "back"}, {"f0", x - 0.05, 0.44, "beam"}, {"f1", x, 0.50, "beam"},
          {"f2", x - 0.05, 0.58, "beam"}, {"f3", x - 0.05, 0.61, "beam"}, {"f4", x, 0.69, "beam"},
          {"f5", x - 0.05, 0.75, "beam"}, {"b1", x - 0.08, 0.75, "back"}};
}

/** A line (the output 1) and its chords (0). With a section also what is swept along them (2), its body after the full
 * check (3), and places on the chords (4) and on the line (5). */
struct ChordBench : RoadBench {
  ChordBench(const Turns &points, const HeightsAt &heights, const Ask &ask = {}, const SectionPoints &section = {},
             double spacing = 2)
  {
    table = &chord_table();
    DefMaker d(*table, "d1");
    std::string line = add_line(d, points);
    if (!heights.empty()) {
      line = add_heights(d, line, heights);
    }
    node_ = heights.empty() ? 2 : 6;
    const std::string chords = add_chords(d, line, ask);
    d.out("curve", chords);
    d.out("curve", line);
    if (!section.empty()) {
      const std::string shape = d.add("sweep", {{"section", add_section(d, section, true, *table)}, {"curve", chords}});
      d.out("shape", shape);
      d.out("body", add_finish(d, shape, true));
      /* also at the corners */
      d.out("coll", add_line_stations(d, chords, spacing, true));
      d.out("coll", add_line_stations(d, line, spacing, true));
    }
    use_defs(*this, {&d});
  }
  void ask(const Ask &a)
  {
    const double values[] = {a.deviation, a.angle, a.from, a.to};
    for (int i = 0; i < 4; i++) {
      set("d1", node_, number(values[i]), Kind::Input, i + 1);
    }
  }
  const Path &of(const Ask &a)
  {
    ask(a);
    run_ok();
    return path(0);
  }
  bool refuses(const Ask &a, const char *part)
  {
    ask(a);
    return fails(ErrorCode::OpFailed, part);
  }

private:
  int64_t node_ = 0;
};

/** A bend in the origin that turns by @p degrees, with @p leg metres of straight line on both sides. */
Turns one_bend(double radius, double degrees, double transition = 0, double leg = 40)
{
  const double turn = degrees * kPi / 180, room = shape::bend_room({radius, transition, turn}) + leg;
  return {{"a", -room, 0}, {"b", 0, 0, radius, transition}, {"c", room * std::cos(turn), room * std::sin(turn)}};
}
/** Two bends of 45 degrees with @p gap metres between them. The second goes on to the same side or back. */
Turns two_bends(double gap, bool same_side, double second_radius = 30)
{
  const double turn = kPi / 4, room = shape::bend_room({30, 0, turn});
  const double other = shape::bend_room({second_radius, 0, turn});
  const double leg = room + gap + other, x = leg * std::cos(turn), y = leg * std::sin(turn);
  const double last = same_side ? 2 * turn : 0, far = other + 20;
  return {{"a", -room - 20, 0},
          {"b", 0, 0, 30},
          {"c", x, y, second_radius},
          {"d", x + far * std::cos(last), y + far * std::sin(last)}};
}
double length_of(const Turns &points)
{
  LineBench b;
  return Measured(b.of(points)).length();
}
/** Heights that go up and down by about @p grade. */
HeightsAt hilly(double length, double grade)
{
  const double z[] = {0, 0.2, 0.5, 0.6, 0.4, 0.3, 0.6};
  HeightsAt out;
  for (int i = 0; i <= 6; i++) {
    out.push_back({length * i / 6, 20 + z[i] * grade * length / 2});
  }
  return out;
}

/* ---- Names and places ---- */

void test_names()
{
  const Turns points = one_bend(30, 40);
  ChordBench b(points, {});
  const Path &all = b.of({});
  UT_CHECK(is_text(keys_text(all), "a b/in b/1 b/2 b/3 b/4 b/5 b/6 b/7 b/8 b/9 b/out c"));
  UT_CHECK(!all.has_bends() && all.heights().empty() && !all.closed());
  const Path &line = b.path(1);
  const Measured along(line);
  for (const auto &[point, own] : {std::pair(0, 0), {1, 1}, {11, 2}, {12, 3}}) {
    UT_CHECK(all.id(point) == line.id(own) && all.x(point) == line.x(own) && all.y(point) == line.y(own));
  }
  for (int i = 1; i < 10; i++) {
    const Frame f = along.on_run(1, i / 10.0);
    UT_CHECK(std::hypot(all.x(1 + i) - f.at[0], all.y(1 + i) - f.at[1]) < 1e-12);
  }
  /* the plan's table: the angle decides below a radius of 21 m, and the deviation above it */
  for (const auto &[radius, pieces] : {std::pair(12.0, 12), {30.0, 15}, {120.0, 29}, {500.0, 59}}) {
    ChordBench other(one_bend(radius, 60), {});
    UT_CHECK(other.of({}).runs() == pieces + 2 && other.of({1e9}).runs() == 12 + 2);
  }

  /* cuts */
  const double in = along.start(1), out = along.start(2), length = along.length();
  UT_CHECK(is_text(keys_text(b.of({0.02, 5, 10, in + 5})), "/from b/in b/1 b/2 /to"));
  UT_CHECK(b.path(0).x(0) == line.x(0) + 10);
  UT_CHECK(is_text(keys_text(b.of({0.02, 5, in + 5, 0})), "/from b/1 b/2 b/3 b/4 b/5 b/6 b/7 b/out c"));
  UT_CHECK(is_text(keys_text(b.of({0.02, 5, in + 5, in + 7})), "/from /to"));
  /* a negative `to` is measured from the end, and a point that is near keeps its name there too */
  b.of({0.02, 5, 10, in + 5});
  const double at[2] = {b.path(0).x(4), b.path(0).y(4)};
  UT_CHECK(is_text(keys_text(b.of({0.02, 5, 10, in + 5 - length})), "/from b/in b/1 b/2 /to"));
  UT_CHECK(std::hypot(b.path(0).x(4) - at[0], b.path(0).y(4) - at[1]) < 1e-9);
  UT_CHECK(is_text(keys_text(b.of({0.02, 5, in, out - length + 0.0199})), "b/in b/1 b/2 b/3 b/4 b/5 b/6 b/7 b/8 b/9 b/out"));
  UT_CHECK(b.of({0.02, 5, 0, -0.0199}).size() == b.of({}).size());
  /* within 2 cm of a point it is that point */
  for (const double off : {-0.0199, -1e-9, 0.0, 1e-9, 0.0199}) {
    const std::string keys = keys_text(b.of({0.02, 5, in + off, out - off}));
    UT_CHECK(is_text(keys, "b/in b/1 b/2 b/3 b/4 b/5 b/6 b/7 b/8 b/9 b/out"));
    UT_CHECK(b.path(0).id(0) == b.path(1).id(1));
    UT_CHECK(b.of({0.02, 5, off, length + off}).size() == 13 && b.path(0).x(12) == b.path(1).x(3));
  }
  UT_CHECK(is_text(keys_text(b.of({0.02, 5, 0.021, length - 0.021})), "/from b/in b/1 b/2 b/3 b/4 b/5 b/6 b/7 b/8 b/9 "
                                                                      "b/out /to"));

  /* new corners on a straight run have the key of its start, and the result has the heights of the profile */
  const HeightsAt climb = hilly(length, 0.1);
  ChordBench up(points, climb);
  const Path &high = up.of({});
  const std::string keys = keys_text(high);
  UT_CHECK(keys.find("a a/1 a/2 ") == 0 && keys.find(" b/out b/out/1 b/out/2 ") != std::string::npos);
  const Measured measured(up.path(1));
  for (int i = 0; i < high.size(); i++) {
    const std::string key(high.key(i));
    if (key.rfind("b/out/", 0) == 0) {
      const int piece = std::stoi(key.substr(6)), pieces = piece + high.size() - 1 - i;
      const double at = measured.start(2) + measured.length(2) * piece / pieces;
      UT_CHECK(std::fabs(high.z(i) - up.path(1).heights().at(at)) < 1e-12);
    }
  }
}

/* What a path without bends and without a profile gives, and what the op does with its own result. */
void test_unchanged()
{
  DefMaker d(chord_table(), "d1");
  const auto polyline = [&d](const PathPoints &points, bool closed) {
    return d.add("curve.polyline", {{"points", waypoint_list(points, chord_table())}, {"closed", flag_value(closed)}});
  };
  const PathPoints points = {{"a", 0.1, 0.2, 3}, {"b", 30.7, 1e-14, 4}, {"c", 30.7, 41.3, 9}};
  const std::string open = polyline(points, false), loop = polyline(points, true);
  const std::string line = add_heights(d, add_line(d, one_bend(30, 60)), hilly(length_of(one_bend(30, 60)), 0.1));
  const std::string once = add_chords(d, line, {});
  for (const std::string &path : {open, loop, once}) {
    d.out("curve", path);
    d.out("curve", add_chords(d, path, {}));
  }
  d.out("curve", add_chords(d, open, {0.02, 5, 10, 50}));
  const std::string corner = d.add("test.corner", {{"curve", add_line(d, one_bend(30, 60, 0, 0))}});
  d.out("curve", add_chords(d, corner, {}));
  RoadBench b;
  b.table = &chord_table();
  use_defs(b, {&d});
  b.run_ok();
  const SavedForm form(shape::kCurveType, chord_table());
  for (int i = 0; i < 6; i += 2) {
    UT_CHECK(form.bytes(b.path(i)) == form.bytes(b.path(i + 1)));
  }
  UT_CHECK(is_text(path_text(b.path(6)).substr(0, 6), "/from ") && b.path(6).size() == 3);
  UT_CHECK(b.path(6).id(1) == b.path(0).id(1) && b.path(6).z(1) == 4);
  /* a corner between two short runs stays, and the straight run behind it is joined to the bend */
  UT_CHECK(is_text(keys_text(b.path(7)).substr(0, 14), "k0 k1 b/1 b/2 "));
}

/* ---- The two limits ---- */

double segment_distance(const double p[3], const double a[3], const double b[3])
{
  double along = 0, square = 0;
  for (int c = 0; c < 3; c++) {
    along += (p[c] - a[c]) * (b[c] - a[c]);
    square += (b[c] - a[c]) * (b[c] - a[c]);
  }
  const double t = square > 0 ? std::clamp(along / square, 0.0, 1.0) : 0;
  double sum = 0;
  for (int c = 0; c < 3; c++) {
    const double off = p[c] - a[c] - t * (b[c] - a[c]);
    sum += off * off;
  }
  return std::sqrt(sum);
}

/** How far the line is from the path at most, from @p from to @p to. */
double most_off(const SecondLine &line, const shape::HeightLine *heights, const Path &path, double from, double to)
{
  double most = 0;
  constexpr int kSamples = 1200;
  for (int i = 0; i <= kSamples; i++) {
    const double at = from + (to - from) * i / kSamples;
    const Spot spot = line.at(at);
    const double p[3] = {spot.x, spot.y, heights ? heights->at(at) : 0};
    double least = 1e9;
    for (int run = 0; run < path.runs(); run++) {
      const double a[3] = {path.x(run), path.y(run), path.z(run)};
      const double b[3] = {path.x(run + 1), path.y(run + 1), path.z(run + 1)};
      if (std::fabs(a[0] - p[0]) + std::fabs(a[1] - p[1]) < 60 + std::hypot(b[0] - a[0], b[1] - a[1]) * 1.5) {
        least = std::min(least, segment_distance(p, a, b));
      }
    }
    most = std::max(most, least);
  }
  return most;
}
/** The largest turn between two runs, in degrees. */
double most_turn(const Path &path)
{
  const Measured along(path);
  double most = 0;
  for (int run = 0; run + 1 < path.runs(); run++) {
    const shape::Direction a = along.direction(run), b = along.direction(run + 1);
    most = std::max(most, std::fabs(std::atan2(a.x * b.y - a.y * b.x, a.x * b.x + a.y * b.y)));
  }
  return most * 180 / kPi;
}

void test_limits()
{
  litestl::test::SplitMix64 random{42};
  const auto from_to = [&](double a, double b) { return a + (b - a) * double(random.next() >> 11) * 0x1p-53; };
  int made = 0, with_heights = 0, with_cuts = 0;
  double off = 0, turn = 0;
  for (int i = 0; i < 260; i++) {
    Turns points;
    double x = 0, y = 0, angle = from_to(-3, 3);
    const int count = 3 + int(from_to(0, 4));
    for (int k = 0; k < count; k++) {
      points.push_back({std::string(1, char('a' + k)), x, y, from_to(12, 200)});
      points.back().transition = from_to(0, 1) < 0.5 ? from_to(1, 25) : 0;
      const double leg = from_to(40, 200);
      angle += from_to(-1.2, 1.2);
      x += leg * std::cos(angle);
      y += leg * std::sin(angle);
    }
    const SecondLine line(points);
    if (!line.refused.empty()) {
      continue;
    }
    HeightsAt heights;
    if (from_to(0, 1) < 0.6) {
      const int parts = std::max(1, int(line.length / from_to(25, 120)));
      double z = 0;
      for (int k = 0; k <= parts; k++) {
        heights.push_back({line.length * k / parts, z});
        z += from_to(-0.08, 0.08) * line.length / parts;
      }
    }
    Ask ask;
    ask.deviation = from_to(0, 1) < 0.5 ? 0.02 : from_to(0.001, 0.3);
    ask.angle = from_to(1, 15);
    if (from_to(0, 1) < 0.5) {
      ask.from = from_to(0, line.length * 0.4);
      ask.to = from_to(line.length * 0.5, line.length);
    }
    ChordBench b(points, heights, ask);
    b.run_ok();
    const Path &path = b.path(0), &before = b.path(1);
    const double end = ask.to > 0 ? ask.to : line.length;
    const double worst = most_off(line, heights.empty() ? nullptr : &before.heights(), path, ask.from, end);
    const double sharpest = most_turn(path);
    UT_CHECK(worst <= ask.deviation * (1 + 1e-5) + line.tolerance() && sharpest <= ask.angle * (1 + 1e-5));
    off = std::max(off, worst / ask.deviation);
    turn = std::max(turn, sharpest / ask.angle);
    made++;
    with_heights += !heights.empty();
    with_cuts += ask.to > 0;
  }
  UT_CHECK(made > 100 && with_heights > 50 && with_cuts > 40);
  /* no finer than needed */
  UT_CHECK(off > 0.98 && turn > 0.98);

  /* a hump of the profile alone, on a straight line */
  const Turns straight = {{"a", 0, 0}, {"b", 100, 0}};
  ChordBench hump(straight, {{0, 0}, {50, 5}, {100, 0}});
  const Path &path = hump.of({});
  const double worst = most_off(SecondLine(straight), &hump.path(1).heights(), path, 0, 100);
  UT_CHECK(path.runs() > 5 && worst <= 0.02 && worst > 0.01);
  /* and one so sharp that the pieces would be shorter than 1 cm */
  ChordBench sharp({{"a", 0, 0}, {"b", 1, 0}}, {{0, 0}, {0.49, 0}, {0.5, 0.0015}, {0.51, 0}, {1, 0}});
  UT_CHECK(sharp.of({0.001}).runs() <= 100);
}

/* ---- Rails and posts ---- */

using Edges = std::vector<std::array<std::array<double, 3>, 2>>;
/** The edges of the faces that the section's side @p side made. */
Edges edges_of(const Shape &s, const char *side)
{
  Edges out;
  for (int face = 0; face < s.faces().size(); face++) {
    if (cell_text(s, face, shape::kSideColumn) != side) {
      continue;
    }
    const int loop = s.loops()->first_loop(face), size = s.loops()->size(loop);
    const int *points = s.loops()->points(loop);
    for (int i = 0; i < size; i++) {
      const shape::StepPoint a = (*s.places())[points[i]], b = (*s.places())[points[(i + 1) % size]];
      out.push_back({{{a.x * shape::kStep, a.y * shape::kStep, a.z * shape::kStep},
                      {b.x * shape::kStep, b.y * shape::kStep, b.z * shape::kStep}}});
    }
  }
  return out;
}
/** How far the posts are from the beam at most: places @p x to the left of the stations and half a metre above them, and
 * the edge that beam() has there. */
double posts_off(const ChordBench &b, int stations, double x)
{
  double most = 0;
  const Edges edges = edges_of(b.shape(2), "f1");
  const Collection &rows = b.coll(stations);
  UT_CHECK(rows.size() > 10);
  for (int row = 0; row < rows.size(); row++) {
    const Frame f = station_frame(rows, row);
    const double c = f.turn[0] * f.turn[0] - f.turn[3] * f.turn[3], s = 2 * f.turn[0] * f.turn[3];
    const double size = std::hypot(c, s), at[3] = {f.at[0] - s / size * x, f.at[1] + c / size * x, f.at[2] + 0.5};
    double least = 1e9;
    for (const auto &[from, to] : edges) {
      least = std::min(least, segment_distance(at, from.data(), to.data()));
    }
    most = std::max(most, least);
  }
  return most;
}

void test_posts()
{
  /* The largest distances in metres, with places every 3 cm and at the corners. The bend goes to the left, so x < 0 is
   * outside. */
  const struct {
    double radius, x, angle, grade, on_chords;
  } cases[] = {{12, -4.6, 5, 0, 0.0045}, {12, 4.6, 5, 0, 0.018},    {30, -4.6, 5, 0, 0.0029}, {30, 4.6, 5, 0, 0.0115},
               {30, 4.6, 2, 0, 0.0032},  {120, -4.6, 5, 0, 0.0009}, {120, 4.6, 5, 0, 0.0035}, {12, 4.6, 5, 0.1, 0.036},
               {12, -4.6, 5, 0.1, 0.016}};
  for (const auto &c : cases) {
    const Turns points = one_bend(c.radius, 60, 0, 12);
    const double length = length_of(points);
    const HeightsAt heights = c.grade > 0 ? HeightsAt{{0, 5}, {length, 5 + c.grade * length}} : HeightsAt();
    ChordBench b(points, heights, {0.02, c.angle}, beam(c.x), 0.03);
    b.run_ok();
    const double on_chords = posts_off(b, 4, c.x), on_line = posts_off(b, 5, c.x);
    const bool good = on_chords <= c.on_chords && on_chords > c.on_chords / 3;
    if (!good) {
      fprintf(stderr, "radius %g, x %g, angle %g, grade %g: %.5f m, on the line %.5f m\n", c.radius, c.x, c.angle,
              c.grade, on_chords, on_line);
    }
    UT_CHECK(good);
    /* in a wide bend, posts on the line itself would stand off the rail */
    UT_CHECK(c.radius < 120 || on_line > 0.018);
  }
}

/* Rails along bends that climb, with the full check: a beam, a handrail of 5 cm, and a pipe of 6 cm. */
void test_climbing()
{
  SectionPoints pipe;
  for (int i = 0; i < 8; i++) {
    pipe.push_back({"p" + std::to_string(i), 0.03 * std::cos(i * kPi / 4), 1 + 0.03 * std::sin(i * kPi / 4), "pipe"});
  }
  const SectionPoints handrail = {{"a", 0.025, 0.95}, {"b", 0.025, 1}, {"c", -0.025, 1}, {"d", -0.025, 0.95}};
  for (const double radius : {10.0, 40.0}) {
    const Turns points = one_bend(radius, 120, radius / 4, 5);
    const HeightsAt heights = hilly(length_of(points), 0.2);
    for (const SectionPoints &section : {beam(-4.6), beam(4.6), handrail, pipe}) {
      for (const double from : {0.0, 9.0}) {
        ChordBench b(points, heights, {0.02, 5, from}, section);
        b.run_ok();
        const Shape &s = b.shape(2);
        UT_CHECK(s.spaces().size() == 1 && all_differ(s) && b.body(3).k.regions.live_count() == 2);
        UT_CHECK(s.faces().size() >= int(section.size()) * b.path(0).runs() + 2);
        /* each side once for each piece, by the corner where the piece begins */
        std::map<std::string, std::set<std::string>> corners;
        for (int face = 0; face < s.faces().size(); face++) {
          if (s.face_class(face) != "cap") {
            corners[cell_text(s, face, shape::kSideColumn)].insert(std::string(s.corner(face)));
          }
        }
        UT_CHECK(corners.size() == section.size());
        for (const auto &[side, all] : corners) {
          UT_CHECK(int(all.size()) == b.path(0).runs());
        }
      }
    }
  }
}

/* ---- What stays after a change ---- */

std::set<PersistentId> face_ids(const ChordBench &b)
{
  std::set<PersistentId> out;
  const IdArrayPtr &ids = b.shape(2).faces().ids();
  for (int i = 0; i < ids->size(); i++) {
    out.insert((*ids)[i]);
  }
  UT_CHECK(int(out.size()) == ids->size());
  return out;
}
int common(const std::set<PersistentId> &a, const std::set<PersistentId> &b)
{
  return int(std::count_if(a.begin(), a.end(), [&b](const PersistentId &id) { return b.count(id) > 0; }));
}

void test_changes()
{
  const auto made = [](const Turns &points, const Ask &ask, const HeightsAt &heights = {}) {
    ChordBench b(points, heights, ask, beam(-4.6));
    b.run_ok();
    return face_ids(b);
  };
  const Turns points = one_bend(120, 60, 40, 60);
  const std::set<PersistentId> before = made(points, {});
  UT_CHECK(before.size() == 322);
  /* an angle that doesn't decide, and a radius with the same number of pieces */
  UT_CHECK(made(points, {0.02, 3}) == before && made(one_bend(118, 60, 40, 60), {}) == before);
  const std::set<PersistentId> finer = made(points, {0.01});
  UT_CHECK(finer.size() == 450 && common(before, finer) == 322);
  /* the sides of the first piece and the cap at the beginning */
  const std::set<PersistentId> cut = made(points, {0.02, 5, 10});
  UT_CHECK(cut.size() == 322 && common(before, cut) == 322 - 9);
  const double length = length_of(points);
  const std::set<PersistentId> climbing = made(points, {}, hilly(length, 0.05));
  HeightsAt higher = hilly(length, 0.05);
  for (HeightAt &h : higher) {
    h.height *= 1.001;
  }
  UT_CHECK(made(points, {}, higher) == climbing);

  /* a cut in one bend changes the names of no other bend */
  const auto ids_of_bend = [](const Path &path, const std::string &bend) {
    std::vector<PersistentId> out;
    for (int i = 0; i < path.size(); i++) {
      if (std::string(path.key(i)).rfind(bend + "/", 0) == 0) {
        out.push_back(path.id(i));
      }
    }
    return out;
  };
  ChordBench b(two_bends(10, true), {});
  const std::vector<PersistentId> second = ids_of_bend(b.of({}), "c"), first = ids_of_bend(b.of({}), "b");
  UT_CHECK(second.size() == 12 && first.size() == 12);
  UT_CHECK(ids_of_bend(b.of({0.02, 5, 27}), "c") == second && ids_of_bend(b.path(0), "b").size() < 12);
}

/* ---- Short runs ---- */

/* Short straight runs between two bends, and cuts beside all corners. A section can be swept along all of them. */
void test_short_runs()
{
  const double gaps[] = {0, 0.00005, 0.005, 0.02, 0.05, 0.08, 0.12, 0.3, 0.8, 2};
  for (const bool same_side : {true, false}) {
    for (const double gap : gaps) {
      for (const double x : {-4.6, 4.6}) {
        ChordBench b(two_bends(gap, same_side), {}, {}, beam(x));
        b.run_ok();
        const std::string keys = keys_text(b.path(0));
        /* joined below half a piece, which is about a metre */
        UT_CHECK((keys.find(" c/in ") == std::string::npos) == (gap < 1));
      }
    }
  }

  const Turns points = two_bends(0.05, true);
  for (const double x : {-4.6, 4.6}) {
    ChordBench b(points, {}, {}, beam(x));
    b.run_ok();
    Vector<double> corners;
    double length = 0;
    {
      const Measured along(b.path(1));
      for (int corner = 0; corner <= along.runs(); corner++) {
        corners.append(along.start(corner));
      }
      length = along.length();
    }
    for (const double corner : corners) {
      for (const double off : {0.0, 0.005, 0.0101, 0.0201, 0.03, 0.09, 0.4, 1.0, 1.1, 2.3}) {
        for (const double at : {corner - off, corner + off}) {
          if (at > 0.5 && at < length - 0.02) {
            b.of({0.02, 5, at});
          }
          if (at > 0.02 && at < length - 0.5) {
            b.of({0.02, 5, 0, at});
          }
        }
      }
    }
  }

  /* A tight bend of 10 cm behind a wide one isn't joined to it, as all of the wide one would get its short pieces. */
  Turns tight = two_bends(0, true, 12);
  const double turn = 0.1 / 12, room = shape::bend_room({30, 0, kPi / 4}), other = shape::bend_room({12, 0, turn});
  tight[2] = {"c", (room + other) * std::cos(kPi / 4), (room + other) * std::sin(kPi / 4), 12};
  tight[3] = {"d", tight[2].x + 20 * std::cos(kPi / 4 + turn), tight[2].y + 20 * std::sin(kPi / 4 + turn)};
  ChordBench b(tight, {}, {}, beam(4.6));
  UT_CHECK(b.fails(ErrorCode::OpFailed, "is too short for the turns at its ends"));
}

/* ---- Messages and other ops ---- */

void test_refused()
{
  const Turns points = {{"a", 0, 0}, {"b", 100, 0, 30}, {"c", 100, 100}};
  ChordBench b(points, {});
  UT_CHECK(b.refuses({0.0005}, "curve.chords: deviation is 5e-04, but has to be at least 0.001 m"));
  UT_CHECK(b.refuses({-1}, "deviation is -1"));
  UT_CHECK(b.of({0.001, 1}).size() > 90 && b.of({5, 30}).size() == 6);
  UT_CHECK(b.refuses({0.02, 0.9}, "curve.chords: angle is 0.9, but has to be from 1 to 30 degrees"));
  UT_CHECK(b.refuses({0.02, 31}, "angle is 31"));
  UT_CHECK(b.refuses({0.02, 5, -0.03}, "curve.chords: from is -0.03, but the curve goes from 0 to 187.1"));
  UT_CHECK(b.refuses({0.02, 5, 188}, "from is 188, but the curve goes from 0 to 187.1"));
  UT_CHECK(b.refuses({0.02, 5, 0, 188}, "to is 188, but the curve goes from 0 to 187.1"));
  UT_CHECK(b.refuses({0.02, 5, 0, -188}, "to is -188, but the curve goes from 0 to 187.1"));
  UT_CHECK(b.refuses({0.02, 5, 50, -150}, "from is 50, but has to be at least 1 cm before the end, which is at 37.1"));
  UT_CHECK(b.refuses({0.02, 5, 50, 40}, "from is 50, but has to be at least 1 cm before the end, which is at 40 m"));
  UT_CHECK(b.refuses({0.02, 5, 50, 50.005}, "which is at 50.005 m"));
  UT_CHECK(b.of({0.02, 5, 50, 50.01}).size() == 2);

  /* The end of the path is 7 mm after a bend of 5 cm, whose profile asks for pieces of 1 cm. The end of the path stays,
   * and that of the bend doesn't. */
  const double half = 10 * std::tan(0.0025), after = half + 0.007;
  const Turns tiny_bend = {{"a", 0, 0}, {"b", 1, 0, 10}, {"c", 1 + after * std::cos(0.005), after * std::sin(0.005)}};
  HeightsAt waves = {{0, 0}};
  for (int i = 0; i < 6; i++) {
    waves.push_back({0.97 + 0.01 * i, i % 2 ? 0.001 : 0});
  }
  waves.push_back({length_of(tiny_bend), 0});
  ChordBench tiny(tiny_bend, waves);
  const std::string keys = keys_text(tiny.of({0.001}));
  UT_CHECK(keys_text(tiny.path(1)).find("b/in b/out c") != std::string::npos);
  UT_CHECK(keys.find(" b/2 b/3 c") != std::string::npos);

  /* pieces of 1 cm on 200 m */
  ChordBench many({{"a", 0, 0}, {"b", 200, 0}}, {{0, 0}, {0.01, 0.001}, {0.02, 0}, {200, 0}});
  many.options.limits.max_ids = 10000;
  UT_CHECK(many.refuses({0.001}, "curve.chords: more than 10000 rows"));

  RoadBench closed, twice;
  closed.table = twice.table = &chord_table();
  DefMaker d(chord_table(), "d1");
  const Value corners = waypoint_list({{"a", 0, 0}, {"b", 100, 0}, {"c", 0, 100}}, chord_table());
  const std::string loop = d.add("curve.polyline", {{"points", corners}, {"closed", flag_value(true)}});
  d.out("curve", add_chords(d, loop, {0.02, 5, 3}));
  use_defs(closed, {&d});
  UT_CHECK(closed.fails(ErrorCode::OpFailed, "curve.chords: from is 3, but has to be 0, as the curve is closed"));
  closed.set("d1", 2, number(0), ValueSlot::Kind::Input, 3);
  closed.set("d1", 2, number(8), ValueSlot::Kind::Input, 4);
  UT_CHECK(closed.fails(ErrorCode::OpFailed, "curve.chords: to is 8, but has to be 0, as the curve is closed"));

  /* the result with another profile, once more */
  const Turns straight = {{"a", 0, 0}, {"b", 100, 0}};
  const HeightsAt hump = {{0, 0}, {50, 5}, {100, 0}}, wave = {{0, 0}, {3, 0.4}, {6, 0}, {100, 0}};
  DefMaker again(chord_table(), "d1");
  const std::string once = add_chords(again, add_heights(again, add_line(again, straight), hump), {});
  again.out("curve", add_chords(again, add_heights(again, once, wave), {0.001}));
  use_defs(twice, {&again});
  UT_CHECK(twice.fails(ErrorCode::OpFailed, "curve.chords: two points have the key \"a/1\""));
}

/* ground.drape before the op and after it. */
void test_drape()
{
  const Turns points = one_bend(30, 60);
  DefMaker d(chord_table(), "d1");
  const Heights heights(25, 25, hill);
  const std::string ground = add_terrain(d, heights, {});
  const std::string line = add_heights(d, add_line(d, points), hilly(length_of(points), 0.1));
  const auto drape = [&](const std::string &curve) {
    return d.add("ground.drape", {{"terrain", ground}, {"curve", curve}, {"step", number(1)}});
  };
  const std::string after = drape(add_chords(d, line, {}));
  d.out("curve", after);
  d.out("curve", add_chords(d, after, {}));
  d.out("curve", add_chords(d, after, {0.02, 5, 20, 60}));
  RoadBench b;
  b.table = &chord_table();
  use_defs(b, {&d});
  b.run_ok();
  const std::string keys = keys_text(b.path(0));
  UT_CHECK(keys.find(" b/1 b/1~1 b/1~2 b/2 ") != std::string::npos && keys.find(" a/1 a/1~1 ") != std::string::npos);
  for (int i = 0; i < b.path(0).size(); i++) {
    UT_CHECK(std::fabs(b.path(0).z(i) - surface_at(heights, 5, b.path(0).x(i), b.path(0).y(i)).height) < 1e-9);
  }
  const SavedForm form(shape::kCurveType, chord_table());
  UT_CHECK(form.bytes(b.path(0)) == form.bytes(b.path(1)));
  UT_CHECK(b.path(2).key(0) == "/from" && b.path(2).key(b.path(2).size() - 1) == "/to");
}

/* ---- Every compiler ---- */

const char *const kHashes[] = {
    "d9b0df4a39a7930e5c20bbe6771c8bb1",
    "e3bc96a123a51d9348c115b0bd39a19f",
};
/** No function of libm is used for the numbers. */
std::vector<std::string> all_hashes()
{
  const Turns points = {{"a", -80, 3}, {"b", 0, 0, 45, 12}, {"c", 70, 65, 25}, {"d", 170, 40}};
  const double length = length_of(points);
  const SavedForm form(shape::kCurveType, chord_table());
  std::vector<std::string> out;
  for (const Ask &ask : {Ask(), Ask{0.007, 3, 21.5, 160}}) {
    ChordBench b(points, hilly(length, 0.1), ask, beam(-4.6));
    b.run_ok();
    Hasher128 h(ident::tag::TestOnly);
    h.str(form.bytes(b.path(0))).h128(b.r.outputs[2].content_hash()).h128(b.r.outputs[4].content_hash());
    out.push_back(hash_text(h.finish()));
  }
  return out;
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
  test_names();
  test_unchanged();
  test_limits();
  test_posts();
  test_climbing();
  test_changes();
  test_short_runs();
  test_refused();
  test_drape();
  for (size_t i = 0; i < std::size(kHashes); i++) {
    UT_CHECK(is_text(got[i], kHashes[i]));
  }
  return ut_test_end();
}
