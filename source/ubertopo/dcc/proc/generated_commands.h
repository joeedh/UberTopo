#pragma once

/** \file
 * The two commands of generated geometry. Each is one undo step. The kit `ubertopo.procedural` registers them. */

#include "coredcc/base/runtime.h"
#include "coredcc/base/status.h"

namespace ubertopo::dcc {

/** `name`, `location`, `parent` and `select`, as core.object.new has them. An object in the scene, with a block
 * `ubertopo.Generated`, with an empty graph of the kind `ubertopo.procedural`, all three named `name`. The object keeps
 * the block and the block keeps the graph. Outputs `object`, `block` and `graph`. */
inline constexpr const char *kNewGeneratedCommand = "ubertopo.generated.new";
/** `object`: a copy of it, of its block and of the block's graph, in the scene. Groups inside the graph are shared.
 * coredcc's core.object.duplicate copies the object and the block only, so both would show the same graph. With
 * `select` the copy is what is selected, and active. Outputs as above; `graph` is absent if there was none. */
inline constexpr const char *kCopyGeneratedCommand = "ubertopo.generated.copy";
/** Private: the first command runs it. `name` and `graph`. Outputs `block`. */
inline constexpr const char *kCreateGeneratedCommand = "ubertopo.generated.create";

coredcc::Status register_generated_commands(coredcc::Runtime &rt);

} // namespace ubertopo::dcc
