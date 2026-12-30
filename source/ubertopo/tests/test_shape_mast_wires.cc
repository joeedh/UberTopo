/* Wires between masts that are copies of finished assemblies (docs/plans/2026-12-29-wires-between-copies.md): the two ends
 * of each wire against a search over all insulators, on lines of one or two kinds of masts with poses. The other checks
 * are on groups, copies of copies, the mistakes that the ops notice, and the texts data/proc/mast_line.* and
 * mast_line_merged.*, whose wires are the same, and mast_line_one.*, which has all of it in one assembly. Lines with three kinds of masts use `merge`, too.
 *
 *   test_shape_mast_wires              the tests
 *   test_shape_mast_wires --write DIR  writes the texts of all graphs and their hashes to DIR
 *   test_shape_mast_wires --times      times with 300 to 20,000 masts */

#include "support/proc_copy_row_keys.h"
#include "support/proc_mast_line.h"
#include "support/proc_op_times.h"
#include "support/shape_joins.h"
#include "support/shape_wires.h"

#include <array>
#include <random>
#include <set>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

const OpTable &ops()
{
  return product_table();
}
struct LineBench : PoseBench {
  explicit LineBench(const std::vector<const DefMaker *> &defs)
  {
    table = &ops();
    options.copy_row_keys = true;
    use_defs(*this, defs);
  }
};
const PathPoints kPath = {{"a", 0, 0}, {"b", 60, 3, 1}, {"c", 110, 40, 4}, {"d", 70, 90, -2}, {"e", 10, 60}};

/* ---- Checking the wires ---- */

using Point = std::array<double, 3>;
double distance(const Point &a, const Point &b)
{
  return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]);
}
/** Where a wire starts and ends, in the world. */
std::array<Point, 2> ends_of(const Placements &wires, int row)
{
  const shape::BodyParts parts =
      BodyFacts::parts_in(static_cast<const Body &>(*wires.prototype(row).content().object()));
  std::array<Point, 2> out{};
  UT_CHECK(parts.wires.size() == 1);
  for (int end = 0; end < 2; end++) {
    const auto p = geom::to_double3<geom::Lattice>(parts.vertices[end ? parts.wires[0].to : parts.wires[0].from].at);
    const double at[3] = {p[0] * shape::kStep, p[1] * shape::kStep, p[2] * shape::kStep};
    wires.matrix(row).point(at, out[size_t(end)].data());
  }
  return out;
}

/** An end that a wire can have: the place of its mast in the line, its slot, and where it is. */
struct End {
  int mast;
  std::string slot;
  Point at;
};
/** Reads a table of connectors on copies. @p slot can be null. */
void add_ends(const Collection &items, const Collection &places, const char *slot, std::vector<End> &out)
{
  const Placements frames = placements_of(items, PlacementRows::FramesOnly);
  for (int row = 0; row < items.size(); row++) {
    const Frame f = frames.frame(row);
    const int mast = places.ids()->all().index_of((*items.find("copy_of")->refs())[row]);
    UT_CHECK(mast >= 0);
    out.push_back({mast, slot ? std::string(items.find(slot)->text(row)) : "", {f.at[0], f.at[1], f.at[2]}});
  }
}
/** Whether @p wires go from each of @p from to the end of @p to with the same slot, @p step masts further, once each. */
bool fits(const std::vector<const Collection *> &wires, const std::vector<End> &from, const std::vector<End> &to,
          int masts, bool closed, int step = 1)
{
  constexpr double kMost = 2e-4;
  std::vector<std::array<Point, 2>> want;
  for (const End &a : from) {
    for (const End &b : to) {
      const int next = closed ? (a.mast + step) % masts : a.mast + step;
      if (b.mast == next && a.slot == b.slot) {
        want.push_back({a.at, b.at});
      }
    }
  }
  std::vector<int> times(want.size());
  int wrong = 0;
  for (const Collection *table : wires) {
    const Placements rows = placements_of(*table);
    for (int row = 0; row < table->size(); row++) {
      const std::array<Point, 2> wire = ends_of(rows, row);
      int found = 0;
      for (size_t i = 0; i < want.size(); i++) {
        if (distance(wire[0], want[i][0]) < kMost && distance(wire[1], want[i][1]) < kMost) {
          times[i]++;
          found++;
        }
      }
      wrong += found != 1;
    }
  }
  const int once = int(std::count(times.begin(), times.end(), 1));
  if (wrong > 0 || once != int(want.size())) {
    fprintf(stderr, "  %d wires are wrong, and %d of %d are there once\n", wrong, once, int(want.size()));
  }
  return wrong == 0 && once == int(want.size());
}

