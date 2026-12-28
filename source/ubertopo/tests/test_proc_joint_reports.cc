/* What read_assembly() says about joints and about loops of parts (docs/plans/2026-12-28-small-site/ops.md, "Loops").
 *
 *   test_proc_joint_reports            the tests
 *   test_proc_joint_reports --measure  times of loops and chains */

#include "support/proc_joints.h"
#include "support/proc_op_times.h"

#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

/** Whether the report @p number has exactly this text. */
bool says(const std::vector<const Collection *> &items, int number, const std::string &want)
{
  AssemblyList list;
  string why;
  UT_CHECK(read_assembly(tables_of(items), list, why) && int(list.reports.size()) > number);
  return int(list.reports.size()) > number && is_text(list.reports[number].text.c_str(), want.c_str());
}
std::string row_text(const Collection &items, int row)
{
  string out;
  append_row(out, *items.ids(), row);
  return out.c_str();
}

/** Poles, arms on a joint, and insulators that are attached to the arms. */
struct Line {
  Collection poles, arms, insulators;
};
Line make_line(const char *kind = "revolute")
{
  DefMaker d(placement_table(), "d1");
  const std::string poles = add_instances(d, add_stations(d, kLine), add_part(d, 1, kPoleConnectors));
  const std::string seats = add_instances(d, add_connectors(d, poles, "seat"), add_part(d, 2, kArmConnectors));
  const std::string arms =
      add_joint(d, seats, poles, "base", 60, {{"type", kind}, {"most", number(110)}, {"name", text_value("left")}});
  const std::string ends = add_filter(d, add_connectors(d, arms), kConnectorKindColumn, "insulator");
  const std::string insulators = add_instances(d, ends, add_part(d, 3, kInsulatorConnectors));
  for (const std::string &items : {poles, arms, add_mate(d, insulators, arms, "foot")}) {
    d.out("coll", items);
  }
  PlaceBench b({&d});
  b.run_ok();
  return Line{b.coll(0), b.coll(1), b.coll(2)};
}

/* ---- Joints ---- */

void test_moved_and_changed()
{
  for (const char *kind : {"revolute", "slider"}) {
    const Line line = make_line(kind);
    UT_CHECK(is_text(reports_text({&line.poles, &line.arms, &line.insulators}), ""));

    /* the value was changed, but the arm stands where it was */
    const Collection other = with_numbers(line.arms, "mate_value", {60, 60.001, 60, 61});
    UT_CHECK(is_text(reports_text({&line.poles, &other, &line.insulators}), "1 apart: 1 3"));
    UT_CHECK(says({&line.poles, &other}, 0,
                  "t1: attached, but the two connectors don't meet, as the part or its parent was moved or resized "
                  "afterwards, or the value of the joint was changed: 2 rows, the first is " +
                      row_text(other, 1)));
    /* the arm was moved or turned */
    const Collection moved = with_frames(line.arms, 2, [](Frame f) {
      f.at[2] += 0.01;
      return f;
    });
    UT_CHECK(is_text(reports_text({&line.poles, &moved, &line.insulators}), "1 apart: 2\n2 apart: 4 5"));
    const Collection turned = with_frames(line.arms, 0, [](const Frame &f) { return compose(f, turned_by(1)); });
    UT_CHECK(is_text(reports_text({&line.poles, &turned}), "1 apart: 0"));
    /* another kind */
    const Collection fast = with_text(line.arms, "mate", {"fastened"});
    UT_CHECK(is_text(reports_text({&line.poles, &fast}), "1 apart: 0 1 2 3"));
  }
}

