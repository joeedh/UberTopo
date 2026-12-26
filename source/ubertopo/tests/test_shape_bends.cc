/* shape/: bends of a path, the op curve.alignment, and stations along bends (docs/plans/2026-12-25-terrain-and-road/
 * ops.md, "The road's line"). Every place is compared with a numerical integration (support/shape_lines.h).
 *
 *   test_shape_bends           all tests
 *   test_shape_bends --hashes  prints what kHashes has to be */

#include "support/shape_lines.h"

#include "litestl/math/detmath.h"

#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

using litestl::test::SplitMix64;

/* A transition of 30 m, one of 0, and two bends that are far apart. */
const Turns kRoad = {{"a", -310, 12}, {"b", 20, 40, 120, 30}, {"c", 140, 260, 60, 0}, {"d", 420, 300}};
/* The same with an S-curve: the bends at b and c touch. */
const Turns touching(double gap)
{
  const double b = shape::bend_room({50, 20, 1}), c = shape::bend_room({30, 0, -1});
  const double leg = b + c + gap, s = std::sin(1), co = std::cos(1);
  return {{"a", -200, 0}, {"b", 0, 0, 50, 20}, {"c", leg * co, leg * s, 30, 0}, {"d", leg * co + 150, leg * s}};
}

/* ---- The points of a path ---- */

void test_points()
{
  LineBench b;
  const Path &path = b.of(kRoad);
  UT_CHECK(is_text(keys_text(path), "a b/in b/out c/in c/out d") && !path.closed() && path.has_bends());
  UT_CHECK(path.bend(1).radius == 120 && path.bend(1).transition == 30 && path.bend(1).turn > 0);
  UT_CHECK(path.bend(3).radius == 60 && path.bend(3).transition == 0 && path.bend(3).turn < 0);
  UT_CHECK(!path.bend(0) && !path.bend(2) && !path.bend(4) && path.bend_key(1) == "b" && path.bend_key(3) == "c");
  const SecondLine second(kRoad);
  UT_CHECK(second.refused.empty() && !second.touches);
  UT_CHECK(std::fabs(Measured(path).length() - second.length) < 1e-7);
  UT_CHECK(path.x(5) == 420 && path.y(5) == 300 && path.x(0) == -310);
  for (int i = 0; i < path.size(); i++) {
    UT_CHECK(path.z(i) == 0);
  }

  /* two points are a straight line, and it is the one that curve.polyline makes, but for its ids */
  UT_CHECK(is_text(path_text(b.of({{"a", 1, 2, 5, 5}, {"b", 4, 6}})), "a 1,2,0 b 4,6,0 open"));
  UT_CHECK(!b.path(0).has_bends() && b.path(0).points().columns().size() == 5);
  /* a point where the line goes straight on */
  UT_CHECK(is_text(path_text(b.of({{"a", 0, 0}, {"b", 4, 0, 10, 0}, {"c", 9, 0}})), "a 0,0,0 c 9,0,0 open"));
  UT_CHECK(b.of({{"a", 0, 0}, {"m", 100, 0, 100}, {"n", 200, 0, 100}, {"c", 300, 300, 100}, {"d", 0, 900}}).size() ==
           6);
}