/* ---- Random lines ---- */

struct Line {
  int seed = 0, kinds = 1;
  bool closed = false, poses = true;
  double spacing = 25, turned = 0;
  /** The shares of the places that are mirrored, of those without a mast, and of the insulators that are missing. */
  double mirrored = 0, skipped = 0, broken = 0;
  LineMast masts[2];
};
/** Flags that are true for about @p share of the rows. */
std::string add_flags(DefMaker &d, const std::string &items, int seed, const char *name, double share)
{
  const std::string values = d.add("random.value", {{"items", items}, {"seed", whole(seed)}, {"name", name}});
  return d.add("column.compare", {{"a", values}, {"op", "less"}, {"number", number(share)}});
}
std::string add_those_without(DefMaker &d, const std::string &items, const std::string &flags)
{
  return rest_of(d.add("filter", {{"items", items}, {"flags", flags}}));
}
/** The outputs are the places, the ends of each kind, the wires of each pair of kinds, and the rest of each kind. */
void add_line(DefMaker &d, const Line &line)
{
  std::string places = add_line_places(d, kPath, line.spacing, line.closed);
  const std::string pans = d.add("random.value", {{"items", places},
                                                  {"seed", whole(line.seed)},
                                                  {"name", "pan"},
                                                  {"from", number(-170 + line.turned)},
                                                  {"to", number(170)}});
  places = set_column(d, places, "pan", pans);
  places = set_column(d, places, "mirrored", add_flags(d, places, line.seed, "mirrored", line.mirrored));
  d.out("coll", places);
  const std::string kept = add_those_without(d, places, add_flags(d, places, line.seed, "skipped", line.skipped));
  const std::string first = d.add("filter", {{"items", kept}, {"flags", add_flags(d, kept, line.seed, "kind", 0.6)}});
  std::vector<std::string> ends;
  for (int kind = 0; kind < line.kinds; kind++) {
    const std::string own = line.kinds == 1 ? kept : kind == 0 ? first : rest_of(first);
    const std::string copies = add_copies(d, add_line_mast(d, line.masts[kind]), own,
                                          line.poses ? std::vector<PoseEntry>{{"pan"}} : std::vector<PoseEntry>{}, ops());
    const std::string all = add_line_ends(d, copies, own);
    ends.push_back(add_those_without(d, all, add_flags(d, all, line.seed, "broken", line.broken)));
    d.out("coll", ends.back());
  }
  std::vector<std::string> rests;
  JoinOptions once;
  once.one_to_one = true;
  for (const std::string &from : ends) {
    std::string left = from;
    for (const std::string &to : ends) {
      const std::string pairs = add_equal_join(d, left, to, kNextMast, ops(), once);
      d.out("coll", add_line_wires(d, pairs));
      left = rest_of(pairs);
    }
    rests.push_back(left);
  }
  for (const std::string &rest : rests) {
    d.out("coll", rest);
  }
}
bool same_outputs(const Bench &a, const Bench &b)
{
  bool same = a.r.outputs.size() == b.r.outputs.size();
  for (size_t i = 0; same && i < a.r.outputs.size(); i++) {
    same = same_datum(a.r.outputs[i], b.r.outputs[i]);
  }
  return same;
}

