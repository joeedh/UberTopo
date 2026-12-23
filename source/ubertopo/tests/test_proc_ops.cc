/* proc/op_table: what a table of ops refuses. */

#include "support/proc_rig.h"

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

  string why;
  UT_CHECK(t.add_feedback(kFloat, why) < 0 && t.add_feedback(kPair, why) < 0 && t.add_feedback(r.curve, why) < 0);
  const int read = t.add_feedback(r.body, why);
  UT_CHECK(read >= 0 && read == t.find_op("feedback.read.body") && read + 1 == t.find_op("feedback.write.body"));
  UT_CHECK(t.add_op(make_op("a.b", 1, {}, {}), why) >= 0);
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
  test_types();
  return ut_test_end();
}