/* Bends that share a point, also with an end of the line. */
void test_touching()
{
  LineBench b;
  for (const double gap : {0.0, 0.9 * shape::kStep, -0.9 * shape::kStep}) {
    const Turns points = touching(gap);
    const Path &path = b.of(points, 7);
    UT_CHECK(is_text(keys_text(path), "a b/in b/out c/out d") && path.bend(1) && path.bend(2));
    UT_CHECK(path.bend_key(1) == "b" && path.bend_key(2) == "c");
    const SecondLine second(points);
    UT_CHECK(second.refused.empty() && second.touches && same_places(second, b.stations()));
  }
  UT_CHECK(is_text(keys_text(b.of(touching(1.5 * shape::kStep))), "a b/in b/out c/in c/out d"));
  UT_CHECK(b.refuses(touching(-1.5 * shape::kStep), "the bends at the points \"b\" and \"c\" need "));

  /* a bend that begins with the line, and one that ends with it */
  const double room = shape::bend_room({40, 10, std::acos(0.0)});
  const Turns whole = {{"a", -room, 0}, {"b", 0, 0, 40, 10}, {"c", 0, room}};
  const Path &path = b.of(whole, 5);
  UT_CHECK(is_text(keys_text(path), "b/in b/out") && path.x(0) == -room && path.y(1) == room);
  UT_CHECK(same_places(SecondLine(whole), b.stations()));
}

/* ---- Stations ---- */

void test_stations()
{
  LineBench b;
  const SecondLine second(kRoad);
  for (const double spacing : {0.7, 13.0, 200.0}) {
    b.of(kRoad, spacing, false, -4.25);
    const Collection &rows = b.stations();
    UT_CHECK(same_places(second, rows));
    const int count = int(std::floor((second.length + 4.25) / spacing)) - int(std::ceil(4.25 / spacing)) + 1;
    UT_CHECK(rows.size() == count);
    const Cells &numbers = *rows.find("number"), &distances = *rows.find("distance");
    for (int row = 0; row < rows.size(); row++) {
      UT_CHECK(numbers.whole(row) == numbers.whole(0) + row);
      UT_CHECK(std::fabs(distances.number(row) - (double(numbers.whole(row)) * spacing - 4.25)) < 1e-9);
    }

    b.of(kRoad, spacing, true);
    const Collection &even = b.stations();
    UT_CHECK(same_places(second, even));
    /* one at each point, with its key, and equal gaps between */
    const Measured along(b.path(0));
    std::string corners;
    double gap = 0;
    int run = -1;
    for (int row = 0; row < even.size(); row++) {
      const std::string_view corner = even.find("corner")->text(row);
      const double at = even.find("distance")->number(row);
      if (!corner.empty()) {
        corners += (corners.empty() ? "" : " ") + std::string(corner);
        run++;
        gap = run < along.runs() ? along.length(run) / std::ceil(along.length(run) / spacing) : 0;
        UT_CHECK(at == along.start(run));
      }
      const double next = row + 1 < even.size() ? even.find("distance")->number(row + 1) : at;
      UT_CHECK(gap <= spacing && std::fabs(next - at - gap) < 1e-9);
    }
    UT_CHECK(is_text(corners, "a b/in b/out c/in c/out d"));
  }

  /* a changed bend changes neither the ids nor the bits of what lies before it */
  b.of(kRoad, 5, true);
  const Collection before = b.stations();
  Turns other = kRoad;
  other[2].radius = 75;
  b.of(other, 5, true);
  const Collection &after = b.stations();
  int same = 0;
  for (int row = 0; row < before.size() && before.find("corner")->text(row) != "b/out"; row++, same++) {
    const Frame f = station_frame(before, row), g = station_frame(after, row);
    UT_CHECK((*before.ids())[row] == (*after.ids())[row]);
    UT_CHECK(std::equal(f.at, f.at + 3, g.at) && std::equal(f.turn, f.turn + 4, g.turn));
  }
  UT_CHECK(same > 80);
}