void test_random_lines()
{
  std::mt19937 random(7);
  const auto below = [&](int n) { return int(random() % uint32_t(n)); };
  int wires = 0, free = 0;
  for (int i = 0; i < 24; i++) {
    Line line;
    line.seed = i;
    line.kinds = 1 + i % 2;
    line.closed = below(2) == 1;
    line.poses = below(4) > 0;
    line.spacing = 15 + below(50);
    line.mirrored = below(2) * 0.4;
    line.skipped = below(3) == 0 ? 0.3 : 0;
    line.broken = below(3) == 0 ? 0.3 : 0;
    for (LineMast &m : line.masts) {
      m.height = 7 + below(6);
      m.arms = 1 + below(2);
      m.middle = below(2) == 1;
      m.attached = below(2) == 1;
    }
    DefMaker d(ops(), "d1");
    add_line(d, line);
    LineBench b({&d});
    b.run_ok();
    std::vector<End> ends;
    std::vector<const Collection *> tables;
    std::set<PersistentId> ids;
    int rows = 0, rest = 0;
    for (int kind = 0; kind < line.kinds; kind++) {
      add_ends(b.coll(1 + kind), b.coll(0), "slot", ends);
      rest += b.coll(1 + line.kinds + line.kinds * line.kinds + kind).size();
    }
    for (int pair = 0; pair < line.kinds * line.kinds; pair++) {
      tables.push_back(&b.coll(1 + line.kinds + pair));
      rows += tables.back()->size();
      for (const PersistentId &id : tables.back()->ids()->all()) {
        ids.insert(id);
      }
    }
    UT_CHECK(fits(tables, ends, ends, b.coll(0).size(), line.closed));
    UT_CHECK(int(ids.size()) == rows && rows + rest == int(ends.size()));
    wires += rows;
    free += rest;
    /* nothing runs again, and after other poses the cache gives what a new run gives */
    b.run_ok();
    UT_CHECK(b.r.stats.op_runs == 0);
    line.turned = 20;
    DefMaker other(ops(), "d1");
    add_line(other, line);
    use_defs(b, {&other});
    LineBench fresh({&other});
    b.run_ok();
    fresh.run_ok();
    UT_CHECK(same_outputs(b, fresh));
  }
  printf("  %d wires, and %d insulators without one\n", wires, free);
  UT_CHECK(wires > 100 && free > 0);
}

/* Three kinds of masts in one line. After `merge`, one join and one wire.span make the wires between all of them. */
void test_three_kinds()
{
  const LineMast masts[3] = {{8, 1}, {10, 2}, {9, 1, true, true}};
  int wires = 0;
  for (int seed = 0; seed < 8; seed++) {
    const bool closed = seed % 2 == 1;
    DefMaker d(ops(), "d1");
    const std::string places = add_line_places(d, kPath, 12 + seed, closed);
    const auto split = [&](const std::string &items, const char *name, double share) {
      return d.add("filter", {{"items", items}, {"flags", add_flags(d, items, seed, name, share)}});
    };
    const std::string one = split(places, "one", 0.34), two = split(rest_of(one), "two", 0.5);
    const std::string kinds[3] = {one, two, rest_of(two)};
    std::string ends;
    d.out("coll", places);
    for (int kind = 0; kind < 3; kind++) {
      /* the pan goes from -180 to 180 degrees, and a line here has up to 26 masts */
      const std::string copies =
          add_copies(d, add_line_mast(d, masts[kind]), kinds[kind], {{"pan", "number", 5}}, ops());
      const std::string own = add_line_ends(d, copies, kinds[kind]);
      ends = kind == 0 ? own : add_merged(d, ends, own);
      d.out("coll", kinds[kind]);
    }
    JoinOptions once;
    once.one_to_one = true;
    const std::string pairs = add_equal_join(d, ends, ends, kNextMast, ops(), once);
    d.out("coll", ends);
    d.out("coll", add_line_wires(d, pairs));
    d.out("coll", rest_of(pairs));
    LineBench b({&d});
    b.run_ok();
    UT_CHECK(b.coll(1).size() > 0 && b.coll(2).size() > 0 && b.coll(3).size() > 0);
    std::vector<End> all;
    add_ends(b.coll(4), b.coll(0), "slot", all);
    UT_CHECK(fits({&b.coll(5)}, all, all, b.coll(0).size(), closed));
    UT_CHECK(b.coll(5).size() + b.coll(6).size() == b.coll(4).size());
    wires += b.coll(5).size();
  }
  UT_CHECK(wires > 100);
}

/* ---- Other wires ---- */

/** Copies of one mast at @p places with a pose each. */
std::string add_line_copies(DefMaker &d, const std::string &places, const LineMast &mast = {})
{
  return add_copies(d, add_line_mast(d, mast), places, {{"pan", "number", 9}}, ops());
}

