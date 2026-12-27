/* proc/op_table: what a table of ops refuses. */

#include "support/proc_rig.h"

#include "ubertopo/proc/nodes/columns/compare.h"
#include "ubertopo/proc/nodes/columns/number_ops.h"

using namespace ubertopo::test;

static void refuses(OpTable &t, OpDef op, const char *what)
{
  string why;
  const int before = t.op_count();
  const int index = t.add_op(std::move(op), why);
  if (index >= 0 || why.size() == 0 || t.op_count() != before) {
    fprintf(stderr, "not refused: %s\n", what);
    UT_CHECK(false);
  }
}

static void test_ops()
{
  RigTypes r;
  OpTable t = make_table(&r);
  Value none;
  Value wrong;
  wrong.type = kInt;
  refuses(t, make_op("a.b", 1, {}, {}, {{"face", r.face, true, none}}), "a structural Ref parameter");
  refuses(t, make_op("a.b", 1, {}, {}, {{"face", r.face, false, none}}), "a Ref parameter that is a value");
  refuses(t, make_op("a.b", 1, {}, {}, {{"body", r.body, false, none}}), "a body parameter");
  refuses(t, make_op("a.b", 1, {}, {}, {{"c", r.curve, true, none}}), "a structural snapshot");
  refuses(t, make_op("a.b", 1, {}, {}, {{"p", 99, true, none}}), "a parameter without a type");
  refuses(t, make_op("a.b", 1, {}, {}, {{"p", kFloat, true, wrong}}), "a default of another type");
  refuses(t, make_op("a.b", 1, {input("c", r.curve)}, {}), "a snapshot input");
  refuses(t, make_op("a.b", 1, {input("p", kPair)}, {}), "a pair input");
  refuses(t, make_op("a.b", 1, {}, {{"p", kPair}}), "a pair output");
  refuses(t, make_op("a.b", 1, {input("x", kFloat), input("x", kFloat)}, {}), "two inputs of one name");
  refuses(t, make_op("a.b", 1, {input("x", kFloat)}, {}, {{"x", kFloat, true, none}}), "an input and a parameter");
  refuses(t, make_op("a.b", 1, {}, {{"y", kFloat}, {"y", kInt}}), "two outputs of one name");
  refuses(t, make_op("a.b", 1, {input("8", kFloat)}, {}), "a name that isn't an identifier");
  refuses(t, make_op("num.add", 1, {}, {}), "an op's name twice");
  refuses(t, make_op("group", 1, {}, {}), "the word for a group node");
  refuses(t, make_op("a b", 1, {}, {}), "a space in a name");
  refuses(t, make_op("a..b", 1, {}, {}), "an empty part of a name");
  refuses(t, make_op("a.b", 0, {}, {}), "version 0");
  OpDef forged = make_op("a.b", 1, {}, {});
  forged.role = OpRole::FeedbackRead;
  refuses(t, forged, "a feedback role from outside");
  forged.role = OpRole::Switch;
  refuses(t, forged, "the role of a switch from outside");
  UT_CHECK(forged.tier == OpTier::FastOnly);

  string why;
  UT_CHECK(t.add_feedback(kFloat, why) < 0 && t.add_feedback(kPair, why) < 0 && t.add_feedback(r.curve, why) < 0);
  const int read = t.add_feedback(r.body, why);
  UT_CHECK(read >= 0 && read == t.find_op("feedback.read.body") && read + 1 == t.find_op("feedback.write.body"));
  UT_CHECK(t.add_op(make_op("a.b", 1, {}, {}), why) >= 0);
}

