#pragma once

/* What feedback nodes keep from one run to the next (docs/plans/2026-12-23-bridge-spike.md, 3.7).
 *
 * As a text, with one form for a state as the graph has:
 *
 *   state = "ubertopo-state 1"  entry*  "end"
 *   entry = "state" PATH TYPE (literal | STRING)       by path; an object's bytes are in quotes
 *           ("  level" HASH INT)*                      ids that have another level than the path's depth
 *           ("  pair" HASH ID HASH)*                   a completed id, the group node, the inner id
 *   PATH  = (ID "/")* ID                               the group nodes from the root, and the read */

#include "ubertopo/proc/graph/ir.h"
#include "ubertopo/proc/value/datum.h"

namespace ubertopo::proc {

/** The group nodes from the root, and then a node. */
using NodePath = Vector<int64_t, 4>;
int compare_paths(const NodePath &a, const NodePath &b);
/** `30/9/41` */
string path_text(const NodePath &path);

struct StateEntry {
  /** The last one is the feedback read. */
  NodePath path;
  Datum value;
};

struct State {
  /** By path, each once. */
  Vector<StateEntry, 1> entries;

  const Datum *find(const NodePath &path) const;
};

/** Over the paths and the values' hashes. */
Hash128 hash_state(const State &state);

string write_state(const OpTable &table, const State &state);
/** Reads a text that anyone may have written. Whether a graph has a use for an entry is for run()
 * to say. */
bool read_state(std::string_view text, const OpTable &table, const Limits &limits, State &state, Error &error);

} // namespace ubertopo::proc