void test_limits()
{
  const Line line = make_line();
  const auto report = [&](const Collection &arms) { return reports_text({&line.poles, &arms}); };

  /* narrower limits, a value on a limit and one that was rounded past it */
  Collection arms = with_numbers(line.arms, "mate_max", {110, 60, 60 - 0.9e-9, 60 - 1.1e-9});
  UT_CHECK(is_text(report(arms), "1 limit: 3"));
  arms = with_numbers(line.arms, "mate_min", {60 + 0.9e-9, 60 + 1.1e-9, 70, -180});
  UT_CHECK(is_text(report(arms), "1 limit: 1 2"));
  arms = with_numbers(line.arms, "mate_max", {50});
  UT_CHECK(says({&line.poles, &arms}, 0,
                "t1: attached by a joint that can't have its value: 4 rows, the first is " + row_text(arms, 0) +
                    ", whose joint \"left\" has the value 60, but -180 to 50 degrees are allowed"));
  /* the least above the most, and no name */
  arms = with_text(with_numbers(line.arms, "mate_min", {-180, 111}), "mate_name", {""});
  UT_CHECK(is_text(report(arms), "1 limit: 1 3"));
  UT_CHECK(says({&line.poles, &arms}, 0,
                "t1: attached by a joint that can't have its value: 2 rows, the first is " + row_text(arms, 1) +
                    ", whose joint has the least value 111 and the most value 110, but the least can't be above the "
                    "most"));

  /* a changed value beyond the limit has both faults */
  arms = with_numbers(line.arms, "mate_value", {120});
  UT_CHECK(is_text(report(arms), "1 apart: 0 1 2 3\n1 limit: 0 1 2 3"));
  /* also without the parent, but not if the row isn't attached */
  UT_CHECK(is_text(reports_text({&arms}), "0 no parent: 0 1 2 3\n0 limit: 0 1 2 3"));
  const std::vector<PersistentId> poles = ids_of(line.poles, {-1, 1, -1, 3});
  UT_CHECK(is_text(report(with_refs(arms, "attached_to", poles)), "1 apart: 1 3\n1 limit: 1 3"));
  /* the numbers of a fastened part mean nothing */
  arms = with_text(with_numbers(line.arms, "mate_max", {-1000}), "mate", {"fastened", "revolute"});
  UT_CHECK(is_text(report(arms), "1 apart: 0 2\n1 limit: 1 3"));
  /* the largest numbers there are */
  arms = with_numbers(with_numbers(line.arms, "mate_value", {1.7e308}), "mate_max", {1.7e308});
  UT_CHECK(report(arms).find("1 apart: ") == 0 && report(arms).find("limit") == std::string::npos);
}

/* ---- Loops ---- */

/** @p items attached by `base` to the connector `inner` of the instances @p parents. */
Collection attached(const Collection &items, const std::vector<PersistentId> &parents)
{
  return with_text(with_refs(items, "attached_to", parents), "attached_connector", {"inner"});
}
/** The lines of reports_text() about loops. */
std::string loops_text(const std::vector<const Collection *> &items)
{
  const std::string all = reports_text(items);
  std::string out;
  for (size_t at = 0; at < all.size();) {
    const size_t end = std::min(all.find('\n', at), all.size());
    const std::string line = all.substr(at, end - at);
    out += line.find(" loop:") == std::string::npos ? "" : (out.empty() ? "" : "\n") + line;
    at = end + 1;
  }
  return out;
}

