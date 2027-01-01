/* corridor.keep_clear, against the triangles of the finished ground
 * (docs/plans/2026-12-28-small-site-outcome/stage-5b-roads.md).
 *
 *   test_road_keep_clear --look N   prints what N random roads show
 *   test_road_keep_clear --times    measures the op, also on 2 km with 100 places */

#include "support/clear_road.h"
#include "support/gap_roads.h"
#include "support/random_roads.h"
#include "support/second_road.h"

#include "ubertopo/gen/road/keep_clear.h"

#include <chrono>
#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

using Random = litestl::test::SplitMix64;

constexpr const char *kStart = "corridor.keep_clear: the road with its slopes covers a part of the level place ";

/* What the message says: how far the road has to move, and where to. Below 0 there is none. */
struct Move {
  double metres = -1;
  bool to_left = false;
};
Move move_of(const std::string &message)
{
  const size_t at = message.find("it has to move ");
  if (at == std::string::npos) {
    return {};
  }
  return {atof(message.c_str() + at + 15), message.find(" m to the left there") != std::string::npos};
}
double number_after(const std::string &message, const char *words)
{
  const size_t at = message.find(words);
  return at == std::string::npos ? NAN : atof(message.c_str() + at + strlen(words));
}

/* Runs the op for a road that is fitted already. The ground doesn't change with the places. */
struct Beside {
  ClearCase c;
  ClearBench b;

  explicit Beside(const RoadCase &road) : c{road, {}, 1, {}, false}, b(c, true)
  {
    b.run_ok();
  }
  /* The message, or nothing. */
  std::string look(const LevelPlaces &places, const std::vector<int> &order = {})
  {
    c.places = places;
    c.order = order;
    b.use_case(c, true);
    if (b.attempt()) {
      /* the same object, and not a copy */
      UT_CHECK(b.r.outputs[0].object() == b.r.outputs[1].object());
      return "";
    }
    if (b.error().rfind(kStart, 0) != 0) {
      fprintf(stderr, "another error: %s\n", b.error().c_str());
      UT_CHECK(false);
    }
    return b.error();
  }
};

/* ---- Known places ---- */

/* The road of straight() along x at y = 20, 2 m below the ground. Its lanes are 5.5 m wide on each side and fall by
 * 3.5 m * 2% + 2 m * 4% = 0.15 m, so a slope is sqrt(1 + (1.5 * 2.15)^2) m wide. */
const double kSlope = std::sqrt(1 + 1.5 * 2.15 * 1.5 * 2.15), kWide = 5.5 + kSlope;

