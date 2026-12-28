/* shape/scatter: sample.lattice and profile.area (docs/plans/2026-12-27-vegetation-stand/ops.md).
 *
 *   test_shape_lattice --hashes   prints the hashes that every compiler has to give, after a change
 *   test_shape_lattice --times    measures sample.lattice and the ops of test_proc_scatter with 444,000 rows */

#include "support/proc_op_times.h"
#include "support/scatter_bench.h"
#include "support/shape_bench.h"

#include "ubertopo/geom/predicates.h"
#include "ubertopo/shape/scatter/scatter_ops.h"

#include <cmath>
#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

using Corners = std::vector<CornerEntry>;

const OpTable &lattice_table()
{
  static const OpTable table = [] {
    OpTable t = shape_table();
    add_scatter_to(t);
    string why;
    UT_CHECK(shape::add_scatter_ops(t, why));
    return t;
  }();
  return table;
}

Corners box(double x0, double y0, double x1, double y1, int ring = 0)
{
  const std::string r = std::to_string(ring);
  return {{"a" + r, x0, y0, ring}, {"b" + r, x1, y0, ring}, {"c" + r, x1, y1, ring}, {"d" + r, x0, y1, ring}};
}
Corners with(Corners a, const Corners &hole)
{
  a.insert(a.end(), hole.begin(), hole.end());
  return a;
}

/* One node sample.lattice, which keeps its number, so the ids of two areas can be compared. The outputs: the points,
 * the area's size, and the profile. */
struct Lattice : ScatterBench {
  DefMaker d{lattice_table(), "d1"};
  Lattice() : ScatterBench(lattice_table())
  {
    const std::string area = d.add("profile.make", {{"corners", corner_list(box(0, 0, 1, 1))}});
    d.out("coll", d.add("sample.lattice", {{"area", area}, {"spacing", number(3)}, {"seed", whole(1)}}));
    d.out("float", d.add("profile.area", {{"profile", area}}));
    d.out("profile", area);
    use_defs(*this, {&d});
  }
  void give(const Corners &corners, double spacing, int64_t seed)
  {
    set("d1", 1, corner_list(corners));
    set("d1", 2, number(spacing), ValueSlot::Kind::Input, 1);
    set("d1", 2, whole(seed), ValueSlot::Kind::Input, 2);
  }
  const Collection &of(const Corners &corners, double spacing = 3, int64_t seed = 1)
  {
    give(corners, spacing, seed);
    run_ok();
    return coll(0);
  }
  const Profile &profile() const
  {
    return static_cast<const Profile &>(*r.outputs[2].object());
  }
  double size_of(const Corners &corners)
  {
    of(corners, 1000);
    return r.outputs[1].value().f[0];
  }
};

double x_of(const Collection &c, int row)
{
  return c.find("frame")->number(row, 0);
}
double y_of(const Collection &c, int row)
{
  return c.find("frame")->number(row, 1);
}

/* Whether @p some are the rows of @p all that lie in @p area, in the same order and with the same bits. The test is the
 * one of geom/, which looks at every side for every point. */
bool are_those_inside(const Collection &all, const Collection &some, const shape::Profile &area)
{
  std::vector<geom::Point<double>> corners;
  std::vector<uint32_t> ends = {0};
  for (int i = 0; i < area.size(); i++) {
    corners.push_back({area.x(i), area.y(i), 0});
    if (i + 1 == area.start(area.ring(i) + 1)) {
      ends.push_back(uint32_t(i + 1));
    }
  }
  const geom::PolyView<double> view{std::span<const geom::Point<double>>(corners), std::span<const uint32_t>(ends)};
  Vector<int, 1> rows;
  for (int row = 0; row < all.size(); row++) {
    if (geom::point_in_poly_proj<double>({x_of(all, row), y_of(all, row), 0}, view, 2) != geom::PointClass::Outside) {
      rows.append(row);
    }
  }
  const Collection want = all.some_rows(rows);
  return want.ids()->hash() == some.ids()->hash() && want.draw_keys()->hash() == some.draw_keys()->hash() &&
         want.find("frame")->hash() == some.find("frame")->hash();
}