void test_loops_in_one_table()
{
  const Collection arms = make_line().arms;
  const auto of = [&](const std::vector<int> &parents) { return attached(arms, ids_of(arms, parents)); };
  const struct {
    std::vector<int> parents;
    const char *want;
  } cases[] = {
      {{-1, 0, 1, 2}, ""}, /* a chain, down and up */
      {{1, 2, 3, -1}, ""},
      {{0, 0, 1, 2}, "0 loop: 0"}, /* to itself, and what hangs on it isn't in the loop */
      {{1, 0, 1, 2}, "0 loop: 0 1"},
      {{3, 2, 1, 2}, "0 loop: 1 2"}, /* the walk comes to the loop from outside */
      {{1, 2, 0, 0}, "0 loop: 0 1 2"},
      {{1, 0, 3, 2}, "0 loop: 0 1 2 3"}, /* two loops */
      {{1, 2, 3, 0}, "0 loop: 0 1 2 3"},
      {{0, 1, 2, 3}, "0 loop: 0 1 2 3"},
  };
  for (const auto &c : cases) {
    const Collection items = of(c.parents);
    UT_CHECK(is_text(loops_text({&items}), c.want));
  }

  const auto last = [&](const Collection &items) {
    AssemblyList list;
    string why;
    UT_CHECK(read_assembly(tables_of({&items}), list, why) && list.reports.size() > 0);
    const AssemblyReport &report = list.reports[int(list.reports.size()) - 1];
    UT_CHECK(report.fault == AssemblyFault::Loop);
    return std::string(report.text.c_str());
  };
  const std::string start = "t0: attached to each other in a loop, so nothing says where they stand: ";
  Collection items = of({-1, 1, 1, 0});
  UT_CHECK(is_text(last(items), (start + row_text(arms, 1) + ", which is attached to itself").c_str()));
  items = of({3, 3, 1, 2});
  UT_CHECK(
      is_text(last(items), (start + "3 rows, the first is " + row_text(arms, 1) + "; the loop is " + row_text(arms, 1) +
                            " of \"t0\", " + row_text(arms, 3) + " of \"t0\", " + row_text(arms, 2) + " of \"t0\"")
                               .c_str()));
}

void test_loops_through_tables()
{
  DefMaker d(placement_table(), "d1");
  const std::string poles = add_instances(d, add_stations(d, kLine), add_part(d, 1, kPoleConnectors));
  for (int i = 0; i < 3; i++) {
    const std::string arms = add_instances(d, add_connectors(d, poles, "seat"), add_part(d, 2, kArmConnectors));
    d.out("coll", add_joint(d, arms, poles, "base", 10));
  }
  PlaceBench bench({&d});
  bench.run_ok();
  const Collection &gates = bench.coll(0), &posts = bench.coll(1), &walls = bench.coll(2);

  /* gate on post, post on wall, wall on gate; the others hang on one of the three */
  const std::vector<PersistentId> on_posts = ids_of(posts, {2, 2, 2, -1});
  const Collection gate = attached(gates, on_posts), wall = attached(walls, ids_of(gates, {-1, 0, 2, 0}));
  const Collection post = attached(posts, ids_of(walls, {1, -1, 1, 1}));
  UT_CHECK(is_text(loops_text({&gate, &post, &wall}), "0 loop: 0\n1 loop: 2\n2 loop: 1"));
  UT_CHECK(is_text(loops_text({&wall, &gate, &post}), "0 loop: 1\n1 loop: 0\n2 loop: 2"));
  /* without one of them there is no loop, but a missing parent */
  UT_CHECK(is_text(loops_text({&gate, &post}), ""));

  AssemblyList list;
  string why;
  UT_CHECK(read_assembly(tables_of({&gate, &post, &wall}), list, why));
  std::string loop;
  for (const AssemblyReport &r : list.reports) {
    if (r.table == 1 && r.fault == AssemblyFault::Loop) {
      loop = r.text.c_str();
    }
  }
  UT_CHECK(is_text(loop, ("t1: attached to each other in a loop, so nothing says where they stand: " +
                          row_text(posts, 2) + "; the loop is " + row_text(posts, 2) + " of \"t1\", " +
                          row_text(walls, 1) + " of \"t2\", " + row_text(gates, 0) + " of \"t0\"")
                             .c_str()));

  /* two tables */
  const Collection left = attached(gates, ids_of(posts, {1, 0, 3, -1})),
                   right = attached(posts, ids_of(gates, {3, 2, 1, 2}));
  UT_CHECK(is_text(loops_text({&left, &right}), "0 loop: 2\n1 loop: 3"));
}

