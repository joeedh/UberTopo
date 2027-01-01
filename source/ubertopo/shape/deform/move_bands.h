#pragma once

/* Turns or bends a shape: cuts it into bands and moves their corners by a formula. What the ops shape.twist and
 * shape.bend have in common (docs/plans/2026-12-29-graph-bending/ops.md). */

#include "ubertopo/shape/deform/band_cuts.h"

namespace ubertopo::shape {

/** move_bands() writes this int column, which is not an agreed column. Each value gives a face's band
 * (BandCuts::Piece). */
inline constexpr const char *kBandColumn = "band";

/** The most that one band may turn. */
inline constexpr double kMostBandDegrees = 45;

/** The number of bands that an op takes if the user gives 0: one for each 10 degrees or part of them, and at least 1. An
 * angle that is too large by the rounding of a calculation, up to 0.00001 degrees, gets no more for that. It can be more
 * than kMostBands. */
double automatic_bands(double degrees);

/** Where a place goes, both in the frame of the axis and in metres. The function applies the change from z = 0 on. The
 * rotation grows until z = @p length, where the total reaches @p angle (in radians).
 *
 * - Geometry before z = 0 does not move. Geometry past @p length moves as one rigid piece.
 * - Every plane square to the axis stays flat and keeps its shape. The function places each point between two cuts
 *   on the straight line that joins the formula's results at the two cuts.
 * - The formula itself must leave every place unmoved for an angle of 0.
 * - Results must match bit for bit on every machine, so the code uses only + - * /, std::sqrt and detmath. */
using BandFormula = double3 (*)(const double3 &p, double length, double angle);

/** Whether the numbers are finite, and the bands neither too many nor too few or too narrow. The call fails if not, and
 * the message begins with the name of the op. */
bool check_bands(proc::OpCall &call, const Bands &bands);

/** Whether the level is between two cuts, and not on one, before the beginning or beyond the end. */
inline bool is_between_cuts(uint32_t level, const Bands &bands)
{
  return level % 2 == 0 && level > 0 && int(level / 2) <= bands.count;
}

/** Where a place goes, both in the frame of the axis: by the formula on the cuts and outside the bands, and between two
 * cuts to the straight line between what the formula says at both. @p level is Bands::level_of() its z. Corners of
 * shapes and the frames of placed parts (place_ops.h) both move by this function, so they stay together. */
double3 move_place(const double3 &local, uint32_t level, const Bands &bands, BandFormula formula);

/** From the frame of the axis back to the space of the shape, in metres. False if the result is not a number or more
 * than 8192 m from the origin in a direction, which is as far as a shape can reach. */
bool place_from_local(const proc::FrameMatrix &axis, const double3 &local, double (&metres)[3]);

/** What an op checks after the cuts and before the move, when the new points are there too. False if it has failed the
 * call. */
using BandCheck = bool (*)(proc::OpCall &call, const Shape &s, const Bands &bands, const BandCuts &cuts);

/** The changed shape, or null if the call has failed.
 *
 * - A piece that is no longer flat becomes triangles. That is decided as if its band turned by kMostBandDegrees or half
 *   of it, both ways, and not by the real angle, so that another angle doesn't change any id.
 * - A face that is neither cut nor divided keeps its id. A piece gets one from the face and its corners, and a new
 *   point one from the edge and the number of the cut. Pieces have the draw key and all columns of their face.
 * - The spaces stay as they are.
 *
 * Fails, with the name of the op and what is wrong, for a length that isn't above 0, numbers that aren't finite, a
 * number of bands that isn't from 1 to kMostBands, bands that are too narrow or turn too far, points that would be
 * too far from the origin, two corners that fall together, and a face that has no area left. And if @p check fails. */
proc::ObjectPtr move_bands(proc::OpCall &call, const Shape &s, const Bands &bands, BandFormula formula,
                           BandCheck check = nullptr);

} // namespace ubertopo::shape