/* ---- Cells and points ---- */

void test_cells()
{
  Lattice b;
  /* the area is exactly 20 x 14 cells, on all four sides of the origin */
  const Collection points = b.of(box(-30, -21, 30, 21));
  UT_CHECK(points.size() == 280);
  std::vector<double> across, up;
  for (int row = 0; row < points.size(); row++) {
    const Frame f = frame_in(*points.find("frame"), row);
    UT_CHECK(std::floor(f.at[0] / 3) == row % 20 - 10 && std::floor(f.at[1] / 3) == row / 20 - 7);
    UT_CHECK(f.at[2] == 0 && f.turn[0] == 1 && f.turn[1] == 0 && f.turn[2] == 0 && f.turn[3] == 0);
    UT_CHECK(has_one_form(f));
  }
  const Collection many = b.of(box(-300, -300, 300, 300));
  UT_CHECK(many.size() == 40000);
  for (int row = 0; row < many.size(); row++) {
    across.push_back(x_of(many, row) / 3 - (row % 200 - 100));
    up.push_back(y_of(many, row) / 3 - (row / 200 - 100));
  }
  UT_CHECK(unevenness(across, 16) < 32 && unevenness(up, 16) < 32);
  UT_CHECK(std::fabs(correlation(across, up)) < 0.02);

  /* another seed moves the points in their cells, and the rows stay what they are */
  const Collection other = b.of(box(-300, -300, 300, 300), 3, 2);
  UT_CHECK(other.ids()->hash() == many.ids()->hash() && other.draw_keys()->hash() == many.draw_keys()->hash());
  std::vector<double> moved;
  for (int row = 0; row < other.size(); row++) {
    moved.push_back(x_of(other, row) / 3 - (row % 200 - 100));
  }
  UT_CHECK(std::fabs(correlation(across, moved)) < 0.02);

  /* another spacing makes other rows, whose draws have nothing to do with those of the first */
  const Collection finer = b.of(box(-300, -300, 300, 300), 1.5);
  UT_CHECK(finer.size() == 160000);
  std::set<Hash128> keys(many.draw_keys()->all().begin(), many.draw_keys()->all().end());
  std::set<PersistentId> ids(many.ids()->all().begin(), many.ids()->all().end());
  UT_CHECK(keys.size() == 40000 && ids.size() == 40000);
  for (int row = 0; row < finer.size(); row++) {
    UT_CHECK(!keys.count((*finer.draw_keys())[row]) && !ids.count((*finer.ids())[row]));
  }
}

/* ---- Areas ---- */

/* A star around (x, y) with a hole in its middle, turned by @p turn. */
Corners star(double x, double y, double radius, int corners, double turn, bool hole)
{
  Corners out;
  for (int i = 0; i < corners; i++) {
    const double a = turn + i * 6.283185307179586 / corners, r = i % 2 ? radius * 0.6 : radius;
    out.push_back({"s" + std::to_string(i), x + r * std::cos(a), y + r * std::sin(a)});
  }
  for (int i = 0; hole && i < 5; i++) {
    const double a = turn * 2 + i * 6.283185307179586 / 5;
    out.push_back({"h" + std::to_string(i), x + radius * 0.4 * std::cos(a), y + radius * 0.4 * std::sin(a), 1});
  }
  return out;
}

