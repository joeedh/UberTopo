#pragma once

/* Every method uvlab and the tests can name: the phase-1 baselines
 * (baseline.h) and the phase-3 stages (W10b onward: lscm.h, tutte.h; W11: abf.h; W12: arap.h, tutte_sd.h). */

#include <span>
#include <string_view>

#include "ubertopo/uv/param/method.h"

namespace ubertopo::uv {

/** The phase-3 stages, in a fixed order (lscm, tutte, tutte-uniform, abf, arap, tutte-sd). */
std::span<const Method *const> param_methods();

/** The baseline or phase-3 stage named @p name, or nullptr. */
const Method *find_method(std::string_view name);

} // namespace ubertopo::uv
