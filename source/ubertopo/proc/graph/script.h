#pragma once

/* The bridge spike's script language, which is thrown away with the spike
 * (docs/plans/2026-12-23-bridge-spike.md, section 3.8).
 *
 *   script     = statement*
 *   statement  = NAME "=" sum ";"
 *   sum        = product (("+" | "-") product)*
 *   product    = factor (("*" | "/") factor)*
 *   factor     = NUMBER | NAME | "-" factor | "(" sum ")"
 *
 * The interface is the signature: its inputs can be read, and each output is assigned once. A name
 * that is neither is a variable, assigned once and before it is read. Everything is a float. */

#include "ubertopo/proc/graph/ir.h"

namespace ubertopo::proc {

/** Makes the nodes that someone would have wired for the script of @p def: those of number_ops.h.
 * @p out gets its interface, the nodes and the results, and @p values one for each of its
 * value_slots(). @p def is sorted. On failure @p error has everything but the definition; the
 * message starts with the line and the column in the script. */
bool compile_script(const Definition &def, const OpTable &table, Definition &out, Vector<Value, 1> &values,
                    Error &error);

} // namespace ubertopo::proc