void test_known()
{
  Beside road(straight(8));
  UT_CHECK(road.look({}).empty());
  /* 3 m into the slope: there it has gained 2.15 m * (kSlope - 3) / kSlope of 2.15 */
  LevelPlace hut{"hut", 30, 20 + kWide - 3 + 5, 20, 10, 10, 0};
  std::string got = road.look({hut});
  printf("%s\n", got.c_str());
  UT_CHECK(got.find("covers a part of the level place \"hut\". At the distance 180 m it is up to 1.91 m lower than the "
                    "place. If its slopes stay as wide as they are, it has to move 3 m to the right there, seen along the "
                    "road; ") != std::string::npos);
  /* on the other side, and turned by a quarter */
  hut.y = 20 - kWide + 1 - 10;
  hut.direction = 90;
  got = road.look({hut});
  UT_CHECK(got.find("At the distance 180 m it is up to 0.64 m lower than") != std::string::npos);
  UT_CHECK(got.find("it has to move 1 m to the left there") != std::string::npos);
  /* a corner that reaches 2 m into it */
  hut = {"hut", 0, 20 + kWide - 2 + 5 * std::sqrt(2), 10, 10, 10, 45};
  got = road.look({hut});
  UT_CHECK(std::fabs(number_after(got, "At the distance ") - 150) < 0.02);
  UT_CHECK(got.find("it has to move 2 m to the right there") != std::string::npos);
  /* beside it by half a millimetre more or less than the limit, and touching */
  for (const double in : {-1.0, 0.0, 0.0005, 0.0015, 0.01}) {
    hut = {"hut", 30, 20 + kWide - in + 5, 20, 10, 10, 0};
    const bool named = !road.look({hut}).empty();
    if (named != (in > road::kBeside)) {
      fprintf(stderr, "%g m inside: %s\n", in, named ? "an error" : "none");
      UT_CHECK(false);
    }
  }
  /* a road at the height of the place is still a road */
  hut = {"hut", 30, 20, 4, 4, 8, 0};
  got = road.look({hut});
  UT_CHECK(got.find("At the distance 180 m it is up to 0.04 m lower than") != std::string::npos);
  hut.width = hut.depth = 0.1;
  got = road.look({hut});
  UT_CHECK(got.find("it is as high as the place, but a road isn't level ground. If") != std::string::npos);
  /* the road crosses the whole place, and then the place lies in the road. It goes to the side that is less far. */
  hut = {"hut", 30, 24, 20, 40, 10, 0};
  got = road.look({hut});
  UT_CHECK(std::fabs(move_of(got).metres - (20 + kWide - 4)) < 0.011 && !move_of(got).to_left);
  hut = {"hut", 30, 18, 2, 2, 10, 0};
  got = road.look({hut});
  UT_CHECK(std::fabs(move_of(got).metres - (kWide - 1)) < 0.011 && move_of(got).to_left);
  /* where the road leaves the tile, and beyond it, where there is no ground to dig into */
  hut = {"hut", 110, 20, 20.5, 60, 10, 0};
  got = road.look({hut});
  UT_CHECK(number_after(got, "At the distance ") >= 249.7 && number_after(got, "At the distance ") <= 250);
  hut.x = 110.3;
  UT_CHECK(road.look({hut}).empty());
  /* 3 m that have to stay free */
  road.c.distance = 3;
  hut = {"hut", 30, 20 + kWide + 1 + 5, 20, 10, 10, 0};
  got = road.look({hut});
  UT_CHECK(got.find("covers a part of the level place \"hut\", or of the 3 m around it that have to stay free. At the "
                    "distance 180 m it is up to 1.27 m lower than the place. ") != std::string::npos);
  UT_CHECK(got.find("it has to move 2 m to the right there") != std::string::npos);
  hut.y += 2;
  UT_CHECK(road.look({hut}).empty());
  hut.y -= 0.01;
  UT_CHECK(!road.look({hut}).empty());
  road.c.distance = 0;
  /* the whole tile */
  hut = {"tile", 0, 0, 200, 200, 10, 0};
  UT_CHECK(std::fabs(move_of(road.look({hut})).metres - (80 + kWide)) < 0.011);
  /* a fill */
  got = Beside(straight(13)).look({{"hut", 30, 20, 4, 4, 10, 0}});
  UT_CHECK(got.find("it is up to 3 m higher than") != std::string::npos);
}

/* After the move that the message names, the road is beside the place. With 3 cm less it isn't. */
void test_move()
{
  Random random(52);
  for (const double height : {8.0, 11.0}) {
    Beside road(straight(height));
    for (int i = 0; i < 30; i++) {
      LevelPlace p{"hut",    100 * random.unit() - 50, 20 + 24 * random.unit() - 12, 0.3 + 15 * random.unit(), 0.3 + 15 * random.unit(), 10,
                   i % 4 ? 360 * random.unit() : 0};
      const std::string message = road.look({p});
      const Move move = move_of(message);
      if (message.empty()) {
        continue;
      }
      /* the place moves the other way */
      const double y = p.y, down = move.to_left ? -1 : 1;
      p.y = y + down * move.metres;
      const bool clear = road.look({p}).empty();
      p.y = y + down * (move.metres - 0.03);
      const bool covered = move.metres < 0.031 || !road.look({p}).empty();
      if (!clear || !covered) {
        fprintf(stderr, "place %d: %s\n", i, message.c_str());
        UT_CHECK(false);
      }
    }
  }
}

