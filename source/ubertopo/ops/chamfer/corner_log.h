#pragma once

/** \file
 * The log of corners that couldn't be chamfered. Each is one line with all that is needed to solve it again, so a
 * logged corner can become a test. */

#include <functional>
#include <string>
#include <string_view>

#include "ubertopo/ops/chamfer/corner.h"

namespace ubertopo::ops {

/** Gets one line, without a line end. It is called from the thread that solves the corner, so from several at once. */
using CornerLogFn = std::function<void(std::string_view line)>;

/** Where the lines go. An empty function means stderr, as at the start. A call that is already running in another
 * thread may still use the old one. */
void set_corner_log(CornerLogFn fn);

/** The line for a refused corner. Numbers are written so that reading them gives the same bits. */
std::string write_corner(const ChamferCorner &corner, CornerCode code);

/** Reads what write_corner() wrote. False if @p line is something else; then @p corner is unspecified. */
bool read_corner(std::string_view line, ChamferCorner &corner, CornerCode &code);

/** Writes a corner to the log, unless its vertex was logged before in this run for the same reason. Corners without a
 * vertex id are told apart by their line. solve_corner() calls this. */
void log_corner(const ChamferCorner &corner, CornerCode code);

/** Lets every corner be logged again. */
void forget_logged_corners();

} // namespace ubertopo::ops