/* From the connector `out` to the connector `in` of the next mast, and stays from the arm to the pole of a mast. */
void test_other_ends()
{
  for (const bool closed : {false, true}) {
    DefMaker d(ops(), "d1");
    const std::string places = add_line_places(d, kPath, 30, closed), copies = add_line_copies(d, places);
    const std::string from = add_line_ends(d, copies, places, "out");
    const std::string to = add_connectors(d, add_table_of(d, copies, "insulators"), "in");
    const std::string arms = add_connectors(d, add_table_of(d, copies, "arms"), "eye");
    const std::string poles = add_connectors(d, add_table_of(d, copies, "poles"), "eye");
    for (const std::string &out : {places, from, to, add_line_wires(d, add_equal_join(d, from, to, kNextMast, ops())), arms,
                                   poles, add_line_wires(d, add_equal_join(d, arms, poles, {{"copy_of", ""}}, ops()), 0.01)})
    {
      d.out("coll", out);
    }
    LineBench b({&d});
    b.run_ok();
    std::vector<End> outs, ins, on_arms, on_poles;
    add_ends(b.coll(1), b.coll(0), "slot", outs);
    add_ends(b.coll(2), b.coll(0), "slot", ins);
    add_ends(b.coll(4), b.coll(0), nullptr, on_arms);
    add_ends(b.coll(5), b.coll(0), nullptr, on_poles);
    const int masts = b.coll(0).size();
    UT_CHECK(fits({&b.coll(3)}, outs, ins, masts, closed) && b.coll(3).size() == 2 * (closed ? masts : masts - 1));
    UT_CHECK(fits({&b.coll(6)}, on_arms, on_poles, masts, false, 0) && b.coll(6).size() == masts);
  }
}

/* A line with its wires, copied to two places: all wires end at the insulators of their own line. */
void test_copied_line()
{
  DefMaker d(ops(), "d1");
  const std::string places = add_line_places(d, kPath, 30), copies = add_line_copies(d, places);
  const std::string ends = add_line_ends(d, copies, places);
  const std::string wires = add_line_wires(d, add_equal_join(d, ends, ends, kNextMast, ops()));
  const std::string line =
      d.add("assembly.add", {{"before", copies}, {"name", text_value("wires")}, {"items", wires}});
  const std::string two = d.add("place.points", {{"points", place_list({{"n"}, {"s", 5, 200, 45}}, ops())}});
  const std::string all = add_copies(d, line, two, {}, ops());
  d.out("coll", two);
  d.out("coll", add_table_of(d, all, "wires"));
  d.out("coll", add_connectors(d, add_table_of(d, all, "insulators"), "wire"));
  d.out("assembly", all);
  d.out("coll", places);
  LineBench b({&d});
  b.run_ok();
  UT_CHECK(reports_text(b.tables(3)) == "" && b.coll(1).size() == 2 * 2 * (b.coll(4).size() - 1));
  std::vector<End> insulators;
  add_ends(b.coll(2), b.coll(0), "slot", insulators);
  const Placements rows = placements_of(b.coll(1));
  for (int row = 0; row < b.coll(1).size(); row++) {
    const int copy = b.coll(0).ids()->all().index_of((*b.coll(1).find("copy_of")->refs())[row]);
    const std::string slot(b.coll(1).find("slot")->text(row));
    for (const Point &end : ends_of(rows, row)) {
      UT_CHECK(std::any_of(insulators.begin(), insulators.end(), [&](const End &e) {
        return e.mast == copy && e.slot == slot && distance(e.at, end) < 2e-4;
      }));
    }
  }
}

