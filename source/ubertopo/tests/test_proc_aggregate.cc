/* proc/nodes: aggregate (docs/plans/2026-12-27-vegetation-stand/ops.md, "Numbers of a stand").
 *
 *   test_proc_aggregate --hashes   prints the hashes that every compiler has to give, after a change
 *   test_proc_aggregate --times    measures the op with 40,000 rows */

#include "support/proc_op_times.h"
#include "support/scatter_bench.h"
#include "support/splitmix64.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

using Random = litestl::test::SplitMix64;
using Names = std::vector<const char *>;

const OpTable &aggregate_table()
{
  static const OpTable table = [] {
    OpTable t = placement_table();
    string why;
    UT_CHECK(add_aggregate(t, why));
    return t;
  }();
  return table;
}

std::string add_aggregate_of(DefMaker &d, const std::string &items, const char *by, const Names &columns)
{
  return d.add("aggregate", {{"items", items}, {"by", by}, {"columns", name_list(columns)}});
}

/** The table that the op makes of some rows. */
struct SumBench : CollBench {
  SumBench(const std::vector<Cell> &cells, const char *by, const Names &columns)
  {
    table = &aggregate_table();
    DefMaker d(*table, "d1");
    d.out("coll", add_aggregate_of(d, d.add("cell.rows", {{"items", cell_list(cells)}}), by, columns));
    use_defs(*this, {&d});
  }
  const Collection &made()
  {
    run_ok();
    return coll(0);
  }
};
std::string error_of(const std::vector<Cell> &cells, const char *by, const Names &columns)
{
  SumBench b(cells, by, columns);
  UT_CHECK(!b.attempt());
  return b.r.error.describe().c_str();
}
bool has(const std::string &text, const char *part)
{
  if (text.find(part) == std::string::npos) {
    fprintf(stderr, "  got:    %s\n  wanted: %s\n", text.c_str(), part);
    return false;
  }
  return true;
}
double value(const Collection &items, const char *name, int row = 0)
{
  const Cells *cells = items.find(name);
  UT_CHECK(cells && cells->size() > row);
  return cells && cells->size() > row ? cells->as_float(row) : NAN;
}
/* Relative to @p size, or to the wanted value. */
bool is_close(double got, double want, double size = 0)
{
  const bool good = std::fabs(got - want) <= 1e-13 * std::max(std::fabs(want), size);
  if (!good) {
    fprintf(stderr, "  got %.17g, wanted %.17g\n", got, want);
  }
  return good;
}

std::vector<Cell> random_cells(Random &random, int count, int groups, double far, double spread)
{
  const char *const kNames[] = {"oak", "pine", "hazel", "",      "elm",   "ash",
                                "yew", "fir",  "larch", "birch", "alder", "lime"};
  std::vector<Cell> out;
  for (int i = 0; i < count; i++) {
    Cell c;
    c.key = i + 1;
    c.i = int64_t(random.below(uint64_t(groups))) * 7 - 11;
    c.j = int64_t(random.below(1000)) - 500;
    c.f = far + spread * (random.unit() - 0.5);
    c.g = std::ldexp(random.unit() - 0.5, int(random.below(40)) - 20);
    c.s = kNames[random.below(std::min<uint64_t>(uint64_t(groups), std::size(kNames)))];
    out.push_back(c);
  }
  return out;
}

/* ---- Against other ways of adding up ---- */

/* Neumaier's sum, from the last to the first. It is right to about the last bit. */
double careful_sum(const std::vector<double> &values)
{
  double sum = 0, lost = 0;
  for (size_t i = values.size(); i-- > 0;) {
    const double v = values[i], next = sum + v;
    lost += std::fabs(sum) >= std::fabs(v) ? (sum - next) + v : (v - next) + sum;
    sum = next;
  }
  return sum + lost;
}
/* From the differences of all pairs, so no mean is needed. */
double pair_deviation(const std::vector<double> &values)
{
  std::vector<double> squares;
  for (size_t i = 0; i < values.size(); i++) {
    for (size_t k = 0; k < i; k++) {
      squares.push_back((values[i] - values[k]) * (values[i] - values[k]));
    }
  }
  return std::sqrt(careful_sum(squares)) / double(values.size());
}