/* With a transition the direction turns by a rate that has no jumps. */
void test_curvature()
{
  LineBench b;
  const Turns points = {{"a", -200, 0}, {"b", 0, 0, 25, 12}, {"c", 20, 150, 60, 40}, {"d", 260, 260}};
  constexpr double kGap = 0.05;
  b.of(points, kGap);
  const Cells &frames = *b.stations().find("frame");
  double sharpest = 0, change = 0;
  double last_angle = 0, last_rate = 0;
  for (int row = 0; row < frames.size(); row++) {
    const Frame f = frame_in(frames, row);
    const double angle = 2 * std::atan2(f.turn[3], f.turn[0]);
    const double rate = row > 0 ? std::remainder(angle - last_angle, 2 * std::acos(-1.0)) / kGap : 0;
    if (row > 1) {
      change = std::max(change, std::fabs(rate - last_rate));
    }
    sharpest = std::max(sharpest, std::fabs(rate));
    last_angle = angle;
    last_rate = rate;
  }
  UT_CHECK(std::fabs(sharpest - 1.0 / 25) < 1e-6);
  UT_CHECK(change < 1.01 * kGap / (25 * 12)); /* a jump would be 0.04 */
}

/* ---- What is refused ---- */

void test_refused()
{
  LineBench b;
  const auto with = [](int point, double Turn::*field, double value) {
    Turns out = kRoad;
    out[size_t(point)].*field = value;
    return out;
  };
  UT_CHECK(b.refuses({}, "curve.alignment: a line needs at least two points"));
  UT_CHECK(b.refuses({{"a", 0, 0}}, "a line needs at least two points"));
  UT_CHECK(b.refuses({{"a", 0, 0}, {"b", 0.005, 0}}, "the points \"a\" and \"b\" are 0.005 m apart, which is less"));
  UT_CHECK(b.refuses({{"a", 0, 0}, {"b", 1e9, 0}}, "the point \"b\" is more than 67108864 m from the origin"));
  UT_CHECK(
      b.refuses(with(1, &Turn::radius, 9.5), "the radius at the point \"b\" is 9.5 m, but has to be at least 10 m"));
  UT_CHECK(b.refuses(with(2, &Turn::radius, 0), "the radius at the point \"c\" is 0 m"));
  UT_CHECK(b.refuses(with(1, &Turn::transition, -1), "the transition at the point \"b\" is -1 m long, but can't be"));
  UT_CHECK(
      b.refuses(with(1, &Turn::transition, 120), "the transition at the point \"b\" is 120 m long, and a turn of "));
  UT_CHECK(b.refuses(with(1, &Turn::transition, 120), " degrees with the radius 120 m allows at most "));
  UT_CHECK(b.refuses({{"a", 0, 0}, {"b", 100, 0, 10}, {"c", 0, 20}, {"d", 9, 99}},
                     "the line turns by 168.69 degrees at the point \"b\", and can't turn by more than 150"));
  UT_CHECK(b.refuses({{"a", 0, 0}, {"b", 100, 0, 10}, {"c", 0, 0}}, "the line turns by 180 degrees"));
  UT_CHECK(
      b.refuses({{"a", 0, 0}, {"b", 100, 0, 10}, {"c", 200, 0.0005}}, "the bend at the point \"b\" would be less"));
  /* too little room beside an end, and between two bends that would each fit alone */
  UT_CHECK(b.refuses(with(1, &Turn::radius, 700), "the bend at the point \"b\" needs "));
  UT_CHECK(b.refuses(with(1, &Turn::radius, 700), " m of the line from \"a\" to \"b\", which is 331.19 m long"));
  Turns both = with(1, &Turn::radius, 250);
  UT_CHECK(b.of(both).has_bends());
  both[2].radius = 230;
  UT_CHECK(b.refuses(both, "the bends at the points \"b\" and \"c\" need "));
  UT_CHECK(b.refuses(both, " m of the line from \"b\" to \"c\", which is 250.6 m long"));
  both[1].radius = 120;
  UT_CHECK(b.of(both).has_bends());
  for (const double radius : {1e7, 1e9, 1e12, 1e30, 1e300}) {
    UT_CHECK(b.refuses(with(1, &Turn::radius, radius), "m of the line from \"a\" to \"b\""));
  }
  /* the room grows with the bend, also where it is too long to be made */
  for (const double size : {0x1p10, 0x1p25, 0x1p40, 0x1p200}) {
    UT_CHECK(shape::bend_room({50 * size, 20 * size, 1.5}) == size * shape::bend_room({50, 20, 1.5}));
  }
  /* a transition of less than a step is none */
  UT_CHECK(b.of(with(1, &Turn::transition, 1e-200)).bend(1).transition == 0);
  /* the ends have no bend, so theirs doesn't matter */
  const std::string hash = hash_text(b.of(kRoad).points().find("x")->hash());
  UT_CHECK(hash_text(b.of(with(0, &Turn::radius, -5)).points().find("x")->hash()) == hash);
}

