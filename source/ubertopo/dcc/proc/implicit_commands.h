#pragma once

/** \file
 * The two commands of implicit models: objects whose shape is a program in the language of docs/implicit-language.md.
 * Each is one undo step. The kit `ubertopo.procedural` registers them.
 *
 * - Such an object is one of `ubertopo.generated.new` whose graph has a single node, `body.implicit`, and the outputs
 *   `body` and `report`. Without the commands, a graph with more nodes can use the same one.
 * - They read the program and check the settings before they change anything. So a mistake in the program is an error
 *   of the command, with its line, and the document stays as it is.
 * - They don't build the surface. The next Generators::update() does, like for every other graph, and the block's
 *   member `error` has what goes wrong there. Its member `texts` has the report.
 * - An undo step holds texts and numbers, never a mesh.
 */

#include "coredcc/base/runtime.h"
#include "coredcc/base/status.h"

namespace ubertopo::dcc {

/** `text`, `unit` (M, CM or MM), `low`, `high` and `detail`, as the node has them
 * (shape/implicit/implicit_ops.h), `partialResults`, as the block has it, and `name`, `location`, `parent` and `select`,
 * as core.object.new has them. Outputs `object`, `block` and `graph`. */
inline constexpr const char *kNewImplicitCommand = "ubertopo.implicit.new";
/** `object`, and those of `text`, `unit`, `low`, `high`, `detail` and `partialResults` that change. Another object that
 * shows the same graph changes too, except for `partialResults`, which belongs to the object's own block. Refused if the
 * graph has other nodes, because then these may not be its only settings. */
inline constexpr const char *kSetImplicitCommand = "ubertopo.implicit.set";

coredcc::Status register_implicit_commands(coredcc::Runtime &rt);

} // namespace ubertopo::dcc