/* A group that makes a line with its wires, used for two lines and inside another group. */
void test_groups()
{
  DefMaker line(ops(), "d1"), outer(ops(), "d2"), d(ops(), "d3");
  const std::string in = line.in("coll"), copies = add_line_copies(line, in), ends = add_line_ends(line, copies, in);
  line.out("coll", add_line_wires(line, add_equal_join(line, ends, ends, kNextMast, ops())));
  line.out("coll", ends);
  line.out("assembly", copies);
  const auto inside = outer.group("d1", 3, {outer.in("coll")});
  outer.out("coll", inside[0]);
  outer.out("coll", inside[1]);
  outer.out("assembly", inside[2]);

  const std::string first = add_line_places(d, kPath, 30), second = add_line_places(d, {{"p", 0, 300}, {"q", 90, 310}}, 20);
  const auto one = d.group("d1", 3, {first}), two = d.group("d1", 3, {second}), deep = d.group("d2", 3, {first});
  /* a table that leaves the groups, and is joined there */
  const std::string outside = add_line_ends(d, deep[2], first);
  const std::string wires = add_line_wires(d, add_equal_join(d, outside, outside, kNextMast, ops()));
  for (const std::string &out : {first, second, one[0], one[1], two[0], two[1], deep[0], deep[1], wires, outside,
                                 add_equal_join(d, one[1], two[1], kNextMast, ops())})
  {
    d.out("coll", out);
  }
  LineBench b({&line, &outer, &d});
  b.run_ok();
  std::set<PersistentId> ids;
  size_t rows = 0;
  for (int i = 0; i < 4; i++) {
    const Collection &places = b.coll(i == 1);
    std::vector<End> all;
    add_ends(b.coll(3 + 2 * i), places, "slot", all);
    UT_CHECK(fits({&b.coll(2 + 2 * i)}, all, all, places.size(), false) && b.coll(2 + 2 * i).size() > 0);
    if (i < 3) {
      for (const PersistentId &id : b.coll(2 + 2 * i).ids()->all()) {
        ids.insert(id);
        rows++;
      }
    }
  }
  UT_CHECK(ids.size() == rows);
  UT_CHECK(b.coll(10).size() == 0); /* the masts of two lines */
}

/* Lamps that are made after the copying get their keys from the places of the masts. Those keys are in the column `key`,
 * and the lamps have one in the run's keys only when they are copied once more. */
void test_lamp_keys()
{
  DefMaker d(ops(), "d1");
  const std::string places = d.add("place.points", {{"points", place_list({{"a"}, {"b", 20}}, ops())}});
  const std::string copies = add_copies(d, add_line_mast(d, {}), places, {}, ops());
  const std::string on = add_line_ends(d, copies, places, "eye", "arms");
  const std::string lamps =
      add_instances(d, copy_column(d, on, "mast_key", "key"), add_box_part(d, {0.1, 0.1, 0.1}, 0, {}));
  const std::string two = d.add("place.points", {{"points", place_list({{"n"}, {"s", 0, 90}}, ops())}});
  d.out("coll", lamps);
  d.out("coll", add_table_of(d, copies, "arms"));
  d.out("coll", places);
  d.out("coll", add_table_of(d, add_copies(d, add_tables(d, {{"lamps", lamps}}), two, {}, ops()), "lamps"));
  d.out("coll", two);
  LineBench b({&d});
  b.run_ok();
  UT_CHECK(is_text(cells_text(*b.coll(0).find("key")), "string a b"));
  UT_CHECK(is_text(cells_text(*b.coll(3).find("key")), "string a b a b"));
  PartKeys want;
  UT_CHECK(add_part_keys(b.coll(1), b.coll(2), want) && add_part_keys(b.coll(3), b.coll(4), want) && want.size() == 6);
  UT_CHECK(is_text(wrong_keys(b.r.copy_row_keys, want), ""));
}

/* ---- Mistakes ---- */

