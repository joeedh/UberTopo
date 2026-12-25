/* proc/nodes: layout.grid (docs/plans/2026-12-24-simple-building/ops.md). Its reference is the group of 26 nodes in
 * data/proc/facade.graph.txt: both have to put every opening at the same place, to the last bit. */

#include "support/proc_building.h"
#include "support/proc_data.h"

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

using Kind = ValueSlot::Kind;

struct Sizes {
  double spacing = 3, margin = 0.5, width = 1.2, height = 1.4, sill = 0.9;
};

std::string add_layout(DefMaker &d, const std::string &walls, const Sizes &s)
{
  return d.add("layout.grid", {{"walls", walls},
                               {"spacing", number(s.spacing)},
                               {"margin", number(s.margin)},
                               {"width", number(s.width)},
                               {"height", number(s.height)},
                               {"sill", number(s.sill)}});
}

struct LayoutBench : BuildBench {
  LayoutBench(const std::vector<WallEntry> &walls, const Sizes &s = {})
  {
    DefMaker d(*table, "d1");
    const std::string rows = add_walls(d, walls);
    d.out("coll", add_layout(d, rows, s));
    d.out("coll", rows);
    use_defs(*this, {&d});
  }
  std::string of(const char *name)
  {
    return cells_text(*coll(0).find(name), coll(1).ids().get());
  }
};

void test_bays()
{
  /* the walls of the facade */
  LayoutBench b({{10}, {8}, {1.2}, {6.8}});
  b.run_ok();
  UT_CHECK(is_text(names_text(b.coll(0)), "height number wall width x y"));
  UT_CHECK(is_text(b.of("wall"), "ref 0 0 0 1 1 3"));
  UT_CHECK(is_text(b.of("number"), "int 0 1 2 0 1 0"));
  UT_CHECK(is_text(b.of("x"), "float 2 5 8 2.25 5.75 3.4"));
  UT_CHECK(is_text(b.of("y"), "float 0.9 0.9 0.9 0.9 0.9 0.9"));
  UT_CHECK(is_text(b.of("width"), "float 1.2 1.2 1.2 1.2 1.2 1.2"));
  UT_CHECK(is_text(b.of("height"), "float 1.4 1.4 1.4 1.4 1.4 1.4"));

  /* a wall that is too low, and one where the opening just fits */
  Sizes s;
  s.sill = 0.5;
  s.height = 2.5;
  LayoutBench low({{4, 2.99}, {4, 3}, {0, 3}, {-5, 3}}, s);
  low.run_ok();
  UT_CHECK(is_text(low.of("wall"), "ref 1"));

  /* rounding doesn't cost a bay: 0.1 + 0.2 is more than 0.3, and 0.3 / 0.1 less than 3 */
  s = {0.1, 0, 0.05, 1, 0};
  LayoutBench tight({{0.3}}, s);
  tight.run_ok();
  UT_CHECK(tight.coll(0).size() == 3);

  /* 0.5 mm may be missing, but no more than a hundredth of a bay */
  const auto bays = [](double length, double spacing) {
    LayoutBench of({{length}}, {spacing, 0, spacing / 2, 1, 0});
    of.run_ok();
    return of.coll(0).size();
  };
  UT_CHECK(bays(5.9996, 3) == 2 && bays(5.9994, 3) == 1 && bays(2.9996, 3) == 1);
  UT_CHECK(bays(0.0596, 0.03) == 1 && bays(0.0598, 0.03) == 2);

  LayoutBench none(std::vector<WallEntry>{});
  none.run_ok();
  UT_CHECK(none.coll(0).size() == 0 && none.coll(0).columns().size() == 6);
}