void test_areas()
{
  Lattice b;
  Random rng(5);
  for (const double far : {0.0, 4096.0, 500000.0, 60000000.0}) {
    const Collection all = b.of(box(far - 100, -far - 100, far + 100, -far + 100));
    for (int round = 0; round < 12; round++) {
      const double x = far + rng.below(400) * 0.1 - 20, y = -far + rng.below(400) * 0.1 - 20;
      const int corners = 6 + 2 * rng.below(150);
      const Collection some = b.of(star(x, y, 15 + rng.below(60), corners, rng.below(1000) * 0.01, round % 3 != 0));
      UT_CHECK(some.size() > 0 && some.size() < all.size() && are_those_inside(all, some, b.profile()));
    }
  }
  /* sides that run along the edges of cells, and corners on their corners */
  const Collection all = b.of(box(-60, -60, 60, 60));
  const Corners step = {{"a", -30, -30}, {"b", 0, -30}, {"c", 0, 0},     {"d", 30, 0},  {"e", 30, 30},
                        {"f", 15, 30},   {"g", 0, 15},  {"h", -15, 30}, {"i", -30, 30}};
  for (const Corners &area : {step, with(step, box(-21, -21, -9, 9, 1)), with(box(-60, -60, 60, 60), box(-3, -3, 3, 3, 1))}) {
    const Collection some = b.of(area);
    UT_CHECK(some.size() > 0 && are_those_inside(all, some, b.profile()));
  }
  /* nothing in it, and one point */
  UT_CHECK(b.of(box(x_of(all, 0) + 0.01, y_of(all, 0) + 0.01, x_of(all, 0) + 0.02, y_of(all, 0) + 0.02)).size() == 0);
  UT_CHECK(b.of(box(x_of(all, 0) - 0.01, y_of(all, 0) - 0.01, x_of(all, 0) + 0.01, y_of(all, 0) + 0.01)).size() == 1);
}

/* Whether the point is among those in the area. */
bool has_point(Lattice &b, const Corners &area, const PersistentId &id)
{
  return b.of(area).ids()->all().index_of(id) >= 0;
}

void test_on_a_side()
{
  Lattice b;
  const Collection all = b.of(box(-60, -60, 60, 60));
  int slanted = 0;
  for (int row = 0; row < all.size(); row += 37) {
    const double x = x_of(all, row), y = y_of(all, row);
    const PersistentId id = (*all.ids())[row];
    const auto in = [&](const Corners &area) { return has_point(b, area, id); };
    /* on each of the four sides, and the smallest step beyond it */
    const double right = std::nextafter(x, 1e9), left = std::nextafter(x, -1e9);
    const double above = std::nextafter(y, 1e9), below = std::nextafter(y, -1e9);
    UT_CHECK(in(box(x, y - 5, x + 7, y + 4)) && !in(box(right, y - 5, x + 7, y + 4)));
    UT_CHECK(in(box(x - 7, y - 5, x, y + 4)) && !in(box(x - 7, y - 5, left, y + 4)));
    UT_CHECK(in(box(x - 7, y, x + 7, y + 4)) && !in(box(x - 7, above, x + 7, y + 4)));
    UT_CHECK(in(box(x - 7, y - 5, x + 7, y)) && !in(box(x - 7, y - 5, x + 7, below)));
    /* on a corner, and on a side of a hole and just inside the hole */
    UT_CHECK(in(box(x, y, x + 7, y + 4)) && in(box(x - 7, y - 4, x, y)));
    const Corners outer = box(x - 20, y - 20, x + 20, y + 20);
    UT_CHECK(in(with(outer, box(x, y - 5, x + 7, y + 4, 1))) && !in(with(outer, box(left, y - 5, x + 7, y + 4, 1))));
    /* level with a corner, inside and on both sides outside */
    const auto diamond = [&](double cx) {
      return Corners{{"a", cx - 5, y}, {"b", cx, y - 6}, {"c", cx + 5, y}, {"d", cx, y + 6}};
    };
    UT_CHECK(in(diamond(x + 1)) && !in(diamond(x + 9)) && !in(diamond(x - 9)));
    /* on a slanted side, if its middle has no rounding */
    if ((x - 4) + 4 == x && (x + 4) - 4 == x && (y - 5) + 5 == y && (y + 5) - 5 == y && x + 4 - x == 4 &&
        y + 5 - y == 5 && x - (x - 4) == 4 && y - (y - 5) == 5)
    {
      slanted++;
      UT_CHECK(in({{"a", x - 4, y - 5}, {"b", x + 4, y + 5}, {"c", x - 9, y + 5}}));
      UT_CHECK(in({{"a", x - 4, y - 5}, {"b", x + 9, y - 5}, {"c", x + 4, y + 5}}));
    }
  }
  UT_CHECK(slanted > 5);
}

/* ---- What it refuses, the sizes of areas, and depths ---- */