void check_numbers(const Collection &made, int row, const std::string &name, const std::vector<double> &values)
{
  const auto of = [&](const char *what) { return value(made, (name + what).c_str(), row); };
  const double most = *std::max_element(values.begin(), values.end());
  const double least = *std::min_element(values.begin(), values.end());
  std::vector<double> sizes;
  for (const double v : values) {
    sizes.push_back(std::fabs(v));
  }
  const double sum = careful_sum(values), size = careful_sum(sizes);
  UT_CHECK(is_close(of("_sum"), sum, size) && of("_min") == least && of("_max") == most);
  UT_CHECK(is_close(of("_mean"), sum / double(values.size()), size / double(values.size())));
  UT_CHECK(is_close(of("_sd"), pair_deviation(values)));
  UT_CHECK(of("_mean") >= least && of("_mean") <= most);
}

void test_against_plain()
{
  Random random(31);
  for (int round = 0; round < 12; round++) {
    const int groups = std::vector<int>{1, 3, 12, 40}[size_t(round % 4)];
    const double far = std::vector<double>{0, 1e6, -3e12}[size_t(round % 3)];
    const std::vector<Cell> cells = random_cells(random, 200 + 40 * round, groups, far, round % 2 ? 1 : 1000);
    std::map<int64_t, std::vector<Cell>> by_whole;
    std::map<std::string, std::vector<Cell>> by_text;
    std::map<int, std::vector<Cell>> all;
    for (const Cell &c : cells) {
      by_whole[c.i].push_back(c);
      by_text[c.s].push_back(c);
      all[0].push_back(c);
    }
    const auto check = [&](const char *by, const auto &want, const auto &same_value) {
      SumBench b(cells, by, {"j", "f", "g"});
      const Collection &made = b.made();
      UT_CHECK(made.size() == int(want.size()));
      int row = 0;
      for (const auto &[key, rows] : want) {
        UT_CHECK(same_value(made, row, key) && made.find("count")->whole(row) == int64_t(rows.size()));
        std::vector<double> f, g, j;
        for (const Cell &c : rows) {
          f.push_back(c.f);
          g.push_back(c.g);
          j.push_back(double(c.j));
        }
        check_numbers(made, row, "f", f);
        check_numbers(made, row, "g", g);
        check_numbers(made, row, "j", j);
        row++;
      }
    };
    check("", all, [](const Collection &, int, int) { return true; });
    check("i", by_whole, [](const Collection &c, int row, int64_t key) { return c.find("i")->whole(row) == key; });
    check("s", by_text,
          [](const Collection &c, int row, const std::string &key) { return c.find("s")->text(row) == key; });
  }
}

/* The sum is that from the lowest id to the highest one, to the last bit. */
void test_order_of_ids()
{
  Random random(32);
  const std::vector<Cell> cells = random_cells(random, 3000, 3, 0.1, 3);
  SumBench b(cells, "", {"g"});
  const double got = value(b.made(), "g_sum");
  CollBench rows;
  rows.table = &aggregate_table();
  DefMaker d(*rows.table, "d1");
  d.out("coll", d.add("cell.rows", {{"items", cell_list(cells)}}));
  use_defs(rows, {&d});
  rows.run_ok();
  std::map<PersistentId, double> by_id;
  double as_rows = 0;
  for (int i = 0; i < rows.coll(0).size(); i++) {
    by_id[(*rows.coll(0).ids())[i]] = rows.coll(0).find("g")->number(i);
    as_rows += rows.coll(0).find("g")->number(i);
  }
  double sum = 0;
  for (const auto &[id, v] : by_id) {
    sum += v;
  }
  UT_CHECK(got == sum && sum != as_rows);
}

void test_orders()
{
  Random random(33);
  std::vector<Cell> cells = random_cells(random, 2000, 12, 0.1, 3);
  for (const char *by : {"", "i", "s"}) {
    SumBench first(cells, by, {"f", "g", "j"});
    first.run_ok();
    const Hash128 want = first.r.outputs[0].content_hash();
    std::vector<Cell> mixed = cells;
    for (int round = 0; round < 3; round++) {
      for (size_t i = mixed.size() - 1; i > 0; i--) {
        std::swap(mixed[i], mixed[size_t(random.below(i + 1))]);
      }
      SumBench b(mixed, by, {"f", "g", "j"});
      b.run_ok();
      UT_CHECK(b.r.outputs[0].content_hash() == want);
    }
  }
}

/* ---- By hand ---- */

