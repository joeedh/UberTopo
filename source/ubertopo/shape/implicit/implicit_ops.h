#pragma once

/** \file
 * The op that makes a body of a program in the language of implicit surfaces (docs/implicit-language.md,
 * docs/plans/2026-12-31-implicit-report.md). */

#include <string_view>

#include "ubertopo/proc/graph/op_table.h"

namespace ubertopo::shape {

inline constexpr const char *kImplicitOp = "body.implicit";
inline constexpr const char *kImplicitUnitType = "implicit_unit";
/** The items of the enum. */
inline constexpr const char *kImplicitUnits[] = {"m", "cm", "mm"};

/** Adds body.implicit. The table needs the type `body` first (add_shape_ops()).
 *
 * - `text`: the program. It defines `sdf(p)`.
 * - `unit`: the unit of the program's numbers. The body is in metres.
 * - `low` and `high`: two corners of the space in which the mesher looks for the surface, in the program's unit. It cuts
 *   the surface off at the border of this space.
 * - `detail`: the smallest thing that should show, in the program's unit. The surface is built from cells of a third of
 *   it. Half the detail takes about four times as long and gives four times as many triangles; a million is the limit.
 * - The output `body` has a face for each triangle, with the names and materials of the program's parts. A face without
 *   a part has neither.
 * - The output `report` is the text of implicit_report().
 *
 * An error has the line of the program, or the place in the model. */
bool add_implicit_ops(proc::OpTable &table, proc::string &why);

/** With the op's defaults. */
struct ImplicitSettings {
  std::string_view text;
  double low[3] = {-1, -1, -1}, high[3] = {1, 1, 1};
  double detail = 0.05;
};
/** Whether the op can read the text, and has a space and a detail that are possible at all. It takes some milliseconds:
 * for a command that refuses a mistake before it changes a document. It doesn't look for the surface, so the op can
 * still fail. @p why gets the mistake, with its line if it is in the text. */
bool check_implicit(const ImplicitSettings &settings, proc::string &why);

} // namespace ubertopo::shape
