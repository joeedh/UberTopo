#pragma once

/** \file
 * The corners of chamfers with a patch (plan docs/plans/2026-12-30-chamfers/corner-styles.md), as geometry alone.
 *
 * In a way that solve_corner() finds, the planes at a vertex are extended until they meet. Here each contact line and each
 * edge that isn't selected ends at a place that the style gives, and a patch fills what is left between the ends. */

#include "ubertopo/ops/chamfer/corner.h"

namespace ubertopo::ops {

enum class CornerPatchStyle : uint8_t {
  /** The patch goes through the points where the chamfers' borders meet on the faces. With three edges it is a triangle. */
  Flat,
  /** Each chamfer ends square to its edge. */
  Square,
};

/** Why a style doesn't fit at a corner. */
enum class CornerMisfit : uint8_t {
  None,
  /** Two of the faces and chamfers would cross or touch each other. */
  FacesCross,
  /** A face or a chamfer would cross or touch itself. */
  FaceNotSimple,
  /** The patch would cross or touch itself, a face or a chamfer, or it has no area. */
  PatchCrosses,
  /** The faces around a new vertex wouldn't form one fan. */
  NoFan,
};

const char *corner_misfit_name(CornerMisfit misfit);

struct CornerStyleSolution {
  /** Ok, or the same refusal as from solve_corner(), but never NoWay or TooManyPlanes. */
  CornerCode code = CornerCode::Ok;
  /** The face or the edge that a refusal is about, or no id. */
  ident::PersistentId id;
  /** For a refusal, one sentence. */
  std::string message;
  /** A misfit does not refuse the corner, because solve_corner() may still find a way to build the corner. */
  CornerMisfit misfit = CornerMisfit::None;
  /** The corner, if the style fits. It has no patch if the chamfers' ends meet without one. */
  CornerWay way;

  bool ok() const
  {
    return code == CornerCode::Ok;
  }
  bool fits() const
  {
    return ok() && misfit == CornerMisfit::None;
  }
};

/**
 * Makes the corner in one of the styles that have a patch.
 *
 * - At least two edges must be selected. With one, all styles are the same, and solve_corner() has the answer.
 * - There is no limit to the number of planes.
 * - The points don't depend on the ids or on where the ring starts, except for rounding. The ids only decide between
 *   diagonals of the patch that are equally long.
 * - Nothing is written to the log: a style that doesn't fit isn't a refusal.
 * - It can be called from several threads.
 *
 * @param triangles divides the patch into triangles also if it is flat, and gives none of them a fourth corner. This is for
 *   coordinates whose rounding would bend a face with more corners.
 */
CornerStyleSolution solve_corner_style(const ChamferCorner &corner, CornerPatchStyle style, bool triangles = false);

} // namespace ubertopo::ops
