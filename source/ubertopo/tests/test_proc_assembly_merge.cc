/* assembly.merge (docs/plans/2026-12-29-one-line-object.md): the tables and their order, the same result as with
 * assembly.table and assembly.add, parts attached across both, the keys of copies, every error, and the limits.
 * test_shape_mast_wires.cc has a power line that uses it. */

#include "support/proc_merge.h"

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

const OpTable &ops()
{
  static const OpTable table = [] {
    OpTable t = key_table();
    string why;
    UT_CHECK(add_assembly_table(t, why) && add_assembly_merge(t, why));
    return t;
  }();
  return table;
}
struct MergeBench : KeyBench {
  explicit MergeBench(const std::vector<const DefMaker *> &defs)
  {
    table = &ops();
    use_defs(*this, defs);
  }
};
DefMaker def(const char *label = "d1")
{
  return DefMaker(ops(), label);
}

constexpr const char *kTables[] = {"lamps", "cameras", "arms", "masts"};

std::string add_mast(DefMaker &d)
{
  return add_mast_tables(d, add_masts(d, add_origin(d)));
}
std::string names_of(const AssemblyTables &parts)
{
  std::string out;
  for (int t = 0; t < parts.size(); t++) {
    out += std::string(t ? ", " : "") + parts.name(t).c_str() + " " + std::to_string(parts.items(t).size());
  }
  return out;
}

/* ---- The result ---- */

void test_tables()
{
  DefMaker d = def();
  const std::string first = add_mast(d), second = add_copies(d, add_mast(d), add_row(d, 3));
  d.out("assembly", first);
  d.out("assembly", second);
  d.out("assembly", add_joined_parts(d, first, second, "row "));
  /* the same, table by table */
  std::string by_hand = first;
  for (const char *name : kTables) {
    by_hand = d.add("assembly.add", {{"before", by_hand},
                                     {"name", text_value((std::string("row ") + name).c_str())},
                                     {"items", add_table_of(d, second, name)}});
  }
  d.out("assembly", by_hand);
  MergeBench b({&d});
  b.run_ok();
  const AssemblyTables &parts = b.tables(2);
  UT_CHECK(is_text(names_of(parts),
                   "lamps 1, cameras 1, arms 1, masts 1, row lamps 3, row cameras 3, row arms 3, row masts 3"));
  for (int t = 0; t < 8; t++) {
    UT_CHECK(parts.tables()[t].items.get() == b.tables(t / 4).tables()[t % 4].items.get());
  }
  UT_CHECK(b.r.outputs[2].content_hash() == b.r.outputs[3].content_hash());
  UT_CHECK(reports_text(parts) == "");
  b.run_ok();
  UT_CHECK(b.r.stats.op_runs == 0);
}

/* The parent of the arm is in the other assembly, so only the result has no part without a parent. */
void test_attached_across()
{
  DefMaker d = def();
  const Masts m = add_masts(d, add_origin(d));
  const std::string upper = add_tables(d, {{"lamps", m.lamps}, {"cameras", m.cameras}, {"arms", m.arms}});
  const std::string lower = add_tables(d, {{"masts", m.masts}});
  d.out("assembly", upper);
  d.out("assembly", add_joined_parts(d, upper, lower));
  MergeBench b({&d});
  b.run_ok();
  UT_CHECK(reports_text(b.tables(0)) != "" && reports_text(b.tables(1)) == "");
}

/* Copies of the result and a merge of copies both have the key of their row on each part, and every parent. */
void test_copies()
{
  DefMaker line = def("d1");
  const std::string rows = line.in("coll");
  const std::string first = add_mast(line), second = add_mast(line);
  line.out("assembly", add_copies(line, add_joined_parts(line, first, second, "b "), rows));
  line.out("assembly", add_joined_parts(line, add_copies(line, first, rows), add_copies(line, second, rows), "b "));
  DefMaker d = def("d2");
  const std::string places = add_places(d, {{"a", 0, 0}, {"", 5, 0}, {"b", 10, 0}});
  const auto both = d.group("d1", 2, {places});
  d.out("coll", places);
  d.out("assembly", both[0]);
  d.out("assembly", both[1]);
  MergeBench b({&line, &d});
  b.run_ok();
  PartKeys want;
  for (int output = 1; output < 3; output++) {
    for (int t = 0; t < 8; t++) {
      UT_CHECK(add_part_keys(b.tables(output).items(t), b.coll(0), want));
      UT_CHECK(b.tables(output).items(t).size() == 3);
    }
  }
  UT_CHECK(is_text(wrong_keys(b.r.copy_row_keys, want), ""));
  UT_CHECK(reports_text(b.tables(1)) == "" && reports_text(b.tables(2)) == "");
}