void test_mistakes()
{
  const auto refuses = [](const DefMaker &d, const char *part) {
    return LineBench({&d}).fails(ErrorCode::OpFailed, part);
  };
  { /* without the slot, both insulators of the next mast fit */
    DefMaker d(ops(), "d1");
    const std::string places = add_line_places(d, kPath, 30), ends = add_line_ends(d, add_line_copies(d, places), places);
    d.out("coll", add_equal_join(d, ends, ends, {{"mast_next", "copy_of"}}, ops()));
    UT_CHECK(refuses(d, "of from, by \"mast_next\" = \"copy_of\""));
  }
  { /* the next mast has only one insulator: only one_to_one sees that two wires end there */
    for (const bool once : {false, true}) {
      DefMaker d(ops(), "d1");
      const std::string places = add_line_places(d, kPath, 30);
      const std::string ends = add_line_ends(d, add_line_copies(d, places), places);
      JoinOptions o;
      o.one_to_one = once;
      d.out("coll", add_equal_join(d, ends, add_filter(d, ends, "slot", "high/left"), {{"mast_next", "copy_of"}}, ops(), o));
      UT_CHECK(once ? refuses(d, "of items have the same partner, row 1") : LineBench({&d}).attempt());
    }
  }
  { /* arms that are copies themselves: their `copy_of` is replaced, so nothing tells them apart */
    DefMaker d(ops(), "d1");
    const std::string levels = d.add("place.points", {{"points", place_list({{"low", 0, 1}, {"high", 0, 3}}, ops())}});
    const std::string mast = add_copies(d, add_line_mast(d, {}), levels, {}, ops());
    const std::string places = add_line_places(d, kPath, 30);
    const std::string ends = add_line_ends(d, add_copies(d, mast, places, {}, ops()), places);
    d.out("coll", add_equal_join(d, ends, ends, kNextMast, ops()));
    UT_CHECK(refuses(d, "of items has two partners"));
  }
  { /* after a second copying, `copy_of` names the rows of the second one */
    DefMaker d(ops(), "d1");
    const std::string places = add_line_places(d, kPath, 30);
    const std::string two = d.add("place.points", {{"points", place_list({{"n"}, {"s", 5, 200}}, ops())}});
    d.out("coll", add_line_ends(d, add_copies(d, add_line_copies(d, places), two, {}, ops()), places));
    UT_CHECK(refuses(d, "attr.join: row 0"));
  }
  { /* another prefix: wire.span looks for to_frame */
    DefMaker d(ops(), "d1");
    const std::string places = add_line_places(d, kPath, 30), ends = add_line_ends(d, add_line_copies(d, places), places);
    d.out("coll", add_line_wires(d, add_equal_join(d, ends, ends, kNextMast, ops(), {"next_"})));
    UT_CHECK(refuses(d, "wire.span: pairs has no column \"to_frame\""));
  }
  { /* an order of numbers needs whole ones */
    DefMaker d(ops(), "d1");
    std::string places = add_line_places(d, kPath, 30);
    const std::string after = d.add("column.math", {{"a", get_column(d, places, "number")}, {"op", "add"}, {"number", number(1)}});
    places = set_column(d, places, "after", after);
    d.out("coll", add_equal_join(d, places, places, {{"after", "number"}}, ops()));
    UT_CHECK(refuses(d, "column.floor makes whole numbers of floats"));
    DefMaker good(ops(), "d1");
    std::string rows = add_line_places(good, kPath, 30);
    const std::string next = good.add("column.math", {{"a", get_column(good, rows, "number")}, {"op", "add"}, {"number", number(1)}});
    rows = set_column(good, rows, "after", good.add("column.floor", {{"a", next}}));
    good.out("coll", rows);
    good.out("coll", add_equal_join(good, rows, rows, {{"after", "number"}}, ops()));
    LineBench b({&good});
    b.run_ok();
    UT_CHECK(b.coll(1).size() == b.coll(0).size() - 1);
    for (int row = 0; row < b.coll(1).size(); row++) {
      UT_CHECK((*b.coll(1).find("next")->refs())[row] == (*b.coll(0).ids())[row + 1]);
      UT_CHECK(b.coll(1).find("to_number")->whole(row) == b.coll(0).find("number")->whole(row + 1));
    }
  }
}

/* ---- data/proc/mast_line.* and mast_line_merged.* ---- */

/** Runs @p b and compares it with the files `GRAPH.*.txt`, whose texts have to give the same. */
void check_texts(MastLineBench &b, const std::string &name)
{
  for (const auto &[file, text] : mast_line_files(b)) {
    UT_CHECK(text == read_file(name + "." + file + ".txt"));
  }
  const std::string graph = read_file(name + ".graph.txt"), values = read_file(name + ".values.txt");
  Bench read;
  read.table = &ops();
  read.options.tier = RunTier::Strict;
  read.use(graph);
  UT_CHECK(view(write_graph(read.program, *read.table, read.layout).text) == graph);
  Error error;
  UT_CHECK(read_values(values, read.program, *read.table, read.layout, hash_graph_text(graph), Limits(), read.values, error));
  read.run_ok();
  UT_CHECK(is_text(output_hashes(read.r), read_file(name + ".expected.txt").c_str()));
}