void test_by_hand()
{
  const std::vector<Cell> cells = {{1, 2, 9, 2, 0.5, "pine"}, {2, 10, 9, 4, 0.5, "oak"}, {3, 2, 9, 4, 1.5, "oak"},
                                   {4, -3, 9, 6, 2.5, "oak"}, {5, 2, 9, 9, 3.5, "pine"}, {6, 10, 9, 5, 4.5, "oak"}};
  SumBench all(cells, "", {"f"});
  UT_CHECK(is_text(names_text(all.made()), "count f_max f_mean f_min f_sd f_sum"));
  /* 2 4 4 6 9 5: the differences from 5 are -3 -1 -1 1 4 0, and their squares add up to 28 */
  UT_CHECK(all.made().size() == 1 && value(all.made(), "count") == 6 && value(all.made(), "f_sum") == 30);
  UT_CHECK(value(all.made(), "f_mean") == 5 && value(all.made(), "f_sd") == std::sqrt(28.0 / 6));
  UT_CHECK(value(all.made(), "f_min") == 2 && value(all.made(), "f_max") == 9);
  UT_CHECK(all.made().find("count")->type() == CellType::Int && all.made().find("f_sum")->type() == CellType::Float);

  SumBench species(cells, "s", {"f", "i"});
  UT_CHECK(is_text(cells_text(*species.made().find("s")), "string oak pine"));
  UT_CHECK(is_text(cells_text(*species.made().find("count")), "int 4 2"));
  UT_CHECK(is_text(cells_text(*species.made().find("f_sum")), "float 19 11"));
  UT_CHECK(is_text(cells_text(*species.made().find("f_mean")), "float 4.75 5.5"));
  UT_CHECK(is_text(cells_text(*species.made().find("f_sd")), "float 0.82915619758885 3.5"));
  UT_CHECK(is_text(cells_text(*species.made().find("i_min")), "float -3 2"));

  /* by value and not as texts: 10 comes after 2 */
  SumBench numbers(cells, "i", {});
  UT_CHECK(is_text(cells_text(*numbers.made().find("i")), "int -3 2 10"));
  UT_CHECK(is_text(cells_text(*numbers.made().find("count")), "int 1 3 2"));
  UT_CHECK(is_text(names_text(numbers.made()), "count i"));
  /* a column can be both */
  SumBench both(cells, "i", {"i"});
  UT_CHECK(is_text(cells_text(*both.made().find("i_sum")), "float -3 6 20"));
}

/* ---- Large numbers with small differences ---- */

void test_large_numbers()
{
  Random random(34);
  for (const double far : {1.0, 1e6, 1e9, 1e12, -1e15}) {
    std::vector<Cell> cells;
    std::vector<double> steps;
    for (int i = 0; i < 300; i++) {
      const double step = double(random.below(64));
      steps.push_back(step);
      cells.push_back({i, 0, 0, far + step});
    }
    SumBench b(cells, "", {"f"});
    UT_CHECK(is_close(value(b.made(), "f_sd"), pair_deviation(steps)));
    /* the nearest number to it, or the one beside */
    const double want = far + careful_sum(steps) / 300, got = value(b.made(), "f_mean");
    UT_CHECK(got == want || std::nextafter(got, want) == want);
  }
  /* The sum of ten times 0.1 isn't 1, so a tenth of it isn't 0.1. Equal numbers have no deviation all the same. */
  std::vector<Cell> tenths;
  for (int i = 0; i < 10; i++) {
    tenths.push_back({i, 0, 0, 0.1});
  }
  SumBench b(tenths, "", {"f"});
  UT_CHECK(value(b.made(), "f_mean") == 0.1 && value(b.made(), "f_sd") == 0 && value(b.made(), "f_sum") != 1);
}

/* ---- Edges ---- */

void test_few_rows()
{
  SumBench none({}, "", {"f"});
  UT_CHECK(none.made().size() == 1);
  for (const char *name : {"count", "f_sum", "f_min", "f_max", "f_mean", "f_sd"}) {
    UT_CHECK(value(none.made(), name) == 0);
  }
  for (const char *by : {"s", "i"}) {
    SumBench b({}, by, {"f"});
    const std::string names = std::string("count f_max f_mean f_min f_sd f_sum ") + by;
    UT_CHECK(b.made().size() == 0 && is_text(names_text(b.made()), names.c_str()));
  }
  UT_CHECK(has(error_of({}, "nothing", {"f"}), "aggregate: ") && has(error_of({}, "", {"nothing"}), "nothing"));
  SumBench one({{7, 3, 0, -2.5, 0, "elm"}}, "s", {"f"});
  for (const char *name : {"f_sum", "f_min", "f_max", "f_mean"}) {
    UT_CHECK(value(one.made(), name) == -2.5);
  }
  UT_CHECK(value(one.made(), "f_sd") == 0 && value(one.made(), "count") == 1);
}

