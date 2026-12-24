#pragma once

/* The evaluator: runs a program once (docs/plans/2026-12-23-bridge-spike.md, 3.4 to 3.7).
 *
 * - It pulls single outputs, so an output of a group that doesn't depend on an input may feed it.
 * - Results of ops are cached by what went into them. Equal instances of a group find each other's
 *   results, because the ids inside don't say which instance they are from (proc/ids.h).
 * - It keeps its own stack, so neither a long chain of nodes nor nesting can overflow the program's.
 * - It evaluates only the side of a switch that is chosen.
 * - A run uses one thread, though an op may use more inside. Several runs may go on at once, one for each
 *   thread, if they share nothing: each thread has its own OpTable, Program, values, Cache, State, result and
 *   data source. A table belongs to the list because its defaults can hold lists, and the users of a list
 *   are counted without a lock. */

#include "ubertopo/proc/data_source.h"
#include "ubertopo/proc/ids.h"
#include "ubertopo/proc/state.h"
#include "ubertopo/proc/values.h"

namespace ubertopo::proc {

struct RunLimits {
  /** Nodes and sockets of groups to evaluate, cached or not. A short text can stand for 2^64
   * instances. Each takes up to about 200 bytes until the run ends. */
  int64_t max_steps = 2'000'000;
  /** Calls of an op's function. */
  int64_t max_op_runs = 1'000'000;
  int max_state = 1 << 20;
  /** How deep groups may nest. */
  int max_depth = 64;
  /** Ids in one value. */
  int64_t max_ids = 1 << 24;
};

struct RunStats {
  int64_t steps = 0;
  /** Calls of an op's function, and results that the cache had instead. */
  int64_t op_runs = 0;
  int64_t cache_hits = 0;
  /** The same by index of the op in the table. */
  Vector<int64_t> runs_of;
  Vector<int64_t> hits_of;
  int64_t state_reads = 0;
  /** What was done, without what the cache had. */
  RenameCount renames;
  /** Values that left or entered a group and that the cache had already. */
  int64_t rename_hits = 0;
};

/** Results of ops, and values as they are after leaving or entering a group, kept between runs. It has no
 * limit and forgets nothing. Belongs to one OpTable. */
class Cache {
public:
  size_t size() const
  {
    return results_.size();
  }
  void clear()
  {
    results_ = {};
  }

private:
  friend class Runner;
  litestl::util::Map<Hash128, Vector<Datum, 1>> results_;
};

/** State that a run didn't take over. */
struct DroppedState {
  NodePath path;
  string why;
};

struct RunResult {
  /** One for each output of the root, in the order of their ids. Empty after an error. */
  Vector<Datum> outputs;
  /** For the next run. After an error it is the state that was given. */
  State state;
  Vector<DroppedState> dropped;
  RunStats stats;
  Error error;
};

enum class RunTier : uint8_t {
  /** Takes every op. */
  Fast,
  /** For fixtures that are compared between machines. Only ops that are OpTier::Exact: the same graph,
   * values and state give the same bits everywhere. An op that isn't exact fails the run with
   * ErrorCode::NotStrict before anything is evaluated, wherever a definition that the root uses has it,
   * also behind the side of a switch that isn't chosen. */
  Strict,
};

struct RunOptions {
  RunLimits limits;
  RunTier tier = RunTier::Fast;
  /** Has the grids whose samples aren't in the values. Null: there are none, and an op that needs one
   * fails with ErrorCode::Data. It isn't asked for a grid of an op that isn't called, because the cache
   * has its result or because nothing uses it. */
  const DataSource *data = nullptr;
  /** For tests. */
  RuleSwitches rule;
};

/** Runs a program that check() accepted, with values that check_values() accepted; @p layout is
 * check()'s. The first error ends the run. @p state may not be @p result's own. */
bool run(const Program &program, const OpTable &table, const Layout &layout, const RunValues &values,
         const State &state, Cache &cache, const RunOptions &options, RunResult &result);

/** @p v as a value of type @p to, to which its type converts. An int becomes the nearest float. A
 * float loses its fraction, and one that no int can hold becomes the nearest int. */
Value convert(const Value &v, TypeId to);

} // namespace ubertopo::proc