void test_texts()
{
  MastLineBench b;
  check_texts(b, "mast_line");
  std::vector<End> ends;
  std::vector<const Collection *> wires;
  for (const int output : {mast_line::kEnds, mast_line::kTowerEnds}) {
    add_ends(b.coll(output), b.coll(mast_line::kPlaces), "slot", ends);
  }
  for (const int output : {mast_line::kMasts, mast_line::kTowers}) {
    const AssemblyTables &parts = b.tables(output);
    UT_CHECK(reports_text(parts) == "" && parts.size() == 5);
    for (int table = 3; table < parts.size(); table++) {
      wires.push_back(&parts.items(table));
      UT_CHECK(wires.back()->size() > 0);
    }
  }
  UT_CHECK(fits(wires, ends, ends, b.coll(mast_line::kPlaces).size(), false));
  UT_CHECK(b.coll(mast_line::kFree).size() == 2 && b.coll(mast_line::kTowerFree).size() == 4);
  /* the ref to the partner, which goes on with the wires between two towers */
  const Collection &between = b.tables(mast_line::kTowers).items(3);
  const Collection &ends_there = b.coll(mast_line::kTowerEnds);
  UT_CHECK(between.find("next_end"));
  for (int row = 0; row < between.size(); row++) {
    const int at = ends_there.ids()->all().index_of((*between.find("next_end")->refs())[row]);
    UT_CHECK(at >= 0 && ends_there.find("slot")->text(at) == between.find("slot")->text(row));
    UT_CHECK((*ends_there.find("copy_of")->refs())[at] == (*between.find("mast_next")->refs())[row]);
  }
}

/** The slot of a wire and its points in the world, from its first end. */
using WireCurve = std::pair<std::string, std::vector<double>>;
void add_curves(const Collection &wires, std::multiset<WireCurve> &out)
{
  constexpr int kParts = 32;
  const Placements rows = placements_of(wires);
  for (int row = 0; row < wires.size(); row++) {
    const WireShape shape(body_of(wires, row));
    std::vector<double> points;
    for (int i = 0; i <= kParts; i++) {
      double at[3];
      Point world;
      shape.at(double(i) / kParts, at);
      rows.matrix(row).point(at, world.data());
      points.insert(points.end(), world.begin(), world.end());
    }
    out.insert({std::string(wires.find("slot")->text(row)), points});
  }
}

/* One join for all wires gives the wires of the four joins of mast_line, to the last bit. */
void test_merged_texts()
{
  namespace merged = mast_line_merged;
  MastLineBench four, one(mast_line_merged_defs());
  check_texts(one, "mast_line_merged");
  four.run_ok();
  std::multiset<WireCurve> before, now;
  for (const int output : {mast_line::kMasts, mast_line::kTowers}) {
    add_curves(four.tables(output).items(3), before);
    add_curves(four.tables(output).items(4), before);
  }
  add_curves(one.tables(merged::kWires).items(0), now);
  UT_CHECK(now.size() == 18 && now == before);
  UT_CHECK(one.coll(merged::kFree).size() == 6 && one.coll(merged::kEnds).size() == 24);

  /* the arms of both kinds, which are copies, and one that isn't */
  const Collection &arms = one.coll(merged::kArms);
  UT_CHECK(is_text(cells_text(*arms.find("arm")), "string high high high high high high high low high low spare"));
  UT_CHECK(is_text(cells_text(*arms.find("copy_of"), one.coll(merged::kPlaces).ids().get()), "ref 0 1 4 5 6 7 2 2 3 3 -"));
  UT_CHECK(is_text(cells_text(*arms.find("scale")), "float 1 1 1 1 1 1 1 1 1 1 1.5"));
  UT_CHECK(arms.find("mate")->text(9) == "revolute" && arms.find("mate")->text(10) == "fastened");
}

