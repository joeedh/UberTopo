/* Every line that an op ever had still leads to an op of today (docs/design/procedural-migrations.md): a node of each is
 * made and migrated, with the lines of data/proc/all_ops.txt and old_ops.txt. If this fails after a change of an op, a
 * step is missing in dcc/proc/migrations.cc, or it is wrong. The rest checks on other tables that mistakes are found. */

#include "proc_kits.h"
#include "proc_old_ops.h"

#include "../support/proc_building_proof.h"

namespace {

using ubertopo::test::describe;
using ubertopo::test::NewLines;
using ubertopo::test::write_history;

std::string with_name(std::string text, const char *from, const std::string &to)
{
  const size_t at = text.find(from);
  UT_CHECK(at != std::string::npos);
  return text.replace(at, std::string(from).size(), to);
}

void test_product()
{
  Doc d(load_kits);
  const std::vector<std::string> wrong =
      check_old_ops(d, ubertopo::test::read_file("all_ops.txt"), ubertopo::test::read_file("old_ops.txt"));
  for (const std::string &w : wrong) {
    fprintf(stderr, "%s\n", w.c_str());
  }
  UT_CHECK(wrong.empty());
}

/* The ops as they are after each change. Every change is written as a developer does it, and the last table is the
 * program's. */
std::string wrong_after(const std::vector<std::string> &tables, const StepList &steps, int *graphs = nullptr)
{
  std::string all = describe(table_of(tables[0])), old, out;
  for (size_t i = 1; i < tables.size(); i++) {
    const NewLines made = write_history(all, old, table_of(tables[i]));
    for (const std::string &w : made.wrong) {
      fprintf(stderr, "the table is refused: %s\n", w.c_str());
    }
    UT_CHECK(made.wrong.empty());
    all = made.all;
    old = made.old;
  }
  Doc d(table_of(tables.back()), {}, nullptr, std::span<const dcc::MigrationStep>(steps.data(), steps.size()));
  for (const std::string &w : check_old_ops(d, all, old, graphs)) {
    out += w + "\n";
  }
  return out;
}

bool finds(const std::vector<std::string> &tables, const StepList &steps, const std::string &what)
{
  const std::string said = wrong_after(tables, steps);
  const bool good = said.find(what) != std::string::npos;
  if (!good) {
    fprintf(stderr, "expected: %s\nit says: %s\n", what.c_str(), said.c_str());
  }
  return good;
}

const std::string kTypes = "type shape opaque\ntype curve opaque\ntype mate enum fastened slider\n";
const std::string kSweep1 = kTypes + "op sweep 1 exact in curve:curve in turns:float param kind:mate=slider out shape:shape\n";

/* Changes that are right. */
void test_right()
{
  int graphs = 0;
  UT_CHECK(wrong_after({kSweep1}, {}, &graphs).empty() && graphs == 0); /* nothing to do for an op that never changed */
  const std::string more = kTypes + "op sweep 2 exact in fineness:int=12 in curve:curve in turns:float optional hint:shape"
                                    " param kind:mate param sure:bool=true out shape:shape\n";
  UT_CHECK(wrong_after({kSweep1, more}, {}, &graphs).empty() && graphs == 3);
  const std::string renamed = kTypes + "op sweep 2 exact in path:curve in turns:float param type:mate out body:shape\n";
  const StepList rename = {{"sweep", 1, [](OldNode &n) {
                           n.rename_input("curve", "path");
                           n.rename_param("kind", "type");
                           n.rename_output("shape", "body");
                         }}};
  UT_CHECK(wrong_after({kSweep1, renamed}, rename).empty());
  /* removed, with a message */
  UT_CHECK(wrong_after({kSweep1, kTypes + "op other 1 exact out x:int"},
                       {{"sweep", 1, [](OldNode &n) { n.fail("sweep was removed"); }}})
               .empty());
  /* split, and an op replaced by another */
  const std::string split = kTypes + "op sweep 2 exact in curve:curve in turns:float param kind:mate out shape:shape\n"
                                     "op cap 1 exact in shape:shape in size:float=1 out shape:shape\n";
  UT_CHECK(wrong_after({kSweep1, split}, {{"sweep", 1, [](OldNode &n) {
                                             NewNode cap = n.add("cap", 1, "cap");
                                             n.move_links("shape", cap, "shape");
                                             cap.link("shape", n, "shape");
                                           }}})
               .empty());
  UT_CHECK(wrong_after({kSweep1, with_name(kSweep1, "op sweep", "op extrude")},
                       {{"sweep", 1, [](OldNode &n) { n.become("extrude", 1); }}})
               .empty());
  /* an item with another name */
  const std::string items = kTypes.substr(0, kTypes.find("type mate")) + "type mate enum fastened sliding\n" +
                            "former mate slider sliding\n";
  UT_CHECK(wrong_after({kSweep1, items + "op sweep 1 exact in curve:curve in turns:float param kind:mate=sliding out "
                                         "shape:shape\n"},
                       {}, &graphs)
               .empty() &&
           graphs == 4);
}

/* Changes that a developer wrote into the files with --write, and forgot or mistook the migration. */
void test_mistakes()
{
  const auto next = [](const char *line) { return kTypes + "op sweep 2 exact " + line + "\n"; };
  const char *const same = "in curve:curve in turns:float param kind:mate=slider out shape:shape";
  const auto step = [](void (*run)(OldNode &)) { return StepList{{"sweep", 1, run}}; };
  const auto nothing = [](OldNode &) {};

  /* no step */
  const std::string path = next("in path:curve in turns:float param kind:mate=slider out shape:shape");
  UT_CHECK(finds({kSweep1, path}, {}, "the input curve is gone in the next version"));
  UT_CHECK(finds({kSweep1, path}, {}, "the new input path is neither optional nor has a default"));
  UT_CHECK(finds({kSweep1, path}, {}, "the link to input curve was dropped"));
  UT_CHECK(finds({kSweep1, next("in curve:curve in turns:float param kind:mate=slider out body:shape")}, {},
                 "the output shape is gone"));
  UT_CHECK(finds({kSweep1, next("in curve:curve in turns:float out shape:shape")}, {}, "the parameter kind is gone"));
  UT_CHECK(finds({kSweep1, next("in curve:curve in turns:int param kind:mate=slider out shape:shape")}, {},
                 "the input turns has another type"));
  UT_CHECK(finds({kSweep1, next("in curve:curve in turns:float param kind:int=0 out shape:shape")}, {},
                 "the parameter kind has another type"));
  UT_CHECK(finds({kSweep1, next("in curve:curve in turns:float in more:float param kind:mate=slider out shape:shape")},
                 {}, "the new input more is neither optional nor has a default"));
  UT_CHECK(finds({kSweep1, next("in curve:curve in turns:float param kind:mate=slider param more:mate out shape:shape")},
                 {}, "the new parameter more is neither optional nor has a default"));
  UT_CHECK(finds({kSweep1, kTypes + "op other 1 exact out x:int"}, {},
                 "it ends as version 1 of proc.sweep, which isn't there"));

  /* a wrong step */
  UT_CHECK(finds({kSweep1, path}, step(nothing), "the link to input curve was dropped"));
  UT_CHECK(finds({kSweep1, path}, step([](OldNode &n) { n.drop("curve"); }),
                 "the input path of proc.sweep gets nothing and has no default"));
  UT_CHECK(finds({kSweep1, path}, step([](OldNode &n) { n.rename_input("curve", "turns"); }), "a link gives curve"));
  UT_CHECK(finds({kSweep1, path}, step([](OldNode &n) { n.rename_input("curve", "paht"); }), "paht was dropped"));
  UT_CHECK(finds({kSweep1, next("in curve:curve in turns:int param kind:mate=slider out shape:shape")}, step(nothing),
                 "the value of input turns (2.5) was dropped"));
  UT_CHECK(finds({kSweep1, next(same)}, step([](OldNode &n) { n.become("sweep", 1); }), "don't come to an end"));
  UT_CHECK(finds({kSweep1, next(same)}, step([](OldNode &n) { n.become("sweeep", 2); }), "which this program doesn't"));
  UT_CHECK(finds({kSweep1, next(same)}, step([](OldNode &n) { n.set_param("kind", "sliding"); }), "sliding"));
  UT_CHECK(finds({kSweep1, next("in curve:curve in turns:float in more:float param kind:mate=slider out shape:shape")},
                 step(nothing), "the input more of proc.sweep gets nothing"));
  UT_CHECK(finds({kSweep1, next(same) + "op cap 1 exact in shape:shape out shape:shape"},
                 step([](OldNode &n) { n.move_links("shape", n.add("cap", 1, "cap"), "shape"); }),
                 "the input shape of proc.cap gets nothing"));

  /* an op that a step makes changes later */
  const StepList become = {{"sweep", 1, [](OldNode &n) { n.become("extrude", 1); }}};
  const std::string extrude = with_name(kSweep1, "op sweep", "op extrude");
  UT_CHECK(finds({kSweep1, extrude, with_name(with_name(extrude, "curve:curve", "path:curve"), "extrude 1", "extrude 2")},
                 become, "a node of sweep 1: the link to input curve was dropped"));
}

/* A field of a list changes. The ops with a parameter of the type have the same line as before. */
void test_lists()
{
  const std::string use = "op use 1 exact param stops:stop out x:float\n";
  const auto stops = [&](const char *fields, const char *add, const std::string &use) {
    return std::string("type side enum left right\ntype stop list ") + fields + "\nop stop.add " + add +
           " out items:stop\n" + use;
  };
  const std::string one = stops("key:string (key) at:float side:side",
                                "1 exact optional before:stop in key:string in at:float param side:side", use);
  /* a new field */
  UT_CHECK(wrong_after({one, stops("key:string (key) at:float side:side z:float=1",
                                   "2 exact optional before:stop in key:string in at:float in z:float=1 param side:side",
                                   use)},
                       {})
               .empty());
  /* renamed, with and without its former name */
  const std::string renamed = stops("key:string (key) where:float side:side",
                                    "2 exact optional before:stop in key:string in where:float param side:side", use);
  UT_CHECK(wrong_after({one, renamed + "former stop at where"}, {}).empty());
  UT_CHECK(finds({one, renamed}, {}, "a node of stop.add 1: the input at is gone"));
  UT_CHECK(finds({one, renamed}, {}, "a node of use 1: "));
  /* gone: every op with a list of the type needs a version and a step */
  const std::string gone = stops("key:string (key) side:side",
                                 "2 exact optional before:stop in key:string param side:side", use);
  const StepList drop = {{"stop.add", 1, [](OldNode &n) { n.drop("at"); }}};
  UT_CHECK(finds({one, gone}, drop, "a node of use 1: "));
  const auto without_at = [](const cd::PropValue &list) {
    proc::Vector<cd::PropValue> entries;
    list.listEach([&](size_t, const cd::PropValue &e) {
      proc::Vector<cd::PropValue::Field> fields;
      for (size_t i = 0; i < e.structSize(); i++) {
        if (str(e.structName(i)) != "at") {
          fields.append(cd::PropValue::Field{e.structName(i), e.structValue(i)});
        }
      }
      entries.append(cd::PropValue::ofStruct(std::move(fields)));
      return true;
    });
    return cd::PropValue::ofList(std::move(entries));
  };
  static cd::PropValue (*const convert)(const cd::PropValue &) = without_at;
  const StepList both = {drop[0], {"use", 1, [](OldNode &n) { n.convert("stops", convert); }}};
  const std::string raised = with_name(gone, "use 1", "use 2");
  UT_CHECK(finds({one, raised}, drop, "a node of use 1: "));
  UT_CHECK(wrong_after({one, raised}, both).empty());
  /* an op that came later never had the old list */
  UT_CHECK(wrong_after({one, raised, raised + "op late 1 exact param stops:stop out x:float\n"}, both).empty());
}

} // namespace

int main()
{
  test_product();
  test_right();
  test_mistakes();
  test_lists();
  return ut_test_end();
}