void test_refusals()
{
  Lattice b;
  const auto fails = [&](const Corners &area, double spacing, const char *part) {
    b.give(area, spacing, 1);
    return b.fails(ErrorCode::OpFailed, part);
  };
  for (const double spacing : {0.0, -3.0, 0.0999, 1e300}) {
    UT_CHECK(fails(box(0, 0, 10, 10), spacing, "sample.lattice: spacing has to be from 0.1 to 67108864 m"));
  }
  UT_CHECK(b.of(box(0, 0, 10, 10), 0.1).size() > 9800);
  UT_CHECK(b.of(box(0, 0, 10, 10), 0x1p26).size() == 0);
  UT_CHECK(fails(box(0, 0, 6000.5, 6000.5), 3, "sample.lattice: the box round the area has 4004001 cells, and at most 4000000"));
  UT_CHECK(fails(box(-6e7, -6e7, 6e7, 6e7), 0.1, "cells, and at most 4000000 are allowed"));
}

void test_profile_area()
{
  Lattice b;
  UT_CHECK(b.size_of(box(0, 0, 4, 3)) == 12);
  UT_CHECK(b.size_of(with(box(-4, -3, 4, 3), box(-1, -1, 1, 1.5, 1))) == 43);
  UT_CHECK(b.size_of({{"a", 0, 0}, {"b", 0, 3}, {"c", 4, 0}}) == 6); /* profile.make turns it */
  UT_CHECK(b.size_of(box(6e7, -6e7, 6e7 + 0.5, -6e7 + 0.25)) == 0.125);
  const double star_size = b.size_of(star(3, 5, 100, 10, 0.3, true));
  const double want = 10 * 0.5 * 100 * 60 * std::sin(6.283185307179586 / 10) -
                      5 * 0.5 * 40 * 40 * std::sin(6.283185307179586 / 5);
  UT_CHECK(std::fabs(star_size - want) < 1e-9);
}

void test_depths()
{
  DefMaker d(lattice_table(), "d1");
  const std::string area = d.add("profile.make", {{"corners", corner_list(box(-30, -30, 30, 30))}});
  for (int i = 0; i < 2; i++) {
    d.out("coll", d.add("sample.lattice", {{"area", area}, {"spacing", number(3)}, {"seed", whole(1)}}));
  }
  ScatterBench b(lattice_table());
  use_two_depths(b, d, {"coll", "coll"});
  b.run_ok();
  UT_CHECK(b.coll(0).size() == 400);
  /* the op twice in one definition, and the definition at two depths */
  UT_CHECK(same_but_ids(b.coll(0), b.coll(1)) && same_but_ids(b.coll(0), b.coll(2)));

  OpTable bare;
  string why;
  UT_CHECK(!shape::add_scatter_ops(bare, why) &&
           is_text(why.c_str(), "the ops on areas need the types coll and profile in the table first"));
}

/* ---- Hashes ---- */

/* The ids, the draw keys and the places of some areas, and their sizes. */
const char *const kHashes[] = {
    "a99f5eb8fecf9b6ff7d4f029151086bb",
};

