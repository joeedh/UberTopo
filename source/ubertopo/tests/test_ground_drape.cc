/* gen/terrain: the op ground.drape, and a drive that is laid with it (docs/plans/2026-12-28-small-site/ops.md), without
 * coredcc.
 *
 *   test_ground_drape           all tests
 *   test_ground_drape --hashes  prints what kHashes has to be */

#include "support/ground_level.h"
#include "support/shape_lines.h"
#include "support/splitmix64.h"

#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

constexpr double kSpacing = 2;

/* The line on the ground is the output 0, and as it was the output 1. */
struct DrapeBench : Bench {
  DrapeBench()
  {
    table = &product_table();
    options.tier = RunTier::Strict;
  }
  DrapeBench(const Heights &h, const PathPoints &points, bool closed, double step, double above, int64_t margin = 2)
      : DrapeBench()
  {
    use_line(h, points, closed, step, above, margin);
  }
  void use_line(const Heights &h, const PathPoints &points, bool closed, double step, double above, int64_t margin = 2)
  {
    DefMaker d(*table, "d1");
    GroundOptions o;
    o.spacing = kSpacing;
    o.margin = margin;
    const std::string ground = add_terrain(d, h, o), line = add_straight_line(d, points, closed);
    d.out("curve", d.add("ground.drape",
                         {{"terrain", ground}, {"curve", line}, {"step", number(step)}, {"above", number(above)}}));
    d.out("curve", line);
    use_defs(*this, {&d});
  }
  const shape::Path &path(int output = 0) const
  {
    return static_cast<const shape::Path &>(*r.outputs[output].object());
  }
};

Heights ground()
{
  return hills(41, 45, 7, 15);
}

/* The corners stay, and between them there are as few points as the step allows, at equal distances and on the
 * ground. */
void check_line(const Heights &h, const PathPoints &points, bool closed, double step, double above)
{
  DrapeBench b(h, points, closed, step, above);
  b.run_ok();
  const shape::Path &got = b.path(), &was = b.path(1);
  UT_CHECK(got.closed() == closed && !got.has_bends() && got.heights().empty());
  int at = 0;
  for (int i = 0; i < was.size(); i++) {
    UT_CHECK(got.key(at) == was.key(i) && got.id(at) == was.id(i));
    UT_CHECK(got.x(at) == was.x(i) && got.y(at) == was.y(i));
    int more = 0;
    if (i < was.runs()) {
      const int to = was.end(i);
      const double x = was.x(to) - was.x(i), y = was.y(to) - was.y(i);
      more = std::max(int(std::ceil(std::hypot(x, y) / step - 1e-5)), 1) - 1;
      for (int k = 1; k <= more; k++) {
        const double part = double(k) / (more + 1);
        UT_CHECK(std::string(got.key(at + k)) == points[size_t(i)].key + "~" + std::to_string(k));
        UT_CHECK(std::fabs(got.x(at + k) - was.x(i) - x * part) < 1e-9);
        UT_CHECK(std::fabs(got.y(at + k) - was.y(i) - y * part) < 1e-9);
      }
    }
    at += more + 1;
  }
  UT_CHECK(at == got.size());
  for (int i = 0; i < got.size(); i++) {
    UT_CHECK(std::fabs(got.z(i) - above - surface_at(h, kSpacing, got.x(i), got.y(i)).height) < 1e-9);
  }
}

void test_line()
{
  const Heights h = ground();
  /* the tile goes to 40 m along x and 36 m along y */
  const PathPoints fence = {{"sw", -20, -15.5}, {"se", 30, -15}, {"ne", 40, 36}, {"nw", -18.7, 20}};
  for (const double step : {0.4, 2.0, 7.0, 500.0}) {
    check_line(h, fence, true, step, 0.05);
    check_line(h, fence, false, step, -1.5);
  }
  /* a run of exactly some steps, and one that is as short as a line can have */
  check_line(h, {{"a", 0, 0}, {"b", 10, 0}, {"c", 10, 0.01}}, false, 2, 0);
}

std::map<std::string, PersistentId> ids_by_key(const shape::Path &p)
{
  std::map<std::string, PersistentId> out;
  for (int i = 0; i < p.size(); i++) {
    out[std::string(p.key(i))] = p.id(i);
  }
  UT_CHECK(int(out.size()) == p.size());
  return out;
}

/* One side of a fence gets longer: the points of the others keep their ids, and so do the first ones of that side. */
void test_ids()
{
  PathPoints fence = {{"sw", -20, -16}, {"se", 20, -16}, {"ne", 20, 16}, {"nw", -20, 16}};
  DrapeBench b(ground(), fence, true, 2, 0);
  b.run_ok();
  const auto before = ids_by_key(b.path());
  UT_CHECK(before.size() == 4 + 19 + 15 + 19 + 15 && before.count("nw~3"));
  std::set<PersistentId> all;
  for (const auto &[key, id] : before) {
    all.insert(id);
  }
  UT_CHECK(all.size() == before.size());
  fence[1].x = fence[2].x = 28;
  b.use_line(ground(), fence, true, 2, 0);
  b.run_ok();
  const auto after = ids_by_key(b.path());
  UT_CHECK(after.size() == before.size() + 8);
  for (const auto &[key, id] : before) {
    UT_CHECK(after.count(key) && after.at(key) == id);
  }
  /* a corner that is put in between doesn't change the others */
  fence.insert(fence.begin() + 2, {"e", 29, 0});
  b.use_line(ground(), fence, true, 2, 0);
  b.run_ok();
  const auto more = ids_by_key(b.path());
  UT_CHECK(more.at("ne~4") == before.at("ne~4") && more.at("nw~3") == before.at("nw~3") &&
           more.at("sw~19") == before.at("sw~19") && more.at("se") == before.at("se"));
}

