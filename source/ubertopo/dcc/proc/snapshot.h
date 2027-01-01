#pragma once

/** \file
 * What a graph takes from the document besides itself (plan 2026-12-23-bridge-spike §3.9): blocks
 * that a value parameter of an op points to, read into snapshots and grids.
 *
 * An op's value parameter of a snapshot type or a grid type is a pointer in coredcc. A ProcSnapshotKind
 * says which blocks it may point to and how they are read. Ids from outside enter a graph only this way
 * (DEC-025).
 *
 * Stamps (docs/plans/2026-12-23-evaluator-core/grids.md):
 * - Without a stamp every translation hashes the whole block, to see that it is the same. A grid of
 *   2,000 x 2,000 samples is 32 MB.
 * - A stamp stands for the state of a payload. The bridge skips hashing a block whose stamp is unchanged. Two states
 *   with different content must never have the same stamp in one process, also not when they are of two
 *   payloads, one of which is gone.
 * - A host with a payload of its own keeps a Hash128 in it. It takes a new one from next_stamp() in three
 *   places: when the payload is made, when it is loaded or copied, and after each change of its content, undo
 *   and redo included.
 * - Forgetting one of these gives an old result without an error. ProcBridge::check_stamps() finds it: run the
 *   host's tests with it.
 * - Not good enough: a counter in each payload that starts at 0 or 1. Another payload at the same address
 *   may have reached the same number.
 * - Taking a new stamp although nothing changed is allowed. The block is hashed once more, and the texts stay
 *   the same.
 * - For a complex use complex_stamp() (complex_stamp.h).
 */

#include "ubertopo/proc/graph/values.h"
#include "ubertopo/proc/value/grid.h"

namespace ubertopo::dcc {

/** How the snapshots or the grids of one type are made. */
struct ProcSnapshotKind {
  /** The name of the snapshot type or grid type in the op table. */
  proc::string type;
  /** The name of the block type, and of the struct that a pointer to such a block has. */
  proc::string block;
  /** A hash of everything that read() or read_grid() uses. A snapshot is made again when it differs, so it
   * may cover more. @p data is the block's, never null. */
  proc::Hash128 (*content)(const void *data) = nullptr;
  /** For a snapshot type. Appends the rows. The same content has to give the same rows in the same order.
   * Returns false and says why for a block that can't be used: the text follows "parameter NAME: ". */
  bool (*read)(const void *data, proc::Vector<proc::SnapshotRow, 1> &rows, proc::string &why) = nullptr;
  /** For a grid type. Copies the samples into a grid (proc::Grid::make). The same content has to give the
   * same grid. Null, with a reason, for a block that can't be used. A block without samples may give a grid
   * of 0 x 0: whether that is an error is up to the op. */
  proc::GridPtr (*read_grid)(const void *data, proc::string &why) = nullptr;
  /** Optional: the payload's stamp, see above. content() is only called when it is another one, or when the
   * block's data is at another address. A stamp of zeros says nothing: the block is then hashed. Has to be
   * fast, since every translation asks for it. */
  proc::Hash128 (*stamp)(const void *data) = nullptr;
};

/** A stamp that nobody had before in this process. All kinds share one counter. Any thread may call it. */
proc::Hash128 next_stamp();

/** Ordinary data that a program makes and passes on, like the op table. */
class ProcSnapshots {
public:
  /** Replaces the kind of that type, if there is one. */
  void add(ProcSnapshotKind kind);
  /** Null if there is none. Valid until the next add(). */
  const ProcSnapshotKind *find(const proc::string &type) const;

private:
  proc::Vector<ProcSnapshotKind> kinds_;
};

} // namespace ubertopo::dcc
