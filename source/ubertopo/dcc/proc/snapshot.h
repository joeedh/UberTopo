#pragma once

/** \file
 * What a graph takes from the document besides itself (plan 2026-12-23-bridge-spike §3.9): blocks
 * that a value parameter of an op points to, read into snapshots.
 *
 * An op's value parameter of a snapshot type is a pointer in coredcc. A ProcSnapshotKind says which
 * blocks it may point to and how they are read. Ids from outside enter a graph only this way
 * (DEC-025).
 */

#include "ubertopo/proc/values.h"

namespace ubertopo::dcc {

/** How the snapshots of one type are made. */
struct ProcSnapshotKind {
  /** The snapshot type's name in the op table. */
  proc::string type;
  /** The name of the block type, and of the struct that a pointer to such a block has. */
  proc::string block;
  /** A hash of everything that read() uses. A snapshot is made again when it differs, so it may cover
   * more. @p data is the block's, never null. */
  proc::Hash128 (*content)(const void *data) = nullptr;
  /** Appends the rows. The same content has to give the same rows in the same order. Returns false and
   * says why for a block that can't be used: the text follows "parameter NAME: ". */
  bool (*read)(const void *data, proc::Vector<proc::SnapshotRow, 1> &rows, proc::string &why) = nullptr;
};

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
