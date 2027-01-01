#pragma once

/* The evaluator: runs a program once (docs/plans/2026-12-23-bridge-spike.md, 3.4 to 3.7).
 *
 * - It pulls single outputs, so an output of a group that doesn't depend on an input may feed it.
 * - Results of ops are cached by what went into them. Equal instances of a group find each other's
 *   results, because the ids inside don't say which instance they are from (proc/run/ids.h).
 * - It keeps its own stack, so neither a long chain of nodes nor nesting can overflow the program's.
 * - It evaluates only the side of a switch that is chosen.
 * - A run uses one thread, though an op may use more inside. Several runs may go on at once, one for each
 *   thread, if they share nothing: each thread has its own OpTable, Program, values, Cache, State, result and
 *   data source. A table belongs to the list because its defaults can hold lists, and the users of a list
 *   are counted without a lock. */

#include "ubertopo/proc/graph/values.h"
#include "ubertopo/proc/run/cache.h"
#include "ubertopo/proc/run/copy_row_keys.h"
#include "ubertopo/proc/run/ids.h"
#include "ubertopo/proc/run/state.h"
#include "ubertopo/proc/value/data_source.h"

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
  /** Bytes of all values in the run, by estimate: literals, inputs, state, what ops and renames gave, whether
   * now or from the cache, and grids from the data source. All of them stay until the run ends. Each object,
   * each part of one (TypeFns::parts) and each Datum counts once. The run's own tables aren't in it (see max_steps).
   *
   * If the cache threw out a value that an op kept, and still has a result that holds it, an equal new one counts again.
   * So the sum can depend a little on earlier runs. */
  int64_t max_bytes = int64_t(2) << 30;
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
  /** Values that ops kept for later calls (OpCall::keep()), and those that they found. */
  int64_t kept_made = 0;
  int64_t kept_hits = 0;
  /** What RunLimits::max_bytes counts, in three parts. An object is in the part of the value that had it first,
   * so a value that only passes through a group adds its book to renamed_bytes and not its content. */
  int64_t given_bytes = 0; /* literals, inputs, state, grids from the data source */
  int64_t result_bytes = 0;
  int64_t renamed_bytes = 0;
  /** What the cache threw out when the run had ended. */
  Cache::Thrown thrown_out;
};

/** State that a run didn't take over. */
struct DroppedState {
  NodePath path;
  string why;
};

struct RunResult {
  /** One for each output of the root, in the order of their ids. Empty after an error, but with
   * RunOptions::each_output only an output that failed is `none`. */
  Vector<Datum> outputs;
  /** Only with RunOptions::each_output: one for each output, without a code if it worked. */
  Vector<Error> errors;
  /** Only with RunOptions::copy_row_keys. Empty if the run ended with an error; with RunOptions::each_output it has the
   * parts in the outputs that worked. */
  CopyRowKeys copy_row_keys;
  /** For the next run. After an error, and always with RunOptions::each_output, it is the state that was given. */
  State state;
  Vector<DroppedState> dropped;
  RunStats stats;
  /** The error that ended the run. With RunOptions::each_output, `error` holds the first entry of `errors`. */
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
  /** An error ends only the outputs of the root that need the value, and RunResult::errors has one for each output.
   * run() returns false if any output failed.
   *
   * - Limits of the whole run (steps, op calls, bytes, state) fail every output, also those that were ready or had an
   *   error of their own. So the order of the outputs doesn't decide which of them has a value. An error before the
   *   first output (such as a script that doesn't compile) fails every output too.
   * - The values of feedback writes aren't worked out, so a write can't fail, and there is no new state. */
  bool each_output = false;
  /** Fills RunResult::copy_row_keys, which says for each copied part in the outputs on which row it stands. Turning
   * the option on leaves results, hashes, statistics and cache contents unchanged. Filling takes about 3 ms for 10,000
   * copied parts with different keys, also if the cache has everything. */
  bool copy_row_keys = false;
  /** An op that fails may give what it had made until then, for a host to show (Error::partial). That can take as long
   * as the op itself. Values, hashes, cache contents and the errors' texts stay the same. RunLimits::max_bytes doesn't
   * count it. */
  bool partial_results = false;
  /** For tests. */
  RuleSwitches rule;
};

/** Runs a program that check() accepted, with values that check_values() accepted; @p layout is
 * check()'s. The first error ends the run (but see RunOptions::each_output). @p state may not be @p result's own.
 *
 * At the end, also after an error, the cache throws out what is over its limit. A strict run that is refused
 * leaves the cache as it was. */
bool run(const Program &program, const OpTable &table, const Layout &layout, const RunValues &values,
         const State &state, Cache &cache, const RunOptions &options, RunResult &result);

/** @p v as a value of type @p to, to which its type converts. An int becomes the nearest float. A
 * float loses its fraction, and one that no int can hold becomes the nearest int. */
Value convert(const Value &v, TypeId to);

} // namespace ubertopo::proc
