#pragma once

/** \file
 * Runs a program once, with p unknown. */

#include "ubertopo/implicit/lang/context.h"
#include "ubertopo/implicit/lang/syntax.h"
#include "ubertopo/implicit/lang/value.h"

namespace ubertopo::implicit::lang {

/** Runs the program's lines and then `sdf(p)`. @p out: the node of the distance. It may still be a constant. */
bool run(Context &context, const Syntax &syntax, int32_t &out);

/** Only runs the lines, and gives the value that @p name has at the end, or unset. For tests. */
bool run_lines(Context &context, const Syntax &syntax, std::string_view name, Value &out);

} // namespace ubertopo::implicit::lang