static void test_switch()
{
  RigTypes r;
  OpTable t = make_table(&r);
  string why;
  ListDef list;
  list.name = "corner";
  list.fields.append(FieldDef{"at", kVec2, Value()});
  const TypeId corner = t.add_list(list, why);
  TypeDef grid;
  grid.name = "samples";
  grid.kind = TypeKind::Grid;
  const TypeId samples = t.add_type(grid, why);
  UT_CHECK(corner >= 0 && samples >= 0);

  const int before = t.op_count();
  for (TypeId type : {kPair, r.curve, samples, TypeId(99), kNoType}) {
    why = string();
    UT_CHECK(t.add_switch(type, why) < 0 && why.size() > 0);
  }
  UT_CHECK(t.op_count() == before);
  for (TypeId type : {kBool, kFloat, kVec3, r.mode, r.body, r.face, corner}) {
    const int index = t.add_switch(type, why);
    UT_CHECK(index >= 0 && index == t.find_op(view(string("switch.") + t.type(type)->name)));
    const OpDef &op = *t.op(index);
    UT_CHECK(op.role == OpRole::Switch && op.tier == OpTier::Exact && op.version == 1 && !op.fn);
    UT_CHECK(op.inputs.size() == 3 && op.outputs.size() == 1 && op.params.size() == 0);
    UT_CHECK(view(op.inputs[0].name) == "choice" && op.inputs[0].type == kBool && !op.inputs[0].optional);
    UT_CHECK(view(op.inputs[1].name) == "no" && op.inputs[1].type == type && !op.inputs[1].optional);
    UT_CHECK(view(op.inputs[2].name) == "yes" && op.inputs[2].type == type && !op.inputs[2].optional);
    UT_CHECK(view(op.outputs[0].name) == "value" && op.outputs[0].type == type);
  }
  UT_CHECK(t.add_switch(kFloat, why) < 0); /* there already */

  /* what the table makes itself is exact */
  UT_CHECK(t.op(t.find_op("corner.add"))->tier == OpTier::Exact);
  UT_CHECK(t.op(t.find_op("feedback.read.float"))->tier == OpTier::Exact);
  UT_CHECK(t.op(t.find_op("feedback.write.float"))->tier == OpTier::Exact);
  UT_CHECK(add_number_ops(t, why) && add_compare_op(t, why) && !add_compare_op(t, why));
  for (const char *name : {"math.add", "math.sub", "math.mul", "math.div", "math.compare"}) {
    UT_CHECK(t.op(t.find_op(name))->tier == OpTier::Exact);
  }
}

static void test_types()
{
  RigTypes r;
  OpTable t = make_table(&r);
  string why;
  UT_CHECK(t.find_type("bool") == kBool && t.find_type("int") == kInt && t.find_type("float") == kFloat);
  UT_CHECK(t.find_type("string") == kString && t.find_type("vec2") == kVec2 && t.find_type("vec3") == kVec3);
  UT_CHECK(t.find_type("vec4") == kVec4 && t.find_type("pair") == kPair && t.find_type("nothing") == kNoType);
  UT_CHECK(t.has_literal(kVec4) && t.has_literal(r.mode));
  UT_CHECK(!t.has_literal(kPair) && !t.has_literal(r.body) && !t.has_literal(r.face) && !t.has_literal(r.curve));

  TypeDef def;
  def.name = "body";
  UT_CHECK(t.add_type(def, why) < 0);
  def.name = "9lives";
  UT_CHECK(t.add_type(def, why) < 0);
  def.name = "again";
  def.kind = TypeKind::Float;
  UT_CHECK(t.add_type(def, why) < 0);
  def.kind = TypeKind::Enum;
  UT_CHECK(t.add_type(def, why) < 0);
  def.items = Vector<string>{"a", "a"};
  UT_CHECK(t.add_type(def, why) < 0);
  def.items = Vector<string>{"none"};
  UT_CHECK(t.add_type(def, why) < 0);
  def.kind = TypeKind::Snapshot;
  def.row = "sample";
  UT_CHECK(t.add_type(def, why) < 0); /* no columns */
  def.columns = 5;
  UT_CHECK(t.add_type(def, why) < 0);
  def.columns = 4;
  def.name = "input";
  UT_CHECK(t.add_type(def, why) < 0);
  def.name = "terrain";
  UT_CHECK(t.add_type(def, why) >= 0);

  UT_CHECK(OpTable::converts(kInt, kFloat) && OpTable::converts(kFloat, kInt) && OpTable::converts(kVec3, kVec3));
  UT_CHECK(!OpTable::converts(kBool, kInt) && !OpTable::converts(kFloat, kVec3) && !OpTable::converts(kInt, r.mode));
}

int main()
{
  test_ops();
  test_switch();
  test_types();
  return ut_test_end();
}
