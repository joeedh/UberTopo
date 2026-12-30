/* The op shape.twist (docs/plans/2026-12-29-graph-bending/ops.md). test_shape_move_bands.cc has the tests of the
 * function that cuts and moves.
 *
 *   test_shape_twist                  all tests, with 60 random shapes
 *   test_shape_twist --cases N [SEED] N random shapes from another start
 *   test_shape_twist --hashes         prints the hashes that every compiler has to give, after a change
 *   test_shape_twist --times          how long a tower takes */

#include "support/shape_bands.h"
#include "support/shape_joins.h"

#include "ubertopo/proc/text/text.h"

#include <chrono>
#include <cmath>
#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;
using shape::Bands;
using shape::kStep;
using shape::StepPoint;

namespace {

using Vec = std::array<double, 3>;

/* The inputs of the op. An axis without a direction isn't linked. */
struct Twist {
  double degrees = 0, extent = 0;
  int64_t bands = 0;
  Vec at = {0, 0, 0}, x = {1, 0, 0}, z = {0, 0, 0};
};

Value vec(const Vec &v)
{
  return vector_value(v[0], v[1], v[2]);
}
std::string add_twist(DefMaker &d, const std::string &shape, const Twist &t)
{
  std::map<std::string, From> given = {
      {"shape", shape}, {"angle", number(t.degrees)}, {"extent", number(t.extent)}, {"bands", whole(t.bands)}};
  if (t.z != Vec{0, 0, 0}) {
    given.emplace("axis", d.add("frame.make", {{"at", vec(t.at)}, {"x", vec(t.x)}, {"z", vec(t.z)}}));
  }
  return d.add("shape.twist", given);
}

const OpTable &twist_table()
{
  static const OpTable table = [] {
    OpTable t = join_table();
    string why;
    UT_CHECK(shape::add_deform_ops(t, why));
    return t;
  }();
  return table;
}

/* A shape (the output 0), the twisted one (1), its frame `end` (2), and its body after the full check (3). */
struct TwistBench : BuildingBench {
  TwistBench(const Make &make, const Twist &t, bool finish = false)
  {
    table = &twist_table();
    DefMaker d(*table, "d1");
    const std::string from = make(d), twisted = add_twist(d, from, t);
    node_ = std::stoll(twisted.substr(twisted.find_first_of("0123456789")));
    d.out("shape", from);
    d.out("shape", twisted);
    d.out("frame", other_output(twisted, "end"));
    if (finish) {
      d.out("body", add_finish(d, twisted, true));
    }
    use_defs(*this, {&d});
  }
  /** Other numbers with the same nodes, and so the same ids. The axis stays. */
  void change(const Twist &t)
  {
    set("d1", node_, number(t.degrees), Kind::Input, 2);
    set("d1", node_, number(t.extent), Kind::Input, 3);
    set("d1", node_, whole(t.bands), Kind::Input, 4);
  }
  const Shape &made() const
  {
    return shape(1);
  }
  double volume() const
  {
    return volume_of(shape(1)) / volume_of(shape(0));
  }
  const Frame &end() const
  {
    return static_cast<const FrameValue &>(*r.outputs[2].object()).frame;
  }

private:
  int64_t node_ = 0;
};

Make building(const Outline &outline, const Storeys &storeys)
{
  return [=](DefMaker &d) { return add_building(d, {outline, storeys}); };
}
Make facade(const Outline &outline, const Storeys &storeys, Ground ground = Ground::Windows)
{
  return [=](DefMaker &d) { return add_facade(d, {outline, storeys}, ground); };
}
/* A box with its middle at x = @p off and y = 0. */
Outline plan(double width, double depth, double off = 0)
{
  return {{"a", off - width / 2, -depth / 2},
          {"b", off + width / 2, -depth / 2},
          {"c", off + width / 2, depth / 2},
          {"d", off - width / 2, depth / 2}};
}
const Outline kTower = plan(20, 16);

int bands_in(const Shape &s)
{
  std::set<int64_t> all;
  for (int face = 0; face < s.faces().size(); face++) {
    all.insert(band_of(s, face));
  }
  return int(all.size());
}
bool same_places(const Shape &a, const Shape &b)
{
  bool same = a.places()->size() == b.places()->size();
  for (int i = 0; same && i < a.places()->size(); i++) {
    const StepPoint &p = (*a.places())[i], &q = (*b.places())[i];
    same = p.x == q.x && p.y == q.y && p.z == q.z;
  }
  return same;
}

/* ---- Volumes and floors ---- */

/* The table in docs/plans/2026-12-29-graph-bending/measurements.md. */
void test_volumes()
{
  const struct {
    Make make;
    double degrees;
    std::vector<std::pair<int, double>> volumes;
    double most = 0.0015;
  } cases[] = {
      {building(plan(0.3, 0.3), {{0, 2}}), 90, {{4, 0.975}, {9, 0.995}, {16, 0.999}}},
      {building(plan(0.3, 0.01), {{0, 2}}), 90, {{4, 0.975}, {9, 0.994}, {16, 0.997}}},
      /* a corkscrew */
      {building(plan(0.02, 0.02, 0.1), {{0, 2}}), 1080, {{36, 0.959}, {108, 0.996}}},
      {building(plan(0.012, 0.012), {{0, 0.6}}), 720, {{72, 0.999}}},
      {facade(kEll, equal_storeys(6, 3), Ground::Door), 45, {{6, 0.999}, {9, 1}}, 0.005},
  };
  for (const auto &c : cases) {
    for (const auto &[bands, volume] : c.volumes) {
      for (const int way : {1, -1}) {
        TwistBench b(c.make, {way * c.degrees, 0, bands}, true);
        b.run_ok();
        UT_CHECK(near(b.volume(), volume, c.most) && is_closed(b.made()));
      }
    }
  }
}

/* A tower with a band for each storey: every floor is whole, level, and turned by its share. */
void test_tower()
{
  constexpr int kStoreys = 6;
  const Storeys storeys = equal_storeys(kStoreys, 3);
  TwistBench b(facade(kTower, storeys, Ground::Door), {60, 0, kStoreys}, true);
  b.run_ok();
  const Shape &before = b.shape(0), &made = b.made();
  /* no new points, since every cut is at a floor */
  UT_CHECK(made.places()->size() == before.places()->size() && near(b.volume(), 1, 0.01));
  const std::map<PersistentId, StepPoint> old = places_by_id(before);
  int level = 0;
  for (int face = 0; face < made.faces().size(); face++) {
    if (made.face_class(face) != "floor" && made.face_class(face) != "roof") {
      continue;
    }
    level++;
    const int loop = made.loops()->first_loop(face);
    for (int i = 0; i < made.loops()->size(loop); i++) {
      const int point = made.loops()->points(loop)[i];
      const StepPoint &from = old.at((*made.point_ids())[point]), &to = (*made.places())[point];
      const double turn = from.z * kStep / 18 * 1.0471975511965976, c = std::cos(turn), s = std::sin(turn);
      UT_CHECK(to.z == from.z && std::fabs(to.x - (c * from.x - s * from.y)) < 1 &&
               std::fabs(to.y - (s * from.x + c * from.y)) < 1);
    }
  }
  UT_CHECK(level == kStoreys + 1);
}

/* A ground floor of 4.5 m and five storeys of 3 m, with a band for each: two twists, whose angles are in the
 * proportion of the heights. The second begins at the first floor. */
void test_unequal_storeys()
{
  Storeys storeys = equal_storeys(6, 3);
  storeys[0].height = 4.5;
  TwistBench b([&](DefMaker &d) { return add_twist(d, add_facade(d, {kTower, storeys}, Ground::Door), {15, 4.5, 1}); },
               {50, 0, 5, {0, 0, 4.5}, {1, 0, 0}, {0, 0, 1}}, true);
  b.run_ok();
  UT_CHECK(near(b.volume(), 1, 0.01) && is_closed(b.made()));
  std::set<int32_t> heights;
  for (const auto &[id, p] : places_by_id(b.made())) {
    heights.insert(p.z);
  }
  int whole_floors = 0;
  for (int face = 0; face < b.made().faces().size(); face++) {
    whole_floors += b.made().face_class(face) == "floor" || b.made().face_class(face) == "roof";
    /* the second twist writes the column again */
    UT_CHECK(band_of(b.made(), face) >= -1 && band_of(b.made(), face) <= 5);
  }
  UT_CHECK(whole_floors == 7 && bands_in(b.made()) == 6);
  /* 65 degrees at the top */
  Frame lifted;
  lifted.at[2] = 19.5;
  const Frame top = compose(turned_by(65), lifted);
  const FrameMatrix want = matrix_of(top), have = matrix_of(compose(turned_by(15), b.end()));
  for (int r = 0; r < 3; r++) {
    for (int c = 0; c < 4; c++) {
      UT_CHECK(near(have.m[r][c], want.m[r][c], 1e-9));
    }
  }
}

/* ---- The inputs ---- */

/* 0 for the number of bands takes one for each 10 degrees. */
void test_automatic_bands()
{
  const Make bar = building(plan(0.3, 0.3), {{0, 3}});
  TwistBench b(bar, {});
  const struct {
    double degrees;
    int bands;
  } cases[] = {{0, 1},
               {1e-9, 1},
               {10, 1},
               {10.001, 2},
               {-10, 1},
               {-10.001, 2},
               {30, 3},
               {0.1 * 3 * 100, 3},
               {-0.1 * 3 * 100, 3},
               {29.999, 3},
               {90, 9},
               {359, 36},
               {1.1 * 1.1 * 1000, 121},
               {720, 72}};
  UT_CHECK(0.1 * 3 * 100 > 30);
  for (const auto &c : cases) {
    UT_CHECK(shape::automatic_bands(c.degrees) == c.bands);
    if (c.bands < 100) {
      b.change({c.degrees});
      b.run_ok();
      UT_CHECK(bands_in(b.made()) == c.bands);
      const auto chosen = b.r.outputs[1].hash();
      b.change({c.degrees, 0, c.bands});
      b.run_ok();
      UT_CHECK(b.r.outputs[1].hash() == chosen);
    }
  }
  UT_CHECK(shape::automatic_bands(10000) == 1000 && shape::automatic_bands(10000.1) == 1001);
}

/* The axis and the extent: what is beyond moves as one piece, and what is before stays. */
void test_extent()
{
  /* without a frame, about the origin and not about the middle of the shape */
  TwistBench far(building(plan(0.4, 0.4, 5), {{0, 3}}), {90, 0, 9}, true);
  far.run_ok();
  bool turned_away = false;
  for (const auto &[id, p] : places_by_id(far.made())) {
    turned_away =
        turned_away || (std::fabs(p.x * kStep) < 0.21 && std::fabs(p.y * kStep - 5) < 0.21 && p.z == at(0, 0, 3).z);
  }
  UT_CHECK(turned_away);

  /* 0 is the end of the shape, along the axis */
  const Vec from = {0, 0, 0.5}, up = {0, 0, 1}, x = {1, 0, 0};
  TwistBench b(building(plan(0.4, 0.2), {{0, 3}}), {90, 0, 9, from, x, up});
  b.run_ok();
  const auto to_end = b.r.outputs[1].hash();
  b.change({90, 2.5, 9});
  b.run_ok();
  UT_CHECK(b.r.outputs[1].hash() == to_end);
  UT_CHECK(band_of(b.made(), find_face(b.shape(0), "floor 0")) == -1);

  /* a part in the middle */
  b.change({90, 1, 9});
  b.run_ok();
  std::set<std::array<int32_t, 2>> top;
  for (const auto &[id, p] : places_by_id(b.made())) {
    if (p.z == at(0, 0, 3).z) {
      top.insert({p.x, p.y});
    }
  }
  const StepPoint corner = at(0.1, 0.2, 0);
  UT_CHECK(top.size() == 4 && top.count({corner.x, corner.y}) == 1);

  /* beyond the end of the shape: it turns by its share only */
  b.change({90, 5, 9});
  b.run_ok();
  UT_CHECK(near(b.end().at[2], 5.5, 1e-12) && bands_in(b.made()) == 6);

  /* another direction: what lies along x turns about x */
  TwistBench lying([](DefMaker &d) { return add_sweep(d, {block(0.4, 0.2), {{"p", 0, 0, 0}, {"q", 3, 0, 0}}}); },
                   {90, 0, 9, {0, 0, 0}, {0, 0, 1}, {1, 0, 0}}, true);
  lying.run_ok();
  UT_CHECK(near(lying.end().at[0], 3, 1e-9) && near(lying.volume(), 1, 0.01));
}

/* The angle 0 cuts and moves nothing. The ids stay at every angle with a given number of bands. */
void test_angles()
{
  TwistBench b(facade(kEll, equal_storeys(3, 3)), {0, 0, 8});
  b.run_ok();
  const std::set<PersistentId> ids = face_ids(b.made());
  const std::map<PersistentId, StepPoint> points = places_by_id(b.made());
  UT_CHECK(near(b.volume(), 1, 1e-9) && bands_in(b.made()) == 8);
  for (const auto &[id, p] : places_by_id(b.shape(0))) {
    const StepPoint &q = points.at(id);
    UT_CHECK(p.x == q.x && p.y == q.y && p.z == q.z);
  }
  for (int i = 1; i <= 40; i++) {
    b.change({(i % 2 ? 1 : -1) * (i <= 10 ? std::pow(10, -i) : 350.0 * i / 40), 0, 8});
    b.run_ok();
    const std::map<PersistentId, StepPoint> now = places_by_id(b.made());
    UT_CHECK(face_ids(b.made()) == ids && now.size() == points.size());
    UT_CHECK(std::all_of(now.begin(), now.end(), [&](const auto &p) { return points.count(p.first) == 1; }));
  }
}

/* `end` moves like the shape: what is put at a place in it stays beside the same corner. */
void test_end()
{
  for (const Vec &z : {Vec{0, 0, 1}, Vec{1, 2, 3}, Vec{0, 0, 0}}) {
    for (const double degrees : {0.0, 25.0, 90.0, -200.0, 725.0}) {
      const Make bar = building(plan(0.5, 0.3, 0.4), {{0, 2}, {1, 1}});
      TwistBench b(bar, {degrees, 0.75, 0, {0.2, -0.1, 0.5}, {1, 0, 0}, z}),
          still(bar, {0, 0.75, 1, {0.2, -0.1, 0.5}, {1, 0, 0}, z});
      b.run_ok();
      still.run_ok();
      /* by the position in the table: a corner of the top, which is beyond the extent */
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
      UT_CHECK(beyond >= 4);
    }
  }
}

void test_empty()
{
  const Make none = [](DefMaker &d) { return d.add("shape.empty", {}); };
  const Vec at = {1, 2, 3}, x = {1, 0, 0}, up = {0, 0, 1};
  /* the end of an empty shape is the axis itself, also with so many bands that they would be too narrow in 1 m */
  for (const Twist &t : {Twist{40, 0, 0, at, x, up}, Twist{40, 0, 1000, at, x, up}, Twist{10000, 0, 0, at, x, up}}) {
    TwistBench b(none, t);
    b.run_ok();
    UT_CHECK(b.made().faces().size() == 0 && b.made().faces().find("band"));
    UT_CHECK(std::equal(at.begin(), at.end(), std::begin(b.end().at)) && b.end().turn[0] == 1 && b.end().turn[1] == 0 &&
             b.end().turn[2] == 0 && b.end().turn[3] == 0);
  }
  TwistBench b(none, {90, 2, 0, at, x, up});
  b.run_ok();
  UT_CHECK(near(b.end().at[2], 5, 1e-12));
  /* the numbers are checked all the same */
  UT_CHECK(TwistBench(none, {90, 0, 1}).fails(ErrorCode::OpFailed, "1 band for 90 degrees is too few"));
  UT_CHECK(TwistBench(none, {NAN}).fails(ErrorCode::OpFailed, "angle isn't a finite number"));
}

/* ---- Refusals ---- */

void test_refusals()
{
  const Make bar = building(plan(0.3, 0.3), {{0, 3}});
  const Vec x = {1, 0, 0}, up = {0, 0, 1};
  const double infinite = std::numeric_limits<double>::infinity();
  const auto refuses = [&](const Twist &t, const char *part) {
    return TwistBench(bar, t).fails(ErrorCode::OpFailed, part);
  };
  for (const double bad : {infinite, -infinite, double(NAN)}) {
    UT_CHECK(refuses({bad}, "shape.twist: angle isn't a finite number"));
    UT_CHECK(refuses({10, bad}, "shape.twist: extent is "));
  }
  UT_CHECK(refuses({10, -1}, "shape.twist: extent is -1 m, but has to be from "
                             "0 to 1000000 m; 0 reaches to the end of the "
                             "shape"));
  UT_CHECK(refuses({10, 1000001}, "extent is 1000001 m, but has to be from 0"));
  UT_CHECK(refuses({10, 0, -1}, "shape.twist: bands is -1, but has to be from "
                                "0 to 1000; 0 lets the op choose"));
  UT_CHECK(refuses({10, 0, 1001}, "bands is 1001, but has to be from 0 to 1000"));
  UT_CHECK(refuses({10, 0, int64_t(1) << 32}, "bands is 4294967296, but has to be from 0 to 1000"));
  UT_CHECK(refuses({90, 0, 1}, "shape.twist: 1 band for 90 degrees is too few: "
                               "45 degrees in a band is the most, so use at "
                               "least 2, or 0 to let the op choose"));
  /* here 0 would be refused as well, so the message doesn't offer it */
  TwistBench steep(bar, {11000, 0, 200});
  UT_CHECK(steep.fails(ErrorCode::OpFailed, "so use at least 245"));
  UT_CHECK(!steep.r.error.describe().contains("let the op choose"));
  UT_CHECK(refuses({10001}, "shape.twist: angle is 10001 degrees, which is too "
                            "much for 1000 bands of 10 degrees; use a "
                            "smaller angle, or give the number of bands"));
  UT_CHECK(refuses({1e300}, "which is too much for 1000 bands"));
  UT_CHECK(refuses({10, 0.5, 500}, "shape.twist: the bands would be 0.001 m wide, which is too narrow"));
  UT_CHECK(
      refuses({10, 0, 0, {0, 0, 1.5e6}, x, up}, "shape.twist: the axis begins more than 1000000 m from the origin"));
  UT_CHECK(refuses({10, 0, 0, {0, 0, 3}, x, up}, "shape.twist: nothing of the shape lies beyond the "
                                                 "beginning of the axis: "
                                                 "it ends at 0 m along it"));
  UT_CHECK(refuses({10, 1, 0, {0, 0, 4}, x, up}, "it ends at -1 m along it"));
  UT_CHECK(TwistBench(building(plan(1, 1, 8000), {{0, 3}}), {90, 0, 0, {-8000, 0, 0}, x, up})
               .fails(ErrorCode::OpFailed, "would be more than 8192 m from the origin"));

  /* exactly 45 degrees in a band, and 1000 bands, are allowed */
  TwistBench most(bar, {0.1 * 3 * 450, 0, 3});
  most.run_ok();
  most.change({10000});
  most.run_ok();
  UT_CHECK(bands_in(most.made()) == 1000);

  /* a sheet has no volume to compare, however far it is off */
  const Make sheet = by_hand([](shape::ShapeMaker &m, const Shape &) {
    add_sheet(m, "sheet", {at(-1, 0, 0), at(1, 0, 0), at(1, 0, 2), at(-1, 0, 2)});
  });
  TwistBench flat(sheet, {90, 0, 2});
  flat.run_ok();
}

/* A plate of 1 m whose back has bumps, so its two sides get other diagonals. */
Outline bumpy(double thick)
{
  Outline out = {{"a", 0, 0}, {"b", 1, 0}, {"c", 1, thick}};
  for (int i = 2; i >= 0; i--) {
    const std::string n = std::to_string(i);
    out.push_back({"p" + n, 0.25 * i + 0.3, thick});
    out.push_back({"q" + n, 0.25 * i + 0.3, thick + 0.02});
    out.push_back({"r" + n, 0.25 * i + 0.2, thick + 0.02});
    out.push_back({"s" + n, 0.25 * i + 0.2, thick});
  }
  out.push_back({"d", 0, thick});
  return out;
}

/* A volume that is off by more than half is refused, and one that is off by less isn't. */
void test_volume_check()
{
  const Make plate = building(bumpy(0.01), {{0, 2}});
  const char *const kMessage = "shape.twist: the space of storey 0 would change its volume from ";
  int refused = 0, made = 0;
  for (int bands = 2; bands <= 80; bands += bands < 12 ? 1 : 17) {
    for (const int way : {1, -1}) {
      /* test.bands doesn't compare the volumes */
      BandBench plain(plate, {{upwards(2, bands, way * 60), twist}}, false);
      plain.run_ok();
      const double change = std::fabs(volume_of(plain.made()) / volume_of(plain.shape(0)) - 1);
      TwistBench b(plate, {way * 60.0, 0, bands});
      if (change > 0.5) {
        UT_CHECK(b.fails(ErrorCode::OpFailed, kMessage));
        refused++;
      }
      else {
        b.run_ok();
        UT_CHECK(same_places(b.made(), plain.made()));
        made++;
      }
    }
  }
  UT_CHECK(refused >= 5 && made >= 5);
  UT_CHECK(TwistBench(plate, {60, 0, 6})
               .fails(ErrorCode::OpFailed, "but a twist keeps it. 6 bands are too few for a part "
                                           "that is so wide and thin; "
                                           "use more"));

  /* a space that isn't closed, or is inside out, has no volume to compare */
  for (const bool open : {true, false}) {
    const Make broken = [&](DefMaker &d) {
      change_op().change = [open](shape::ShapeMaker &m, const Shape &s) {
        for (int face = 0; face < s.faces().size(); face++) {
          shape::FaceValues v = m.values(face);
          if (!open) {
            std::swap(v.side[0], v.side[1]);
          }
          else if (s.face_class(face) == "roof") {
            v.side[0] = v.side[1] = PersistentId();
          }
          m.set_values(face, std::move(v));
        }
      };
      return d.add("test.change", {{"shape", plate(d)}, {"round", whole(0)}});
    };
    TwistBench b(broken, {60, 0, 6});
    b.run_ok();
    UT_CHECK(is_closed(b.shape(0)) == !open);
  }

  /* each space for itself: one bad storey counts, though it is a small part of the whole */
  const Make tall = building(bumpy(0.01), {{0, 2}, {1, 100}});
  UT_CHECK(TwistBench(tall, {60, 2, 6}).fails(ErrorCode::OpFailed, kMessage));
  /* a hollow building whose walls have holes and windows: they are thin plates too */
  Outline hollow = kRectangle;
  for (const OutlineCorner &c : Outline{{"p", 0.1, 0.1}, {"q", 0.1, 5.9}, {"r", 9.9, 5.9}, {"s", 9.9, 0.1}}) {
    hollow.push_back({c.key, c.x, c.y, 1});
  }
  const Make walls = [&](DefMaker &d) {
    const std::string shape = add_building(d, {hollow, {{0, 3}}});
    const std::string outer = add_filter(d, d.add("shape.faces", {{"shape", shape}}), "corner", "a");
    const std::string windows = d.add("layout.grid", {{"walls", add_filter(d, outer, "class", "wall")},
                                                      {"spacing", number(2.5)},
                                                      {"margin", number(0.5)},
                                                      {"width", number(1.2)},
                                                      {"height", number(1.4)},
                                                      {"sill", number(0.9)}});
    return d.add("face.openings", {{"shape", shape}, {"openings", windows}, {"depth", number(0.05)}});
  };
  for (const int way : {1, -1}) {
    UT_CHECK(TwistBench(walls, {way * 80.0, 0, 2}).fails(ErrorCode::OpFailed, kMessage));
    TwistBench b(walls, {way * 80.0, 0, 8});
    b.run_ok();
  }

  /* far from the origin the same */
  Outline away = bumpy(0.01);
  for (OutlineCorner &c : away) {
    c.x += 5000;
    c.y -= 3000;
  }
  UT_CHECK(TwistBench(building(away, {{0, 2}}), {60, 0, 6, {5000, -3000, 0}, {1, 0, 0}, {0, 0, 1}})
               .fails(ErrorCode::OpFailed, kMessage));
}

/* The rule for wide thin plates: width * angle of a band / 4 is at most 0.15 of the thickness. */
void test_wide_plate()
{
  /* 1 m times 60 degrees in 35 bands, by 4: 0.0075 m */
  for (const int way : {1, -1}) {
    TwistBench b(building(bumpy(0.05), {{0, 2}}), {way * 60.0, 0, 35}, true);
    b.run_ok();
    UT_CHECK(near(b.volume(), 1, 0.05));
  }
}

/* ---- With other ops ---- */

/* A twisted tower whose `glass` gets a material after the twist, as a prototype that stands in three places, joined to
 * one body, and once more inside a group. */
void test_in_a_graph()
{
  DefMaker d(twist_table(), "d1");
  const std::string tower = add_facade(d, {plan(6, 5), equal_storeys(3, 3)}, Ground::Door);
  const std::string twisted = add_twist(d, tower, {30, 0, 3});
  /* the faces of the upper band only, by the new column */
  const std::string faces = d.add("shape.faces", {{"shape", twisted}});
  const std::string upper =
      d.add("column.compare", {{"a", get_column(d, faces, "band")}, {"op", "equal"}, {"number", number(2)}});
  const std::string materials =
      d.add("select", {{"choice", upper}, {"no_text", text_value("brick")}, {"yes_text", text_value("glass")}});
  const std::string changed =
      d.add("shape.set_faces", {{"shape", twisted}, {"faces", set_column(d, faces, "material", materials)}});
  const std::string body = add_finish(d, changed, true);
  const std::string part = d.add("proto.make.body", {{"content", body}});
  const std::string rows =
      add_instances_of(d, PartRows("towers", Mesh(), placed_at({{0, 0, 0}, {20, 0, 0}, {40, 5, 0}})), part);
  const std::string all = d.add("body.realize", {{"parts", add_assembly_of(d, {{"towers", rows}})}});
  d.out("shape", changed);
  d.out("body", body);
  d.out("coll", rows);
  d.out("body", all);
  d.out("shape", tower);

  BuildingBench b;
  b.table = &twist_table();
  use_two_depths(b, d, {"shape", "body", "coll", "body", "shape"});
  b.run_ok();
  for (const int depth : {0, 5}) {
    const Shape &s = b.shape(depth), &before = b.shape(depth + 4);
    int glass = 0;
    std::set<PersistentId> keys;
    for (const PersistentId &key : before.faces().draw_keys()->all()) {
      keys.insert(key);
    }
    for (int face = 0; face < s.faces().size(); face++) {
      glass += cell_text(s, face, "material") == "glass";
      UT_CHECK((cell_text(s, face, "material") == "glass") == (band_of(s, face) == 2));
      /* pieces keep the draw key of their wall */
      UT_CHECK(keys.count((*s.faces().draw_keys())[face]) == 1);
    }
    UT_CHECK(glass > 20 && b.coll(depth + 2).size() == 3);
    const BodyFacts one(b.body(depth + 1)), joined(b.body(depth + 3));
    double single = 0, triple = 0;
    for (const auto &[id, space] : one.spaces) {
      single += space.inside == Occupancy::Unknown ? 0 : space.volume;
    }
    for (const auto &[id, space] : joined.spaces) {
      triple += space.inside == Occupancy::Unknown ? 0 : space.volume;
    }
    UT_CHECK(joined.faces.size() == 3 * one.faces.size() && near(triple, 3 * single, 1e-6 * (1 + std::fabs(single))));
  }
  /* inside a group: the same shape with other ids, and the same draw keys */
  UT_CHECK(is_text(kept_text(b.shape(0), b.shape(5)), "0 faces, 0 points"));
  UT_CHECK(same_places(b.shape(0), b.shape(5)));
  UT_CHECK(b.shape(0).faces().draw_keys()->hash() == b.shape(5).faces().draw_keys()->hash());
}

/* ---- Random shapes ---- */

void test_random(int count, uint64_t from)
{
  int made = 0, crossed = 0, wrong_volume = 0, not_made = 0, wrong = 0;
  double worst = 0;
  for (int i = 0; i < count; i++) {
    ShapeRandom r(from + uint64_t(i));
    Make make;
    Twist t;
    std::string kind;
    if (r.chance(0.4)) {
      kind = "facade";
      const int storeys = 1 + r.below(4);
      const double height = r.in(2.6, 4);
      make = facade(turned(r.chance(0.5) ? kEll : plan(12, 9), r.in(0, 6)), equal_storeys(storeys, height),
                    r.chance(0.5) ? Ground::Door : Ground::Windows);
      t.at = {r.in(-2, 2), r.in(-2, 2), r.in(-1, height * storeys / 2)};
      t.z = {r.in(-0.4, 0.4), r.in(-0.4, 0.4), 1};
      t.extent = r.chance(0.5) ? 0 : r.in(0.4, 1) * height * storeys;
    }
    else {
      Swept s;
      while (kind.empty() || !s.closed) {
        s.section = random_section(r, s.closed, kind);
      }
      const double length = r.in(1, 8), heading = r.in(0, 6), c = std::cos(heading), n = std::sin(heading);
      s.path = {{"p", 0, 0, 0}, {"q", length * c, length * n, 0}};
      make = [=](DefMaker &d) { return add_sweep(d, s); };
      const double begin = r.in(-0.2, 0.5) * length;
      t.at = {begin * c, begin * n, 0};
      t.z = {c, n, 0};
      t.x = {0, 0, 1};
      t.extent = r.chance(0.5) ? 0 : r.in(0.3, 1) * length;
    }
    t.degrees = r.in(1, 180) * (r.chance(0.5) ? 1 : -1);
    /* the body before the twist has to be good */
    TwistBench b(make, {0, t.extent, t.bands, t.at, t.x, t.z}, true);
    if (!b.attempt()) {
      not_made++;
      continue;
    }
    b.change(t);
    bool good = true;
    if (b.attempt()) {
      made++;
      worst = std::max(worst, std::fabs(b.volume() - 1));
      good = is_closed(b.made());
    }
    else {
      const std::string message = b.r.error.describe().c_str();
      const bool volume = message.find("would change its volume") != std::string::npos;
      wrong_volume += volume;
      crossed += !volume;
      good = volume || message.find("body.finish") != std::string::npos;
    }
    if (!good) {
      fprintf(stderr, "  case %llu, %s by %g: %s\n", (unsigned long long)(from + uint64_t(i)), kind.c_str(), t.degrees,
              b.r.error.describe().c_str());
      wrong++;
    }
  }
  printf("  %d shapes: %d twisted, %d refused by the full check, %d by their "
         "volume, %d not made at all, %d wrong; worst "
         "volume %.1f %%\n",
         count, made, crossed, wrong_volume, not_made, wrong, 100 * worst);
  /* no sound section or building may be refused for its volume */
  UT_CHECK(wrong == 0 && wrong_volume == 0 && crossed <= count / 25 && made > count * 3 / 4 && worst < 0.2);
}

/* ---- Hashes and times ---- */

const char *const kHashes[] = {
    "1c43185454d18be8c5504e5827dcd90a", "d9470fa2923e09913ece0aee16f6b695", "fbda4f825965925b48e717e7cb721476",
    "490b3ff51b3e591cdd8340506dde1b38", "2cd014e8fae12f256501275836c6c985", "5a6ec77d090226c252bb8ca23150d4fb",
};

/* Of the shapes, the frames and the bodies. */
std::vector<std::string> all_hashes()
{
  std::vector<std::string> out;
  const Make house = facade(turned(kEll, 0.2), equal_storeys(3, 3.1), Ground::Door);
  for (const Twist &t : {Twist{-65}, Twist{40, 6, 5, {1, 2, 0.5}, {1, 0, 0}, {1, 2, 3}}}) {
    TwistBench b(house, t, true);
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
double time_of(TwistBench &b, const Twist &t, int runs)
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
const Make kHighTower = facade(kTower, equal_storeys(40, 3.2));

/* 40 storeys take about 60 ms in RelWithDebInfo. The limit is for something that grows with the square of the faces. */
void test_time()
{
  TwistBench b(kHighTower, {90, 0, 40});
  b.run_ok();
  UT_CHECK(b.made().faces().size() > 14000);
  UT_CHECK(time_of(b, {90, 0, 40}, 3) < 5000);
}
void print_times()
{
  for (const int bands : {40, 80, 1000}) {
    TwistBench b(kHighTower, {90, 0, bands});
    b.run_ok();
    printf("  tower of 40 storeys, %d bands: %d faces to %d, %.1f ms\n", bands, b.shape(0).faces().size(),
           b.made().faces().size(), time_of(b, {90, 0, bands}, 5));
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
  test_volumes();
  test_tower();
  test_unequal_storeys();
  test_automatic_bands();
  test_extent();
  test_angles();
  test_end();
  test_empty();
  test_refusals();
  test_volume_check();
  test_wide_plate();
  test_in_a_graph();
  test_random(60, 1);
  test_hashes();
  test_time();
  return ut_test_end();
}
