#pragma once

/** \file
 * The block `ubertopo.Heights`: a grid of height samples in a document, which a graph's `terrain.grid` points to
 * (docs/design/procedural-terrain.md).
 *
 * - The samples are a proc::Grid, which nobody changes. A command that changes some of them (height_commands.h) puts
 *   another grid in the block. So the graph's run, which has the same grid without a copy, stays as it was.
 * - The rows go from south to north and the columns from west to east, in metres. The op, not the block, stores the
 *   sample spacing, because an author may want to change or link that single number.
 */

#include "ubertopo/dcc/proc/snapshot.h"

#include "coredcc/base/runtime.h"
#include "coredcc/lib/library.h"

namespace ubertopo::dcc {

/** The block's type, and the struct of its data. */
inline constexpr const char *kHeightsType = "ubertopo.Heights";

/** The block's data. */
class Heights {
public:
  /** Without samples: 0 x 0. */
  Heights();

  const proc::GridPtr &grid() const
  {
    return grid_;
  }
  /** Not null. */
  void set_grid(proc::GridPtr grid);
  /** Another one after every change, and for every block (snapshot.h). */
  proc::Hash128 stamp() const
  {
    return stamp_;
  }

  /** Nothing: a client block needs a class with bindings. */
  static coredcc::lbt::Struct<Heights> *defineBindings();

private:
  proc::GridPtr grid_;
  proc::Hash128 stamp_;
};

/** Null unless @p h is a live block of the type. */
Heights *heights_of(const coredcc::Library &lib, coredcc::BlockHandle h);

/** The heights that a run used, as they were then. */
struct UsedHeights {
  coredcc::BlockId id;
  /** Zeros: there was no such block. */
  proc::Hash128 stamp;

  bool operator==(const UsedHeights &) const = default;
};
/** What @p id is now. */
UsedHeights used_heights(const coredcc::Library &lib, coredcc::BlockId id);

/** How a graph reads the block (ProcSnapshots). It gives the block's own grid. */
ProcSnapshotKind heights_kind();

/** Registers the block type and its members. The kit `ubertopo.procedural` calls it, before it registers the graphs. */
coredcc::Status register_heights(coredcc::Runtime &rt);

} // namespace ubertopo::dcc