/* The assembly of the whole line has the tables of the separate ones, with the same places and wires. */
void test_one_assembly()
{
  namespace merged = mast_line_merged;
  namespace whole = mast_line_one;
  MastLineBench apart(mast_line_merged_defs()), one(mast_line_one_defs());
  check_texts(one, "mast_line_one");
  apart.run_ok();
  const AssemblyTables &line = one.tables(whole::kLine);
  constexpr const char *kNames[] = {"poles",      "arms", "insulators", "tower poles", "tower arms", "tower insulators",
                                    "wires"};
  UT_CHECK(line.size() == 7 && reports_text(line) == "");
  for (int t = 0; t < line.size(); t++) {
    UT_CHECK(view(line.name(t)) == kNames[t]);
    const AssemblyTables &from = apart.tables(t < 3 ? merged::kMasts : t < 6 ? merged::kTowers : merged::kWires);
    const Collection &rows = line.items(t), &want = from.items(t < 6 ? t % 3 : 0);
    UT_CHECK(rows.size() == want.size());
    if (t == 6) {
      std::multiset<WireCurve> before, now;
      add_curves(want, before);
      add_curves(rows, now);
      UT_CHECK(now.size() == 18 && now == before);
      continue;
    }
    const Placements a = placements_of(rows), b = placements_of(want);
    for (int row = 0; row < rows.size(); row++) {
      /* The ids of arms and insulators differ, because the groups have two more nodes for the material. */
      UT_CHECK(same_frame(a.frame(row), b.frame(row)));
      UT_CHECK(rows.find("material")->text(row) == (t < 3 ? "steel" : "red steel"));
    }
  }
  PartKeys want;
  const Collection &places = one.coll(whole::kPlaces);
  for (int t = 0; t < 6; t++) {
    const Collection &rows = line.items(t);
    for (int row = 0; row < rows.size(); row++) {
      const int at = places.ids()->all().index_of((*rows.find("copy_of")->refs())[row]);
      const std::string key(places.find("key")->text(at));
      if (!key.empty()) {
        want[(*rows.ids())[row]] = key;
      }
    }
  }
  UT_CHECK(is_text(wrong_keys(one.r.copy_row_keys, want), ""));
  UT_CHECK(one.coll(whole::kFree).size() == 6);
}

/* ---- Times ---- */

void print_times()
{
  for (const int masts : {300, 10000, 20000}) {
    const int arms = masts == 20000 ? 1 : 2;
    const std::string rows = std::to_string(2 * masts * arms) + " rows";
    const auto line = [&](DefMaker &d) {
      return add_line_places(d, {{"a", 0, 0}, {"b", (masts - 1) * 30.0, 0}}, 30);
    };
    for (const bool once : {false, true}) {
      OpTimer timer("attr.join_equal", ops());
      DefMaker d(timer.table(), "d1");
      const std::string places = line(d);
      const std::string ends = add_line_ends(d, add_line_copies(d, places, {8, arms}), places);
      const std::string made = d.add("timed", {{"items", ends},
                                               {"from", ends},
                                               {"one_to_one", flag_value(once)},
                                               {"columns", column_pair_list(kNextMast, ops())},
                                               {"prefix", "to_"},
                                               {"ref", ""}});
      d.out("coll", made);
      timer.print(d, made, (rows + (once ? ", once" : "")).c_str());
    }
    OpTimer timer("assembly.table", ops());
    DefMaker d(timer.table(), "d1");
    const std::string copies = add_line_copies(d, line(d), {8, arms});
    const std::string made = d.add("timed", {{"parts", copies}, {"name", text_value("insulators")}});
    d.out("coll", made);
    timer.print(d, made, rows.c_str());
  }
}

} // namespace

int main(int argc, char **argv)
{
  if (argc == 3 && !strcmp(argv[1], "--write")) {
    write_mast_line_files(argv[2], "mast_line", mast_line_defs());
    write_mast_line_files(argv[2], "mast_line_merged", mast_line_merged_defs());
    write_mast_line_files(argv[2], "mast_line_one", mast_line_one_defs());
    return ut_test_end();
  }
  if (argc == 2 && !strcmp(argv[1], "--times")) {
    print_times();
    return ut_test_end();
  }
  test_random_lines();
  test_three_kinds();
  test_other_ends();
  test_copied_line();
  test_groups();
  test_lamp_keys();
  test_mistakes();
  test_texts();
  test_merged_texts();
  test_one_assembly();
  return ut_test_end();
}