/* Lengths and heights can be ints, and other columns don't matter. */
void test_columns()
{
  DefMaker d(building_table(), "d1");
  const std::string rows = add_walls(d, {{10}, {7}});
  const auto get = [&](const char *name) { return d.add("attr.get", {{"items", rows}, {"name", name}}); };
  const std::string whole_length = d.add("column.floor", {{"a", get("length")}});
  const std::string whole_height = d.add("column.floor", {{"a", get("height")}});
  const std::string some = d.add("attr.set", {{"items", rows}, {"name", "length"}, {"values", whole_length}});
  d.out("coll", add_layout(d, d.add("attr.set", {{"items", some}, {"name", "height"}, {"values", whole_height}}), {}));
  BuildBench b(d);
  b.run_ok();
  UT_CHECK(is_text(cells_text(*b.coll(0).find("x")), "float 2 5 8 2 5"));

  const auto refused_without = [&](const char *column, const char *part) {
    DefMaker e(building_table(), "d1");
    const std::string walls = add_walls(e, {{10}});
    e.out("coll", add_layout(e, e.add("attr.remove", {{"items", walls}, {"names", name_list({column})}}), {}));
    return BuildBench(e).fails(ErrorCode::OpFailed, part);
  };
  UT_CHECK(refused_without("length", "layout.grid: walls has no column \"length\"; it has"));
  UT_CHECK(refused_without("height", "layout.grid: walls has no column \"height\"; it has"));
  DefMaker t(building_table(), "d1");
  const std::string walls = add_walls(t, {{10}});
  const std::string text = t.add("column.text", {{"rows", walls}, {"text", text_value("long")}});
  t.out("coll", add_layout(t, t.add("attr.set", {{"items", walls}, {"name", "length"}, {"values", text}}), {}));
  UT_CHECK(BuildBench(t).fails(ErrorCode::OpFailed,
                               "layout.grid: the column \"length\" has values of the type string, not int or float"));
}

void test_errors()
{
  const struct {
    Sizes sizes;
    const char *part;
  } wrong[] = {{{0}, "layout.grid: spacing is 0, but has to be above 0"},
               {{-3}, "layout.grid: spacing is -3, but has to be above 0"},
               {{3, -0.1}, "layout.grid: margin is -0.1, but can't be negative"},
               {{3, 0.5, 0}, "layout.grid: width is 0, but has to be above 0"},
               {{3, 0.5, 1, 0}, "layout.grid: height is 0, but has to be above 0"},
               {{3, 0.5, 1, 1, -1}, "layout.grid: sill is -1, but can't be negative"},
               {{3, 0.5, 3.5}, "layout.grid: the openings are wider than the spacing"}};
  for (const auto &w : wrong) {
    UT_CHECK(LayoutBench({{10}}, w.sizes).fails(ErrorCode::OpFailed, w.part));
  }
  /* it says so before it makes them */
  Sizes s;
  s.spacing = s.width = 1e-3;
  UT_CHECK(LayoutBench({{1e9}}, s).fails(ErrorCode::OpFailed, "layout.grid: more than"));
  UT_CHECK(LayoutBench({{1e300}, {1e300}}, s).fails(ErrorCode::OpFailed, "layout.grid: more than"));
  s.spacing = s.width = 1e-300;
  UT_CHECK(LayoutBench({{1e300}}, s).fails(ErrorCode::OpFailed, "layout.grid: more than"));
}

/* ---- Against the facade's group ---- */

