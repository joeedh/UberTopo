/* shape/: the type `curve`, and the ops curve.polyline and curve.stations (docs/plans/
 * 2026-12-24-barriers-and-power-lines/ops.md, "Paths"). test_shape_path_random.cc has random paths and paths in many
 * directions.
 *
 *   test_shape_path            all tests
 *   test_shape_path --hashes   prints the hashes that every compiler has to give, after a change
 *   test_shape_path --times    measures; nothing is compared with a limit */

#include "support/proc_op_times.h"
#include "support/proc_sizes.h"
#include "support/shape_paths.h"
#include "support/shape_saved.h"

#include <cmath>
#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;
using shape::Path;

namespace {

/* Up by 2 m over 20 m, then left and level for 10 m. */
const PathPoints kBend = {{"a", 0, 0, 0}, {"b", 20, 0, 2}, {"c", 20, 10, 2}};
/* 12 by 8 m, with one corner higher than the others. */
const PathPoints kLoop = {{"a", 0, 0}, {"b", 12, 0}, {"c", 12, 8, 4}, {"d", 0, 8}};

/* ---- curve.polyline ---- */

void test_polyline()
{
  PathBench b;
  b.of({kBend});
  const Path &open = b.path(0);
  UT_CHECK(is_text(path_text(open), "a 0,0,0 b 20,0,2 c 20,10,2 open"));
  UT_CHECK(open.size() == 3 && open.runs() == 2 && open.end(1) == 2);
  UT_CHECK(is_text(cells_text(*open.points().find("run")), "int 1 1 0"));
  b.of({kLoop, 10, false, true});
  const Path &closed = b.path(0);
  UT_CHECK(is_text(path_text(closed), "a 0,0,0 b 12,0,0 c 12,8,4 d 0,8,0 closed"));
  UT_CHECK(closed.runs() == 4 && closed.end(3) == 0);
  /* no -0, and 1 cm also where rounding makes a little less of it */
  b.of({{{"a", -0.0, 5, -0.0}, {"b", -0.0, 5.01}}, 1});
  UT_CHECK(!std::signbit(b.path(0).x(0)) && !std::signbit(b.path(0).z(0)) && 5.01 - 5.0 < 0.01);
  /* a path may cross itself and come back to a place */
  b.of({{{"a", 0, 0}, {"b", 10, 0}, {"c", 5, 5}, {"d", 5, -5}, {"e", 0, 0}}});
}

void test_polyline_refusals()
{
  PathBench b;
  const auto refused = [&](const PathPoints &points, bool closed, const char *part) {
    return b.refuses({points, 10, false, closed}, part);
  };
  UT_CHECK(refused({}, false, "curve.polyline: a path needs at least two points"));
  UT_CHECK(refused({{"a", 0, 0}}, false, "a path needs at least two points"));
  UT_CHECK(refused({{"a", 0, 0}, {"b", 1, 0}}, true, "curve.polyline: a closed path needs at least three points"));
  UT_CHECK(refused({{"a", 0, 0}, {"", 1, 0}}, false, "curve.polyline: a point has an empty key"));
  UT_CHECK(refused({{"a", 0, 0}, {"b", 1, 0}, {"a", 2, 0}}, false, "\"a\""));
  UT_CHECK(refused({{"a", 0, 0}, {"b", 1, 0, 1e8}}, false,
                   "curve.polyline: the point \"b\" is more than 67108864 m from the origin"));
  UT_CHECK(refused({{"a", 0, -1e8}, {"b", 1, 0}}, false, "the point \"a\" is more than"));
  UT_CHECK(refused({{"a", 0, 0}, {"b", 1, 0}, {"c", 1, 0.009}}, false,
                   "curve.polyline: the run from \"b\" to \"c\" is 0.009 m long in plan, which is less than 1 cm"));
  /* one above the other */
  UT_CHECK(refused({{"a", 0, 0}, {"b", 0, 0, 5}}, false, "the run from \"a\" to \"b\" is 0 m long in plan"));
  /* the last run of a closed path */
  UT_CHECK(refused({{"a", 0, 0}, {"b", 1, 0}, {"c", 0, 0}}, true, "the run from \"c\" to \"a\" is 0 m long"));
}

/* Points whose fields are linked come before those of the list. */
void test_before()
{
  DefMaker d(path_table(), "d1");
  const std::string first = d.add("waypoint.add", {{"key", text_value("first")}, {"x", number(-5)}, {"z", number(1)}});
  const std::string curve = d.add("curve.polyline", {{"before", first}, {"points", waypoint_list(kBend)}});
  d.out("curve", curve);
  PathBench b({&d});
  b.run_ok();
  UT_CHECK(is_text(path_text(b.path(0)), "first -5,0,1 a 0,0,0 b 20,0,2 c 20,10,2 open"));
}

/* ---- curve.stations, by hand ---- */

/* The bisector at a corner from east to north. */
bool is_north_east(const Frame &f)
{
  const FrameMatrix m = matrix_of(f);
  return std::fabs(m.m[0][0] - std::sqrt(0.5)) < 1e-15 && std::fabs(m.m[1][0] - std::sqrt(0.5)) < 1e-15 &&
         m.m[2][0] == 0 && m.m[2][2] == 1;
}

void test_exact()
{
  PathBench b;
  /* on the slope the places are 8 m apart in plan, x stays level, and the height follows the run */
  UT_CHECK(is_text(stations_text(b.of({kBend, 8})), "0 @0 0,0,0 +x a\n"
                                                    "1 @8 8,0,0.8 +x\n"
                                                    "2 @16 16,0,1.6 +x\n"
                                                    "3 @24 20,4,2 +y"));
  UT_CHECK(is_text(names_text(b.coll(1)), "corner distance frame is_last next number"));
  UT_CHECK(is_text(refs_text(b.coll(1), "next", b.coll(1)), "ref 1 2 3 -"));
  UT_CHECK(is_text(cells_text(*b.coll(1).find("is_last")), "bool false false false true"));

  /* an anchor on the path: the numbers go below 0. One station stands on the corner */
  const char *want = "-1 @4 4,0,0.4 +x\n0 @12 12,0,1.2 +x\n1 @20 20,0,2 ~ b\n2 @28 20,8,2 +y";
  UT_CHECK(is_text(stations_text(b.of({kBend, 8, false, false, 12})), want));
  UT_CHECK(is_north_east(station_frame(b.coll(1), 2)));
  /* anchors beyond both ends */
  UT_CHECK(is_text(stations_text(b.of({kBend, 8, false, false, -20})),
                   "3 @4 4,0,0.4 +x\n4 @12 12,0,1.2 +x\n5 @20 20,0,2 ~ b\n6 @28 20,8,2 +y"));
  UT_CHECK(is_text(stations_text(b.of({kBend, 20, false, false, 1000})), "-50 @0 0,0,0 +x a\n-49 @20 20,0,2 ~ b"));
  /* one station, by an anchor in the middle or a spacing longer than the path */
  UT_CHECK(is_text(stations_text(b.of({kBend, 100, false, false, 25})), "0 @25 20,5,2 +y"));
  UT_CHECK(is_text(refs_text(b.coll(1), "next", b.coll(1)), "ref -"));
  UT_CHECK(is_text(stations_text(b.of({kBend, 1e300})), "0 @0 0,0,0 +x a"));

  /* the end belongs to the path */
  UT_CHECK(is_text(stations_text(b.of({kBend, 15})), "0 @0 0,0,0 +x a\n1 @15 15,0,1.5 +x\n2 @30 20,10,2 +y c"));
}

/* 0.5 mm may be missing or be there too much, but no more than a hundredth of the spacing. */
void test_tolerance()
{
  PathBench b;
  const auto count = [&](double length, double spacing, bool even, double anchor = 0) {
    return b.of({{{"a", 0, 0}, {"b", length, 0}}, spacing, even, false, anchor}).size();
  };
  UT_CHECK(count(9.9996, 5, false) == 3 && count(9.9994, 5, false) == 2);
  UT_CHECK(count(10.0004, 5, true) == 3 && count(10.0006, 5, true) == 4);
  UT_CHECK(count(0.9999, 0.02, false) == 51 && count(0.9997, 0.02, false) == 50);
  UT_CHECK(count(1.0001, 0.02, true) == 51 && count(1.0003, 0.02, true) == 52);
  UT_CHECK(count(10, 5, false, -0.0004) == 3 && count(10, 5, false, -0.0006) == 2);
  /* such a station stands on the end of the path */
  UT_CHECK(is_text(stations_text(b.of({{{"a", 0, 0}, {"b", 9.9996, 0}}, 5, false, false, -0.0004})),
                   "0 @0 0,0,0 +x a\n1 @4.9996 4.9996,0,0 +x\n2 @9.9996 9.9996,0,0 +x b"));
  /* and on a corner */
  const PathPoints bend = {{"a", 0, 0}, {"b", 5.0004, 0}, {"c", 5.0004, 10}};
  const PathPoints longer = {{"a", 0, 0}, {"b", 5.0006, 0}, {"c", 5.0006, 10}};
  UT_CHECK(is_text(cells_text(*b.of({bend, 5}).find("corner")), "string a b  c"));
  UT_CHECK(b.coll(1).find("distance")->number(1) == 5.0004 && station_frame(b.coll(1), 1).at[0] == 5.0004);
  UT_CHECK(is_text(cells_text(*b.of({longer, 5}).find("corner")), "string a   "));
  UT_CHECK(b.coll(1).find("distance")->number(1) == 5);
}

void test_even()
{
  PathBench b;
  UT_CHECK(is_text(stations_text(b.of({kBend, 6, true})), "0 @0 0,0,0 +x a\n"
                                                          "1 @5 5,0,0.5 +x\n"
                                                          "2 @10 10,0,1 +x\n"
                                                          "3 @15 15,0,1.5 +x\n"
                                                          "4 @20 20,0,2 ~ b\n"
                                                          "5 @25 20,5,2 +y\n"
                                                          "6 @30 20,10,2 +y c"));
  UT_CHECK(is_north_east(station_frame(b.coll(1), 4)));
  UT_CHECK(is_text(refs_text(b.coll(1), "next", b.coll(1)), "ref 1 2 3 4 5 6 -"));
  /* a gap may be as long as the spacing, and a run may be shorter */
  UT_CHECK(is_text(stations_text(b.of({kBend, 10, true})),
                   "0 @0 0,0,0 +x a\n1 @10 10,0,1 +x\n2 @20 20,0,2 ~ b\n3 @30 20,10,2 +y c"));
  UT_CHECK(is_text(stations_text(b.of({kBend, 1e300, true})), "0 @0 0,0,0 +x a\n1 @20 20,0,2 ~ b\n2 @30 20,10,2 +y c"));
}

void test_closed()
{
  PathBench b;
  /* 40 m around: the station at 40 m would be the one at 0 m again */
  UT_CHECK(is_text(stations_text(b.of({kLoop, 10, false, true})), "0 @0 0,0,0 ~ a\n"
                                                                  "1 @10 10,0,0 +x\n"
                                                                  "2 @20 12,8,4 ~ c\n"
                                                                  "3 @30 2,8,0.6666666666666665 -x"));
  UT_CHECK(is_text(refs_text(b.coll(1), "next", b.coll(1)), "ref 1 2 3 0"));
  UT_CHECK(is_text(cells_text(*b.coll(1).find("is_last")), "bool false false false true"));
  /* the first corner's bisector is that of the last run and the first one, from south to east */
  const FrameMatrix m = matrix_of(station_frame(b.coll(1), 0));
  UT_CHECK(std::fabs(m.m[0][0] - std::sqrt(0.5)) < 1e-15 && std::fabs(m.m[1][0] + std::sqrt(0.5)) < 1e-15);
  /* a spacing that doesn't divide the length leaves a shorter gap at the end */
  UT_CHECK(
      is_text(stations_text(b.of({kLoop, 15, false, true, 5})), "0 @5 5,0,0 +x\n1 @20 12,8,4 ~ c\n2 @35 0,5,0 -y"));
  /* a station at the end stands on the first point */
  UT_CHECK(is_text(stations_text(b.of({kLoop, 30, false, true, 10})), "0 @10 10,0,0 +x\n1 @40 0,0,0 ~ a"));
  UT_CHECK(is_text(refs_text(b.coll(1), "next", b.coll(1)), "ref 1 0"));
  /* one station has no neighbour */
  UT_CHECK(is_text(stations_text(b.of({kLoop, 40, false, true})), "0 @0 0,0,0 ~ a"));
  UT_CHECK(is_text(refs_text(b.coll(1), "next", b.coll(1)), "ref -"));

  UT_CHECK(is_text(stations_text(b.of({kLoop, 6, true, true})), "0 @0 0,0,0 ~ a\n"
                                                                "1 @6 6,0,0 +x\n"
                                                                "2 @12 12,0,0 ~ b\n"
                                                                "3 @16 12,4,2 +y\n"
                                                                "4 @20 12,8,4 ~ c\n"
                                                                "5 @26 6,8,2 -x\n"
                                                                "6 @32 0,8,0 ~ d\n"
                                                                "7 @36 0,4,0 -y"));
  UT_CHECK(is_text(refs_text(b.coll(1), "next", b.coll(1)), "ref 1 2 3 4 5 6 7 0"));
}

/* All frames along an axis are exact, also those where rounding turned the run a little. */
void test_axes()
{
  PathBench b;
  /* 0.1 + 0.2 isn't 0.3 */
  const PathPoints nearly = {{"a", 0, 0.1 + 0.2}, {"b", 7, 0.3}, {"c", 14, 0.1 + 0.2}};
  UT_CHECK(is_text(stations_text(b.of({nearly, 7})), "0 @0 0,0.30000000000000004,0 +x a\n"
                                                     "1 @7 7,0.3,0 +x b\n"
                                                     "2 @14 14,0.30000000000000004,0 +x c"));
  /* the bisector of two slanted runs of other lengths can lie along an axis too */
  for (int i = 1; i < 200; i++) {
    const double w = i * 0.37, h = i * 0.11, more = 1 + i * 0.013;
    const PathPoints roof = {{"a", 0, 0}, {"b", w, h}, {"c", w + more * w, h - more * h}};
    const PathPoints turned = {{"a", 0, 0}, {"b", -h, w}, {"c", -h + more * h, w + more * w}};
    UT_CHECK(heading_text(station_frame(b.of({roof, 1000, true}), 1)) == "+x");
    UT_CHECK(heading_text(station_frame(b.of({turned, 1000, true}), 1)) == "+y");
  }
  /* 0.0001 m over 10 km is a direction of its own */
  UT_CHECK(heading_text(station_frame(b.of({{{"a", 0, 0}, {"b", 10000, 0.0001}}, 1000}), 3)) == "~");
}

void test_stations_refusals()
{
  PathBench b;
  UT_CHECK(b.refuses({kBend, 0.009}, "curve.stations: spacing is 0.009, but has to be at least 0.01 m"));
  UT_CHECK(b.refuses({kBend, 0, true}, "curve.stations: spacing is 0, but has to be at least 0.01 m"));
  UT_CHECK(b.refuses({kBend, -5}, "spacing is -5"));
  UT_CHECK(b.of({kBend, 0.01}).size() == 3001);
  UT_CHECK(b.refuses({kBend, 10, true, false, 5}, "curve.stations: anchor is 5, but has to be 0 with the spread even"));
  UT_CHECK(b.refuses({kBend, 10, false, false, 1e8},
                     "curve.stations: anchor is 1e+08, but can't be more than 67108864 m "
                     "from the start"));
  UT_CHECK(b.refuses({kBend, 10, false, false, -1e300}, "but can't be more than 67108864 m"));
  UT_CHECK(
      b.refuses({kBend, 100, false, false, 50}, "curve.stations: no station lies on the path, which is 30 m long"));
  UT_CHECK(b.refuses({kBend, 100, false, false, -50}, "no station lies on the path"));
  const PathPoints far = {{"a", 0, 0}, {"b", 1e6, 0}};
  for (const bool even : {false, true}) {
    UT_CHECK(
        b.refuses({far, 0.5, even}, "curve.stations: there would be 2000001 stations, which is more than 1048576"));
  }
  UT_CHECK(b.of({far, 1}).size() == 1000001);
  UT_CHECK(b.refuses({{{"a", -6e7, 0}, {"b", 6e7, 0}}, 0.01}, "which is more than 1048576"));
  b.options.limits.max_ids = 1000;
  UT_CHECK(b.refuses({far, 100}, "curve.stations: "));
  b.options.limits.max_ids = RunLimits().max_ids;

  /* back along the same line: only a station on that corner needs a direction */
  const PathPoints back = {{"a", 0, 0}, {"b", 3.3, 1.1}, {"c", 0, 0}};
  const char *message =
      "curve.stations: the path turns by 180 degrees at the corner \"b\", so the station there has no "
      "direction";
  UT_CHECK(b.refuses({back, 10, true}, message));
  UT_CHECK(b.refuses({{{"a", 0, 0}, {"b", 10, 0}, {"c", 5, 0}}, 5}, message));
  UT_CHECK(is_text(stations_text(b.of({{{"a", 0, 0}, {"b", 10, 0}, {"c", 5, 0}}, 4})),
                   "0 @0 0,0,0 +x a\n1 @4 4,0,0 +x\n2 @8 8,0,0 +x\n3 @12 8,0,0 -x"));
  UT_CHECK(b.refuses({{{"a", 0, 0}, {"b", 10, 0}, {"c", 5, 0}}, 10, true, true}, "180 degrees at the corner \"a\""));
  /* a very sharp corner has a bisector */
  UT_CHECK(b.of({{{"a", 0, 0}, {"b", 10, 0}, {"c", 0, 0.001}}, 10, true}).size() == 3);
}

/* ---- Ids and draw keys ---- */

struct Row {
  PersistentId id;
  Hash128 draw_key;
  Frame frame;
};
std::vector<Row> rows_of(const Collection &items)
{
  std::vector<Row> out;
  for (int i = 0; i < items.size(); i++) {
    out.push_back({(*items.ids())[i], (*items.draw_keys())[i], station_frame(items, i)});
  }
  return out;
}
bool same_frame(const Frame &a, const Frame &b)
{
  return !std::memcmp(a.at, b.at, sizeof(a.at)) && !std::memcmp(a.turn, b.turn, sizeof(a.turn));
}

/* A longer run in the middle: the stations of the other runs stay as they are, but for the shared corners' bisectors.
 */
void test_other_runs()
{
  const PathPoints before = {{"a", 0, 0}, {"b", 31, 7, 1}, {"c", 40, 30, 2}, {"d", 80, 35}, {"e", 85, 60}};
  PathPoints after = before;
  after[2] = {"c", 47, 61, 5};
  PathBench b;
  for (const bool closed : {false, true}) {
    const std::vector<Row> old = rows_of(b.of({before, 4, true, closed}));
    const std::vector<Row> now = rows_of(b.of({after, 4, true, closed}));
    /* the runs from b and from c have changed. The first is a, of 31.8 m: 8 gaps */
    UT_CHECK(b.coll(1).find("corner")->text(8) == "b" && now.size() != old.size());
    std::map<PersistentId, Row> by_id;
    for (const Row &r : now) {
      by_id[r.id] = r;
    }
    int same_ids = 0, same_frames = 0;
    for (size_t i = 0; i < old.size(); i++) {
      const auto at = by_id.find(old[i].id);
      if (at != by_id.end()) {
        UT_CHECK(at->second.draw_key == old[i].draw_key);
        same_ids++;
        same_frames += same_frame(at->second.frame, old[i].frame);
      }
    }
    const int tail = closed ? 7 + 26 : 7; /* 25.5 m from d to e, and 103.9 m back to a */
    for (int i = 0; i < 8; i++) {
      UT_CHECK(old[i].id == now[i].id && same_frame(old[i].frame, now[i].frame));
    }
    for (int i = 1; i <= tail; i++) {
      const Row &x = old[old.size() - i], &y = now[now.size() - i];
      UT_CHECK(x.id == y.id && x.draw_key == y.draw_key && same_frame(x.frame, y.frame));
    }
    /* b and d keep their ids and places, and only their bisectors change */
    UT_CHECK(old[8].id == now[8].id && !same_frame(old[8].frame, now[8].frame));
    UT_CHECK(std::equal(old[8].frame.at, old[8].frame.at + 3, now[8].frame.at));
    /* the changed runs keep the ids of the stations that they still have */
    UT_CHECK(same_ids == int(old.size()) && same_frames == 8 + tail);
  }

  /* exact: an id follows from the number, so a change behind a station leaves it alone */
  const std::vector<Row> old = rows_of(b.of({before, 4}));
  const std::vector<Row> now = rows_of(b.of({after, 4}));
  for (size_t i = 0; i < old.size(); i++) {
    UT_CHECK(old[i].id == now[i].id && old[i].draw_key == now[i].draw_key);
    UT_CHECK(i >= 8 || same_frame(old[i].frame, now[i].frame));
  }
  /* another anchor in the same grid gives other numbers to the same places */
  const std::vector<Row> moved = rows_of(b.of({before, 4, false, false, 8}));
  UT_CHECK(moved.size() == old.size() && moved[2].id == old[0].id && same_frame(moved[2].frame, old[2].frame));
}

/* A point's id follows from its key, whatever its place in the list. */
void test_point_ids()
{
  PathBench b;
  b.of({kBend});
  const PersistentId id = b.path(0).id(1);
  const Hash128 draw_key = b.path(0).draw_key(1);
  b.of({{{"b", 1, 1}, {"new", 5, 5}, {"a", 9, 9}}});
  UT_CHECK(b.path(0).id(0) == id && b.path(0).draw_key(0) == draw_key && draw_key == shape::waypoint_draw_key("b"));
}

/* ---- In groups and behind a switch ---- */

/* The same definition at two depths: other ids, but the same draw keys and everything else. */
void test_depths()
{
  DefMaker d(path_table(), "d1");
  const std::string curve = add_path(d, kLoop, true);
  d.out("curve", curve);
  d.out("coll", add_path_stations(d, curve, {{}, 3}));
  d.out("coll", add_path_stations(d, curve, {{}, 3, true}));
  PathBench b;
  use_two_depths(b, d, {"curve", "coll", "coll"});
  b.run_ok();
  UT_CHECK(same_but_ids(b.path(0).points(), b.path(3).points()));
  UT_CHECK(same_but_ids(b.coll(1), b.coll(4)) && same_but_ids(b.coll(2), b.coll(5)));
  for (int output : {1, 2, 4, 5}) {
    std::set<PersistentId> ids;
    for (const PersistentId &id : b.coll(output).ids()->all()) {
      ids.insert(id);
    }
    UT_CHECK(int(ids.size()) == b.coll(output).size());
    UT_CHECK(b.coll(output).find("next")->refs()->all().index_of(ident::kNoId) < 0);
  }
}

/* A group that makes a path, one that takes it, and switch.curve between two. */
void test_groups()
{
  DefMaker make(path_table(), "d1"), take(path_table(), "d2"), root(path_table(), "d3");
  make.out("curve", add_path(make, kBend));
  const std::string given = take.in("curve");
  take.out("curve", given);
  take.out("coll", add_path_stations(take, given, {{}, 15}));
  const std::string own = add_path(root, kLoop, true), other = root.group("d1", 1)[0];
  const std::string chosen = root.add("switch.curve", {{"choice", flag_value(false)}, {"no", other}, {"yes", own}});
  const std::vector<std::string> taken = root.group("d2", 2, {chosen});
  root.out("curve", taken[0]);
  root.out("coll", taken[1]);
  root.out("curve", other);
  PathBench b({&make, &take, &root});
  b.run_ok();
  UT_CHECK(is_text(path_text(b.path(0)), "a 0,0,0 b 20,0,2 c 20,10,2 open"));
  UT_CHECK(b.r.outputs[0].hash() == b.r.outputs[2].hash());
  UT_CHECK(is_text(cells_text(*b.coll(1).find("corner")), "string a  c"));
  b.set("d3", 3, flag_value(true), ValueSlot::Kind::Input, 0);
  b.run_ok();
  UT_CHECK(is_text(path_text(b.path(0)), "a 0,0,0 b 12,0,0 c 12,8,4 d 0,8,0 closed"));
  UT_CHECK(is_text(cells_text(*b.coll(1).find("distance")), "float 0 15 30"));
}

/* ---- What later graphs do with stations ---- */

/* A pole on each station and a wire from each to the next: both ends have to be there. */
void test_spans()
{
  const auto spans = [](const Asked &a) {
    DefMaker d(path_table(), "d1");
    const std::string stations = add_path_stations(d, add_path(d, a.points, a.closed), a);
    const std::string content = add_finish(d, add_building(d, {kRectangle, equal_storeys(1, 3)}));
    const std::string pole =
        d.add("proto.make.body",
              {{"content", content}, {"connectors", connector_list({{"wire", "wire", {0, 1, 8}}}, path_table())}});
    d.out("coll", add_wires(d, add_instances(d, stations, pole)));
    PathBench b({&d});
    b.run_ok();
    string out;
    const Collection &wires = b.coll(0);
    for (int row = 0; row < wires.size(); row++) {
      append(out, row > 0 ? " | " : "");
      for (const char *name : {"frame", "to_frame"}) {
        const Frame f = frame_in(*wires.find(name), row);
        append(out, name[0] == 't' ? " to " : "");
        for (int c = 0; c < 3; c++) {
          append(out, c > 0 ? "," : "");
          append_float(out, f.at[c]);
        }
      }
    }
    return std::string(out.c_str());
  };
  /* 1 m left of the path and 8 m above it */
  UT_CHECK(is_text(spans({{{"a", 0, 0}, {"b", 20, 0, 2}}, 10}), "0,1,8 to 10,1,9 | 10,1,9 to 20,1,10"));
  /* around a square of 10 m, with the stations in the middle of its sides */
  const PathPoints square = {{"a", 0, 0}, {"b", 10, 0}, {"c", 10, 10}, {"d", 0, 10}};
  UT_CHECK(is_text(spans({square, 10, false, true, 5}),
                   "5,1,8 to 9,5,8 | 9,5,8 to 5,9,8 | 5,9,8 to 1,5,8 | 1,5,8 to 5,1,8"));
}

/* ---- The saved form ---- */

/* The table of a path with other values than curve.polyline writes. */
struct Point {
  const char *key;
  double x, y, z;
  int64_t run;
};
Collection points_table(const std::vector<Point> &points, const char *prefix = "waypoint")
{
  const int n = int(points.size());
  Rows rows;
  CellsBuilder key(CellType::String, n), run(CellType::Int, n);
  CellsBuilder at[3] = {{CellType::Float, n}, {CellType::Float, n}, {CellType::Float, n}};
  for (const Point &p : points) {
    rows.add(ident::derive(ident::tag::TestOnly, p.key, rows.size()),
             ident::derive(ident::tag::ProcDraw, prefix, p.key));
    key.add_text(p.key);
    run.add_int(p.run);
    at[0].add_float(p.x);
    at[1].add_float(p.y);
    at[2].add_float(p.z);
  }
  string why;
  Collection out(std::move(rows));
  out.set("key", key.finish(why));
  out.set("run", run.finish(why));
  out.set("x", at[0].finish(why));
  out.set("y", at[1].finish(why));
  out.set("z", at[2].finish(why));
  return out;
}

void test_saved()
{
  /* through a feedback, as the state of a graph */
  DefMaker d(path_table(), "d1");
  const std::string first = add_path(d, kBend), second = add_path(d, kLoop, true);
  const std::string read = d.add("feedback.read.curve", {{"initial", first}});
  d.add("feedback.write.curve", {{"pair", other_output(read, "pair")}, {"value", second}});
  d.out("curve", read);
  d.out("curve", second);
  PathBench b({&d});
  b.run_ok();
  UT_CHECK(b.path(0).size() == 3);
  const string saved = write_state(*b.table, b.state);
  State state;
  Error error;
  UT_CHECK(b.state.entries.size() == 1 && read_state(view(saved), *b.table, b.limits, state, error));
  UT_CHECK(hash_state(state) == hash_state(b.state) && write_state(*b.table, state) == saved);
  const Hash128 kept = b.r.outputs[1].hash();
  b.state = state;
  b.cache.clear();
  b.run_ok();
  UT_CHECK(b.r.outputs[0].hash() == kept && b.r.dropped.size() == 0);

  const SavedForm form(shape::kCurveType, path_table());
  UT_CHECK(form.fns.complete());
  for (const bool closed : {false, true}) {
    b = PathBench();
    b.of({turned_path(kLoop, 0.8, 0.6, 100, 200), 5, false, closed});
    UT_CHECK(form.check(b.path(0), 1) > 0);
    form.check_rename(b.path(0));
  }
  /* open and closed paths with the same points differ */
  const auto hash = [&](bool closed) {
    b.of({kLoop, 5, false, closed});
    return b.r.outputs[0].hash();
  };
  UT_CHECK(!(hash(false) == hash(true)));

  const auto refuses = [&](const Collection &table, const char *part) {
    string text, why;
    coll_fns().write(table, text);
    const bool good = !form.read(view(text), why) && std::string(why.c_str()).find(part) != std::string::npos;
    if (!good) {
      fprintf(stderr, "  got: %s\n  wanted: %s\n", why.c_str(), part);
    }
    return good;
  };
  const Point a = {"a", 0, 0, 0, 1}, c = {"c", 5, 5, 0, 1}, end = {"b", 5, 0, 1, 0};
  string text, why;
  coll_fns().write(points_table({a, end}), text);
  UT_CHECK(form.read(view(text), why));
  UT_CHECK(refuses(points_table({{"a", 0, 0, 0, 3}, end}),
                   "the run from \"a\" is of the kind 3, which this version doesn't know"));
  /* a bend without the columns for one; test_shape_bends.cc has those with them */
  UT_CHECK(refuses(points_table({{"a", 0, 0, 0, 2}, end}), "don't go with its kind, which is 2"));
  UT_CHECK(refuses(points_table({a, {"b", 5, 0, 0, -1}}), "is of the kind -1"));
  UT_CHECK(refuses(points_table({a, end, c}), "a path has no run after the point \"b\", which isn't its last one"));
  UT_CHECK(refuses(points_table({}), "a path needs at least two points"));
  UT_CHECK(refuses(points_table({a, c}), "a closed path needs at least three points"));
  UT_CHECK(refuses(points_table({a, a, end}), "two points have the key \"a\""));
  UT_CHECK(refuses(points_table({{"", 0, 0, 0, 1}, end}), "empty key"));
  UT_CHECK(refuses(points_table({{"a", -0.0, 0, 0, 1}, end}), "one form"));
  UT_CHECK(refuses(points_table({{"a", 0, 0, 1e60, 1}, end}), "from the origin"));
  UT_CHECK(refuses(points_table({{"a", 5, 0, 0, 1}, end}), "is 0 m long in plan"));
  UT_CHECK(refuses(points_table({a, end}, "corner"), "the draw key of a point doesn't follow from its key"));
  Collection more = points_table({a, end});
  more.set("w", CellsPtr(more.find("x")));
  UT_CHECK(refuses(more, "a path has other columns than key, run, x, y and z"));
  more = points_table({a, end});
  more.set("run", CellsPtr(more.find("x")));
  UT_CHECK(refuses(more, "a path has other columns"));
}

/* ---- Sizes, the table and times ---- */

PathPoints many_points(int count)
{
  PathPoints out;
  for (int i = 0; i < count; i++) {
    out.push_back({"point " + std::to_string(i), i * 7.0, (i % 5) * 3.0, i * 0.25});
  }
  return out;
}

void test_size()
{
  PathBench b;
  b.of({many_points(3000), 1000});
  UT_CHECK(good_size("a path of 3000 points", measure(b)));
  b.of({kBend, 0.01});
  UT_CHECK(good_size("3001 stations", measure(b)));
}

void test_table()
{
  OpTable bare;
  string why;
  UT_CHECK(!shape::add_path_ops(bare, why) &&
           view(why) == "the ops on paths need the types coll and frame in the table first");
  for (const char *name : {"curve.polyline", "curve.stations", "waypoint.add", "switch.curve"}) {
    UT_CHECK(path_table().op(path_table().find_op(name))->tier == OpTier::Exact);
    UT_CHECK(build_table().find_op(name) < 0);
  }
}

void print_times()
{
  OpTimer timer("curve.stations", path_table());
  for (const bool even : {false, true}) {
    for (const int stations : {1000, 100000}) {
      for (const int points : {2, 1000}) {
        DefMaker d(timer.table(), "d1");
        PathPoints path;
        for (int i = 0; i < points; i++) {
          path.push_back(
              {"point " + std::to_string(i), i * 0.8 * stations / (points - 1), i * 0.6 * stations / (points - 1)});
        }
        const std::string made =
            d.add("timed", {{"curve", add_path(d, path)}, {"spacing", number(1)}, {"spread", spread_value(even)}});
        d.out("coll", made);
        const std::string what = std::to_string(stations) + (even ? " even, " : " exact, ") + std::to_string(points);
        timer.print(d, made, what.c_str());
      }
    }
  }
}

/* ---- Every compiler ---- */

const char *const kHashes[] = {
    "476cbee50b70b167cb07ba2efc35db23",
};

/* Paths at angles that need no sine: turned by a Pythagorean triple. */
std::vector<std::string> all_hashes()
{
  Hasher128 h(ident::tag::TestOnly);
  PathBench b;
  Random rng(78);
  for (int round = 0; round < 500; round++) {
    const double m = 2 + rng.below(50), n = 1 + rng.below(int(m) - 1), size = m * m + n * n;
    Asked a;
    a.points = turned_path(round % 3 ? kLoop : kBend, (m * m - n * n) / size, 2 * m * n / size, m * 0.1, -n);
    a.spacing = 0.5 + rng.below(1000) * 0.0137;
    a.even = round % 2 == 1;
    a.closed = rng.below(2) == 1;
    a.anchor = a.even ? 0 : rng.below(1000) * 0.31 - 200;
    b.give(a);
    /* a spacing longer than the path may leave no station */
    if (b.attempt()) {
      for (const Datum &v : b.r.outputs) {
        h.h128(v.hash());
      }
    }
  }
  string text;
  append_hash(text, h.finish());
  return {text.c_str()};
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
  test_polyline();
  test_polyline_refusals();
  test_before();
  test_exact();
  test_tolerance();
  test_even();
  test_closed();
  test_axes();
  test_stations_refusals();
  test_other_runs();
  test_point_ids();
  test_depths();
  test_groups();
  test_spans();
  test_saved();
  test_size();
  test_table();
  test_hashes();
  return ut_test_end();
}
