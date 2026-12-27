#pragma once

/* For the proc/ tests: a table of ops on numbers (and a few names of types, as nothing here runs),
 * a graph that uses every part of the IR text, and random programs. */

#include "ubertopo/proc/text/format.h"

#include "../ut_test.h"

#include <cstdint>
#include <string>

namespace ubertopo::test {

using namespace ubertopo::proc;

struct RigTypes {
  TypeId mode, body, face, points, curve;
};

inline InputDef input(const char *name, TypeId type, bool optional = false)
{
  return InputDef{name, type, optional, Value()};
}

inline OpDef make_op(const char *name, uint32_t version, Vector<InputDef> inputs, Vector<OutputDef> outputs,
                     Vector<ParamDef> params = {})
{
  OpDef op;
  op.name = name;
  op.version = version;
  op.inputs = std::move(inputs);
  op.outputs = std::move(outputs);
  op.params = std::move(params);
  return op;
}

/** @p scale_version: num.scale's, to compare two tables. @p reversed adds the ops in another order,
 * which no text may depend on. */
inline OpTable make_table(RigTypes *types = nullptr, uint32_t scale_version = 2, bool reversed = false)
{
  OpTable t;
  string why;
  RigTypes r;
  TypeDef def;
  def.name = "mode";
  def.kind = TypeKind::Enum;
  def.items = Vector<string>{"up", "down"};
  r.mode = t.add_type(def, why);
  def = TypeDef();
  def.name = "body";
  r.body = t.add_type(def, why);
  def.name = "points";
  r.points = t.add_type(def, why);
  def.name = "ref.face";
  def.kind = TypeKind::Ref;
  r.face = t.add_type(def, why);
  def.name = "curve";
  def.kind = TypeKind::Snapshot;
  def.row = "point";
  def.columns = 3;
  r.curve = t.add_type(def, why);
  UT_CHECK(r.mode >= 0 && r.body >= 0 && r.points >= 0 && r.face >= 0 && r.curve >= 0);

  Vector<OpDef> ops;
  ops.append(make_op("num.add", 1, {input("a", kFloat), input("b", kFloat)}, {{"sum", kFloat}}));
  ops.append(make_op("num.scale", scale_version, {input("x", kFloat)}, {{"y", kFloat}},
                     {{"mode", r.mode, true, Value()}, {"factor", kFloat, false, Value()}}));
  ops.append(make_op("num.divmod", 1, {input("a", kInt), input("b", kInt)}, {{"quot", kInt}, {"rem", kInt}}));
  ops.append(make_op("num.clamp", 1, {input("x", kFloat), input("limit", kFloat, true)}, {{"y", kFloat}}));
  ops.append(make_op("num.pick", 1, {input("flag", kBool), input("v", kVec3), input("mode", r.mode)},
                     {{"v", kVec3}},
                     {{"name", kString, true, Value()}, {"size", kVec2, true, Value()}, {"on", kBool, true, Value()}}));
  ops.append(make_op("body.make", 1, {input("size", kFloat)}, {{"body", r.body}, {"top", r.face}}));
  ops.append(make_op("body.cap", 1, {input("body", r.body), input("face", r.face)}, {{"body", r.body}}));
  ops.append(make_op("doc.curve", 1, {}, {{"points", r.points}}, {{"block", r.curve, false, Value()}}));
  for (size_t i = 0; i < ops.size(); i++) {
    UT_CHECK(t.add_op(ops[reversed ? ops.size() - 1 - i : i], why) >= 0);
  }
  UT_CHECK(t.add_feedback(kFloat, why) >= 0);
  UT_CHECK(t.add_feedback(kInt, why) >= 0);
  if (types) {
    *types = r;
  }
  return t;
}

/** Two groups, one of them used twice and one with feedback; conversions, `none`, a `Ref`. */
inline const char *const kSampleGraph = R"(ubertopo-proc 1
op body.cap 1
op body.make 1
op doc.curve 1
op feedback.read.float 1
op feedback.write.float 1
op num.add 1
op num.clamp 1
op num.scale 2
def d1 group
  in 811 float "height"
  in 812 float "limit"
  out 902 body "body"
  out 903 float "a \"quoted\"\nname"
  out 904 ref.face "top"
  node 41 body.make
    size = 57 y
  node 57 num.scale
    param mode up
    x = in 811
  node 60 num.clamp
    x = value
    limit = in 812
  result 902 = 41 body
  result 903 = 60 y
  result 904 = 41 top
def d2 group
  in 5 float "target"
  out 6 float "value"
  node 10 feedback.read.float
    initial = in 5
  node 11 num.add
    a = 10 value
    b = in 5
  node 12 feedback.write.float
    pair = 10 pair
    value = 11 sum
  result 6 = 11 sum
def d3 root
  in 1 float "spacing"
  in 2 int "count"
  in 7 float "ground"
  out 3 body "body"
  out 4 float "fallback"
  node 20 group d1
    811 = in 2
    812 = none
  node 21 group d1
    811 = 30 6
    812 = value
  node 22 body.cap
    body = 20 902
    face = 21 904
  node 30 group d2
    5 = in 1
  node 31 doc.curve
  node 32 num.clamp
    x = 30 6
    limit = in 7
  result 3 = 22 body
  result 4 = value
end
)";