/* A place in a gap is refused like one on the road, with the same message. */
void test_gaps()
{
  Beside with(straight_with_gaps()), without(straight(13));
  /* The gaps go from x -50 to -26 and from x 30 to 40. The last two places are beside the road. */
  const LevelPlaces places = {{"hut", -38, 20, 4, 4, 10, 0}, {"hut", -38, 33, 6, 6, 10, 0},
                              {"hut", 35, 5, 8, 8, 10, 0},   {"hut", -50, 20, 5, 5, 10, 0},
                              {"hut", -38, 40, 6, 6, 10, 30}, {"hut", 35, 0, 8, 8, 10, 0}};
  /* without the end, which says where the corridor is from */
  const auto start_of = [](const std::string &message) { return message.substr(0, message.find("; input corridor")); };
  for (size_t i = 0; i < places.size(); i++) {
    const std::string got = with.look({places[i]});
    UT_CHECK(is_text(start_of(got), start_of(without.look({places[i]})).c_str()));
    UT_CHECK(got.empty() == (i >= 4));
  }
}

/* ---- Many places and one road ---- */

/* A road that turns by half a circle, so that its two ends are 24 m apart. */
RoadCase turned_back()
{
  RoadCase c = straight(11);
  c.points = {{"a", -150, -12}, {"b", 50, -12, 11.9, 0}, {"c", 50, 12, 11.9, 0}, {"d", -150, 12}};
  c.heights = {{0, 11}, {SecondLine(c.points).length, 11}};
  return c;
}

void test_several()
{
  Beside road(turned_back());
  /* between its two arms, whose feet are 24 m - 2 * (5.5 + about 2) m apart: it reaches 3 m into one and 1 m into the
   * other, and each has to move away on its own */
  const std::string between = road.look({{"yard", -20, 1, 30, 13, 10, 0}});
  UT_CHECK(move_of(between).metres > 2 && move_of(between).metres < 4 && !move_of(between).to_left);
  /* over the whole first arm and 3 m into the second: 27.5 m to the left are less than 29.5 m to the right, and the
   * second arm doesn't change that */
  const Move over = move_of(road.look({{"yard", -20, -13, 30, 42, 10, 0}}));
  UT_CHECK(over.to_left && std::fabs(over.metres - 27.5) < 0.7);
  /* the worst first, in any order of the rows */
  LevelPlaces places;
  for (int i = 0; i < 12; i++) {
    places.push_back({"p" + std::to_string(i), -90.0 + 11 * i, -22 + 0.3 * (i * 5 % 12), 4, 4, 10, 0});
  }
  const std::string want = road.look(places);
  printf("%s\n", want.c_str());
  UT_CHECK(want.find("the level place \"p7\". At") != std::string::npos);
  UT_CHECK(want.find("The same goes for \"p2\", ") != std::string::npos && want.find(" more; ") != std::string::npos);
  Random random(53);
  for (int i = 0; i < 6; i++) {
    UT_CHECK(is_text(road.look(places, mixed_order(int(places.size()), random)), want.c_str()));
  }
  /* equally bad ones too */
  for (LevelPlace &p : places) {
    p.y = -20;
  }
  const std::string same = road.look(places);
  for (int i = 0; i < 6; i++) {
    UT_CHECK(is_text(road.look(places, mixed_order(int(places.size()), random)), same.c_str()));
  }
}

/* ---- Close to the edge ---- */

/* Places at any angle that are moved to where the drawn road just touches them. A little farther there is no error, and
 * a little nearer there is one. */
