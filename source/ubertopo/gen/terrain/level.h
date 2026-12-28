#pragma once

/* Ground that is level where something stands on it (docs/plans/2026-12-28-small-site/ops.md, "terrain.level"): which
 * samples have to be fixed, and how the ground leads from there to where it was. No graph is needed here.
 *
 * Samples are numbered row by row, as in a heightfield. Heights and lengths are in metres. Everything is made of
 * + - * / and std::sqrt, and every result is the largest or the smallest of numbers that don't depend on each other. So
 * neither an order nor a number of threads changes a bit of it. */

#include "ubertopo/proc/graph/op_table.h"

namespace ubertopo::terrain {

using litestl::util::Vector;

/** Which sample is where. The origin is in the middle of all samples. */
struct SampleGrid {
  int rows = 0, columns = 0;
  double spacing = 1;

  int size() const
  {
    return rows * columns;
  }
  double x(int column) const
  {
    return (column - (columns - 1) / 2.0) * spacing;
  }
  double y(int row) const
  {
    return (row - (rows - 1) / 2.0) * spacing;
  }
};

/** A rectangle in plan. Its length goes along (ux, uy), whose length is 1. Without a width it is a line. */
struct Rectangle {
  double x = 0, y = 0;
  double ux = 1, uy = 0;
  double half_length = 0, half_width = 0;
};

/** Whether the rectangle and the box around (x, y) that goes qx and qy to each side have more in common than their
 * edges. */
bool box_overlaps(const Rectangle &r, double x, double y, double qx, double qy);
/** How far the two are from each other, or 0. */
double box_distance(const Rectangle &r, double x, double y, double qx, double qy);

/** Whether the surface at any place less than @p beyond from the rectangle depends on this sample. For @p beyond 0
 * those are the places inside. A sample reaches two spacings far along x and along y. */
bool sample_touches(const SampleGrid &grid, const Rectangle &r, int row, int column, double beyond = 0);

/** The rows and columns whose samples may touch it, the last ones included. Empty if it is far outside. */
struct SampleRange {
  int row0 = 0, row1 = -1, column0 = 0, column1 = -1;
};
SampleRange samples_near(const SampleGrid &grid, const Rectangle &r, double beyond = 0);

/** A sample whose height is given. */
struct FixedSample {
  int sample = 0;
  double height = 0;
  /** Whether the ground around has to lead to it. If not, it only stays as it is. */
  bool leads = true;
};

/** Two fixed samples that are too close together for their heights. */
struct SteepPair {
  int low = 0, high = 0;
  /** The slope between them. No other pair needs a larger one. */
  double slope = 0;
};

/** Gives the fixed samples their heights. Every other sample moves as little as it can, so that it lies at most
 * @p slope x distance above or below each fixed one that leads. So no two neighbours are steeper than that, unless they
 * were so before.
 *
 * @p fixed has each sample at most once and in rising order. False if two of them, of which at least one leads, are
 * steeper than @p slope. Then @p heights hasn't changed, and @p steep is the steepest pair. Of several that are equally
 * steep, it doesn't depend on anything but the heights which one that is. */
bool lead_to_fixed(const SampleGrid &grid, const Vector<FixedSample> &fixed, double slope, Vector<double> &heights,
                   SteepPair &steep);

/** The next larger multiple of 0.01, as a message gives it. */
double slope_that_does(double needed);

/** The op terrain.level: ground that is exactly level under rectangles. */
void terrain_level(proc::OpCall &call);
/** The op terrain.level_along: ground that is level across a line, and beside it leads to where it was. Places that
 * were made level before can be kept. */
void terrain_level_along(proc::OpCall &call);

} // namespace ubertopo::terrain
