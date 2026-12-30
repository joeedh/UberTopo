/* Enum items and fields of lists that have another name now, in saved documents: they are replaced wherever they stand,
 * whatever the versions of the ops are (docs/plans/2026-12-30-graph-migrations.md, "An enum item is renamed"). */

#include "proc_migration_rig.h"

#include "coredcc/props/value.h"

namespace {

using Value = cd::PropValue;

const std::string kOps = " in how:compare in at:float param when:compare structural kind:compare out same:bool\n";
const std::string kOld = "type compare enum equal less greater\nop test 1 exact" + kOps +
                         "op other 1 exact in how:compare out how:compare";
const std::string kNew = "type compare enum equal less_than greater\nformer compare less less_than\nop test 1 exact" +
                         kOps + "op other 2 exact in how:compare out how:compare";

Value entry(std::initializer_list<std::pair<const char *, Value>> fields)
{
  proc::Vector<Value::Field> list;
  for (const auto &[name, value] : fields) {
    list.append(Value::Field{name, value});
  }
  return Value::ofStruct(std::move(list));
}
Value list_of(std::initializer_list<Value> entries)
{
  proc::Vector<Value> list;
  for (const Value &v : entries) {
    list.append(v);
  }
  return Value::ofList(std::move(list));
}

/* An op's input and both kinds of parameters. A node of an old version gets them too, and its step sees them. */
void test_items()
{
  const StepList steps = {{"other", 1, [](OldNode &n) {
                          const bool seen = str(n.input("how", "").asString()) == "less_than";
                          n.set_input("how", seen ? "less_than" : "equal");
                        }}};
  const File file = document({{1, "test", 1, {{"how", "less"}}, {{"when", "less"}, {"kind", "less"}}},
                              {2, "test", 1, {{"how", "greater"}}},
                              {3, "other", 1, {{"how", "less"}}},
                              {4, "test", 1, {{"at", 2.0}}}});
  UT_CHECK(same(migrate(kNew, steps, file),
                "1 test 1 how=\"less_than\" param kind=\"less_than\" param when=\"less_than\"\n"
                "2 test 1 how=\"greater\"\n3 other 2 how=\"less_than\"\n4 test 1 at=2\n"));
  Program p(kNew, steps, file);
  UT_CHECK(migrated(p.g) == 2);
  /* a program whose table has no former names leaves them, and says so when the graph is used */
  UT_CHECK(migrate("type compare enum equal less_than greater\nop test 1 exact" + kOps, {}, file)
               .starts_with("1 test 1 how=\"less\""));
  /* the node stays as it was if its step fails */
  UT_CHECK(same(migrate(kNew, {{"other", 1, [](OldNode &n) { n.fail("no more"); }}},
                        document({{3, "other", 1, {{"how", "less"}}}})),
                "3 other 1 how=\"less\"\nfailed 3: no more\n"));
}

/* Where no op has a version: the default of a graph's input, a value set on a group, and one of the graph's output. */
void test_without_an_op()
{
  const File file = document(
      [](Doc &d, const Graph &g) {
        const char *const type = "proc.compare";
        const Graph sub = d.make("sub");
        UT_CHECK(ok(sub.def->addInterface(cd::SocketSide::Input, "how", type, -1, 7).status()));
        UT_CHECK(ok(sub.def->setInterfaceDefault(7, Value::ofString("less"))));
        put(sub, {{8, cd::kGraphInputType}, {9, "test"}}, {{8, key(7), 9, "how"}});
        UT_CHECK(ok(g.def->addInterface(cd::SocketSide::Output, "how", type, -1, 5).status()));
        put(g, {{1, cd::kGraphGroupType}, {2, cd::kGraphOutputType}});
        UT_CHECK(ok(g.def->setGroup(cd::NodeId{1}, sub.id)));
        UT_CHECK(ok(g.def->setLiteral(cd::NodeId{1}, key(7), Value::ofString("less"))));
        UT_CHECK(ok(g.def->setLiteral(cd::NodeId{2}, key(5), Value::ofString("less"))));
      },
      kOld);
  Program p(kNew, {}, file);
  UT_CHECK(same(p.graph_text(), "1 graph.group #7=\"less_than\"\n2 graph.output #5=\"less_than\"\n"));
  const Graph sub = p.named("sub");
  UT_CHECK(sub.def->upgradeReport().defaults == 1 && sub.def->upgradeReport().nodes == 0);
  UT_CHECK(sub.def->interfaceSockets(cd::SocketSide::Input)[0].defaultValue == Value::ofString("less_than"));
  const Text t = p.good(p.g.h);
  UT_CHECK(t.warnings.empty() && t.run.find("less_than") != std::string::npos);
  Program again(kNew, {}, save(p));
  UT_CHECK(migrated(again.g) == 0 && again.named("sub").def->upgradeReport().defaults == 0);
}

/* A field and an enum's item in a list, and the inputs and parameters of the op that adds an entry. */
void test_fields()
{
  const std::string enums = "type side enum left right\n";
  const std::string old_table = enums + "type stop list key:string (key) at:float side:side\n"
                                        "op stop.add 1 exact optional before:stop in key:string in at:float param side:side out items:stop\n"
                                        "op use 1 exact optional before:stop param stops:stop out number:float";
  const std::string table = "type side enum port right\nformer side left port\n"
                            "type stop list key:string (key) where:float which:side extra:float=2\n"
                            "former stop at where\nformer stop side which\n"
                            "op stop.add 2 exact optional before:stop in key:string in where:float in extra:float=2 "
                            "param which:side out items:stop\n"
                            "op use 1 exact optional before:stop param stops:stop out number:float";
  const File file = document(
      [](Doc &, const Graph &g) {
        put(g, {{1, "stop.add", 1, {{"key", "a"}, {"at", 3.0}}, {{"side", "left"}}},
                {2, "stop.add", 1, {{"key", "b"}}},
                {3, "use", 1, {},
                 {{"stops", list_of({entry({{"key", Value::ofString("c")}, {"at", number(4)}, {"side", Value::ofString("left")}}),
                                     entry({{"key", Value::ofString("d")}, {"at", number(5)}})})}}},
                {4, "num"}},
            {{1, "items", 2, "before"}, {4, "y", 2, "at"}, {2, "items", 3, "before"}});
      },
      old_table);
  const std::string text = migrate(table, {}, file);
  const Value want = list_of(
      {entry({{"key", Value::ofString("c")}, {"where", number(4)}, {"which", Value::ofString("port")}}),
       entry({{"key", Value::ofString("d")}, {"where", number(5)}})});
  UT_CHECK(same(text, "1 stop.add 2 key=\"a\" where=3 param which=\"port\"\n2 stop.add 2 key=\"b\"\n"
                      "3 use 1 param stops=" + std::string(want.toString().c_str()) + "\n4 num 1\n"
                      "1.items > 2.before\n2.items > 3.before\n4.y > 2.where\n"));
  /* under both names: the one of today counts, and the rest is dropped */
  UT_CHECK(same(migrate(table, {}, document({{1, "stop.add", 1, {{"at", 1.0}, {"where", 2.0}}}})),
                "1 stop.add 2 where=2\n"
                "warning 1: the value of input at (1) was dropped, because this version of the op has none of that "
                "name\n"));
}

/* What a table refuses. */
void test_refused()
{
  const auto refused = [](const std::string &lines) {
    proc::OpTable t;
    proc::string why;
    const bool good = ubertopo::test::add_lines(t, lines, why);
    UT_CHECK(good || why.size() > 0);
    return !good;
  };
  const std::string item = "type e enum a b c\n", field = "type l list x:float y:float\n";
  for (const std::string &type : {item + "former e ", field + "former l "}) {
    const bool list = type == field + "former l ";
    const std::string one = list ? "x" : "a", two = list ? "y" : "b", name = type.substr(type.rfind('\n') + 1);
    UT_CHECK(!refused(type + "old " + one + "\n" + name + "older " + one));
    UT_CHECK(refused(type + one + " " + two));                       /* one of today */
    UT_CHECK(refused(type + "old gone"));                            /* leads nowhere */
    UT_CHECK(refused(type + "old " + one + "\n" + name + "old " + two)); /* twice */
    UT_CHECK(refused(type + "old " + one + "\n" + name + "older old")); /* a chain */
    UT_CHECK(refused(type + "o-ld " + one));
  }
  UT_CHECK(refused("type o opaque\nformer o a b"));
}

} // namespace

int main()
{
  test_items();
  test_without_an_op();
  test_fields();
  test_refused();
  return ut_test_end();
}