/* ---- Saved, renamed and in groups ---- */

template <typename Change> Collection changed(const Path &path, const char *column, int row, Change change)
{
  const Collection &points = path.points();
  const Cells &old = *points.find(column);
  CellsBuilder cells(old.type(), old.size());
  for (int i = 0; i < old.size(); i++) {
    if (old.type() == CellType::Int) {
      cells.add_int(int64_t(i == row ? change(double(old.whole(i))) : double(old.whole(i))));
    }
    else {
      cells.add_float(i == row ? change(old.number(i)) : old.number(i));
    }
  }
  string why;
  Collection out = points;
  out.set(column, cells.finish(why));
  return out;
}

void test_saved()
{
  const SavedForm form(shape::kCurveType, line_table());
  const auto refuses = [&](const Collection &table, const char *part) {
    string text, why;
    coll_fns().write(table, text);
    const bool good = !form.read(view(text), why) && std::string(why.c_str()).find(part) != std::string::npos;
    if (!good) {
      fprintf(stderr, "  got: %s\n  wanted: %s\n", why.c_str(), part);
    }
    return good;
  };
  const auto to = [](double v) { return [v](double) { return v; }; };
  const auto by = [](double v) { return [v](double old) { return old + v; }; };
  LineBench b;
  for (const Turns &points : {kRoad, touching(0)}) {
    const Path path = b.of(points);
    UT_CHECK(form.check(path, 7) > 0);
    form.check_rename(path);
    UT_CHECK(path.points().columns().size() == 8);
  }
  const Path path = b.of(kRoad);
  UT_CHECK(refuses(changed(path, "radius", 1, to(9)), "the bend from \"b/in\" to \"b/out\" has a radius below 10 m"));
  UT_CHECK(refuses(changed(path, "radius", 1, to(0)), "don't go with its kind, which is 2"));
  UT_CHECK(refuses(changed(path, "radius", 1, to(-120)), "don't go with its kind"));
  UT_CHECK(refuses(changed(path, "radius", 0, to(50)), "don't go with its kind, which is 1"));
  UT_CHECK(refuses(changed(path, "turn", 0, to(1)), "don't go with its kind, which is 1"));
  UT_CHECK(refuses(changed(path, "run", 1, to(1)), "don't go with its kind, which is 1"));
  UT_CHECK(refuses(changed(path, "run", 1, to(3)), "don't go with its kind, which is 3"));
  UT_CHECK(refuses(changed(path, "turn", 0, to(-0.0)), "one form"));
  UT_CHECK(refuses(changed(path, "turn", 1, to(2.7)), "turns by more than 150 degrees"));
  UT_CHECK(refuses(changed(path, "turn", 1, by(0.01)), "doesn't end where its radius"));
  UT_CHECK(refuses(changed(path, "transition", 1, by(0.5)), "doesn't end where its radius"));
  UT_CHECK(refuses(changed(path, "transition", 1, to(-1)), "a transition that is longer than its turn allows"));
  UT_CHECK(refuses(changed(path, "transition", 1, to(500)), "a transition that is longer than its turn allows"));
  UT_CHECK(refuses(changed(path, "x", 1, by(0.1)), "doesn't end where its radius"));
  /* the straight part before a bend has another direction */
  UT_CHECK(refuses(changed(path, "y", 0, by(5)), "the line has a corner at the point \"b/in\", where a bend"));
  UT_CHECK(refuses(changed(path, "y", 5, by(1)), "the line has a corner at the point \"c/out\", where a bend"));
  UT_CHECK(refuses(changed(path, "transition", 1, to(1e-5)), "a transition that is less than a step of 2^-13 m long"));
  /* any size of a wrong number is refused at once */
  for (const char *column : {"radius", "transition", "turn"}) {
    for (int power = -300; power <= 300; power += 5) {
      const double v = std::pow(10.0, power);
      if (changed(path, column, 1, to(v)).find(column)->number(1) != path.points().find(column)->number(1)) {
        UT_CHECK(refuses(changed(path, column, 1, to(v)), "the bend from \"b/in\" to \"b/out\" "));
      }
    }
  }
  /* a bend from the last point: the path would be closed */
  Collection closed = changed(path, "run", 5, to(1));
  UT_CHECK(refuses(closed, "a closed path can't have bends"));

  /* the columns without a bend, and a part of them */
  const Path straight = b.of({{"a", 0, 0}, {"b", 9, 0}});
  CellsBuilder zeros(CellType::Float, 2);
  zeros.add_float(0);
  zeros.add_float(0);
  string why;
  const CellsPtr zero = zeros.finish(why);
  Collection more = straight.points();
  more.set("radius", CellsPtr(zero));
  UT_CHECK(refuses(more, "other columns than key, run, x, y and z, and with bends radius, transition and turn"));
  more.set("transition", CellsPtr(zero));
  more.set("turn", CellsPtr(zero));
  UT_CHECK(refuses(more, "a path without bends has the columns for them"));

  /* the key of a bend is that of its end without /out */
  Vector<shape::Waypoint> points = shape::waypoints_of(path);
  points[2].key = "b";
  UT_CHECK(!shape::make_path(points, false, why) &&
           std::string(why.c_str()).find("from \"b/in\" to \"b\" has no key") != std::string::npos);
}