std::vector<std::string> all_hashes()
{
  Hasher128 h(ident::tag::TestOnly);
  Lattice b;
  for (int round = 0; round < 20; round++) {
    Corners area = with(box(-40.7 - round, -35.1, 38.3, 60.9 + round), box(-8.2, -7.7, 9.9, 12.4 + round, 1));
    for (CornerEntry &c : area) {
      const double x = c.x;
      c.x = 0.8 * x - 0.6 * c.y + 100.3 * round;
      c.y = 0.6 * x + 0.8 * c.y - 5000.9 * round;
    }
    b.of(area, 0.7 + 0.13 * round, round - 3);
    h.h128(b.r.outputs[0].hash());
    h.h128(b.r.outputs[1].hash());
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

/* ---- Times ---- */

/* 2 km x 2 km with 304 corners: a wavy edge and a hole. */
Corners large_area()
{
  Corners out;
  for (int i = 0; i < 300; i++) {
    const double t = i / 75.0, along = (t - std::floor(t)) * 2000 - 1000, in = 1000 - 8 * (i % 5);
    const int side = int(t);
    out.push_back({"e" + std::to_string(i), side == 0 ? along : side == 1 ? in : side == 2 ? -along : -in,
                   side == 0 ? -in : side == 1 ? along : side == 2 ? in : -along});
  }
  return with(out, box(-50, -40, 50, 60, 1));
}
/* A comb with 4096 corners, whose teeth all reach nearly through 2 km x 2 km. */
Corners comb()
{
  Corners out;
  for (int i = 0; i < 1023; i++) {
    const double x = i * 1.95 - 1000;
    out.push_back({"a" + std::to_string(i), x, -990});
    out.push_back({"b" + std::to_string(i), x, 990});
    out.push_back({"c" + std::to_string(i), x + 0.97, 990});
    out.push_back({"d" + std::to_string(i), x + 0.97, -990});
  }
  out.push_back({"e", 999, -990});
  out.push_back({"f", 999, -999});
  out.push_back({"g", -1000, -999});
  return out;
}

void print_times()
{
  const auto area = [](DefMaker &d, const Corners &corners) {
    return d.add("profile.make", {{"corners", corner_list(corners)}});
  };
  const auto points = [&](DefMaker &d) {
    return d.add("sample.lattice",
                 {{"area", area(d, box(-1000, -1000, 1000, 1000))}, {"spacing", number(3)}, {"seed", whole(1)}});
  };
  const struct {
    const char *what;
    Corners corners;
    double spacing;
  } areas[] = {{"4 corners", box(-1000, -1000, 1000, 1000), 3},
               {"304 corners", large_area(), 3},
               {"4095 corners, comb", comb(), 3},
               {"4,000,000 cells", box(-999.75, -999.75, 999.75, 999.75), 1}};
  for (const auto &a : areas) {
    OpTimer timer("sample.lattice", lattice_table());
    DefMaker d(timer.table(), "d1");
    const std::string made =
        d.add("timed", {{"area", area(d, a.corners)}, {"spacing", number(a.spacing)}, {"seed", whole(1)}});
    d.out("coll", made);
    timer.print(d, made, a.what);
  }
  const auto time = [&](const char *op, const char *input, std::map<std::string, From> given, const char *what) {
    OpTimer timer(op, lattice_table());
    DefMaker d(timer.table(), "d1");
    const std::string rows = points(d);
    const auto species = [&](const char *name) {
      return d.add("random.pick",
                   {{"items", rows}, {"seed", whole(1)}, {"name", name}, {"choices", choice_list({{"oak", 0.4}, {"pine", 0.3}, {"hazel", 0.3}})}});
    };
    if (std::string(input) == "keys") {
      const TypeId type = timer.table().find_type(kTextNumberType);
      ListBuilder list(timer.table().type(type)->list);
      for (const char *name : {"oak", "pine", "hazel"}) {
        const Value v[2] = {text_value(name), number(2)};
        list.append(v);
      }
      given.insert({"keys", species("species")});
      given.insert({"numbers", list_value(type, list.finish())});
    }
    else if (std::string(input) == "a") {
      given.insert({"a", species("species")});
      given.insert({"b", species("shape")});
    }
    else {
      given.insert({input, rows});
      given.insert({"seed", whole(1)});
    }
    const std::string made = d.add("timed", given);
    d.out("column", made);
    timer.print(d, made, what);
  };
  time("field.noise", "points", {{"size", number(60)}, {"octaves", whole(1)}}, "1 octave");
  time("field.noise", "points", {{"size", number(60)}, {"octaves", whole(3)}}, "3 octaves");
  time("field.noise", "points", {{"size", number(60)}, {"octaves", whole(5)}}, "5 octaves");
  time("random.value", "items", {{"name", "size"}}, "");
  time("random.turn", "items", {{"name", "turn"}}, "");
  time("random.pick", "items", {{"name", "a"}, {"choices", choice_list({{"a", 0.4}, {"b", 0.3}, {"c", 0.3}})}},
       "3 choices");
  time("column.by_text", "keys", {}, "3 texts");
  time("column.join_text", "a", {{"between", text_value(" ")}}, "");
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
  test_cells();
  test_areas();
  test_on_a_side();
  test_refusals();
  test_profile_area();
  test_depths();
  test_hashes();
  return ut_test_end();
}