void test_edge()
{
  /* The outline is within half a millimetre of the road, and triangles of a body are up to a centimetre off in a bend. */
  constexpr double kOff = 0.012;
  Random random(54);
  int checked = 0, roads = 0, inside = 0;
  for (RoadCase c : {straight(8), curved(), through_corner(), turned_back(), curved()}) {
    if (++roads == 5) {
      c.fit.verge = 3;
      c.above = -1.5;
    }
    Beside road(c);
    ClearBench drawn(road.c, false);
    drawn.run_ok();
    const DrawnTop top(drawn.body(), true);
    const Corridor &corridor = drawn.corridor();
    const RoadPlaces places(corridor);
    for (int i = 0; i < 7; i++) {
      LevelPlace p{"hut", 0, 0, 0.3 + 14 * random.unit(), 0.3 + 14 * random.unit(), 10, 360 * random.unit()};
      const int side = random.coin() ? road::kLeft : road::kRight;
      const road::Border &foot = corridor.borders[corridor.foot(side)];
      const double s = foot.enter + (foot.leave - foot.enter) * random.unit();
      const auto move_to = [&](double out) {
        const Spot at = places.at(s, foot.offset.eval(s) + road::sign_of(side) * out / kStepSize);
        p.x = at.x;
        p.y = at.y;
      };
      double near = 0, far = 11;
      for (int k = 0; k < 16; k++) {
        const double middle = (near + far) / 2;
        move_to(middle);
        (top.under(p).road > 0 ? near : far) = middle;
      }
      for (const double by : {-1.0, -0.05, -0.02, 0.02, 0.05, 1.0}) {
        move_to(near + by);
        const double depth = top.under(p).road;
        const bool named = !road.look({p}).empty();
        if (depth > kOff || depth < -kOff) {
          checked++;
          inside += named;
          if (named != (depth > 0)) {
            fprintf(stderr, "road %d, place %d: the drawn road is %g m inside, and there is %s\n", roads, i, depth,
                    named ? "an error" : "no error");
            UT_CHECK(false);
          }
        }
      }
    }
  }
  printf("%d places close to the edge of %d roads, %d of them covered\n", checked, roads, inside);
  UT_CHECK(checked > 115 && inside > 45 && checked - inside > 45);
}

/* The outline of a road through a corner of the tile goes along two edges, around the corner. */
void test_corner(bool enters_there)
{
  RoadCase c = through_corner();
  if (!enters_there) {
    std::swap(c.points[0].x, c.points[1].x);
    std::swap(c.points[0].y, c.points[1].y);
  }
  Beside road(c);
  ClearBench drawn(road.c, false);
  drawn.run_ok();
  const DrawnTop top(drawn.body(), true);
  const double x = ((road.c.road.ground.columns - 1) / 2.0 - double(road.c.road.margin)) * road.c.road.spacing,
               y = ((road.c.road.ground.rows - 1) / 2.0 - double(road.c.road.margin)) * road.c.road.spacing;
  int covered = 0;
  for (const double sx : {-1.0, 1.0}) {
    for (const double sy : {-1.0, 1.0}) {
      const LevelPlace p{"hut", sx * (x - 0.3), sy * (y - 0.3), 0.4, 0.4, 10, 0};
      const bool on_road = top.under(p).road > 0;
      covered += on_road;
      UT_CHECK(on_road == !road.look({p}).empty());
    }
  }
  UT_CHECK(covered == 1);
}

/* ---- How far, in a second way ---- */

/* Many points along the edge of the place, each seen from the road. For each piece of 5 cm of the road that has the
 * place beside it or on it, that gives the part of the place straight across. */
double second_reach(const SecondRoad &road, const LevelPlace &p)
{
  const auto corner = corners_of(p);
  std::map<int64_t, std::pair<double, double>> across;
  for (int side = 0; side < 4; side++) {
    const PlanPoint a = corner[size_t(side)], b = corner[size_t(side + 1) % 4];
    const int count = int(std::hypot(a.x - b.x, a.y - b.y) / 0.02) + 1;
    for (int i = 0; i <= count; i++) {
      road.beside({a.x + (b.x - a.x) * i / count, a.y + (b.y - a.y) * i / count}, [&](double s, double t) {
        const auto [at, is_new] = across.insert({int64_t(std::floor(s * kStepSize / 0.05)), {t, t}});
        at->second = {std::min(at->second.first, t), std::max(at->second.second, t)};
      });
    }
  }
  double worst = 0, left = 0, right = 0;
  int64_t last = -10;
  for (const auto &[number_of, t] : across) {
    const double s = (double(number_of) + 0.5) * 0.05 / kStepSize;
    const double lo = road.offset(road::kRight, s), hi = road.offset(road::kLeft, s);
    if (std::max(lo, t.first) >= std::min(hi, t.second)) {
      continue;
    }
    if (number_of > last + 2) {
      worst = std::max(worst, std::min(left, right));
      left = right = 0;
    }
    last = number_of;
    left = std::max(left, t.second - lo);
    right = std::max(right, hi - t.first);
  }
  return std::max(worst, std::min(left, right)) * kStepSize;
}