void test_many_groups()
{
  constexpr int kGroups = 50000;
  std::vector<Cell> cells;
  std::vector<std::string> texts;
  for (int i = 0; i < kGroups; i++) {
    texts.push_back("plant " + std::to_string((i * 7919LL) % kGroups));
  }
  for (int i = 0; i < kGroups; i++) {
    cells.push_back({i, (i * 7919LL) % kGroups - 100, i, double(i), 0, texts[size_t(i)].c_str()});
  }
  SumBench whole(cells, "i", {"f"}), text(cells, "s", {"f"});
  UT_CHECK(whole.made().size() == kGroups && text.made().size() == kGroups);
  int wrong = 0;
  for (int row = 0; row < kGroups; row++) {
    wrong += whole.coll(0).find("i")->whole(row) != row - 100 || whole.coll(0).find("count")->whole(row) != 1;
    wrong += row > 0 && !(text.coll(0).find("s")->text(row - 1) < text.coll(0).find("s")->text(row));
    /* the value came from the row with that text */
    const int from = int(value(text.coll(0), "f_sum", row));
    wrong += text.coll(0).find("s")->text(row) != texts[size_t(from)];
  }
  UT_CHECK(wrong == 0);
  /* as many ids as a run may have */
  whole.options.limits.max_ids = kGroups - 1;
  whole.cache.clear();
  UT_CHECK(!whole.attempt());
}

void test_names()
{
  const std::vector<Cell> cells = {{1, 1, 5, 2, 0, "a"}, {2, 1, 7, 3, 0, "b"}};
  const auto run = [&](const char *from, const char *to, const char *by, const Names &columns,
                       const std::function<void(CollBench &)> &check) {
    CollBench b;
    b.table = &aggregate_table();
    DefMaker d(*b.table, "d1");
    const std::string rows = copy_column(d, d.add("cell.rows", {{"items", cell_list(cells)}}), from, to);
    d.out("coll", add_aggregate_of(d, rows, by, columns));
    use_defs(b, {&d});
    check(b);
  };
  /* a column count of the input isn't in the result, but can be added up */
  run("j", "count", "", {"count"}, [](CollBench &b) {
    b.run_ok();
    UT_CHECK(value(b.coll(0), "count") == 2 && value(b.coll(0), "count_sum") == 12);
  });
  run("j", "count", "count", {}, [](CollBench &b) {
    UT_CHECK(b.fails(ErrorCode::OpFailed, "the result would have two columns with the name \"count\""));
  });
  run("s", "f_sum", "f_sum", {"f"}, [](CollBench &b) {
    UT_CHECK(b.fails(ErrorCode::OpFailed, "the result would have two columns with the name \"f_sum\""));
  });
  /* these two only look alike */
  run("j", "f_sum", "", {"f", "f_sum"}, [](CollBench &b) {
    b.run_ok();
    UT_CHECK(value(b.coll(0), "f_sum") == 5 && value(b.coll(0), "f_sum_sum") == 12);
  });
  /* the empty name is a name for a column, and for nothing else */
  run("j", "", "", {""}, [](CollBench &b) {
    b.run_ok();
    UT_CHECK(value(b.coll(0), "_sum") == 12 && value(b.coll(0), "count") == 2);
  });
}

void test_before()
{
  CollBench b;
  b.table = &aggregate_table();
  const auto use = [&](const Names &first, const Names &own) {
    DefMaker d(*b.table, "d1");
    std::string before = "none";
    for (const char *name : first) {
      before = d.add("column_name.add", {{"before", before}, {"name", text_value(name)}});
    }
    const std::string rows = d.add("cell.rows", {{"items", cell_list({{1, 1, 5, 2}, {2, 1, 7, 3}})}});
    d.out("coll", d.add("aggregate", {{"items", rows}, {"before", before}, {"by", ""}, {"columns", name_list(own)}}));
    use_defs(b, {&d});
  };
  use({"f"}, {"j"});
  b.run_ok();
  UT_CHECK(value(b.coll(0), "f_sum") == 5 && value(b.coll(0), "j_sum") == 12);
  use({"f"}, {"f"});
  UT_CHECK(!b.attempt());
}

