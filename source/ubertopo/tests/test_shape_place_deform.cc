/* The ops place.twist and place.bend (docs/plans/2026-12-29-graph-bending/stage-5-places.md): where parts go, how they
 * turn, what stays, and all messages. test_shape_place_walls.cc measures parts on the walls of random shapes. */

#include "support/shape_followers.h"

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;
using shape::kStep;
using shape::StepPoint;

namespace {

const Vec kUp = {0, 0, 1};

/* The turn between two frames about the direction @p about, in degrees. All else has to be the same. */
double turn_between(const Frame &from, const Frame &to, const Vec &about)
{
  const FrameMatrix a = matrix_of(from), b = matrix_of(to);
  double r[3][3];
  for (int i = 0; i < 3; i++) {
    for (int j = 0; j < 3; j++) {
      r[i][j] = b.m[i][0] * a.m[j][0] + b.m[i][1] * a.m[j][1] + b.m[i][2] * a.m[j][2];
    }
  }
  const Vec axis = {r[2][1] - r[1][2], r[0][2] - r[2][0], r[1][0] - r[0][1]};
  const double s = (axis[0] * about[0] + axis[1] * about[1] + axis[2] * about[2]) / 2;
  const double c = (r[0][0] + r[1][1] + r[2][2] - 1) / 2;
  for (int i = 0; i < 3; i++) {
    UT_CHECK(near(axis[size_t(i)], 2 * s * about[size_t(i)], 1e-9));
  }
  return std::atan2(s, c) / shape::kRadians;
}

/* ---- Where parts go ---- */

/* A part at a corner of a shape goes where the corner goes, to the last grid step. So the two can't drift apart. */
void test_corners()
{
  const Make make = building(turned(kEll, 0.4), equal_storeys(3, 3));
  const Deform cases[] = {{50, 9, 4, {0, 0, 0}, {1, 0, 0}, kUp},
                          {-20, 5, 0, {0, 0, 2}, {0, 1, 0}, kUp},
                          {40, 25, 4, {-15, 1, 0}, {0, 1, 0}, {1, 0, 0}},
                          {25, 30, 7, {-9, -8, -3}, {-1, 3, 0.2}, {1, 0.4, 0.3}}};
  for (const bool bends : {false, true}) {
    for (const Deform &t : cases) {
      const char *op = bends ? "shape.bend" : "shape.twist";
      Deform flat = t;
      flat.degrees = 0;
      flat.bands = bands_of(t).count;
      DeformBench before(op, make, flat), after(op, make, t);
      before.run_ok();
      after.run_ok();
      const std::map<PersistentId, StepPoint> old = places_by_id(before.shape(0)), cut = places_by_id(before.made()),
                                              now = places_by_id(after.made());
      std::vector<Station> stations;
      std::vector<PersistentId> ids;
      for (const auto &[id, p] : cut) {
        stations.push_back({int64_t(stations.size() + 1), {p.x * kStep, p.y * kStep, p.z * kStep}});
        ids.push_back(id);
      }
      FollowBench b(bends, stations, t);
      b.run_ok();
      const Placements parts = b.placements(1);
      UT_CHECK(parts.size() == int(now.size()) && cut.size() > old.size());
      for (int row = 0; row < parts.size(); row++) {
        const Frame f = parts.frame(row);
        const StepPoint &want = now.at(ids[size_t(row)]);
        /* the new corners were rounded once more here */
        const int64_t most = old.count(ids[size_t(row)]) ? 0 : 2;
        UT_CHECK(std::abs(shape::to_steps(f.at[0]) - want.x) <= most);
        UT_CHECK(std::abs(shape::to_steps(f.at[1]) - want.y) <= most);
        UT_CHECK(std::abs(shape::to_steps(f.at[2]) - want.z) <= most);
        UT_CHECK(has_one_form(f));
      }
      UT_CHECK(is_text(frame_text(b.end()), frame_text(after.end()).c_str()));
      for (int i = 0; i < 4; i++) {
        UT_CHECK(b.end().turn[i] == after.end().turn[i] && (i == 3 || b.end().at[i] == after.end().at[i]));
      }
    }
  }
}

/* Worked out by hand: 90 degrees over 10 m in two bands, so the radius is 6.366 m. */
void test_by_hand()
{
  const double r = 20 / 3.14159265358979323846, c45 = std::sqrt(0.5);
  const Deform t = {90, 10, 2};
  std::vector<Station> stations;
  for (const double z : {-3.0, 0.0, 2.5, 5.0, 7.5, 10.0, 12.0}) {
    stations.push_back({int64_t(stations.size() + 1), {1, 2, z}});
  }
  FollowBench b(true, stations, t), w(false, stations, t);
  b.run_ok();
  w.run_ok();
  const Vec mid = {r - (r - 1) * c45, 2, (r - 1) * c45}, end = {r, 2, r - 1};
  const Vec bent[] = {{1, 2, -3},
                      {1, 2, 0},
                      {(1 + mid[0]) / 2, 2, mid[2] / 2},
                      mid,
                      {(mid[0] + end[0]) / 2, 2, (mid[2] + end[2]) / 2},
                      end,
                      {r + 2, 2, r - 1}};
  /* the middle angle of the band between two cuts */
  const double bent_by[] = {0, 0, 22.5, 45, 67.5, 90, 90}, twisted_by[] = {0, 0, 22.5, 45, 67.5, 90, 90};
  for (int row = 0; row < 7; row++) {
    const Frame from = b.placements(0).frame(row), to = b.placements(1).frame(row);
    UT_CHECK(is_near(to.at, bent[row].data(), 1e-12));
    UT_CHECK(near(turn_between(from, to, {0, 1, 0}), bent_by[row], 1e-9));
    const Frame turned = w.placements(1).frame(row);
    UT_CHECK(near(turn_between(from, turned, kUp), twisted_by[row], 1e-9) && turned.at[2] == from.at[2]);
  }
  /* quarter turns are exact */
  UT_CHECK(frame_text(w.placements(1).frame(6)).ends_with(" x 0,1,0 z 0,0,1"));
  UT_CHECK(frame_text(b.placements(1).frame(6)).ends_with(" x 0,0,-1 z 1,0,0"));
}

/* Within a band a bend turns all parts alike, and a twist more and more. Both agree on the cuts. */
void test_turns()
{
  const Deform t = {-50, 20, 4, {3, -2, 1}, {2, 1, 0}, {-1, 2, 2}};
  const shape::Bands bands = bands_of(t);
  const FrameMatrix m = matrix_of(bands.axis);
  std::vector<Station> stations;
  std::vector<double> heights;
  for (double z = -1.25; z <= 23; z += 0.3125) { /* also on all cuts */
    for (const double off : {0.0, 0.0005, -0.0005}) {
      const double local[3] = {0.5, 4, z + off};
      Station s{int64_t(stations.size() + 1), {}, {1, 3, 0.2}, {0.3, -1, 5}, stations.size() % 3 == 1};
      m.point(local, s.at);
      stations.push_back(s);
      heights.push_back(z + off);
    }
  }
  const Vec about[] = {{m.m[0][2], m.m[1][2], m.m[2][2]}, {m.m[0][1], m.m[1][1], m.m[2][1]}};
  for (const bool bends : {false, true}) {
    FollowBench b(bends, stations, t);
    b.run_ok();
    int on_cuts = 0;
    for (int row = 0; row < b.placements(0).size(); row++) {
      const double z = heights[size_t(row)], width = 5, near_cut = std::round(z / width) * width;
      const bool on_cut = std::fabs(z - near_cut) < 0.00095 && near_cut >= 0 && near_cut <= 20;
      const double part = z <= 0   ? 0 :
                          z >= 20  ? 1 :
                          on_cut   ? near_cut / 20 :
                          bends    ? (std::floor(z / width) + 0.5) * width / 20 :
                                     z / 20;
      on_cuts += on_cut;
      const double got = turn_between(b.placements(0).frame(row), b.placements(1).frame(row), about[bends]);
      UT_CHECK(near(got, -50 * part, 1e-8));
      UT_CHECK(b.placements(1).is_mirrored(row) == b.placements(0).is_mirrored(row));
      UT_CHECK(has_one_form(b.placements(1).frame(row)));
    }
    UT_CHECK(on_cuts == 15);
  }
}

/* ---- What stays ---- */

void test_unchanged()
{
  const Deform still = {0, 9, 3, {5, 1, 0}, {1, 2, 0}, {0.3, -0.1, 1}}, turned = {40, 9, 3, {22, 1, 4}, {1, 0, 0}, kUp};
  for (const bool bends : {false, true}) {
    /* the angle 0, and rows before the beginning: the same bits */
    for (const Deform &t : {still, turned}) {
      FollowBench b(bends, kSkew, t);
      b.run_ok();
      UT_CHECK(b.placements(0).frames->hash() == b.placements(1).frames->hash());
      UT_CHECK(t.degrees != 0 || frame_text(b.end()) != frame_text(Frame()));
    }
    /* ids, keys, sizes and columns of a table with prototypes */
    FollowBench b(bends, [](DefMaker &d) {
      const std::string poles = add_instances(d, add_stations(d, kLine), add_part(d, 1, kPoleConnectors));
      return add_connectors(d, poles);
    }, turned);
    b.run_ok();
    const Collection &from = b.coll(0), &to = b.coll(1);
    UT_CHECK(from.size() == 8 && from.ids()->hash() == to.ids()->hash());
    UT_CHECK(from.draw_keys()->hash() == to.draw_keys()->hash() && names_text(from) == names_text(to));
    for (const Collection::Column &c : from.columns()) {
      UT_CHECK((view(c.name) == "frame") == (to.find(view(c.name)) != c.cells.get()));
    }
    /* an empty table still has an end */
    FollowBench none(bends, [](DefMaker &d) { return add_filter(d, add_stations(d, kLine), "part", "no such part"); },
                     turned);
    none.run_ok();
    UT_CHECK(none.coll(1).size() == 0 && names_text(none.coll(0)) == names_text(none.coll(1)));
    UT_CHECK(is_text(frame_text(none.end()), frame_text(b.end()).c_str()));
  }
}

/* An assembly is moved first and attached then. */
void test_attached()
{
  for (const bool bends : {false, true}) {
    const auto arms = [](DefMaker &d) { return add_mated_assembly(d, add_stations(d, kLine)).arms; };
    FollowBench b(bends, arms, {10, 5});
    UT_CHECK(b.fails(ErrorCode::OpFailed, bends ? "place.bend: row 0 (id " : "place.twist: row 0 (id "));
    UT_CHECK(b.fails(ErrorCode::OpFailed, "): it is attached by its connector \"base\"; attr.remove of attached_to, "
                                          "attached_connector, mate_connector and mate_offset detaches it"));
  }
}

/* ---- Messages ---- */

void check_message(bool bends, const std::vector<Station> &stations, const Deform &t, const std::string &want)
{
  FollowBench b(bends, stations, t);
  const std::string whole = (bends ? "place.bend: " : "place.twist: ") + want;
  UT_CHECK(b.fails(ErrorCode::OpFailed, whole.c_str()));
}

void test_messages()
{
  const double inf = std::numeric_limits<double>::infinity();
  const std::string extent = " m, but has to be above 0 and at most 1000000 m; give the one that the shape got, "
                             "or if that was 0, how far the shape reaches along the axis";
  for (const bool bends : {false, true}) {
    check_message(bends, kLine, {inf, 5}, "angle isn't a finite number");
    check_message(bends, kLine, {10, 0}, "extent is 0" + extent);
    check_message(bends, kLine, {10, -2}, "extent is -2" + extent);
    check_message(bends, kLine, {10, 2e6}, "extent is 2e+06" + extent);
    check_message(bends, kLine, {10, std::nan("")}, "extent is ");
    check_message(bends, kLine, {10, 5, -1}, "bands is -1, but has to be from 0 to 1000; 0 lets the op choose");
    check_message(bends, kLine, {10, 5, 1001}, "bands is 1001, but has to be from 0 to 1000; 0 lets the op choose");
    check_message(bends, kLine, {10, 5, 1, {0, -1.1e6, 0}, {1, 0, 0}, kUp},
                  "the axis begins more than 1000000 m from the origin");
    check_message(bends, kLine, {10001, 5}, "angle is 10001 degrees, which is too much for 1000 bands of 10 degrees");
    check_message(bends, kLine, {91, 5, 2}, "2 bands for 91 degrees are too few: 45 degrees in a band is the most, so "
                                            "use at least 3, or 0 to let the op choose");
    check_message(bends, kLine, {10, 0.004, 4}, "the bands would be 0.001 m wide, which is too narrow; use fewer bands "
                                                "or a greater extent");
    /* a row that goes beyond where a shape can be */
    FollowBench far(bends, std::vector<Station>{{1}, {2, {bends ? -8000.0 : 6000.0, bends ? 0.0 : 6000.0, 3000}}},
                    {45, 3000, 1});
    UT_CHECK(far.fails(ErrorCode::OpFailed, ": row 1 (id "));
    UT_CHECK(far.fails(ErrorCode::OpFailed, "): it would be more than 8192 m from the origin"));
    /* a second column of frames would stay where it is */
    FollowBench two(bends, [](DefMaker &d) { return copy_column(d, add_stations(d, kLine), "frame", "to_frame"); },
                    {10, 5});
    UT_CHECK(two.fails(ErrorCode::OpFailed, "items has a second column of frames, \"to_frame\""));
  }
}

/* A radius of 10 m. Parts on a cut may stand beyond the centre, like the faces that lie there. */
void test_reach()
{
  const double degrees = 1 / shape::kRadians;
  const Deform t = {degrees, 10, 2};
  FollowBench good(true, std::vector<Station>{{1, {9.99, 0, 1}}, {2, {30, 0, 5}}, {3, {30, 0, -1}}, {4, {30, 0, 11}},
                                              {5, {-30, 0, 4}}, {6, {30, 0, 10}}},
                   t);
  good.run_ok();
  for (const int way : {1, -1}) {
    Deform to = t;
    to.degrees *= way;
    FollowBench bad(true, std::vector<Station>{{1, {way * 11.0, 0, 1}}, {2, {way * 12.0, 0, 6}}, {3, {0, 0, 6}}}, to);
    UT_CHECK(bad.fails(ErrorCode::OpFailed, "place.bend: row 1 (id "));
    UT_CHECK(bad.fails(ErrorCode::OpFailed, "): the bend reaches its centre: the part stands 12 m towards it, and the "
                                            "radius is 10 m; use an extent of more than 12 m, a smaller angle, or an "
                                            "axis that lies nearer to the inner side"));
  }
  /* a twist has no centre */
  FollowBench twist(false, std::vector<Station>{{1, {500, 0, 1}}}, t);
  twist.run_ok();
}

} // namespace

int main()
{
  test_corners();
  test_by_hand();
  test_turns();
  test_unchanged();
  test_attached();
  test_messages();
  test_reach();
  return ut_test_end();
}