/* The group `d1` as it is in the file, beside the op, on the same walls. */
struct Both : BuildBench {
  Both()
  {
    const std::string file = read_file("facade.graph.txt");
    const size_t from = file.find("def d1 group\n"), to = file.find("def d2 ");
    UT_CHECK(from != std::string::npos && to != std::string::npos);
    use(graph_text(file.substr(from, to - from) + R"(def d2 root
  out 901 coll "openings"
  out 902 coll "of the group"
  node 1 wall.rows
    before = none
  node 2 attr.get
    param name "width"
    items = 1 items
  node 3 attr.set
    param name "length"
    items = 1 items
    values = 2 values
  node 4 group d1
    1 = 1 items
    2 = value
    3 = value
    4 = value
    5 = value
  node 5 layout.grid
    walls = 3 items
    spacing = value
    margin = value
    width = value
    height = value
    sill = value
  result 901 = 5 openings
  result 902 = 4 6
)"));
    /* the group's own numbers, from the facade's file: d1/101.b and 116.number, and compare() sets 105.number. The
     * rest is 0. */
    set("d1", 101, number(-2), Kind::Input, 1);
    set("d1", 116, number(0.5), Kind::Input, 2);
    const std::string values = read_file("facade.values.txt");
    for (const char *line : {"d1/101.b -2\n", "d1/106.number 0\n", "d1/110.first 0\n", "d1/116.number 0.5\n",
                             "d1/121.first 0\n"})
    {
      UT_CHECK(values.find(line) != std::string::npos);
    }
  }
  /* The number of openings, or -1. */
  int compare(const std::vector<WallEntry> &walls, const Sizes &s)
  {
    set("d2", 1, wall_list(walls));
    /* The part of a bay that may be missing. The file has a millionth, layout.grid allows 0.5 mm. */
    set("d1", 105, number(std::min(0.0005 / s.spacing, 0.01)), Kind::Input, 2);
    const double of_group[] = {s.spacing, s.margin, 3, s.sill};
    const double of_op[] = {s.spacing, s.margin, s.width, s.height, s.sill};
    for (int i = 0; i < 4; i++) {
      set("d2", 4, number(of_group[i]), Kind::Input, 2 + i);
    }
    for (int i = 0; i < 5; i++) {
      set("d2", 5, number(of_op[i]), Kind::Input, 1 + i);
    }
    run_ok();
    const Collection &a = coll(0), &b = coll(1);
    const auto same = [&](const char *x, const char *y) { return a.find(x)->hash() == b.find(y)->hash(); };
    const bool good = same("x", "bay_x") && same("y", "z") && same("number", "bay_number");
    /* the group's bay names its wall */
    bool walls_same = a.size() == b.size();
    std::map<PersistentId, int64_t> wall_of;
    for (int row = 0; walls_same && row < a.size(); row++) {
      const auto at = wall_of.insert({(*a.find("wall")->refs())[row], b.find("bay_wall_key")->whole(row)}).first;
      walls_same = at->second == b.find("bay_wall_key")->whole(row);
    }
    return good && walls_same ? a.size() : -1;
  }
};

void test_against_group()
{
  Both b;
  UT_CHECK(b.compare({{10}, {8}, {1.2}, {6.8}}, {}) == 6);
  UT_CHECK(b.compare({}, {}) == 0);
  Random rng(5);
  int openings = 0;
  for (int round = 0; round < 60; round++) {
    std::vector<WallEntry> walls;
    for (int i = 0; i < 50; i++) {
      /* some are whole numbers of bays, where rounding decides */
      walls.push_back({i % 3 ? rng.below(40000) * 0.001 : rng.below(100) * 0.3});
    }
    Sizes s;
    s.spacing = round % 2 ? 0.3 * (1 + rng.below(20)) : 0.2 + rng.below(6000) * 0.001;
    s.margin = round % 3 ? rng.below(1000) * 0.001 : 0;
    s.width = s.spacing / 2;
    s.sill = rng.below(1500) * 0.001;
    const int count = b.compare(walls, s);
    UT_CHECK(count >= 0);
    openings += count;
  }
  printf("  layout.grid: %d openings as the facade's group puts them\n", openings);
  UT_CHECK(openings > 10000);
}

/* ---- Ids and draw keys ---- */

void test_keys()
{
  DefMaker d(building_table(), "d1");
  const std::string rows = add_walls(d, {{10}, {8}, {6.8}});
  d.out("coll", add_layout(d, rows, {}));
  BuildBench b;
  use_two_depths(b, d, {"coll"});
  b.run_ok();
  UT_CHECK(b.coll(0).size() == 6 && same_but_ids(b.coll(0), b.coll(1)));

  /* the order of the walls doesn't matter to an opening, nor do other openings */
  const auto keys = [](const std::string &order, double spacing) {
    DefMaker e(building_table(), "d1");
    std::string walls = add_walls(e, {{10}, {8}, {6.8}});
    if (!order.empty()) {
      walls = e.add(order.c_str(), {{"items", walls}});
    }
    Sizes s;
    s.spacing = spacing;
    e.out("coll", add_layout(e, walls, s));
    BuildBench c(e);
    c.run_ok();
    std::set<std::pair<PersistentId, Hash128>> out;
    for (int row = 0; row < c.coll(0).size(); row++) {
      out.insert({(*c.coll(0).ids())[row], (*c.coll(0).draw_keys())[row]});
    }
    UT_CHECK(int(out.size()) == c.coll(0).size());
    return out;
  };
  const auto plain = keys("", 3), more = keys("", 2);
  UT_CHECK(keys("x.reverse", 3).size() == 6);
  std::set<Hash128> draw;
  for (const auto &k : plain) {
    draw.insert(k.second);
    UT_CHECK(more.count(k) == 1);
  }
  UT_CHECK(draw.size() == plain.size() && more.size() > plain.size());
}

} // namespace

int main()
{
  test_bays();
  test_columns();
  test_errors();
  test_against_group();
  test_keys();
  return ut_test_end();
}