void test_reach()
{
  Random random(55);
  double worst = 0;
  int count = 0;
  for (const RoadCase &c : {curved(), turned_back()}) {
    Beside road(c);
    CorridorBench b(c);
    b.run_ok();
    const SecondRoad second(b.corridor());
    for (int i = 0; i < 8; i++) {
      LevelPlace p{"hut", 130 * random.unit() - 65, 0, 1 + 14 * random.unit(), 1 + 14 * random.unit(), 100, 360 * random.unit()};
      p.y = p.x * 0.5 + 40 * random.unit() - 20;
      const Move move = move_of(road.look({p}));
      const double want = second_reach(second, p);
      if (move.metres < 0) {
        UT_CHECK(want < 0.02);
        continue;
      }
      count++;
      worst = std::max(worst, std::fabs(move.metres - want));
      if (std::fabs(move.metres - want) > 0.06) {
        fprintf(stderr, "place %d: %g m, and in the second way %g m\n", i, move.metres, want);
        UT_CHECK(false);
      }
    }
  }
  printf("%d moves, at most %.3f m from the second way\n", count, worst);
  UT_CHECK(count > 8);
}

/* ---- What it refuses, and odd places ---- */

void test_odd()
{
  Beside road(straight(8));
  /* far outside, and nothing else */
  UT_CHECK(road.look({{"far", 1e6, 0, 10, 10, 10, 0}, {"farther", -1e300, 1e300, 10, 10, 10, 30}}).empty());
  /* an entry without a key has a number */
  ClearCase c = road.c;
  const auto refused = [&](const LevelPlaces &places, const char *text) {
    c.places = places;
    ClearBench b(c, true);
    return b.fails(ErrorCode::OpFailed, text);
  };
  UT_CHECK(refused({{"a", 0, -60, 0, 5}}, "corridor.keep_clear: the place \"a\" has the width 0, but it has to be more than 0"));
  for (const double distance : {-0.5, 1001.0, double(NAN)}) {
    c.distance = distance;
    UT_CHECK(refused({{"a", 0, -60, 5, 5}}, "corridor.keep_clear: the distance is ") || distance != distance);
  }
  c.distance = 0;
  UT_CHECK(refused({{"a", 0, -60, 5, -1}}, "corridor.keep_clear: the place \"a\" has the depth -1, but it has to be more than 0"));
}

struct Seen {
  int roads = 0, places = 0, covered = 0, beside = 0, close = 0, refused = 0, wrong = 0;
  /* at places without an error */
  double worst_off = 0, worst_off_apart = 0, worst_more = 0, deepest_road = -1e30;
  /* at places with one: the smallest part of the road in them */
  double least_road = 1e30;
};

/* The largest difference of the drawn ground from the place, by how many quarters of a sample the road is away. */
double off_at[20] = {};
/* A road over the drawn ground, and one place after the other: the op names it exactly if triangles of the road are in
 * it. */
