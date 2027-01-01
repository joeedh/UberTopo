/* The list of steps for ops that have changed (docs/design/procedural-migrations.md). A row reads: a node of this op and
 * version becomes one of the next version. For example
 *
 *   {"sweep", 2, [](OldNode &n) { n.rename_input("curve", "path"); }},
 *
 * No step is needed for a new input that is optional or has a default, nor for a renamed enum item or list field
 * (proc::FormerName). Rows are never removed, since documents of every version are around. If an item is renamed, look
 * for its old name here: steps use the names of today. */

#include "ubertopo/dcc/proc/migrations.h"

namespace ubertopo::dcc {

/* The ops that have changed so far need no step, and an array can't be empty. The first row replaces this one. */
static constexpr std::span<const MigrationStep> kSteps;

std::span<const MigrationStep> proc_migrations()
{
  return kSteps;
}

} // namespace ubertopo::dcc
