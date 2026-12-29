/* assembly.table (docs/plans/2026-12-29-wires-between-copies.md, "The ops"): the table is the one that is in the
 * assembly, and the keys of copies (RunOptions::copy_row_keys) stay when a table is taken out, also in nested groups. */

#include "support/proc_copy_row_keys.h"
#include "support/proc_join_equal.h"

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

const OpTable &ops()
{
  static const OpTable table = [] {
    OpTable t = key_table();
    string why;
    UT_CHECK(add_assembly_table(t, why));
    return t;
  }();
  return table;
}
struct TableBench : KeyBench {
  explicit TableBench(const std::vector<const DefMaker *> &defs)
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

/* ---- One table ---- */

void test_same_table()
{
  DefMaker d = def();
  const std::string one = add_mast_tables(d, add_masts(d, add_origin(d), 25, 10));
  const std::string copies = add_copies(d, one, add_row(d, 3));
  d.out("assembly", one);
  d.out("assembly", copies);
  for (const std::string &parts : {one, copies}) {
    for (const char *name : kTables) {
      d.out("coll", add_table_of(d, parts, name));
    }
  }
  TableBench b({&d});
  b.run_ok();
  for (int which = 0; which < 2; which++) {
    const AssemblyTables &parts = b.tables(which);
    for (int t = 0; t < 4; t++) {
      UT_CHECK(view(parts.name(t)) == kTables[t]);
      UT_CHECK(b.r.outputs[2 + 4 * which + t].object() == parts.tables()[t].items.get());
    }
  }
  b.run_ok();
  UT_CHECK(b.r.stats.op_runs == 0);
}

/* An assembly of the tables that were taken out of another one is equal to it. */
void test_put_back()
{
  DefMaker d = def();
  const std::string copies = add_copies(d, add_mast_tables(d, add_masts(d, add_origin(d))), add_row(d, 2));
  std::vector<std::pair<const char *, std::string>> tables;
  for (const char *name : kTables) {
    tables.push_back({name, add_table_of(d, copies, name)});
  }
  d.out("assembly", copies);
  d.out("assembly", add_tables(d, tables));
  TableBench b({&d});
  b.run_ok();
  UT_CHECK(b.r.outputs[0].content_hash() == b.r.outputs[1].content_hash());
  UT_CHECK(reports_text(b.tables(1)) == "");
}

/** Takes the table @p name out of an assembly with the tables `t0`, `t1` ... */
DefMaker from_many(int tables, const char *name)
{
  DefMaker d = def();
  std::vector<std::string> names;
  for (int i = 0; i < tables; i++) {
    names.push_back("t" + std::to_string(i));
  }
  std::vector<std::pair<const char *, std::string>> all;
  for (const std::string &n : names) {
    all.push_back({n.c_str(), add_instances(d, add_origin(d), add_part(d, 1, {}))});
  }
  d.out("coll", add_table_of(d, add_tables(d, all), name));
  return d;
}

void test_errors()
{
  const auto fails = [](int tables, const char *name, const char *message) {
    const DefMaker d = from_many(tables, name);
    return TableBench({&d}).fails(ErrorCode::OpFailed, message);
  };
  UT_CHECK(fails(2, "T0", "assembly.table: the assembly has no table \"T0\"; it has \"t0\", \"t1\""));
  UT_CHECK(fails(1, "", "the assembly has no table \"\"; it has \"t0\""));
  UT_CHECK(fails(22, "x", "\"t18\", \"t19\" and 2 more"));
  const DefMaker last = from_many(22, "t21");
  TableBench b({&last});
  b.run_ok();
  UT_CHECK(b.coll(0).size() == 1);
  OpTable bare;
  string why;
  UT_CHECK(!add_assembly_table(bare, why) && std::string(why.c_str()).find("assembly") != std::string::npos);
}

/* ---- The keys of the copies ---- */

/* A group that copies a mast to its rows and gives one table, and another group around it that puts a sign on each arm.
 * The root uses both, the first one twice, and copies the result of a group again. */
void test_keys()
{
  DefMaker line = def("d1");
  const std::string at = line.in("coll");
  const std::string copies = add_copies(line, add_mast_tables(line, add_masts(line, add_origin(line))), at);
  line.out("coll", add_table_of(line, copies, "arms"));
  line.out("coll", add_table_of(line, copies, "masts"));
  line.out("assembly", copies);

  DefMaker outer = def("d2");
  const std::string rows = outer.in("coll");
  const auto inner = outer.group("d1", 3, {rows});
  outer.out("coll", inner[0]);
  outer.out("coll", add_table_of(outer, inner[2], "cameras"));
  outer.out("assembly", inner[2]);

  DefMaker d = def("d3");
  const std::string first = add_places(d, {{"a", 0, 0}, {"", 5, 0}, {"b", 10, 0}});
  const std::string second = add_places(d, {{"c", 0, 9}, {"d", 5, 9}});
  const std::string districts = add_places(d, {{"n", 0, 100}, {"s", 0, -100}});
  const auto one = d.group("d1", 3, {first}), two = d.group("d1", 3, {second}), deep = d.group("d2", 3, {first});
  const std::string again = add_copies(d, deep[2], districts);
  d.out("coll", first);
  d.out("coll", second);
  d.out("coll", districts);
  for (const std::string &items : {one[0], one[1], two[0], two[1], deep[0], deep[1]}) {
    d.out("coll", items);
  }
  d.out("coll", add_table_of(d, again, "lamps"));
  /* new parts on the parts of a table: assembly.place didn't make them, so they have no key */
  d.out("coll", add_instances(d, add_connectors(d, add_table_of(d, one[2], "arms"), "axle"), add_part(d, 7, {})));

  TableBench b({&line, &outer, &d});
  b.run_ok();
  PartKeys want;
  const int places[] = {0, 0, 1, 1, 0, 0, 2};
  for (int i = 0; i < 7; i++) {
    UT_CHECK(add_part_keys(b.coll(3 + i), b.coll(places[i]), want));
  }
  UT_CHECK(want.size() == 2u * 4 + 2 * 2 + 6);
  for (const PersistentId &id : b.coll(10).ids()->all()) {
    UT_CHECK(!b.r.copy_row_keys.find(id));
  }
  UT_CHECK(is_text(wrong_keys(b.r.copy_row_keys, want), ""));
  /* the option changes nothing else */
  TableBench plain({&line, &outer, &d});
  plain.options.copy_row_keys = false;
  plain.run_ok();
  UT_CHECK(is_text(run_difference(b, plain), ""));
}

} // namespace

int main()
{
  test_same_table();
  test_put_back();
  test_errors();
  test_keys();
  return ut_test_end();
}
