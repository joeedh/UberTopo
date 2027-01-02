#pragma once

/* The evaluator's class, for run.cc, run_rows.cc and copy_row_keys.cc only. Callers use run.h. */

#include "ubertopo/proc/graph/row_groups.h"
#include "ubertopo/proc/graph/script.h"
#include "ubertopo/proc/run/op_call.h"
#include "ubertopo/proc/run/run.h"

#include "litestl/util/set.h"

namespace ubertopo::proc {

/* A definition, prepared for one run. */
struct Plan {
  const Definition *def = nullptr;
  /* A script's nodes; def points here. */
  Definition script;
  /* What is evaluated at one go is a vertex: an op's node, one output of a group node, and at the
   * end the inputs of the interface. By node: its first vertex. */
  Vector<int> first_vertex;
  int first_in = 0;
  /* The definition's literals, and by node where its own start: value parameters, then inputs. */
  Vector<Datum> literals;
  Vector<int> first_literal;
  /* How many of them belong to nodes; those of the results follow. */
  int node_literals = 0;
  /* By result: its literal, or -1. */
  Vector<int> result_literal;
  /* By node: for an op the part of the cache key that is the same in every instance, and for a
   * feedback read the index of its write. */
  Vector<Hash128> key;
  Vector<int> write;
  /* By node: for a group that runs once for each row of a table the input that gets it (table_input()), and -1
   * otherwise. */
  Vector<int> table_input;
};

inline int index_of(const Definition &def, int64_t node)
{
  return int(find_node(def, node) - def.nodes.data());
}

inline int socket_index(const Vector<InterfaceSocket, 1> &sockets, int64_t id)
{
  return int(find_socket(sockets, id) - sockets.data());
}

/* Where the literal of a node's input is. */
inline int literal_of(const Plan &p, const OpTable &table, int node, int input)
{
  const Node &n = p.def->nodes[node];
  int at = p.first_literal[node];
  const OpDef *op = table.op(n.op);
  for (size_t i = 0; op && i < op->params.size(); i++) {
    at += !op->params[i].structural;
  }
  for (int i = 0; i < input; i++) {
    at += n.inputs[i].source.kind == Source::Kind::Value;
  }
  return at;
}

/* The input of a switch that its choice names. */
inline int chosen_side(const Datum &choice)
{
  return choice.value().b ? 2 : 1;
}

class Runner {
public:
  Runner(const Program &program, const OpTable &table, const Layout &layout, const RunValues &values,
         const State &state, Cache &cache, const RunOptions &options, RunResult &result)
      : program_(program), table_(table), layout_(layout), values_(values), state_(state), cache_(cache),
        limits_(options.limits), tier_(options.tier), each_output_(options.each_output),
        partial_results_(options.partial_results),
        copy_row_keys_(options.copy_row_keys), rule_(options.rule), data_(options.data), types_(table), result_(result)
  {
  }

  bool run();
  /** Whether it got as far as evaluating something. */
  bool started() const
  {
    return frames_.size() > 0;
  }
  /** Fills RunResult::copy_row_keys from the outputs. In copy_row_keys.cc. */
  void find_copy_row_keys();

private:
  /* An instance of a definition. */
  struct Frame {
    int def = 0;
    int parent = -1;
    /* Index of the group node in the parent. */
    int node = 0;
    int depth = 0;
    /* The row of the table that it runs for, or -1. */
    int row = -1;
  };
  struct Task {
    int frame = 0;
    int vertex = 0;
  };
  struct Slot {
    bool done = false;
    /* Index in failures_, or -1. Only with RunOptions::each_output. */
    int failure = -1;
    Vector<Datum, 1> values;
  };
  enum class Fetch : uint8_t { Ready, Pending };
  /* What an op with OpDef::copy_rows_input got and gave. */
  struct Copying {
    int frame = 0;
    Datum rows, copies;
  };
  /* How many rows have the value that a task for an output of a group for each row needs. */
  struct RowsReady {
    int count = 0;
  };

  /* For a Map, which hashes only the lower 32 bits of a number, so the frame has to get into them.
   * This is splitmix64's mixing, which gives each key another number. */
  static uint64_t key_of(Task t)
  {
    uint64_t z = uint64_t(uint32_t(t.frame)) << 32 | uint32_t(t.vertex);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
    return z ^ (z >> 31);
  }
  const Plan &plan(int frame) const
  {
    return plans_[frames_[frame].def];
  }