void test_refusals()
{
  const std::vector<Cell> cells = {{1, 1, 5, 2, 0, "a"}, {2, 1, 7, 3, 0, "b"}};
  UT_CHECK(has(error_of(cells, "nothing", {}), "\"nothing\"") && has(error_of(cells, "", {"nothing"}), "\"nothing\""));
  UT_CHECK(has(error_of(cells, "", {"f", "s"}), "\"s\""));
  UT_CHECK(has(error_of(cells, "f", {}),
               "has values of the type float. Rows can be put together by a text or a whole number"));
  UT_CHECK(has(error_of(cells, "b", {}), "has values of the type bool"));
  UT_CHECK(has(error_of(cells, "", {"b"}), "\"b\""));
  /* the sum of the numbers, and that of their squares */
  UT_CHECK(has(error_of({{1, 0, 0, 1e308}, {2, 0, 0, 1e308}}, "", {"f"}),
               "the numbers of the column \"f\" are too large to add up"));
  UT_CHECK(has(error_of({{1, 0, 0, 1e200}, {2, 0, 0, -1e200}}, "", {"f"}), "are too large to add up"));
  Random random(37);
  for (int round = 0; round < 20; round++) { /* the first mean is off, and the square of that is infinite too */
    UT_CHECK(has(error_of(random_cells(random, 7, 1, 1e200, 1e200), "", {"f"}), "are too large to add up"));
  }
}

/* ---- Ids and draw keys ---- */

void test_ids()
{
  const std::vector<Cell> cells = {{1, 1, 0, 2, 0, "1"}, {2, 2, 0, 3, 0, "2"}, {3, 5, 0, 3, 0, "5"}};
  const std::vector<Cell> fewer = {{9, 5, 0, 7, 0, "5"}, {8, 1, 0, 2, 0, "1"}};
  for (const char *by : {"i", "s"}) {
    SumBench all(cells, by, {"f"}), some(fewer, by, {"f"});
    const Collection &a = all.made(), &b = some.made();
    /* both follow from the value alone */
    for (const auto &[x, y] : {std::pair(0, 0), std::pair(2, 1)}) {
      UT_CHECK((*a.ids())[x] == (*b.ids())[y] && (*a.draw_keys())[x] == (*b.draw_keys())[y]);
    }
    UT_CHECK((*a.draw_keys())[0] != (*a.draw_keys())[1] && (*a.ids())[0] != (*a.ids())[1]);
  }
  SumBench whole(cells, "i", {}), text(cells, "s", {}), one(cells, "", {});
  UT_CHECK((*whole.made().draw_keys())[0] != (*text.made().draw_keys())[0]);
  UT_CHECK((*one.made().draw_keys())[0] != (*text.made().draw_keys())[0]);
  UT_CHECK(!((*one.made().draw_keys())[0] == Hash128()));

  /* at another depth all ids are others, and nothing else is */
  CollBench b;
  b.table = &aggregate_table();
  DefMaker d(*b.table, "d1");
  const std::string rows = d.add("cell.rows", {{"items", cell_list(cells)}});
  d.out("coll", add_aggregate_of(d, rows, "s", {"f"}));
  d.out("coll", add_aggregate_of(d, rows, "i", {"f"}));
  use_two_depths(b, d, {"coll", "coll"});
  b.run_ok();
  UT_CHECK(same_but_ids(b.coll(0), b.coll(2)) && same_but_ids(b.coll(1), b.coll(3)));
}

/* ---- Hashes ---- */

const char *const kHashes[] = {
    "bf2257f412f7bfec29052b8939eaad31",
};

std::vector<std::string> all_hashes()
{
  Hasher128 h(ident::tag::TestOnly);
  Random random(35);
  for (int round = 0; round < 6; round++) {
    const std::vector<Cell> cells = random_cells(random, 700, 12, round % 2 ? 4e9 : 0, 10);
    for (const char *by : {"", "i", "s"}) {
      SumBench b(cells, by, {"f", "g", "j"});
      b.run_ok();
      h.h128(b.r.outputs[0].content_hash());
    }
  }
  string text;
  append_hash(text, h.finish());
  return {text.c_str()};
}

void test_hashes()
{
  const std::vector<std::string> got = all_hashes();
  for (size_t i = 0; i < std::size(kHashes); i++) {
    UT_CHECK(is_text(got[i], kHashes[i]));
  }
}

void print_times()
{
  Random random(36);
  const std::vector<Cell> cells = random_cells(random, 40000, 3, 10, 5);
  OpTimer timer("aggregate", aggregate_table());
  for (const char *by : {"", "s", "i"}) {
    DefMaker d(timer.table(), "d1");
    const std::string rows = d.add("cell.rows", {{"items", cell_list(cells)}});
    const std::string made = d.add("timed", {{"items", rows}, {"by", by}, {"columns", name_list({"f", "g", "j", "i"})}});
    d.out("coll", made);
    timer.print(d, made, by[0] ? by : "all rows");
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
  test_against_plain();
  test_order_of_ids();
  test_orders();
  test_by_hand();
  test_large_numbers();
  test_few_rows();
  test_many_groups();
  test_names();
  test_before();
  test_refusals();
  test_ids();
  test_hashes();
  return ut_test_end();
}
