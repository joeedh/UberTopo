/* The proof graph of plan 3, the openings of a facade, from the texts in data/proc and without coredcc
 * (docs/plans/2026-12-23-evaluator-core/proof.md). test_dcc_proc_facade makes the same graph in a document.
 *
 *   test_proc_facade             compares with data/proc/facade.expected.txt, and checks the records
 *   test_proc_facade --hashes    prints that file, after an edit
 *   test_proc_facade --print     prints the records, for people
 *   test_proc_facade --times     measures; nothing is compared with a limit */

#include "support/proc_facade.h"
#include "support/proc_sizes.h"

#include <cstring>

using namespace ubertopo::test;

namespace {

using Kind = ValueSlot::Kind;

/* The definitions of facade.graph.txt, in the order in which they are needed. */
constexpr const char *kGrid = "d1", *kFacade = "d2";
constexpr int64_t kWalls = 101, kLayout = 105, kPick = 106;
/* The inputs of the root. */
constexpr int kSeed = 0, kLevel = 1;

const char *const kGridOps[] = {"math.mul", "column.math", "column.floor", "series.each", "attr.join"};

struct Facade : Bench {
  explicit Facade(const std::string &text = read_file("facade.graph.txt"))
  {
    table = &facade_table();
    use(text);
  }
  /** The values of the file. */
  void load()
  {
    Error error;
    const std::string text = read_file("facade.values.txt");
    if (!read_values(text, program, *table, layout, hash_graph_text(read_file("facade.graph.txt")), Limits(), values, error)) {
      fprintf(stderr, "%s\n", error.describe().c_str());
      UT_CHECK(false);
      exit(1);
    }
  }
  /** Runs with this level, and gives the lines of facade.expected.txt for it. */
  std::string level(int v)
  {
    values.inputs[kLevel] = whole(v);
    run_ok();
    return facade_hashes(r, v);
  }
};

struct WallEntry {
  int64_t key;
  bool party;
  double width;
  int64_t storeys;
};
const std::vector<WallEntry> kPlanWalls = {{1, false, 10, 2}, {2, true, 8, 2}, {3, false, 1.2, 3}, {4, false, 6.8, 1}};

Value wall_values(const std::vector<WallEntry> &walls)
{
  const OpTable &t = facade_table();
  const TypeId type = t.find_type("wall");
  const auto &list = t.type(type)->list;
  ListBuilder b(list);
  for (const WallEntry &w : walls) {
    Value v[4];
    v[0] = whole(w.key);
    v[1].type = list->fields[1].type;
    v[1].i = w.party ? 1 : 0;
    v[2] = number(w.width);
    v[3] = whole(w.storeys);
    b.append(v);
  }
  return list_value(type, b.finish());
}

/* ---- The files ---- */

std::string all_hashes(Facade &f)
{
  std::string out = f.level(1);
  check_openings(f.r);
  out += f.level(0);
  check_walls(f.r);
  return out;
}

void test_files()
{
  const std::string graph = read_file("facade.graph.txt"), expected = read_file("facade.expected.txt");
  Facade f;
  f.load();
  UT_CHECK(view(write_graph(f.program, *f.table, f.layout).text) == graph);
  UT_CHECK(view(write_values(f.program, *f.table, f.layout, f.values, hash_graph_text(graph))) ==
           read_file("facade.values.txt"));
  UT_CHECK(f.r.dropped.size() == 0);

  const std::string got = all_hashes(f);
  if (got != expected) {
    fprintf(stderr, "wanted:\n%sgot:\n%s", expected.c_str(), got.c_str());
  }
  UT_CHECK(got == expected);

  /* strict runs, with the cache of the fast ones, and then without any */
  f.options.tier = RunTier::Strict;
  UT_CHECK(all_hashes(f) == expected);
  Facade g;
  g.load();
  g.options.tier = RunTier::Strict;
  std::string again = g.level(1);
  g.cache.clear();
  again += g.level(0);
  UT_CHECK(again == expected && g.hits("filter") == 0);

  /* the walls of the files are those of the plan */
  Facade h;
  h.load();
  h.set(kFacade, kWalls, wall_values(kPlanWalls));
  UT_CHECK(view(write_values(h.program, *h.table, h.layout, h.values, hash_graph_text(graph))) ==
           read_file("facade.values.txt"));
}

/* ---- The level ---- */

void test_level()
{
  Facade f;
  f.load();
  f.level(0);
  /* the switch is in the facade, so what is behind it doesn't run at any depth */
  for (const char *op : kGridOps) {
    UT_CHECK(f.runs(op) == 0 && f.hits(op) == 0);
  }
  UT_CHECK(f.runs("random.pick") == 0 && f.hits("random.pick") == 0);
  /* an id names the depth of its node, so the three facades share no result */
  UT_CHECK(f.runs("filter") == kFacades && f.hits("filter") == 0);

  f.level(1);
  UT_CHECK(f.hits("filter") == kFacades && f.runs("random.pick") == kFacades && f.runs("series.each") == 2 * kFacades);
  f.run_ok();
  UT_CHECK(f.r.stats.op_runs == 0);
  /* and back: the cache has it all */
  f.level(0);
  UT_CHECK(f.r.stats.op_runs == 0 && f.hits("random.pick") == 0);
}

/* ---- The walls ---- */

/** For each facade, whether it has all openings of @p before, with their windows. */
bool all_keep(const std::vector<std::map<PersistentId, std::string>> &before, const RunResult &r)
{
  bool all = true;
  for (int i = 0; i < kFacades; i++) {
    all = all && keeps_windows(before[i], windows_by_id(records_of(r, i)));
  }
  return all;
}

void test_walls()
{
  Facade f;
  f.load();
  f.level(1);
  std::vector<std::map<PersistentId, std::string>> before;
  for (int i = 0; i < kFacades; i++) {
    before.push_back(windows_by_id(records_of(f.r, i)));
  }
  /* a wall before the first one, with 2 bays and 2 storeys */
  std::vector<WallEntry> walls = kPlanWalls;
  walls.insert(walls.begin(), {9, false, 7.5, 2});
  f.set(kFacade, kWalls, wall_values(walls));
  f.run_ok();
  UT_CHECK(records_of(f.r, 0).size() == 11 && all_keep(before, f.r));
  /* the others in another order */
  std::swap(walls[1], walls[4]);
  f.set(kFacade, kWalls, wall_values(walls));
  f.run_ok();
  UT_CHECK(records_of(f.r, 0).size() == 11 && all_keep(before, f.r));
  /* one more storey on the first wall: 3 openings more */
  walls = kPlanWalls;
  walls[0].storeys = 3;
  f.set(kFacade, kWalls, wall_values(walls));
  f.run_ok();
  UT_CHECK(records_of(f.r, 0).size() == 10 && all_keep(before, f.r));
  /* another key makes other openings */
  walls = kPlanWalls;
  walls[0].key = 11;
  f.set(kFacade, kWalls, wall_values(walls));
  f.run_ok();
  UT_CHECK(records_of(f.r, 0).size() == 7 && !all_keep(before, f.r));
}

/* ---- T8: the depth of a group isn't part of a draw ---- */

/** The root as a group in another root, which has a second instance of the facade too. */
std::string wrapped(std::string text)
{
  const std::string root = "def d5 root", end = "end\n";
  UT_CHECK(text.find(root) != std::string::npos && text.compare(text.size() - end.size(), end.size(), end) == 0);
  text.replace(text.find(root), root.size(), "def d5 group");
  text.replace(text.size() - end.size(), end.size(), R"(def d6 root
  in 1 int "seed"
  in 2 int "level"
  out 3 coll "facade"
  out 4 coll "floor"
  out 5 coll "tower"
  out 6 coll "again"
  node 101 group d5
    1 = in 1
    2 = in 2
  node 102 group d2
    1 = in 1
    2 = in 2
  result 3 = 101 3
  result 4 = 101 4
  result 5 = 101 5
  result 6 = 102 3
end
)");
  return text;
}

void test_depths()
{
  Facade f, g(wrapped(read_file("facade.graph.txt")));
  f.load();
  copy_values(f, g);
  std::set<std::string> different;
  for (int seed = 0; seed < 20; seed++) {
    f.values.inputs[kSeed] = g.values.inputs[kSeed] = whole(seed);
    f.level(1);
    g.level(1);
    UT_CHECK(g.r.outputs.size() == kFacades + 1);
    const std::string picks = column_text(records_of(f.r, 0), "window");
    std::set<PersistentId> ids;
    for (int i = 0; i < kFacades; i++) {
      UT_CHECK(column_text(records_of(f.r, i), "window") == picks);
      const IdArrayPtr rows = records_of(f.r, i).ids();
      ids.insert(rows->all().begin(), rows->all().end());
    }
    for (int i = 0; i <= kFacades; i++) {
      const Collection &c = records_of(g.r, i);
      UT_CHECK(column_text(c, "window") == picks);
      ids.insert(c.ids()->all().begin(), c.ids()->all().end());
    }
    UT_CHECK(ids.size() == 7 * (2 * kFacades + 1));
    different.insert(picks);
  }
  UT_CHECK(different.size() > 10);
}

/* ---- The size of the cache ---- */

/** The plan's four walls, again and again. */
std::vector<WallEntry> many_walls(int walls)
{
  std::vector<WallEntry> entries;
  for (int i = 0; i < walls; i++) {
    entries.push_back(kPlanWalls[i % 4]);
    entries.back().key = i + 1;
  }
  return entries;
}

/** Of the cache after a run with that many walls. */
Size facade_size(int walls)
{
  Facade f;
  f.load();
  f.set(kFacade, kWalls, wall_values(many_walls(walls)));
  f.level(1);
  return measure(f);
}

void test_size()
{
  /* measured 1.00 for each; 1.62 and 1.80 with 4 and 100 walls when each table counted the columns that it shares with
   * others */
  for (const int walls : {4, 100, 1000}) {
    const Size size = facade_size(walls);
    UT_CHECK(good_size("the cache of the facade", size) && std::abs(size.counted - size.real) < size.real / 50);
  }
}

/* ---- By hand ---- */

void print_records()
{
  Facade f;
  f.load();
  for (int level : {1, 0}) {
    f.level(level);
    for (int i = 0; i < kFacades; i++) {
      const Collection &c = records_of(f.r, i);
      printf("level %d, %s: %d rows\n", level, kFacadeNames[i], c.size());
      for (const Collection::Column &column : c.columns()) {
        printf("  %-18s %s\n", column.name.c_str(), column_text(c, column.name.c_str()).c_str());
      }
    }
  }
}

void line(const char *what, double ms, const Facade &f)
{
  printf("  %-44s %10.4f ms, %4d ops run, %4d found\n", what, ms, int(f.r.stats.op_runs), int(f.r.stats.cache_hits));
}

void times(int walls, int rounds)
{
  std::vector<WallEntry> entries = many_walls(walls);
  const Value list = wall_values(entries);
  entries[0].width = 13;
  const Value wider = wall_values(entries);

  Facade f;
  f.load();
  f.set(kFacade, kWalls, list);
  f.values.inputs[kLevel] = whole(1);
  const auto first = [&] {
    f.cache.clear();
    f.run_ok();
  };
  first();
  printf("%d walls, %d openings in each of 3 facades\n", walls, records_of(f.r, 0).size());
  line("the first run", median_ms(rounds, first), f);
  line("nothing changed", median_ms(rounds, [&] { f.run_ok(); }), f);
  /* each round changes to a value that the cache doesn't have */
  int round = 0;
  const auto changed = [&](const char *what, const auto &change) {
    f.cache.clear();
    f.run_ok();
    line(what, median_ms(rounds, [&] {
           change(++round);
           f.run_ok();
         }), f);
  };
  changed("another seed", [&](int i) { f.values.inputs[kSeed] = whole(1000 + i); });
  changed("another sill", [&](int i) { f.set(kFacade, kLayout, number(0.9 + i * 1e-3), Kind::Input, 5); });
  changed("another module", [&](int i) { f.set(kFacade, kLayout, number(3 + i * 1e-6), Kind::Input, 2); });
  changed("the first wall wider", [&](int i) {
    entries[0].width = 13 + i * 1e-3;
    f.set(kFacade, kWalls, wall_values(entries));
  });
  f.set(kFacade, kWalls, wider);
  f.run_ok();
  round = 0;
  line("from level 1 to 0 and back, both known", median_ms(rounds, [&] {
         f.level(0);
         f.level(1);
       }), f);
}

} // namespace

int main(int argc, char **argv)
{
  if (argc == 2 && !strcmp(argv[1], "--hashes")) {
    Facade f;
    f.load();
    printf("%s", all_hashes(f).c_str());
    return ut_test_end();
  }
  if (argc == 2 && !strcmp(argv[1], "--print")) {
    print_records();
    return ut_test_end();
  }
  if (argc == 2 && !strcmp(argv[1], "--times")) {
    times(4, 501);
    times(1000, 21);
    for (int walls : {4, 100, 1000}) {
      print(("the cache with " + std::to_string(walls) + " walls").c_str(), facade_size(walls));
    }
    return ut_test_end();
  }
  test_files();
  test_level();
  test_walls();
  test_depths();
  test_size();
  return ut_test_end();
}