void look(const ClearCase &c, Seen &seen, bool print = false)
{
  ClearBench drawn(c, false);
  if (!drawn.attempt()) {
    seen.refused++;
    if (print) {
      printf("  refused: %.150s\n", drawn.error().c_str());
    }
    return;
  }
  ClearBench b(c, true);
  const bool clear = b.attempt();
  const std::string message = clear ? "" : b.error();
  if (!clear && message.find("corridor.keep_clear: the road with its slopes covers") == std::string::npos) {
    fprintf(stderr, "%s\n", message.c_str());
    UT_CHECK(false);
    return;
  }
  seen.roads++;
  const DrawnTop top(drawn.body()), before(drawn.body(2));
  bool any = false;
  for (const LevelPlace &p : c.places) {
    const DrawnPlace d = top.under(p);
    const bool named = names(message, p);
    any = any || named;
    seen.places++;
    seen.covered += named;
    seen.beside += !named && d.road > -1 - c.distance;
    seen.close += std::fabs(d.road + c.distance) < 0.02;
    if (named) {
      seen.least_road = std::min(seen.least_road, d.road + c.distance);
    }
    else {
      seen.deepest_road = std::max(seen.deepest_road, d.road + c.distance);
      double &worst = c.distance > 0 ? seen.worst_off_apart : seen.worst_off;
      worst = std::max(worst, d.off);
      const double was = before.under(p).off;
      double &most = off_at[std::min(int(-d.road / c.road.spacing / 0.25), 19)];
      most = std::max(most, d.off);
      seen.worst_more = std::max(seen.worst_more, d.off - was);
      if (print && d.off > was + 0.001) {
        printf("  %s: road %g m inside, the ground is %g m off, and %g m without the road\n", p.key.c_str(), d.road,
               d.off, was);
      }
    }
    if (print && named != (d.road > -c.distance)) {
      printf("  %s: road %g m inside%s\n", p.key.c_str(), d.road, named ? ", named" : "");
    }
  }
  UT_CHECK(any == !clear);
}

/* Places round a road that is known already. */
LevelPlaces places_near(const RoadCase &c, const Corridor &corridor, int count, Random &random, double apart = 6)
{
  const RoadPlaces road(corridor);
  const double half = ((c.ground.columns - 1) / 2.0 - double(c.margin)) * c.spacing;
  LevelPlaces out;
  for (int tries = 0; int(out.size()) < count && tries < 40 * count; tries++) {
    LevelPlace p;
    p.key = "p" + std::to_string(out.size());
    p.width = random.coin() ? 2 + 28 * random.unit() : 0.2 + 3 * random.unit();
    p.depth = random.coin() ? 2 + 18 * random.unit() : 0.2 + 3 * random.unit();
    p.direction = random.coin() ? 360 * random.unit() : 0;
    const int side = random.coin() ? road::kLeft : road::kRight;
    const road::Border &foot = corridor.borders[corridor.foot(side)];
    const double s = foot.enter + (foot.leave - foot.enter) * random.unit();
    const double off = std::hypot(p.width, p.depth) / 2 * random.unit() + 3.5 * c.spacing * random.unit();
    const Spot at = road.at(s, foot.offset.eval(s) + road::sign_of(side) * off / kStepSize);
    p.x = at.x;
    p.y = at.y;
    bool good = std::fabs(p.x) < half + 3 && std::fabs(p.y) < half + 3;
    for (const LevelPlace &q : out) {
      good = good && std::hypot(p.x - q.x, p.y - q.y) > (std::hypot(p.width, p.depth) + std::hypot(q.width, q.depth)) / 2 +
                                                            apart * c.spacing;
    }
    if (good) {
      p.height = surface_at(c.ground, c.spacing, p.x, p.y).height + 4 * random.unit() - 2;
      out.push_back(p);
    }
  }
  return out;
}

Seen random_roads(int count, bool print)
{
  constexpr GroundKind kGrounds[] = {GroundKind::Smooth, GroundKind::Terraces, GroundKind::Banks, GroundKind::Noise};
  Random random(51);
  Seen seen;
  for (int i = 0; i < count; i++) {
    RandomRoads of;
    of.kind = RoadKind(i % 7);
    of.ground = kGrounds[i % 4];
    of.grade = 0.03 + 0.03 * (i % 3);
    of.least_radius = 60;
    of.most_radius = 300;
    of.tile = 400;
    ClearCase c;
    c.road = random_road(of, 700 + i);
    CorridorBench b(c.road);
    if (!b.attempt()) {
      seen.refused++;
      continue;
    }
    c.places = places_near(c.road, b.corridor(), 6, random);
    c.distance = i % 2 ? 2 * c.road.spacing : 0;
    if (print) {
      printf("road %d\n", i);
    }
    look(c, seen, print);
  }
  return seen;
}

