/* The type `assembly` and the op assembly.add (docs/plans/2026-12-24-barriers-and-power-lines/ops.md): the tables, the
 * refusals, groups, saved state and the saved form.
 *
 *   test_proc_assembly_type           all tests
 *   test_proc_assembly_type --hashes  prints the hashes that every compiler has to give, after a change */

#include "support/proc_building.h"
#include "support/proc_placements.h"
#include "support/proc_sizes.h"
#include "support/shape_saved.h"

#include "ubertopo/proc/text/text.h"

#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

const OpTable &assembly_table()
{
  static const OpTable table = [] {
    OpTable t = placement_table();
    string why;
    UT_CHECK(add_assembly_ops(t, why));
    UT_CHECK(t.add_feedback(t.find_type(kAssemblyType), why) >= 0);
    return t;
  }();
  return table;
}

std::string add_table(DefMaker &d, const std::string &before, const char *name, const std::string &items)
{
  std::map<std::string, From> given = {{"name", text_value(name)}, {"items", items}};
  if (!before.empty()) {
    given.emplace("before", before);
  }
  return d.add("assembly.add", given);
}

struct TypeBench : PlaceBench {
  TypeBench()
  {
    table = &assembly_table();
  }
  explicit TypeBench(const std::vector<const DefMaker *> &defs) : TypeBench()
  {
    use_defs(*this, defs);
  }
  const AssemblyTables &tables(int output) const
  {
    UT_CHECK(r.outputs[output].type() == table->find_type(kAssemblyType));
    return static_cast<const AssemblyTables &>(*r.outputs[output].object());
  }
};

/* Poles, arms that are attached to them, and insulators, of which the last table has no rows if @p none. */
std::string add_line(DefMaker &d, bool none = false)
{
  const Assembly a = add_mated_assembly(d, add_stations(d, kLine));
  const std::string last = none ? add_filter(d, a.insulators, kConnectorKindColumn, "nothing") : a.insulators;
  return add_table(d, add_table(d, add_table(d, "", "poles", a.poles), "arms", a.arms), "insulators", last);
}

/* `poles 4, arms 4` */
std::string names_text(const AssemblyTables &tables)
{
  std::string out;
  for (int i = 0; i < tables.size(); i++) {
    out += (i > 0 ? ", " : "") + std::string(tables.name(i).c_str()) + " " + std::to_string(tables.items(i).size());
  }
  return out;
}

/* ---- The op ---- */

void test_tables()
{
  DefMaker d(assembly_table(), "d1");
  const Assembly a = add_mated_assembly(d, add_stations(d, kLine));
  const std::string poles = add_table(d, "", "poles", a.poles);
  d.out("coll", a.poles);
  d.out("assembly", poles);
  d.out("assembly", add_table(d, poles, "arms", a.arms));
  d.out("assembly", add_table(d, add_table(d, "", "arms", a.arms), "poles", a.poles));
  d.out("assembly", add_line(d, true));
  d.out("assembly", d.add("switch.assembly", {{"choice", flag_value(true)}, {"no", poles}, {"yes", add_line(d)}}));
  TypeBench b({&d});
  b.run_ok();
  UT_CHECK(is_text(names_text(b.tables(1)), "poles 4") && is_text(names_text(b.tables(2)), "poles 4, arms 4"));
  UT_CHECK(is_text(names_text(b.tables(3)), "arms 4, poles 4"));
  UT_CHECK(is_text(names_text(b.tables(4)), "poles 4, arms 4, insulators 0"));
  UT_CHECK(is_text(names_text(b.tables(5)), "poles 4, arms 4, insulators 8"));
  UT_CHECK(b.tables(5).row_count() == 16);
  /* the table isn't copied */
  UT_CHECK(&b.tables(1).items(0) == &b.coll(0) && &b.tables(2).items(0) == &b.coll(0));
  /* the order is part of the value */
  UT_CHECK(!(b.r.outputs[2].hash() == b.r.outputs[3].hash()));

  /* the reader for hosts takes it */
  const Vector<AssemblyTable, 1> views = b.tables(5).views();
  AssemblyList list;
  string why;
  UT_CHECK(read_assembly({views.data(), views.size()}, list, why) && list.instances.size() == 16);
  UT_CHECK(list.reports.size() == 0 && list.instances[4].parent_at == 0);
}

