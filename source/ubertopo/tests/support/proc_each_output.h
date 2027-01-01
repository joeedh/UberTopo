#pragma once

/* For the tests of RunOptions::each_output: compares each output with a run of a graph that has only this one. Those
 * runs don't use the option. */

#include "proc_bench.h"

#include <tuple>

namespace ubertopo::test {

/** What a run needs besides the table. */
struct Runnable {
  Program program;
  Layout layout;
  RunValues values;
};

/** The graph with only the output @p output of its root, or with all of them if that is -1. Its feedback writes get the
 * value of their read, so that none can fail: with the option they aren't worked out. */
inline Runnable without_writes(const OpTable &table, const Runnable &from, int output)
{
  using Kind = ValueSlot::Kind;
  std::map<std::tuple<int, Kind, int, int64_t>, const Value *> known;
  const auto place = [](int def, const ValueSlot &s) {
    return std::make_tuple(def, s.kind, s.kind == Kind::Result ? 0 : s.at, s.key);
  };
  Vector<ValueSlot> slots;
  for (int d : from.layout.order) {
    slots.clear();
    value_slots(from.program, table, d, slots);
    for (size_t i = 0; i < slots.size(); i++) {
      known[place(d, slots[i])] = &from.values.defs[d][i];
    }
  }

  Runnable to;
  to.program = from.program;
  to.values.inputs = from.values.inputs;
  if (output >= 0) {
    const Definition &all = from.program.defs[from.program.root];
    Definition &root = to.program.defs[to.program.root];
    root.outs = {};
    root.results = {};
    root.outs.append(all.outs[output]);
    root.results.append(all.results[output]);
  }
  for (Definition &d : to.program.defs) {
    for (Node &n : d.nodes) {
      const OpDef *op = table.op(n.op);
      if (op && op->role == OpRole::FeedbackWrite) {
        n.inputs[1].source = Source::node(n.inputs[0].source.id, 0);
      }
    }
  }
  Error error;
  UT_CHECK(check(to.program, table, Limits(), to.layout, error));
  to.values.defs.resize(to.program.defs.size());
  for (int d : to.layout.order) {
    slots.clear();
    value_slots(to.program, table, d, slots);
    for (const ValueSlot &s : slots) {
      to.values.defs[d].append(*known.at(place(d, s)));
    }
  }
  return to;
}

inline bool same_error(const Error &a, const Error &b)
{
  return a.code == b.code && a.def == b.def && a.def_label == b.def_label && a.node == b.node &&
         a.instance == b.instance && a.row == b.row && a.line == b.line && a.message == b.message;
}
/** Also the ids with their levels. */
inline bool same_datum(const Datum &a, const Datum &b)
{
  return a.type() == b.type() && a.hash() == b.hash();
}

/** What has to hold for every result with the option; empty if it does. */
inline std::string wrong_form(const RunResult &r, bool ok, size_t outputs, const State &given)
{
  if (r.outputs.size() != outputs || r.errors.size() != outputs) {
    return "not one value and one error for each output";
  }
  Error first;
  for (size_t i = 0; i < outputs; i++) {
    if (r.errors[i].code == ErrorCode::None) {
      continue;
    }
    if (first.code == ErrorCode::None) {
      first = r.errors[i];
    }
    if (!r.outputs[i].is_none()) {
      return "a failed output has a value";
    }
  }
  if (!same_error(first, r.error) || ok != (first.code == ErrorCode::None)) {
    return "the error of the run isn't the first one of an output";
  }
  if (!(hash_state(r.state) == hash_state(given)) || r.dropped.size() != 0) {
    return "the state isn't the one that was given";
  }
  return {};
}

struct EachCount {
  int ready = 0, failed = 0;
  /** Runs in which some outputs failed and others didn't. */
  int mixed = 0;
};

/** Runs the graph once per option set and once per single output, both without a cache and with @p warm. Returns a
 * description of the differences (empty if none). @p options must not limit the whole run. */
inline std::string compare_outputs(const OpTable &table, const Runnable &graph, const State &state, RunOptions options,
                                   Cache &warm, EachCount &count)
{
  const size_t outputs = graph.program.defs[graph.program.root].outs.size();
  const auto run_it = [&](const Runnable &g, bool each, Cache &cache, RunResult &r) {
    options.each_output = each;
    return proc::run(g.program, table, g.layout, g.values, state, cache, options, r);
  };
  Cache none;
  RunResult together[2];
  for (int i = 0; i < 2; i++) {
    const bool ok = run_it(graph, true, i ? warm : none, together[i]);
    const std::string why = wrong_form(together[i], ok, outputs, state);
    if (!why.empty()) {
      return why;
    }
  }

  int ready = 0;
  for (size_t i = 0; i < outputs; i++) {
    const Runnable single = without_writes(table, graph, int(i));
    for (int cached = 0; cached < 2; cached++) {
      Cache own;
      RunResult alone;
      const bool ok = run_it(single, false, cached ? warm : own, alone);
      for (const RunResult &r : together) {
        const std::string where = "output " + std::to_string(i) + (cached ? ", alone with a cache: " : ", alone: ");
        if (!same_error(r.errors[i], alone.error)) {
          return where + alone.error.describe().c_str() + "\n  together: " + r.errors[i].describe().c_str();
        }
        if (ok && !same_datum(r.outputs[i], alone.outputs[0])) {
          return where + "another value";
        }
      }
    }
    ready += together[0].errors[i].code == ErrorCode::None;
  }
  count.ready += ready;
  count.failed += int(outputs) - ready;
  count.mixed += ready > 0 && ready < int(outputs);

  /* all outputs without the option: the first error ends the run */
  RunResult plain;
  const bool ok = run_it(without_writes(table, graph, -1), false, none, plain);
  if (ok != (ready == int(outputs)) || !same_error(plain.error, together[0].error) || plain.errors.size() != 0 ||
      plain.outputs.size() != (ok ? outputs : 0)) {
    return std::string("without the option: ") + plain.error.describe().c_str();
  }
  return {};
}

inline Runnable runnable(const Bench &b)
{
  return Runnable{b.program, b.layout, b.values};
}

} // namespace ubertopo::test
