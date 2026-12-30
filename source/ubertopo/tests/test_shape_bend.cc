/* The op shape.bend (docs/plans/2026-12-29-graph-bending/ops.md). test_shape_move_bands.cc has the tests of the function
 * that cuts and moves, and test_shape_twist.cc those of the inputs that both ops read alike.
 *
 *   test_shape_bend                  all tests, with 80 random shapes
 *   test_shape_bend --cases N [SEED] N random shapes from another start
 *   test_shape_bend --hashes         prints the hashes that every compiler has to give, after a change
 *   test_shape_bend --times          how long a terrace takes */

#include "support/shape_bent_volume.h"

#include <chrono>
#include <cmath>
#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;
using shape::kStep;
using shape::StepPoint;

namespace {

constexpr double kDegree = 3.14159265358979323846 / 180;

struct BendBench : DeformBench {
  BendBench(const Make &make, const Deform &t, bool finish = false) : DeformBench("shape.bend", make, t, finish) {}
};
std::string add_bend(DefMaker &d, const std::string &shape, const Deform &t)
{
  return add_deform(d, "shape.bend", shape, t);
}

/* What the op makes of the inputs. The extent has to be given. */
shape::Bands bands_of(const Deform &t)
{
  shape::Bands out;
  if (t.z != Vec{0, 0, 0}) {
    UT_CHECK(frame_from_directions(t.at.data(), t.x.data(), t.z.data(), out.axis) == DirectionFault::None);
  }
  out.length = t.extent;
  out.count = t.bands ? int(t.bands) : int(shape::automatic_bands(t.degrees));
  out.degrees = t.degrees;
  return out;
}

/* The largest error of the volume of a space, as a part of what it was. */
double volume_error(const Make &make, const Deform &t, const Shape &made)
{
  const shape::Bands bands = bands_of(t);
  Deform flat = t;
  flat.degrees = 0;
  flat.bands = bands.count;
  BendBench b(make, flat);
  b.run_ok();
  const SpaceVolumes old = space_volumes(b.shape(0)), want = bent_volumes(b.made(), bands), have = space_volumes(made);
  double worst = 0;
  for (const auto &[id, volume] : want) {
    worst = std::max(worst, std::fabs(have.at(id) - volume) / old.at(id));
  }
  return worst;
}

/* A terrace along x. It bends to the left, towards y, and the axis is @p in from its street side. */
Deform street(double degrees, double extent, int64_t bands = 0, double in = 0, double side = 1)
{
  return {degrees, extent, bands, {0, in, 0}, {0, side, 0}, {1, 0, 0}};
}
Outline terrace(double length, double depth)
{
  return {{"a", 0, 0}, {"b", length, 0}, {"c", length, depth}, {"d", 0, depth}};
}

/* ---- The formula ---- */

/* Down to the smallest angles, against the first terms of the series, which subtract nothing. */
void test_small_angles()
{
  for (const double length : {0.01, 3.0, 80.0, 1e6}) {
    for (int power = 3; power <= 330; power += power < 20 ? 1 : 31) {
      for (const double way : {1.0, -1.0, 3.7}) {
        const double angle = way * std::pow(10, -power);
        for (const double part : {-0.5, 0.0, 0.3, 1.0, 1.5}) {
          for (const double x : {-20.0, 0.0, 0.004, 30.0}) {
            const double z = part * length, t = std::clamp(z, 0.0, length), a = angle / length * t, e = z - t;
            const double3 got = shape::bend(double3(x, 7, z), length, angle);
            const double arc = t * a / 2 * (1 - a * a / 12);
            const double3 want(x + arc - x * a * a / 2 + e * a * (1 - a * a / 6), 7,
                               z - t * a * a / 6 - x * a * (1 - a * a / 6) - e * a * a / 2);
            /* the next terms have a^4, and 1e-9 m is far below a grid step */
            const double most = 1e-9 + a * a * a * a * (length + 30) + 1e-12 * std::fabs(z);
            UT_CHECK(near(got[0], want[0], most) && got[1] == 7 && near(got[2], want[2], most));
          }
        }
      }
    }
  }
  const double3 p(1, 2, 3);
  const auto same = [&](double angle) {
    const double3 q = shape::bend(p, 4, angle);
    return q[0] == p[0] && q[1] == p[1] && q[2] == p[2];
  };
  UT_CHECK(same(0) && same(-0.0) && same(5e-324) && same(-1e-310) && same(9e-16));

  /* on both sides of that limit, and at angles that move a corner by a few steps only */
  const Make row = facade(terrace(30, 8), equal_storeys(2, 3), Ground::Door);
  BendBench b(row, street(0, 0, 3));
  b.run_ok();
  const Shape flat = b.made();
  const std::map<PersistentId, StepPoint> before = places_by_id(flat);
  for (const double degrees : {1e-320, 1e-20, 5.7e-14, 5.8e-14, 1e-9, 1e-5, 1e-3}) {
    for (const int way : {1, -1}) {
      b.change(street(way * degrees, 0, 3));
      b.run_ok();
      const double most = 30 * degrees * kDegree / kStep + 1;
      UT_CHECK(face_ids(b.made()) == face_ids(flat) && (degrees > 1e-5 || same_places(flat, b.made())));
      for (const auto &[id, p_now] : places_by_id(b.made())) {
        const StepPoint &q = before.at(id);
        UT_CHECK(std::abs(p_now.x - q.x) <= most && std::abs(p_now.y - q.y) <= most && p_now.z == q.z);
        /* towards the side of the sign */
        UT_CHECK(degrees > 1e-5 ? way * (p_now.y - q.y) >= 0 : true);
      }
    }
  }
}

/* ---- Volumes ---- */

/* The table in docs/plans/2026-12-29-graph-bending/measurements.md, and what is calculated. */
void test_volumes()
{
  const Vec none = {0, 0, 0}, x = {1, 0, 0}, y = {0, 1, 0}, up = {0, 0, 1};
  const struct {
    Make make;
    Deform t;
    double volume;
  } cases[] = {
      {building(plan(0.3, 0.3), {{0, 2}}), {90, 2, 4}, 0.974},
      {building(plan(0.3, 0.3), {{0, 2}}), {90, 2, 9}, 0.995},
      {building(plan(0.3, 0.3), {{0, 2}}), {90, 2, 16}, 0.998},
      {building(plan(0.3, 0.01), {{0, 2}}), {90, 2, 4, none, y, up}, 0.973},
      {building(plan(0.3, 0.01), {{0, 2}}), {90, 2, 9, none, x, up}, 0.994},
      /* a half circle with a radius of 0.64 m, and one whose inner radius is 9 mm */
      {building(plan(0.3, 0.3), {{0, 2}}), {180, 2, 18}, 0.995},
      {building(plan(0.3, 0.3), {{0, 0.5}}), {180, 0.5, 18}, 0.995},
      {facade(terrace(80, 12), equal_storeys(5, 3.2), Ground::Door), street(90, 80, 9, 6), 0.995},
      {facade(terrace(80, 12), equal_storeys(5, 3.2), Ground::Door), street(359, 80, 0, 6), 0.995},
  };
  for (const auto &c : cases) {
    for (const int way : {1, -1}) {
      Deform t = c.t;
      t.degrees *= way;
      BendBench b(c.make, t, true);
      b.run_ok();
      UT_CHECK(near(volume_of(b.made()) / volume_of(b.shape(0)), c.volume, 0.0015) && is_closed(b.made()));
      UT_CHECK(volume_error(c.make, t, b.made()) < 0.002);
    }
  }
  /* to one side of the axis the volume changes by the way of its middle: 6 m of a radius of 50.9 m */
  const Make row = building(terrace(80, 12), {{0, 3}});
  for (const double side : {1.0, -1.0}) {
    BendBench b(row, street(90, 80, 90, 0, side), true);
    b.run_ok();
    UT_CHECK(near(volume_of(b.made()) / volume_of(b.shape(0)), 1 - side * 6 / (80 / (90 * kDegree)), 0.001));
  }
}

/* ---- Buildings ---- */

/* A curved terrace with windows: a band for each house, so that no cut goes through a window. */
void test_terrace()
{
  constexpr int kHouses = 6;
  const Make row = facade(terrace(36, 9), equal_storeys(3, 3), Ground::Windows);
  BendBench b(row, street(60, 0, kHouses), true);
  b.run_ok();
  const Shape &made = b.made(), &before = b.shape(0);
  /* walls, windows and floors stay whole pieces, and everything upright stays upright */
  UT_CHECK(count_triangles(made) == 0 && is_closed(made) && bent_by(made) < 6 && bands_in(made) == kHouses);
  const std::map<PersistentId, StepPoint> old = places_by_id(before), now = places_by_id(made);
  for (const auto &[id, p] : old) {
    UT_CHECK(now.at(id).z == p.z);
  }
  UT_CHECK(now.size() > old.size());
  /* the street side keeps its length on the arc: its corner is at the end of it */
  const double r = 36 / (60 * kDegree);
  const StepPoint corner = at(r * std::sin(60 * kDegree), r * (1 - std::cos(60 * kDegree)), 0);
  UT_CHECK(std::any_of(now.begin(), now.end(), [&](const auto &p) { return p.second == corner; }));

  /* bent walls are flat between two cuts, so windows can be cut after the bend as well */
  const Make late = [&](DefMaker &d) {
    const std::string bent = add_bend(d, add_building(d, {terrace(36, 9), equal_storeys(3, 3)}), street(60, 0, kHouses));
    return d.add("face.openings", {{"shape", bent}, {"openings", add_grid(d, bent, Ground::Windows)}, {"depth", number(0.15)}});
  };
  BendBench after(late, {0, 0, 1}, true);
  after.run_ok();
  int windows = 0;
  for (int face = 0; face < after.shape(0).faces().size(); face++) {
    windows += after.shape(0).face_class(face) == "pane";
  }
  UT_CHECK(windows > 30 && is_closed(after.made()));
}

/* A tower that leans more and more, with a band for each storey: the floors stay whole and tip. */
void test_tower()
{
  constexpr int kStoreys = 6;
  BendBench b(facade(plan(12, 10), equal_storeys(kStoreys, 3), Ground::Door), {30, 0, kStoreys}, true);
  b.run_ok();
  const Shape &made = b.made();
  UT_CHECK(made.places()->size() == b.shape(0).places()->size() && count_triangles(made) == 0);
  int floors = 0;
  for (int face = 0; face < made.faces().size(); face++) {
    if (made.face_class(face) != "floor" && made.face_class(face) != "roof") {
      continue;
    }
    floors++;
    const std::array<double, 3> n = face_area(made, face);
    const double size = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    const double turn = made.face_class(face) == "roof" ? 30 : made.number(face) * 5;
    UT_CHECK(near(size, 120, 0.01) && near(std::fabs(n[0]) / size, std::sin(turn * kDegree), 1e-4));
  }
  UT_CHECK(floors == kStoreys + 1);
}

/* ---- The inputs ---- */

/* What is before the axis stays, and what is beyond the extent moves as one piece. */
void test_extent()
{
  const Vec x = {1, 0, 0}, up = {0, 0, 1};
  /* a gooseneck: straight for 1 m, a quarter circle of 2 m, and an arm of 1 m */
  BendBench b(building(plan(0.2, 0.1), {{0, 4}}), {90, 2, 9, {0, 0, 1}, x, up}, true);
  b.run_ok();
  const double r = 2 / (90 * kDegree);
  const std::map<PersistentId, StepPoint> old = places_by_id(b.shape(0)), now = places_by_id(b.made());
  for (const auto &[id, p] : old) {
    const double px = p.x * kStep, py = p.y * kStep;
    UT_CHECK(now.at(id) == (p.z == 0 ? p : at(r + 1, py, 1 + r - px)));
  }
  UT_CHECK(near(b.end().at[0], r, 1e-12) && near(b.end().at[2], 1 + r, 1e-12));
  std::set<int64_t> bands;
  for (int face = 0; face < b.made().faces().size(); face++) {
    bands.insert(band_of(b.made(), face));
  }
  UT_CHECK(bands.size() == 11 && *bands.begin() == -1 && *bands.rbegin() == 9);

  /* 0 is the end of the shape, and 0 bands are one for each 10 degrees */
  b.change({90, 3, 9});
  b.run_ok();
  const auto given = b.r.outputs[1].hash();
  b.change({90, 0, 0});
  b.run_ok();
  UT_CHECK(b.r.outputs[1].hash() == given);
  /* beyond the end of the shape: it bends by its share only */
  b.change({90, 6, 6});
  b.run_ok();
  UT_CHECK(bands_in(b.made()) == 5);

  /* without an axis: about the origin, from z up towards x */
  BendBench plain(building(plan(0.2, 0.1), {{0, 4}}), {45});
  plain.run_ok();
  UT_CHECK(plain.end().at[0] > 1 && plain.end().at[1] == 0 && plain.end().at[2] < 4);
  plain.change({-45});
  plain.run_ok();
  UT_CHECK(plain.end().at[0] < -1);
}

/* `end` moves like the shape, also about a slanted axis. */
void test_end()
{
  for (const Vec &z : {Vec{0, 0, 1}, Vec{1, 2, 3}, Vec{0, 0, 0}, Vec{1, 0, 0}}) {
    for (const double degrees : {0.0, 25.0, 60.0, -55.0, 1e-14}) {
      const Make bar = building(plan(0.2, 0.1, 0.1), {{0, 2}, {1, 1}});
      const Vec x = {0, -1, 0.5}, begin = {0, 0, z[2] == 0 ? 0 : 0.5};
      BendBench b(bar, {degrees, 1.25, 0, begin, x, z}), still(bar, {0, 1.25, 1, begin, x, z});
      if (z[0] == 1 && z[2] == 0) {
        /* across the bar, which is only 0.2 m wide here: too short to go beyond the end */
        b.change({degrees / 100, 0.1, 0});
        still.change({0, 0.1, 1});
      }
      b.run_ok();
      still.run_ok();
      const std::map<PersistentId, StepPoint> before = places_by_id(b.shape(0)), after = places_by_id(b.made());
      const FrameMatrix from = matrix_of(still.end()), to = matrix_of(b.end());
      int beyond = 0;
      for (const auto &[id, p] : before) {
        const double d[3] = {p.x * kStep - from.m[0][3], p.y * kStep - from.m[1][3], p.z * kStep - from.m[2][3]};
        double local[3];
        for (int c = 0; c < 3; c++) {
          local[c] = d[0] * from.m[0][c] + d[1] * from.m[1][c] + d[2] * from.m[2][c];
        }
        if (local[2] < 0) {
          continue;
        }
        beyond++;
        const StepPoint &q = after.at(id);
        const double is[3] = {q.x * kStep, q.y * kStep, q.z * kStep};
        for (int r = 0; r < 3; r++) {
          UT_CHECK(near(is[r], to.m[r][0] * local[0] + to.m[r][1] * local[1] + to.m[r][2] * local[2] + to.m[r][3],
                        0.6 * kStep));
        }
      }
      UT_CHECK(beyond >= 4 && has_one_form(b.end()));
    }
  }
  /* a quarter turn has whole numbers */
  BendBench b(building(plan(0.2, 0.1), {{0, 4}}), {90});
  b.run_ok();
  UT_CHECK(b.end().turn[0] == 1 && b.end().turn[1] == 0 && b.end().turn[2] == 1 && b.end().turn[3] == 0);
  /* two bends in a row, the second from the end of the first: an S with a straight end upwards */
  const Make first = [](DefMaker &d) {
    return add_bend(d, add_building(d, {plan(0.2, 0.1), {{0, 4}}}), {60, 2, 6});
  };
  const double r = 2 / (60 * kDegree), c = 0.5, s = std::sqrt(0.75);
  BendBench second(first, {-60, 2, 6, {r * (1 - c), 0, r * s}, {c, 0, -s}, {s, 0, c}}, true);
  second.run_ok();
  UT_CHECK(near(second.end().at[0], 2 * r * (1 - c), 1e-9) && near(second.end().at[2], 2 * r * s, 1e-9));
  const FrameMatrix m = matrix_of(second.end());
  UT_CHECK(near(m.m[2][2], 1, 1e-12) && near(m.m[0][0], 1, 1e-12));
}

/* The same ids at every angle with a given number of bands. */
void test_angles()
{
  BendBench b(facade(kEll, equal_storeys(2, 3)), {0, 0, 4, {0, 0, 0}, {1, 0.3, 0}, {0, 0, 1}});
  b.run_ok();
  const std::set<PersistentId> ids = face_ids(b.made());
  UT_CHECK(b.made().faces().find("band") && bands_in(b.made()) == 4);
  for (int i = 1; i <= 40; i++) {
    b.change({(i % 2 ? 1 : -1) * (i <= 10 ? std::pow(10, -i) : 0.8 * i), 0, 4});
    b.run_ok();
    UT_CHECK(face_ids(b.made()) == ids);
  }
}

void test_empty()
{
  const Make none = [](DefMaker &d) { return d.add("shape.empty", {}); };
  const Vec at = {1, 2, 3}, x = {1, 0, 0}, up = {0, 0, 1};
  BendBench b(none, {40, 0, 0, at, x, up});
  b.run_ok();
  UT_CHECK(b.made().faces().size() == 0 && b.made().faces().find("band"));
  UT_CHECK(std::equal(at.begin(), at.end(), std::begin(b.end().at)) && b.end().turn[0] == 1 && b.end().turn[2] == 0);
  b.change({90, 2, 0});
  b.run_ok();
  UT_CHECK(near(b.end().at[0], 1 + 2 / (90 * kDegree), 1e-12) && b.end().turn[2] == 1);
}

/* ---- The centre of the arc, and full circles ---- */

/* A shape may reach almost to the centre, and no farther. */
void test_reach()
{
  const Vec x = {1, 0, 0}, up = {0, 0, 1};
  /* a radius of 1 m */
  const double extent = 90 * kDegree;
  const auto bar = [](double low, double high) { return building(plan(high - low, 0.2, (low + high) / 2), {{0, 1.5707}}); };
  for (const int way : {1, -1}) {
    const auto bench = [&](double reach) {
      return BendBench(way == 1 ? bar(-0.5, reach) : bar(-reach, 0.5), {way * 90.0, extent, 9}, true);
    };
    BendBench inside = bench(0.99), outside = bench(1.0);
    inside.run_ok();
    UT_CHECK(is_closed(inside.made()));
    UT_CHECK(outside.fails(ErrorCode::OpFailed,
                           "shape.bend: the bend reaches its centre: the face \"wall\" at the corner "));
    UT_CHECK(outside.r.error.describe().contains(
        "reaches 1 m towards it, and the radius is 1 m; use an extent of more than 1.571 m, a smaller angle, or an axis "
        "that lies nearer to the inner side"));
    /* the other way the same shape has room */
    outside.change({way * -90.0, extent, 9});
    outside.run_ok();
    /* and with the extent that the message asks for */
    outside.change({way * 90.0, 1.6, 9});
    outside.run_ok();
  }

  /* a corner beyond the end that reaches too far only where the cut goes through its edge */
  const auto wing = [](double reach) {
    return by_hand([=](shape::ShapeMaker &m, const Shape &) {
      add_sheet(m, "wing", {at(0, 0, 0), at(0, 0, 2), at(reach, 0, 2)});
    });
  };
  /* half way up, at the end of the bend, it reaches half as far. The radius is 0.637 m */
  UT_CHECK(BendBench(wing(1.3), {90, 1, 9}).fails(ErrorCode::OpFailed, "reaches 0.651 m towards it, and the radius is 0.636 m"));
  BendBench less(wing(1.25), {90, 1, 9});
  less.run_ok();

  /* only what lies in the bands counts: not a wide foot, a wide head, or their flat sides on the first and last cut */
  const auto column = [](bool head) {
    SectionPoints out = {{"a", -0.2, 0.5}, {"b", 0.2, 0.5}, {"c", 0.2, 2.5}, {"d", 3, 2.5}, {"e", 3, 3}, {"f", -3, 3}, {"g", -3, 2.5}, {"h", -0.2, 2.5}};
    if (!head) {
      out = {{"a", -3, 0}, {"b", 3, 0}, {"c", 3, 0.5}, {"d", 0.2, 0.5}, {"e", 0.2, 2.5}, {"f", -0.2, 2.5}, {"g", -0.2, 0.5}, {"h", -3, 0.5}};
    }
    return Make([=](DefMaker &d) { return add_sweep(d, {out, {{"p", 0, 0, 0}, {"q", 0, 1, 0}}}); });
  };
  for (const bool head : {false, true}) {
    for (const int way : {1, -1}) {
      const Deform t = {way * 60.0, 2, 6, {0, 0, 0.5}, x, up};
      BendBench b(column(head), t, true);
      b.run_ok();
      /* the radius of 1.9 m is less than the 3 m of the wide part, a part of which is in the bands now */
      b.change({way * 60.0, head ? 2.1 : 2.0, 6});
      if (head) {
        UT_CHECK(b.fails(ErrorCode::OpFailed, "reaches 3 m towards it"));
      }
      Deform lower = t;
      lower.at[2] = 0.4;
      UT_CHECK(BendBench(column(head), lower).attempt() == head);
    }
  }
}

/* A shape can almost close on itself. If it does, its ends are in one place, and that is refused. */
void test_full_circle()
{
  const Make ring = building(terrace(12, 0.5), {{0, 1}});
  BendBench b(ring, street(359, 0), true);
  b.run_ok();
  UT_CHECK(is_closed(b.made()));
  for (const int way : {1, -1}) {
    UT_CHECK(BendBench(ring, street(way * 360, 0)).fails(ErrorCode::OpFailed, "shape.bend: two corners fell together: "));
    BendBench closed(ring, street(way * 360, 0));
    UT_CHECK(!closed.attempt());
    UT_CHECK(closed.r.error.describe().contains("the shape has turned so far that it meets itself there"));
    /* farther, its ends stand in each other. The op doesn't look for that, but the full check does */
    BendBench over(ring, street(way * 380, 0, 37));
    over.run_ok();
    UT_CHECK(BendBench(ring, street(way * 380, 0, 37), true).fails(ErrorCode::OpFailed, "body.finish"));
  }
  /* two turns of a slanted bar are a coil, whose turns are beside each other */
  const Make bar = [](DefMaker &d) {
    return add_sweep(d, {block(0.05, 0.1), {{"p", 0, 0, 0}, {"q", 12, 2, 0}}});
  };
  BendBench coil(bar, {720, 0, 0, {0, 0, 0}, {0, 0, 1}, {1, 0, 0}}, true);
  coil.run_ok();
  UT_CHECK(is_closed(coil.made()));
}

/* ---- Refusals ---- */

/* The inputs are read as in shape.twist, whose test has all their messages. */
void test_refusals()
{
  const Make bar = building(plan(0.3, 0.3), {{0, 3}});
  const Vec x = {1, 0, 0}, up = {0, 0, 1};
  const auto refuses = [&](const Deform &t, const char *part) {
    return BendBench(bar, t).fails(ErrorCode::OpFailed, part);
  };
  UT_CHECK(refuses({double(NAN)}, "shape.bend: angle isn't a finite number"));
  UT_CHECK(refuses({10, -1}, "shape.bend: extent is -1 m, but has to be from 0 to 1000000 m"));
  UT_CHECK(refuses({10, 0, -1}, "shape.bend: bands is -1, but has to be from 0 to 1000"));
  UT_CHECK(refuses({90, 0, 1}, "shape.bend: 1 band for 90 degrees is too few: 45 degrees in a band is the most, so use "
                               "at least 2, or 0 to let the op choose"));
  UT_CHECK(refuses({10001}, "shape.bend: angle is 10001 degrees, which is too much for 1000 bands"));
  UT_CHECK(refuses({10, 0.5, 500}, "shape.bend: the bands would be 0.001 m wide, which is too narrow"));
  UT_CHECK(refuses({10, 0, 0, {2e6, 0, 0}, x, up}, "shape.bend: the axis begins more than 1000000 m from the origin"));
  UT_CHECK(refuses({10, 0, 0, {0, 0, 3}, x, up}, "shape.bend: nothing of the shape lies beyond the beginning of the axis"));
  /* a long arm behind the bend swings beyond the grid */
  UT_CHECK(BendBench(building(plan(1, 1, 4000), {{0, 8000}}), {90, 4, 0, {4000, 0, 0}, x, up})
               .fails(ErrorCode::OpFailed, "shape.bend: a corner of the face \"wall\" at the corner \"a\" of storey 0 (row 1) "
                                           "would be more than 8192 m from the origin"));
  /* so near to the centre that nothing is left of the inner side */
  UT_CHECK(BendBench(building(plan(1, 0.2, 0.4996), {{0, 1.5707}}), {90, 90 * kDegree, 9})
               .fails(ErrorCode::OpFailed, "shape.bend: two corners fell together: "));
  /* 45 degrees in a band are allowed */
  BendBench most(bar, {90, 0, 2});
  most.run_ok();
}

/* ---- With other ops ---- */

/* A twisted bar that is bent, once in the root and once in a group: other ids, and the same draw keys. */
void test_in_a_graph()
{
  DefMaker d(deform_table(), "d1");
  const std::string bar = add_building(d, {plan(0.2, 0.2), {{0, 3}}});
  const std::string bent = add_bend(d, add_deform(d, "shape.twist", bar, {180, 0, 18}), {90, 2, 9, {0, 0, 0.5}, {1, 0, 0}, {0, 0, 1}});
  d.out("shape", bent);
  d.out("body", add_finish(d, bent, true));
  d.out("frame", other_output(bent, "end"));
  BuildingBench b;
  b.table = &deform_table();
  use_two_depths(b, d, {"shape", "body", "frame"});
  b.run_ok();
  UT_CHECK(is_text(kept_text(b.shape(0), b.shape(3)), "0 faces, 0 points"));
  UT_CHECK(same_places(b.shape(0), b.shape(3)) && is_closed(b.shape(0)));
  UT_CHECK(b.shape(0).faces().draw_keys()->hash() == b.shape(3).faces().draw_keys()->hash());
  UT_CHECK(b.r.outputs[2].hash() == b.r.outputs[5].hash());
}

/* ---- Random shapes ---- */

void test_random(int count, uint64_t from)
{
  int made = 0, crossed = 0, reached = 0, not_made = 0, wrong = 0;
  double worst = 0;
  for (int i = 0; i < count; i++) {
    ShapeRandom r(from + uint64_t(i));
    Make make;
    Deform t;
    std::string kind;
    double reach = 0;
    const double turn = r.in(0, 6.2), c = std::cos(turn), n = std::sin(turn);
    if (r.chance(0.4)) {
      kind = "facade";
      const int storeys = 1 + r.below(4);
      const double height = r.in(2.6, 4);
      /* one after the other: compilers evaluate the arguments of a call in different orders */
      const Ground ground = r.chance(0.5) ? Ground::Door : Ground::Windows;
      const double heading = r.in(0, 6);
      make = facade(turned(r.chance(0.5) ? kEll : plan(12, 9), heading), equal_storeys(storeys, height), ground);
      t.at = {r.in(-2, 2), r.in(-2, 2), r.in(-1, height * storeys / 2)};
      const double slant = r.chance(0.5) ? 0 : 0.4;
      t.z = {r.in(-slant, slant), r.in(-slant, slant), 1};
      t.x = {c, n, 0};
      t.extent = r.in(0.4, 1) * height * storeys;
      reach = 16;
    }
    else {
      Swept s;
      while (kind.empty() || !s.closed) {
        s.section = random_section(r, s.closed, kind);
      }
      const double length = r.in(1, 8), begin = r.in(-0.2, 0.5) * length;
      s.path = {{"p", 0, 0, 0}, {"q", length * c, length * n, 0}};
      make = [=](DefMaker &d) { return add_sweep(d, s); };
      t.at = {begin * c, begin * n, 0};
      t.z = {c, n, 0};
      t.x = {-n * r.in(-1, 1), c * r.in(-1, 1), r.in(0.1, 1)};
      t.extent = r.in(0.3, 1) * length;
      reach = 4;
    }
    /* up to a third beyond what always has room */
    const double most = std::min(300.0, 1.3 * t.extent / reach / kDegree);
    const double size = r.in(0.1, 1) * most;
    t.degrees = r.chance(0.5) ? size : -size;
    BendBench b(make, {0, t.extent, 0, t.at, t.x, t.z}, true);
    if (!b.attempt()) {
      not_made++;
      continue;
    }
    b.change(t);
    bool good = true;
    if (b.attempt()) {
      made++;
      const double error = volume_error(make, t, b.made());
      worst = std::max(worst, error);
      good = is_closed(b.made()) && error < 0.25;
    }
    else {
      const std::string message = b.r.error.describe().c_str();
      const bool centre = message.find("reaches its centre") != std::string::npos;
      reached += centre;
      crossed += !centre;
      good = centre || message.find("body.finish") != std::string::npos;
    }
    if (!good) {
      fprintf(stderr, "  case %llu, %s by %g: %s\n", (unsigned long long)(from + uint64_t(i)), kind.c_str(), t.degrees,
              b.r.error.describe().c_str());
      wrong++;
    }
  }
  printf("  %d shapes: %d bent, %d refused at the centre, %d by the full check, %d not made at all, %d wrong; worst "
         "volume %.1f %%\n",
         count, made, reached, crossed, not_made, wrong, 100 * worst);
  UT_CHECK(wrong == 0 && crossed <= count / 10 && made > count * 2 / 3);
}

/* ---- Hashes and times ---- */

const char *const kHashes[] = {
    "3aa8f5ce5be5db389a501725dfe780ac",
    "020d0990947555c96a8199ef48fd7f64",
    "5f675203940bafdd1bca8dbe90322682",
    "06de9a34e197dca9bba254e61259c0ed",
    "1a66b256b7c00048ffc83d5684956ce3",
    "b017501ec5c9ca316b07e37e8f95cb24",
};

/* Of the shapes, the frames and the bodies. */
std::vector<std::string> all_hashes()
{
  std::vector<std::string> out;
  const Make house = facade(turned(kEll, 0.2), equal_storeys(3, 3.1), Ground::Door);
  for (const Deform &t : {Deform{-25}, Deform{11, 6, 5, {1, 2, 0.5}, {1, 0, 0}, {1, 2, 3}}}) {
    BendBench b(house, t, true);
    b.run_ok();
    for (const int output : {1, 2, 3}) {
      string text;
      append_hash(text, b.r.outputs[output].hash());
      out.push_back(text.c_str());
    }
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

/* The best of @p runs, in milliseconds. */
double time_of(BendBench &b, const Deform &t, int runs)
{
  double best = 1e9;
  for (int i = 0; i < runs; i++) {
    b.change({t.degrees - 0.001 * (i + 1), t.extent, t.bands});
    const auto start = std::chrono::steady_clock::now();
    b.run_ok();
    best = std::min(best, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
  }
  return best;
}
Make long_terrace()
{
  return facade(terrace(200, 12), equal_storeys(6, 3.2), Ground::Door);
}

/* 200 m with 6 storeys. The limit is for something that grows with the square of the faces. */
void test_time()
{
  BendBench b(long_terrace(), street(120, 0, 50));
  b.run_ok();
  UT_CHECK(b.made().faces().size() > 4000);
  UT_CHECK(time_of(b, street(120, 0, 50), 3) < 5000);
}
void print_times()
{
  for (const int bands : {12, 50, 1000}) {
    BendBench b(long_terrace(), street(120, 0, bands));
    b.run_ok();
    printf("  terrace of 200 m, %d bands: %d faces to %d, %.1f ms\n", bands, b.shape(0).faces().size(),
           b.made().faces().size(), time_of(b, street(120, 0, bands), 5));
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
  test_small_angles();
  test_volumes();
  test_terrace();
  test_tower();
  test_extent();
  test_end();
  test_angles();
  test_empty();
  test_reach();
  test_full_circle();
  test_refusals();
  test_in_a_graph();
  test_random(80, 1);
  test_hashes();
  test_time();
  return ut_test_end();
}