void test_groups()
{
  DefMaker d(line_table(), "d1");
  const std::string curve = add_line(d, kRoad);
  d.out("curve", curve);
  d.out("coll", add_line_stations(d, curve, 5));
  RoadBench b;
  use_two_depths(b, d, {"curve", "coll"});
  b.run_ok();
  UT_CHECK(same_but_ids(b.path(0).points(), b.path(2).points()) && same_but_ids(b.coll(1), b.coll(3)));
}

/* ---- Many lines ---- */

/* 300 lines whose bends often touch or have too little room. Returns the hash of all that were made. */
std::string random_lines(bool compare)
{
  SplitMix64 random(2026);
  const auto between = [&](double low, double high) { return low + random.unit() * (high - low); };
  Hasher128 all(ident::tag::TestOnly);
  LineBench b;
  int made = 0, touching = 0, refused = 0;
  std::map<std::string, int> reasons;
  for (int round = 0; round < 300; round++) {
    const int size = 3 + int(random.below(5));
    /* turns, radii and transitions first, and then lines that are just long enough, longer, or too short */
    std::vector<shape::Bend> bends(static_cast<size_t>(size));
    for (int i = 1; i + 1 < size; i++) {
      shape::Bend &bend = bends[size_t(i)];
      const int wide = int(random.below(3));
      bend.radius = wide == 0 ? between(10, 30) : wide == 1 ? between(30, 200) : between(200, 1000);
      bend.turn = between(0.02, 2.61);
      if (random.coin()) {
        bend.turn = -bend.turn;
      }
      if (random.below(3) > 0) {
        bend.transition = std::fabs(bend.turn) * bend.radius * between(0, 1);
      }
      /* now and then one fault */
      const int fault = int(random.below(60));
      bend.radius = fault == 0 ? 7 : bend.radius;
      bend.transition = fault == 1 ? std::fabs(bend.turn) * bend.radius + 1 : bend.transition;
      bend.turn = fault == 2 ? 2.7 : bend.turn;
    }
    const bool may_fail = random.below(4) == 0;
    Turns points;
    double x = between(-1000, 1000);
    double y = between(-1000, 1000);
    double angle = between(-3, 3);
    for (int i = 0; i < size; i++) {
      const shape::Bend &bend = bends[size_t(i)];
      points.push_back({"p" + std::to_string(i), x, y, bend.radius, bend.transition});
      if (i + 1 == size) {
        break;
      }
      angle += bend.turn;
      const auto room = [&](int at) {
        const shape::Bend &of = bends[size_t(at)];
        return of && of.transition <= std::fabs(of.turn) * of.radius && of.radius >= 10 ? shape::bend_room(of) : 0;
      };
      const double needed = room(i) + room(i + 1);
      const double extra = between(0, 60);
      const int kind = int(random.below(may_fail ? 3 : 2));
      const double leg = kind == 0 ? needed : kind == 1 ? needed + extra : needed * 0.97;
      double s, c;
      litestl::math::detmath::sincos(angle, &s, &c);
      x += c * std::max(leg, 1.0);
      y += s * std::max(leg, 1.0);
    }
    const double spacing = between(3, 90);
    const bool even = random.coin();
    const double anchor = even ? 0 : between(-50, 50);
    b.give(points, spacing, even, anchor);
    const bool good = b.attempt();
    if (good) {
      all.h128(b.r.outputs[0].content_hash());
      all.h128(b.r.outputs[1].content_hash());
    }
    if (!compare) {
      continue;
    }
    const SecondLine second(points);
    UT_CHECK(good == second.refused.empty());
    if (good && second.refused.empty()) {
      made++;
      touching += second.touches;
      UT_CHECK(std::fabs(Measured(b.path(0)).length() - second.length) < second.tolerance());
      UT_CHECK(same_places(second, b.stations()));
      continue;
    }
    refused++;
    const std::string message = b.r.error.describe().c_str();
    const auto is_right = [&](const std::string &part) {
      const bool found = message.find(part) != std::string::npos;
      reasons[part.substr(0, 9)] += found;
      return found;
    };
    if (std::none_of(second.refused.begin(), second.refused.end(), is_right)) {
      fprintf(stderr, "round %d, another reason: %s\n", round, message.c_str());
      UT_CHECK(false);
    }
  }
  if (compare) {
    printf("%d lines made, %d of them with bends that touch, %d refused for %d reasons\n", made, touching, refused,
           int(reasons.size()));
    UT_CHECK(made > 150 && touching > 50 && refused > 40 && reasons.size() == 4);
  }
  string text;
  append_hash(text, all.finish());
  return text.c_str();
}

/* ---- Every compiler ---- */

const char *const kHashes[] = {
    "95d3edc17186913803c130be1b307cd8",
    "bfd346b5a69321633bccb63c6114b187",
};
std::vector<std::string> all_hashes(bool compare)
{
  LineBench b;
  b.of(kRoad, 7);
  Hasher128 h(ident::tag::TestOnly);
  const SavedForm form(shape::kCurveType, line_table());
  h.str(form.bytes(b.path(0))).h128(b.r.outputs[1].content_hash());
  return {hash_text(h.finish()), random_lines(compare)};
}

} // namespace

int main(int argc, char **argv)
{
  if (argc == 2 && !strcmp(argv[1], "--hashes")) {
    for (const std::string &h : all_hashes(false)) {
      printf("    \"%s\",\n", h.c_str());
    }
    return 0;
  }
  test_points();
  test_touching();
  test_stations();
  test_curvature();
  test_refused();
  test_saved();
  test_groups();
  const std::vector<std::string> got = all_hashes(true);
  for (size_t i = 0; i < std::size(kHashes); i++) {
    UT_CHECK(is_text(got[i], kHashes[i]));
  }
  return ut_test_end();
}
