#pragma once

/* Runs small graphs of proc_elements.h's ops that are written as text. */

#include "proc_elements.h"

namespace ubertopo::test {

/** The version of @p op in the table of ops. Only the ops that aren't at version 1 are named here. */
inline const char *op_version(const std::string &op)
{
  return op == "corridor.fit" ? "2" : "1";
}

/** A graph text from its definitions: adds the first lines, an `op` line for each op that a node
 * names or @p more does, and the end. */
inline std::string graph_text(const std::string &defs, std::set<std::string> ops = {})
{
  for (size_t at = 0; (at = defs.find("\n  node ", at)) != std::string::npos;) {
    const size_t name = defs.find(' ', at + 8) + 1;
    const std::string op = defs.substr(name, defs.find('\n', name) - name);
    if (op.compare(0, 6, "group ") != 0) {
      ops.insert(op);
    }
    at = name;
  }
  std::string text = "ubertopo-proc 1\n";
  for (const std::string &op : ops) {
    text += "op " + op + " " + op_version(op) + "\n";
  }
  return text + defs + "end\n";
}

inline Value number(double v)
{
  Value value;
  value.type = kFloat;
  value.f[0] = v;
  return value;
}
inline Value whole(int64_t v)
{
  Value value;
  value.type = kInt;
  value.i = v;
  return value;
}

struct Bench {
  const OpTable *table = &element_table().table;
  Limits limits;
  Program program;
  Layout layout;
  RunValues values;
  RunOptions options;
  Cache cache;
  State state;
  RunResult r;

  Bench() = default;
  explicit Bench(const std::string &text)
  {
    use(text);
  }

  /** Another graph, with zeros for its values. The cache and the state stay. */
  void use(const std::string &text)
  {
    Error error;
    program = Program();
    layout = Layout();
    if (!read_graph(text, *table, limits, program, layout, error)) {
      fprintf(stderr, "%s\n%s\n", error.describe().c_str(), text.c_str());
      UT_CHECK(false);
      exit(1);
    }
    values = RunValues();
    values.defs.resize(program.defs.size());
    for (int d : layout.order) {
      Vector<ValueSlot> slots;
      value_slots(program, *table, d, slots);
      for (const ValueSlot &s : slots) {
        Value v;
        v.type = s.type;
        values.defs[d].append(v);
      }
    }
    for (const InterfaceSocket &s : program.defs[program.root].ins) {
      Value v;
      v.type = s.type;
      values.inputs.append(v);
    }
  }

  /** The value parameter `v` of a node (@p key 0), or its input. */
  void set(const char *def, int64_t node, Value v, ValueSlot::Kind kind = ValueSlot::Kind::Param, int64_t key = 0)
  {
    for (int d : layout.order) {
      Vector<ValueSlot> slots;
      value_slots(program, *table, d, slots);
      for (size_t i = 0; i < slots.size(); i++) {
        if (view(program.defs[d].label) == def && slots[i].kind == kind && slots[i].key == key &&
            program.defs[d].nodes[slots[i].at].id == node) {
          v.type = slots[i].type;
          values.defs[d][i] = std::move(v);
          return;
        }
      }
    }
    UT_CHECK(false);
  }

  /** Runs without expecting it to go well. */
  bool attempt()
  {
    return run(program, *table, layout, values, state, cache, options, r);
  }
  /** Runs and keeps the state. */
  void run_ok()
  {
    if (!attempt()) {
      fprintf(stderr, "%s\n", r.error.describe().c_str());
      UT_CHECK(false);
      exit(1);
    }
    state = r.state;
  }
  /** Expects an error with @p part in it. */
  bool fails(ErrorCode code, const char *part)
  {
    if (attempt()) {
      fprintf(stderr, "no error, but wanted: %s\n", part);
      return false;
    }
    if (r.error.code != code || std::string(r.error.describe().c_str()).find(part) == std::string::npos) {
      fprintf(stderr, "another error: %s\n  wanted: %s\n", r.error.describe().c_str(), part);
      return false;
    }
    return r.outputs.size() == 0;
  }

  Val out(int i) const
  {
    return element_table().val(r.outputs[i]);
  }
  std::set<PersistentId> ids(int i) const
  {
    std::set<PersistentId> set;
    for (const Element &e : out(i).items) {
      set.insert(e.id);
    }
    return set;
  }
  /** How often the last run called an op, and how often it found its result. */
  int64_t runs(const char *op) const
  {
    return r.stats.runs_of[table->find_op(op)];
  }
  int64_t hits(const char *op) const
  {
    return r.stats.hits_of[table->find_op(op)];
  }
};

/** Gives @p to the values of @p from, whose definitions it has too, by their labels. @p to may have more. */
inline void copy_values(const Bench &from, Bench &to)
{
  for (size_t d = 0; d < from.values.defs.size(); d++) {
    for (size_t e = 0; e < to.program.defs.size(); e++) {
      if (view(to.program.defs[e].label) == view(from.program.defs[d].label)) {
        to.values.defs[e] = from.values.defs[d];
      }
    }
  }
  to.values.inputs = from.values.inputs;
}

} // namespace ubertopo::test