/** A post that was only placed on a connector of a gate leaf, to which the leaf is then attached: the leaf hangs on the
 * post, and nothing says that the post hangs on the leaf. */
void test_placed_parts()
{
  const Line line = make_line();
  Collection placed = line.poles;
  placed = with_text(with_refs(placed, "connector_of", ids_of(line.arms, {0, 1, 2, 3})), "connector", {"inner"});
  UT_CHECK(is_text(loops_text({&placed, &line.arms}), ""));
}

/** @p count arms, of which @p parent(row) says to which one a row is attached. */
template <typename F> Collection many_arms(int count, const F &parent)
{
  DefMaker d(placement_table(), "d1");
  d.out("coll", add_instances(d, add_many_frames(d, count), add_part(d, 2, kArmConnectors)));
  PlaceBench b({&d});
  b.run_ok();
  Collection items = b.coll(0);
  std::vector<int> parents;
  for (int row = 0; row < count; row++) {
    parents.push_back(parent(row));
  }
  items = with_numbers(with_text(items, "mate_connector", {"base"}), "mate_offset", {0});
  return attached(items, ids_of(items, parents));
}

void test_long()
{
  constexpr int kCount = 100'000;
  const auto last_loop = [](const Collection &items) {
    AssemblyList list;
    string why;
    UT_CHECK(read_assembly(tables_of({&items}), list, why) && list.reports.size() > 0);
    return list.reports[int(list.reports.size()) - 1];
  };
  UT_CHECK(last_loop(many_arms(kCount, [](int row) { return row - 1; })).fault == AssemblyFault::ConnectorsApart);
  UT_CHECK(last_loop(many_arms(kCount, [](int row) { return row + 1 < kCount ? row + 1 : -1; })).fault ==
           AssemblyFault::ConnectorsApart);
  const AssemblyReport all = last_loop(many_arms(kCount, [](int row) { return (row + 1) % kCount; }));
  UT_CHECK(all.fault == AssemblyFault::Loop && int(all.rows.size()) == kCount);
  const std::string text = all.text.c_str();
  UT_CHECK(text.size() < 1000 && text.find(" and 99992 more") == text.size() - 15);
  /* half of them in loops of two, and the other half on one of those */
  const AssemblyReport pairs = last_loop(many_arms(kCount, [](int row) { return row < kCount / 2 ? row ^ 1 : 0; }));
  UT_CHECK(int(pairs.rows.size()) == kCount / 2);
}

/* ---- Times ---- */

void print_times()
{
  constexpr int kRuns = 15;
  const struct {
    const char *what;
    int (*parent)(int row, int count);
  } cases[] = {{"no parents", [](int, int) { return -1; }},
               {"to the row before", [](int row, int) { return row - 1; }},
               {"to the row after", [](int row, int count) { return row + 1 < count ? row + 1 : -1; }},
               {"one loop", [](int row, int count) { return (row + 1) % count; }}};
  for (const auto &c : cases) {
    for (const int count : {50'000, 100'000, 200'000, 400'000}) {
      const Collection items = many_arms(count, [&](int row) { return c.parent(row, count); });
      std::vector<double> times;
      for (int i = 0; i < kRuns; i++) {
        AssemblyList list;
        string why;
        const auto start = OpTimer::Clock::now();
        UT_CHECK(read_assembly(tables_of({&items}), list, why));
        times.push_back(OpTimer::ms_since(start));
      }
      const double ms = OpTimer::median(times);
      printf("  read_assembly, %7d parts, %-18s %8.2f ms, %6.0f ns for each\n", count, c.what, ms, ms * 1e6 / count);
    }
  }
}

} // namespace

int main(int argc, char **argv)
{
  if (argc == 2 && !strcmp(argv[1], "--measure")) {
    print_times();
    return ut_test_end();
  }
  test_moved_and_changed();
  test_limits();
  test_loops_in_one_table();
  test_loops_through_tables();
  test_placed_parts();
  test_long();
  return ut_test_end();
}