/* ---- Errors ---- */

void test_errors()
{
  const auto fails = [](const DefMaker &d, const char *message) {
    return MergeBench({&d}).fails(ErrorCode::OpFailed, message);
  };
  {
    DefMaker d = def();
    d.out("assembly", add_joined_parts(d, add_mast(d), add_mast(d)));
    UT_CHECK(fails(d, "assembly.merge: first and second both have a table \"lamps\"; set prefix, which is put before the "
                      "names of second, for example to \"b \""));
  }
  {
    DefMaker d = def();
    const std::string two = add_joined_parts(d, add_mast(d), add_mast(d), "b ");
    d.out("assembly", add_joined_parts(d, two, add_mast(d), "b "));
    UT_CHECK(fails(d, "the table \"lamps\" of second gets the name \"b lamps\", but first has a table with this name; use "
                      "another prefix"));
  }
  /* a shared part is reported before the names, as another prefix wouldn't help */
  for (const char *prefix : {"", "b "}) {
    DefMaker d = def();
    const std::string one = add_mast(d);
    d.out("assembly", add_joined_parts(d, one, one, prefix));
    UT_CHECK(fails(d, "is in both, in row 0 of the table \"lamps\" of first and in row 0 of the table \"lamps\" of second; "
                      "an assembly can have each part only once"));
  }
  OpTable bare;
  string why;
  UT_CHECK(!add_assembly_merge(bare, why) && std::string(why.c_str()).find("assembly") != std::string::npos);
}

/* ---- Limits ---- */

/** 2 to the power of @p doublings tables without rows. */
std::string add_many(DefMaker &d, int doublings)
{
  const std::string none = add_filter(d, add_instances(d, add_origin(d), add_part(d, 1, {})), "key", "no such key");
  std::string all = add_tables(d, {{"t", none}});
  for (int i = 0; i < doublings; i++) {
    all = add_joined_parts(d, all, all, std::string(1, char('a' + i)));
  }
  return all;
}

void test_limits()
{
  static_assert(kMostMergedTables == 1 << 12);
  {
    DefMaker d = def();
    d.out("assembly", add_many(d, 12));
    MergeBench b({&d});
    b.run_ok();
    UT_CHECK(b.tables(0).size() == kMostMergedTables);
  }
  {
    DefMaker d = def();
    d.out("assembly", add_many(d, 13));
    UT_CHECK(MergeBench({&d}).fails(ErrorCode::OpFailed, "first has 4096 tables and second has 4096, but the result can "
                                                         "have at most 4096"));
  }
  for (const int length : {kMostMergedName - 5, kMostMergedName - 4}) {
    DefMaker d = def();
    d.out("assembly", add_joined_parts(d, add_box(d), add_box(d), std::string(size_t(length), 'x')));
    MergeBench b({&d});
    UT_CHECK(length + 5 == kMostMergedName ? b.attempt() :
                                             b.fails(ErrorCode::OpFailed, "with prefix, the name of the table \"boxes\" "
                                                                          "of second has more than 4096 bytes"));
  }
  for (const int most : {8, 7}) {
    DefMaker d = def();
    d.out("assembly", add_joined_parts(d, add_mast(d), add_mast(d), "b "));
    MergeBench b({&d});
    b.options.limits.max_ids = most;
    UT_CHECK(most == 8 ? b.attempt() : b.fails(ErrorCode::OpFailed, "assembly.merge: more than 7 rows"));
  }
}

} // namespace

int main()
{
  test_tables();
  test_attached_across();
  test_copies();
  test_errors();
  test_limits();
  return ut_test_end();
}