void test_refused()
{
  const Heights h = ground();
  const PathPoints line = {{"a", -20, 0}, {"b", 20, 0}};
  const auto refuses = [&](const PathPoints &points, double step, const char *part) {
    return DrapeBench(h, points, false, step, 0).fails(ErrorCode::OpFailed, part);
  };
  UT_CHECK(refuses(line, 0.05, "ground.drape: the step is 0.05 m, but has to be at least 0.1 m"));
  UT_CHECK(refuses(line, 0, "ground.drape: the step is 0 m"));
  UT_CHECK(
      refuses({{"a", -20, 0}, {"far", 42.5, 0}}, 2,
              "ground.drape: the point \"a~31\" is at x 40.55 m and y 0 m, outside the tile, which goes to 40 m and "
              "36 m on both sides of its middle"));
  UT_CHECK(
      refuses({{"a", -20, 37}, {"b", 20, 0}}, 2, "ground.drape: the point \"a\" is at x -20 m and y 37 m, outside"));
  /* a key that an added point needs */
  UT_CHECK(refuses({{"a", -20, 0}, {"b", 20, 0}, {"a~3", 20, 10}}, 2, "\"a~3\""));
  DrapeBench many(h, line, false, 0.1, 0);
  many.options.limits.max_ids = 100;
  UT_CHECK(!many.attempt());

  DrapeBench b;
  DefMaker d(*b.table, "d1");
  GroundOptions o;
  o.spacing = kSpacing;
  const TypeId type = b.table->find_type(shape::kBendPointType);
  ListBuilder list(b.table->type(type)->list);
  for (const auto &[key, x, y, radius] :
       {std::tuple{"a", -30.0, 0.0, 0.0}, {"turn", 0.0, 0.0, 10.0}, {"c", 20.0, 20.0, 0.0}})
  {
    const Value v[5] = {text_value(key), number(x), number(y), number(radius), number(0)};
    list.append(v);
  }
  const std::string curve = d.add("curve.alignment", {{"points", list_value(type, list.finish())}});
  d.out("curve", d.add("ground.drape", {{"terrain", add_terrain(d, h, o)}, {"curve", curve}}));
  use_defs(b, {&d});
  UT_CHECK(b.fails(ErrorCode::OpFailed, "ground.drape: the curve has a bend at \"turn\", but only a line of straight "
                                        "pieces can be laid on the ground"));
}

/* A drive that begins in the middle of a level place and is laid on the ground gets a bed that keeps the place. The
 * lines go away from it in all directions, on hills of two heights, with samples of three spacings. */
void test_drive()
{
  litestl::test::SplitMix64 random(5);
  int good = 0, steep = 0;
  for (int i = 0; i < 180; i++) {
    const double spacing = std::array{1.0, 2.0, 5.0}[i % 3], angle = i * 0.5, reach = spacing == 1 ? 26 : 48;
    const int count = spacing == 1 ? 61 : 55;
    LevelBench b;
    DefMaker d(*b.table, "d1");
    GroundOptions o;
    o.spacing = spacing;
    const Heights h = hills(count, count, i % 2 ? 6 : 12, spacing == 1 ? 37 : 23);
    LevelCase c{h, spacing, 0, {{"entrance", 1, 2, 14, 10, 3 + 2 * random.unit(), 360 * random.unit()}}, 0.5};
    const PlaceNodes places = add_places(d, c.places);
    const std::string level = add_level(d, add_terrain(d, h, o), places, 0.5);
    c.line = {{{"a", 1, 2}, {"b", 1 + reach * std::cos(angle), 2 + reach * std::sin(angle)}}, 5, 1, 0};
    const std::string line = d.add("ground.drape", {{"terrain", level},
                                                    {"curve", add_straight_line(d, c.line.points)},
                                                    {"step", number(2)},
                                                    {"above", number(0.06)}});
    c.line.above = 0.06;
    const std::string made = add_level_along(d, level, line, c.line, &places);
    d.out("terrain", made);
    d.out("float", other_output(made, "deepest_cut"));
    d.out("float", other_output(made, "highest_fill"));
    d.out("terrain", level);
    use_defs(b, {&d});
    if (!b.attempt()) {
      steep++;
      UT_CHECK(b.error().find("A slope of ") != std::string::npos);
      if (steep < 4) {
        printf("  %s\n", b.error().c_str());
      }
      continue;
    }
    good++;
    UT_CHECK(unevenness(b.terrain(), c.places[0], 60) < 1e-11);
    UT_CHECK(keeps_slope(b.heights(3), b.heights(), spacing, 1));
  }
  printf("drives from a level place: %d fit, %d need a larger slope\n", good, steep);
  UT_CHECK(good > 170);
}

const char *const kHashes[] = {
    "83aeb6356f5210018ffae97f981394e9",
};
std::vector<std::string> all_hashes()
{
  DrapeBench b(ground(), {{"sw", -20, -15.5}, {"se", 30, -15}, {"ne", 39.9, 35.7}, {"nw", -18.7, 20}}, true, 1.7, 0.05);
  b.run_ok();
  Hasher128 h(ident::tag::TestOnly);
  h.str(SavedForm(shape::kCurveType, product_table()).bytes(b.path())).h128(b.r.outputs[0].content_hash());
  return {hash_text(h.finish())};
}

} // namespace

int main(int argc, char **argv)
{
  const std::vector<std::string> got = all_hashes();
  if (argc == 2 && !strcmp(argv[1], "--hashes")) {
    printf("    \"%s\",\n", got[0].c_str());
    return 0;
  }
  test_line();
  test_ids();
  test_refused();
  test_drive();
  UT_CHECK(is_text(got[0], kHashes[0]));
  return ut_test_end();
}