void test_refusals()
{
  const auto refuses = [](const std::function<std::string(DefMaker &, const Assembly &)> &make, const char *part) {
    DefMaker d(assembly_table(), "d1");
    d.out("assembly", make(d, add_mated_assembly(d, add_stations(d, kLine))));
    return TypeBench({&d}).fails(ErrorCode::OpFailed, part);
  };
  UT_CHECK(refuses([](DefMaker &d, const Assembly &a) { return add_table(d, "", "", a.poles); },
                   "assembly.add: the name is empty"));
  UT_CHECK(refuses([](DefMaker &d, const Assembly &a) {
    return add_table(d, add_table(d, "", "poles", a.poles), "poles", a.arms);
  }, "assembly.add: the assembly has a table \"poles\" already"));
  UT_CHECK(refuses([](DefMaker &d, const Assembly &a) { return add_table(d, "", "seats", a.seats); },
                   "assembly.add: items has no column \"prototype\"; it has "));
  const auto some = [](DefMaker &d, const Assembly &a) {
    return add_table(d, add_table(d, add_table(d, "", "arms", a.arms), "poles", a.poles), "more",
                     d.add("filter", {{"items", a.poles}, {"flags", get_column(d, a.poles, "mirrored")}}));
  };
  UT_CHECK(refuses(some, "assembly.add: the id "));
  UT_CHECK(refuses(some, " is there twice, in row 1 of \"poles\" and in row 0 of \"more\"; it can name only one "
                         "instance"));

  /* a prototype can't hold one, or prototypes could be nested without an end */
  OpTable t = assembly_table();
  string why;
  UT_CHECK(add_prototypes(t, t.find_type(kAssemblyType), why) < 0);
  UT_CHECK(is_text(why.c_str(),
                   "a value of the type assembly can't be in a prototype: it can hold prototypes itself"));
  OpTable bare;
  UT_CHECK(!add_assembly_ops(bare, why));
  UT_CHECK(is_text(why.c_str(), "assembly.add needs the types coll, frame and proto in the table first"));
}

/* ---- Groups and saved forms ---- */

struct LineBench : TypeBench {
  LineBench()
  {
    DefMaker d(*table, "d1");
    d.out("assembly", add_line(d));
    use_two_depths(*this, d, {"assembly"});
    run_ok();
  }
};

void test_groups()
{
  LineBench b;
  UT_CHECK(is_text(names_text(b.tables(0)), names_text(b.tables(1)).c_str()));
  UT_CHECK(!(b.r.outputs[0].hash() == b.r.outputs[1].hash()));
  for (int output = 0; output < 2; output++) {
    const Vector<AssemblyTable, 1> views = b.tables(output).views();
    AssemblyList list;
    string why;
    /* the arms still know their poles */
    UT_CHECK(read_assembly({views.data(), views.size()}, list, why) && list.reports.size() == 0);
    UT_CHECK(list.instances.size() == 16 && list.instances[4].parent_at == 0);
  }
  UT_CHECK(good_size("assemblies", measure(b)));
}

void test_state()
{
  DefMaker d(assembly_table(), "d1");
  const std::string line = add_line(d);
  const std::string read = d.add("feedback.read.assembly", {{"initial", line}});
  d.add("feedback.write.assembly", {{"pair", other_output(read, "pair")}, {"value", line}});
  d.out("assembly", read);
  TypeBench b({&d});
  b.run_ok();
  const string saved = write_state(*b.table, b.state);
  State state;
  Error error;
  UT_CHECK(read_state(view(saved), *b.table, b.limits, state, error) && hash_state(state) == hash_state(b.state));
}

void test_form()
{
  const LineBench b;
  const SavedForm form(kAssemblyType, assembly_table());
  UT_CHECK(form.check(b.tables(0), 13) > 0);
  form.check_rename(b.tables(0));
  form.check(AssemblyTables({}), 1);

  using Table = AssemblyTables::Table;
  const Vector<Table, 1> &good = b.tables(0).tables();
  const auto refuses = [&](const std::vector<Table> &tables, const char *part) {
    Vector<Table, 1> all;
    for (const Table &t : tables) {
      all.append(t);
    }
    return form.refuses(AssemblyTables(std::move(all)), part);
  };
  UT_CHECK(refuses({good[0], {"", good[1].items}}, "a table has no name"));
  UT_CHECK(refuses({good[0], {"poles", good[1].items}}, "two tables have the name \"poles\""));
  UT_CHECK(refuses({good[0], {"more", good[0].items}}, "two instances have one id"));
  Collection bare = b.tables(0).items(0);
  bare.remove(kPrototypeColumn);
  UT_CHECK(refuses({{"poles", make_object(std::move(bare))}}, "poles has no column \"prototype\""));
  /* a size is read as it was written, and a bad one isn't read */
  for (const double size : {2.5, 0.0}) {
    Collection sized = b.tables(0).items(0);
    CellsBuilder sizes(CellType::Float, sized.size());
    for (int row = 0; row < sized.size(); row++) {
      sizes.add_float(row == 1 ? size : 1);
    }
    string why;
    sized.set(kScaleColumn, sizes.finish(why));
    const Table table = {"poles", make_object(std::move(sized))};
    if (size == 0) {
      UT_CHECK(refuses({table}, ") of poles has the size 0 in the column \"scale\""));
      continue;
    }
    Vector<Table, 1> tables;
    tables.append(table);
    form.check(AssemblyTables(std::move(tables)), 5);
  }
  /* a number of tables that the bytes can't be worth */
  string why;
  UT_CHECK(!form.read(std::string(8, '\xff'), why) && is_text(why.c_str(), "it has fewer bytes than its tables need"));
}

/* ---- Hashes ---- */

const char *const kHashes[] = {
    "d80b99031b22c5be3bbba4cc73a7a68b",
    "eb3cf5859cc82dff078d9b79cafbe568",
};
std::vector<std::string> all_hashes()
{
  const LineBench b;
  std::vector<std::string> out;
  for (int i = 0; i < 2; i++) {
    string text;
    append_hash(text, b.r.outputs[i].hash());
    out.push_back(text.c_str());
  }
  return out;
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
  test_tables();
  test_refusals();
  test_groups();
  test_state();
  test_form();
  test_hashes();
  return ut_test_end();
}