struct Loaded {
  Program program;
  Layout layout;
  Error error;
  bool ok = false;
};

inline Loaded load(std::string_view text, const OpTable &table, const Limits &limits = Limits())
{
  Loaded out;
  out.ok = read_graph(text, table, limits, out.program, out.layout, out.error);
  return out;
}

struct Random {
  uint64_t state;
  explicit Random(uint64_t seed) : state(seed) {}
  uint64_t next()
  {
    state += 0x9e3779b97f4a7c15ull;
    uint64_t z = state;
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
    return z ^ (z >> 31);
  }
  int below(int n)
  {
    return int(next() % uint64_t(n));
  }
  int64_t id()
  {
    return int64_t(next() % uint64_t(kMaxId)) + 1;
  }
};

template <typename V> void shuffle(V &items, Random &rng)
{
  for (size_t i = items.size(); i > 1; i--) {
    const size_t j = size_t(rng.below(int(i)));
    if (j != i - 1) {
      std::swap(items[i - 1], items[j]);
    }
  }
}

/** The same program, with everything that has no order put in another one. The definitions stay
 * where they are, as nodes name them by index. */
inline void shuffle_program(Program &p, Random &rng)
{
  for (Definition &d : p.defs) {
    shuffle(d.ins, rng);
    shuffle(d.outs, rng);
    shuffle(d.results, rng);
    for (Node &n : d.nodes) {
      shuffle(n.params, rng);
      shuffle(n.inputs, rng);
    }
    shuffle(d.nodes, rng);
  }
}

inline Value random_value(const OpTable &t, TypeId type, Random &rng)
{
  Value v;
  v.type = type;
  v.b = rng.below(2) != 0;
  v.i = t.type(type)->kind == TypeKind::Enum ? rng.below(int(t.type(type)->items.size())) : int64_t(rng.next());
  for (double &f : v.f) {
    f = double(rng.below(20001) - 10000) / 16.0;
  }
  for (int i = rng.below(6); i > 0; i--) {
    v.s += char(rng.below(255) + 1);
  }
  if (t.type(type)->kind == TypeKind::Snapshot) {
    for (int i = rng.below(4); i > 0; i--) {
      v.rows.append(SnapshotRow{PersistentId{rng.next(), rng.next()}, {v.f[0], v.f[1], v.f[2], 0}});
    }
  }
  return v;
}