void print(const Seen &s)
{
  printf("%d roads, %d refused, %d places: %d covered, %d less than 1 m beside, %d within 2 cm of the edge\n"
         "  with an error the road is at least %.5f m inside; without one at most %.5f m, and the drawn ground is at "
         "most %.5f m off, %.5f m if 2 samples have to stay free, and at most %.5f m more than without the road\n",
         s.roads, s.refused, s.places, s.covered, s.beside, s.close, s.least_road, s.deepest_road, s.worst_off,
         s.worst_off_apart, s.worst_more);
  for (int i = 0; s.roads > 20 && i < 20; i++) {
    printf("  %4.2f samples beside: %.5f m off\n", 0.25 * i, off_at[i]);
  }
}

/* Ground that is made level, and roads that are fitted to it. */
void test_random()
{
  const Seen seen = random_roads(7, false);
  print(seen);
  UT_CHECK(seen.roads == 7 && seen.covered > 15 && seen.beside >= 3 && seen.places - seen.covered > 12);
  UT_CHECK(seen.least_road > 0.0005 && seen.deepest_road < 0.012);
  /* flat triangles beside the road, over the edge of level ground */
  UT_CHECK(seen.worst_off < 0.12 && seen.worst_off_apart < 0.0005);
}

/* The product's op, timed. */
double op_ms = 0;
void time_the_op()
{
  const OpTable &t = line_table();
  const_cast<OpDef *>(t.op(t.find_op("corridor.keep_clear")))->fn = [](OpCall &call) {
    const OpTable &plain = product_table();
    const auto start = std::chrono::steady_clock::now();
    plain.op(plain.find_op("corridor.keep_clear"))->fn(call);
    op_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
  };
}

void print_times()
{
  time_the_op();
  for (const double tile : {400.0, 2000.0}) {
    RandomRoads of;
    of.tile = tile;
    of.grade = 0.05;
    const RoadCase c = random_road(of, 3);
    CorridorBench b(c);
    b.run_ok();
    Random random(56);
    const LevelPlaces all = places_near(c, b.corridor(), 200, random, 0);
    Beside road(c);
    const LevelPlaces some(all.begin(), all.begin() + 100);
    LevelPlaces clear;
    for (const LevelPlace &p : all) {
      if (clear.size() < 100 && road.look({p}).empty()) {
        clear.push_back(p);
      }
    }
    for (const auto &[what, places] : {std::pair{"no place covered", clear}, std::pair{"with covered ones", some}}) {
      std::vector<double> ms;
      LevelPlaces now = places;
      std::string message;
      for (int i = 0; i < 9; i++) {
        now[0].width += 0.001;
        message = road.look(now);
        ms.push_back(op_ms);
      }
      std::sort(ms.begin(), ms.end());
      printf("tile of %g m, road of %.0f m, %d places, %s: %.3f ms%s\n", tile, SecondLine(c.points).length,
             int(places.size()), what, ms[4], message.empty() ? "" : ", an error");
    }
  }
}

} // namespace

int main(int argc, char **argv)
{
  if (argc == 3 && !strcmp(argv[1], "--look")) {
    print(random_roads(atoi(argv[2]), true));
    return ut_test_end();
  }
  if (argc == 2 && !strcmp(argv[1], "--times")) {
    print_times();
    return ut_test_end();
  }
  test_known();
  test_move();
  test_gaps();
  test_several();
  test_edge();
  test_corner(true);
  test_corner(false);
  test_reach();
  test_odd();
  test_random();
  return ut_test_end();
}