  bool prepare(int def);
  bool check_tier(int def);
  bool finish_state();
  NodePath path_of(int frame, int64_t node) const;
  int child(int frame, int node);
  bool fail(int frame, int64_t node, ErrorCode code, string message);
  /* fail() for a limit of the whole run and not of one value, which the code doesn't tell. */
  bool fail_run(int frame, int64_t node, ErrorCode code, string message)
  {
    run_failed_ = true;
    return fail(frame, node, code, std::move(message));
  }
  bool run_each_output();

  Fetch fetch(int frame, const Source &source, int literal, TypeId type, Datum &out, Task &needed) const;
  bool pull(int frame, const Source &source, int literal, TypeId type, Datum &out);
  bool evaluate(Task first);
  /* With RunOptions::each_output: gives all tasks on the stack the error with that index in failures_, or
   * result_.error. */
  bool fail_stack(int failure = -1);
  /* Works on the task on top of the stack: either finishes it or adds one that it needs. */
  bool step();
  bool step_input(Task t, int input);
  bool step_group(Task t, int node, int output);
  bool step_op(Task t, int node);
  bool step_switch(Task t, int node);
  bool call_op(Task t, int node, OpCall &call, Vector<Datum, 1> &out);
  bool fetch_grid(int frame, int64_t node, const ParamDef &param, const Value &v, GridPtr &out);
  /* leave_group() or enter_group(), or its result from the cache. */
  bool cross(const Datum &v, int64_t node, bool leaving, Datum &out, string &why);

  /* ---- run_rows.cc: groups that run for each row, and what an error says ---- */

  /* The same as step_group() for a group that runs once for each row of a table. */
  bool step_rows(Task t, int node, int output);
  /* The first of the frames of its rows, which follow each other. False if there are too many. */
  bool row_frames(Task group, int rows, int &first);
  /* Returns the table for a frame with a row (or for the group node @p node of @p outer). */
  Fetch fetch_table(int outer, int node, Datum &out, Task &needed) const;
  bool give_row(Task t, const Frame &f);
  string rows_text(int frame) const;
  string origin(int frame, const Source &source) const;

  /* Keeps what find_copy_row_keys() needs of a call, or of a result from the cache. In copy_row_keys.cc. */
  void note_copies(int frame, const OpDef &op, const OpCall &call, const Vector<Datum, 1> &made);

  /* The task on top of the stack has its values. @p bytes is the part of the statistics that they belong to;
   * the node, one of the frame, is to blame if they are too many. */
  bool done(Task t, Vector<Datum, 1> values, int64_t &bytes, int frame, int64_t node);
  bool done(Task t, Datum value, int64_t &bytes, int frame, int64_t node)
  {
    Vector<Datum, 1> values;
    values.append(std::move(value));
    return done(t, std::move(values), bytes, frame, node);
  }
  bool count_given();
  /* False if the run has too many bytes with it. */
  bool count(const Datum &v, int64_t &bytes);
  bool within_bytes() const
  {
    const RunStats &s = result_.stats;
    return s.given_bytes + s.result_bytes + s.renamed_bytes <= limits_.max_bytes;
  }

  const Program &program_;
  const OpTable &table_;
  const Layout &layout_;
  const RunValues &values_;
  const State &state_;
  Cache &cache_;
  const RunLimits &limits_;
  const RunTier tier_;
  const bool each_output_;
  const bool partial_results_;
  const bool copy_row_keys_;
  const RuleSwitches &rule_;
  const DataSource *data_;
  const RowTypes types_;
  RunResult &result_;

  Vector<Plan> plans_;
  Vector<Datum> inputs_;
  Vector<Frame> frames_;
  /* By group node: its frame, or that of its first row. */
  litestl::util::Map<uint64_t, int> children_;
  litestl::util::Map<uint64_t, RowsReady> rows_ready_;
  litestl::util::Map<uint64_t, Slot> slots_;
  Vector<Task> stack_;
  Vector<Error> failures_;
  Vector<Copying> copyings_;
  bool run_failed_ = false;
  /* Feedback reads that were evaluated. */
  Vector<Task> reads_;
  /* What data_ gave, for other ops with the same grid. */
  litestl::util::Map<Hash128, GridPtr> grids_;
  /* Values, their objects and the parts of those that were counted. A slot, a literal or grids_ holds each until
   * the end, so no other one gets its address. */
  litestl::util::Set<const void *> counted_;
  /* Of the value that is being counted; here so that its memory is used again. */
  Vector<Part> parts_;
};

} // namespace ubertopo::proc