/** A correct program: numbers, groups in groups, feedback. */
inline Program random_program(const OpTable &t, Random &rng)
{
  Program p;
  const int count = 1 + rng.below(5);
  const int clamp = t.find_op("num.clamp");
  for (int d = 0; d < count; d++) {
    Definition def;
    const TypeId numbers[] = {kInt, kFloat};
    for (int i = rng.below(4); i > 0; i--) {
      def.ins.append(InterfaceSocket{rng.id(), numbers[rng.below(2)], "in"});
    }
    Vector<Source> sources; /* of numbers, which all convert */
    for (const InterfaceSocket &s : def.ins) {
      sources.append(Source::in(s.id));
    }
    auto any = [&]() {
      const int i = rng.below(int(sources.size()) + 1);
      return i == int(sources.size()) ? Source::value() : sources[i];
    };
    Vector<Node> writes;
    for (int n = rng.below(9); n > 0; n--) {
      Node node;
      node.id = rng.id();
      if (d > 0 && rng.below(3) == 0) {
        node.group = rng.below(d);
        for (const InterfaceSocket &s : p.defs[node.group].ins) {
          node.inputs.append(Input{s.id, any()});
        }
        for (const InterfaceSocket &s : p.defs[node.group].outs) {
          sources.append(Source::node(node.id, s.id));
        }
        def.nodes.append(std::move(node));
        continue;
      }
      const char *const names[] = {"num.add", "num.scale", "num.divmod", "num.clamp", "feedback.read.float"};
      node.op = t.find_op(names[rng.below(5)]);
      const OpDef &op = *t.op(node.op);
      for (size_t i = 0; i < op.inputs.size(); i++) {
        const bool none = node.op == clamp && i == 1 && rng.below(2) == 0;
        node.inputs.append(Input{int64_t(i), none ? Source::none() : any()});
      }
      for (size_t i = 0; i < op.params.size(); i++) {
        if (op.params[i].structural) {
          node.params.append(Param{int(i), random_value(t, op.params[i].type, rng)});
        }
      }
      for (size_t i = 0; i < op.outputs.size(); i++) {
        if (op.outputs[i].type != kPair) {
          sources.append(Source::node(node.id, int64_t(i)));
        }
      }
      if (op.role == OpRole::FeedbackRead) {
        Node write;
        write.id = rng.id();
        write.op = t.find_op("feedback.write.float");
        write.inputs.append(Input{0, Source::node(node.id, 1)});
        writes.append(std::move(write));
      }
      def.nodes.append(std::move(node));
    }
    for (Node &w : writes) {
      w.inputs.append(Input{1, any()}); /* may close a loop */
      def.nodes.append(std::move(w));
    }
    for (int i = 1 + rng.below(3); i > 0; i--) {
      const int64_t id = rng.id();
      def.outs.append(InterfaceSocket{id, numbers[rng.below(2)], "out"});
      def.results.append(Input{id, any()});
    }
    p.defs.append(std::move(def));
  }
  p.root = count - 1;
  return p;
}

inline RunValues random_values(const Program &p, const OpTable &t, const Layout &layout, Random &rng)
{
  RunValues v;
  v.defs.resize(p.defs.size());
  Vector<ValueSlot> slots;
  for (int d : layout.order) {
    slots.clear();
    value_slots(p, t, d, slots);
    for (const ValueSlot &s : slots) {
      v.defs[d].append(random_value(t, s.type, rng));
    }
  }
  const Definition &root = p.defs[p.root];
  for (size_t i = 0; i < root.ins.size(); i++) {
    const bool none = layout.root_accepts_none[i] && rng.below(2) == 0;
    v.inputs.append(none ? Value() : random_value(t, root.ins[i].type, rng));
  }
  return v;
}

/** @p text with the first @p from replaced; fails the test if there is none. */
inline std::string replaced(std::string text, std::string_view from, std::string_view to)
{
  const size_t at = text.find(from);
  if (at == std::string::npos) {
    fprintf(stderr, "not in the text: %.*s\n", int(from.size()), from.data());
    UT_CHECK(false);
    return text;
  }
  return text.replace(at, from.size(), to);
}

} // namespace ubertopo::test
