/* lead_to_fixed(), and which samples a rectangle needs. level_ops.cc has the ops. */

#include "ubertopo/gen/terrain/level.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::terrain {

/* ---- Which samples a rectangle needs ---- */

bool box_overlaps(const Rectangle &r, double x, double y, double qx, double qy)
{
  const double a = r.half_length, b = r.half_width;
  const double px = x - r.x, py = y - r.y;
  const double ax = std::fabs(r.ux), ay = std::fabs(r.uy);
  /* two convex shapes overlap if they do so along the directions of all their sides */
  return std::fabs(px * r.ux + py * r.uy) < a + (qx * ax + qy * ay) &&
         std::fabs(py * r.ux - px * r.uy) < b + (qx * ay + qy * ax) && std::fabs(px) < qx + (a * ax + b * ay) &&
         std::fabs(py) < qy + (a * ay + b * ax);
}

double box_distance(const Rectangle &r, double x, double y, double qx, double qy)
{
  if (box_overlaps(r, x, y, qx, qy)) {
    return 0;
  }
  const double a = r.half_length, b = r.half_width;
  const double px = x - r.x, py = y - r.y;
  /* a corner of one of them is a nearest point */
  double best = HUGE_VAL;
  for (int corner = 0; corner < 4; corner++) {
    const double sx = corner & 1 ? 1 : -1, sy = corner & 2 ? 1 : -1;
    const double cx = px + sx * qx, cy = py + sy * qy;
    const double s = std::max(0.0, std::fabs(cx * r.ux + cy * r.uy) - a);
    const double t = std::max(0.0, std::fabs(cy * r.ux - cx * r.uy) - b);
    best = std::min(best, s * s + t * t);
    const double ex = sx * a * r.ux - sy * b * r.uy, ey = sx * a * r.uy + sy * b * r.ux;
    const double v = std::max(0.0, std::fabs(ex - px) - qx), w = std::max(0.0, std::fabs(ey - py) - qy);
    best = std::min(best, v * v + w * w);
  }
  return std::sqrt(best);
}

/* How far a sample reaches along x and y, in spacings. At exactly this distance its weight is 0. */
constexpr double kReach = 2;

bool sample_touches(const SampleGrid &grid, const Rectangle &r, int row, int column, double beyond)
{
  const double reach = kReach * grid.spacing;
  const double x = grid.x(column), y = grid.y(row);
  return beyond > 0 ? box_distance(r, x, y, reach, reach) < beyond : box_overlaps(r, x, y, reach, reach);
}

SampleRange samples_near(const SampleGrid &grid, const Rectangle &r, double beyond)
{
  const double more = beyond + kReach * grid.spacing;
  const double ax = std::fabs(r.ux), ay = std::fabs(r.uy);
  const double far_x = r.half_length * ax + r.half_width * ay + more;
  const double far_y = r.half_length * ay + r.half_width * ax + more;
  /* one more on each side, for the rounding; the limits come before the conversion, as an int has less room */
  const auto low = [&](double from, int count) {
    return int(std::clamp(std::floor(from / grid.spacing + (count - 1) / 2.0) - 1, 0.0, double(count)));
  };
  const auto high = [&](double to, int count) {
    return int(std::clamp(std::ceil(to / grid.spacing + (count - 1) / 2.0) + 1, -1.0, double(count - 1)));
  };
  return {low(r.y - far_y, grid.rows), high(r.y + far_y, grid.rows), low(r.x - far_x, grid.columns),
          high(r.x + far_x, grid.columns)};
}

/* ---- How the ground leads to the fixed samples ---- */

/* Fixed samples can be steeper by this many metres of height, so that a slope which just fits isn't refused for its
 * rounding. */
constexpr double kNoStep = 1e-6;
/* The samples are taken in squares of this many rows and columns. */
constexpr int kSquare = 16;

/* A fixed sample that others have to follow. */
struct Source {
  int row, column;
  double height;
};

/* The sources in one square. */
struct SourceGroup {
  int row0, row1, column0, column1;
  int first, count;
  double highest;
};

/* Those of @p fixed that lead, without the ones whose neighbours all lead to the same height. From such a one, the way
 * to any sample outside passes one of the others that is as high and nearer. */
static Vector<Source> sources_of(const SampleGrid &grid, const Vector<FixedSample> &fixed)
{
  Vector<double> height;
  height.resize(grid.size());
  Vector<uint8_t> leads;
  leads.resize(grid.size());
  std::fill(leads.begin(), leads.end(), uint8_t(0));
  for (const FixedSample &f : fixed) {
    height[f.sample] = f.height;
    leads[f.sample] = f.leads;
  }
  Vector<Source> out;
  for (const FixedSample &f : fixed) {
    if (!f.leads) {
      continue;
    }
    const int row = f.sample / grid.columns, column = f.sample % grid.columns;
    bool inside = true;
    for (int r = std::max(row - 1, 0); r <= std::min(row + 1, grid.rows - 1); r++) {
      for (int c = std::max(column - 1, 0); c <= std::min(column + 1, grid.columns - 1); c++) {
        const int i = r * grid.columns + c;
        inside = inside && leads[i] && height[i] == f.height;
      }
    }
    if (!inside) {
      out.append({row, column, f.height});
    }
  }
  return out;
}

/* Puts the sources of a square next to each other. */
static Vector<SourceGroup> group_sources(Vector<Source> &sources)
{
  std::sort(sources.begin(), sources.end(), [](const Source &a, const Source &b) {
    const int ar = a.row / kSquare, br = b.row / kSquare, ac = a.column / kSquare, bc = b.column / kSquare;
    return ar != br ? ar < br : ac != bc ? ac < bc : a.row != b.row ? a.row < b.row : a.column < b.column;
  });
  Vector<SourceGroup> out;
  for (int i = 0; i < int(sources.size()); i++) {
    const Source &s = sources[i];
    if (out.size() == 0 || out.last().row0 / kSquare != s.row / kSquare ||
        out.last().column0 / kSquare != s.column / kSquare)
    {
      out.append({s.row, s.row, s.column, s.column, i, 0, s.height});
    }
    SourceGroup &g = out.last();
    g.row1 = std::max(g.row1, s.row);
    g.column0 = std::min(g.column0, s.column);
    g.column1 = std::max(g.column1, s.column);
    g.highest = std::max(g.highest, s.height);
    g.count++;
  }
  return out;
}

/* Raises every sample to at least height - fall x distance of every source. The distance is in spacings.
 *
 * A square of samples skips the groups that can't raise any of its samples. What a group can do at most is worked out
 * like the height itself, from its highest source and its least distance. Each step of that keeps the order of two
 * numbers, also when it is rounded, so nothing is skipped that would have changed a bit. */
static void raise_to(const SampleGrid &grid, const Vector<Source> &sources, const Vector<SourceGroup> &groups,
                     double fall, Vector<double> &heights)
{
  struct Near {
    double most;
    int group;
  };
  Vector<Near> near;
  for (int row0 = 0; row0 < grid.rows; row0 += kSquare) {
    const int row1 = std::min(row0 + kSquare, grid.rows);
    for (int column0 = 0; column0 < grid.columns; column0 += kSquare) {
      const int column1 = std::min(column0 + kSquare, grid.columns);
      const auto lowest = [&] {
        double out = HUGE_VAL;
        for (int r = row0; r < row1; r++) {
          for (int c = column0; c < column1; c++) {
            out = std::min(out, heights[r * grid.columns + c]);
          }
        }
        return out;
      };
      double least = lowest();
      near.clear();
      for (int i = 0; i < int(groups.size()); i++) {
        const SourceGroup &g = groups[i];
        const double dx = std::max({0, g.column0 - (column1 - 1), column0 - g.column1});
        const double dy = std::max({0, g.row0 - (row1 - 1), row0 - g.row1});
        const double most = g.highest - fall * std::sqrt(dx * dx + dy * dy);
        if (most > least) {
          near.append({most, i});
        }
      }
      /* the ones that can raise most come first, as the others may have nothing left to do then */
      std::sort(near.begin(), near.end(), [](const Near &a, const Near &b) {
        return a.most != b.most ? a.most > b.most : a.group < b.group;
      });
      for (const Near &n : near) {
        if (n.most <= least) {
          break;
        }
        const SourceGroup &g = groups[n.group];
        for (int i = g.first; i < g.first + g.count; i++) {
          const Source s = sources[i];
          for (int r = row0; r < row1; r++) {
            const double dy = r - s.row, yy = dy * dy;
            double *line = heights.data() + size_t(r) * grid.columns;
            for (int c = column0; c < column1; c++) {
              const double dx = c - s.column;
              const double v = s.height - fall * std::sqrt(dx * dx + yy);
              line[c] = line[c] < v ? v : line[c];
            }
          }
        }
        least = lowest();
      }
    }
  }
}

static void turn_over(Vector<double> &heights)
{
  for (double &v : heights) {
    v = 0 - v;
  }
}

/* Which fixed sample the others would move most, and by how much. */
struct Moved {
  double most = 0;
  /* -1 if none */
  int at = -1;
  bool down = false;
};

/* Puts them back where they belong. @p down: the ground is turned over. */
static void put_fixed(const Vector<FixedSample> &fixed, Vector<double> &heights, bool down, Moved *moved)
{
  for (const FixedSample &f : fixed) {
    const double height = down ? 0 - f.height : f.height;
    const double by = heights[f.sample] - height;
    if (moved && by > kNoStep && by > moved->most) {
      *moved = {by, f.sample, down};
    }
    heights[f.sample] = height;
  }
}

/* Moves the ground, whatever the fixed samples are. If they fit together, none would have moved. */
static Moved lead(const SampleGrid &grid, const Vector<FixedSample> &fixed, double slope, Vector<double> &heights)
{
  Moved out;
  Vector<Source> sources = sources_of(grid, fixed);
  const double fall = slope * grid.spacing;
  put_fixed(fixed, heights, false, nullptr);
  raise_to(grid, sources, group_sources(sources), fall, heights);
  put_fixed(fixed, heights, false, &out);
  /* down is up on the ground turned over */
  turn_over(heights);
  for (Source &s : sources) {
    s.height = 0 - s.height;
  }
  raise_to(grid, sources, group_sources(sources), fall, heights);
  put_fixed(fixed, heights, true, &out);
  turn_over(heights);
  return out;
}

bool lead_to_fixed(const SampleGrid &grid, const Vector<FixedSample> &fixed, double slope, Vector<double> &heights,
                   SteepPair &steep)
{
  Vector<double> made = heights;
  Moved moved = lead(grid, fixed, slope, made);
  if (moved.at < 0) {
    heights = std::move(made);
    return true;
  }
  /* The slope of the pair that fits worst. With that slope another pair can be the worst one, until none is left. The
   * slope grows each time, and there is only so many pairs. */
  while (moved.at >= 0) {
    const FixedSample *own = std::lower_bound(fixed.data(), fixed.data() + fixed.size(), moved.at,
                                              [](const FixedSample &f, int sample) { return f.sample < sample; });
    const int row = moved.at / grid.columns, column = moved.at % grid.columns;
    double most = -HUGE_VAL, rise = 0, run = 1;
    int other = 0;
    for (const FixedSample &f : fixed) {
      if (!f.leads || f.sample == moved.at) {
        continue;
      }
      const double dx = f.sample % grid.columns - column, dy = f.sample / grid.columns - row;
      const double distance = std::sqrt(dx * dx + dy * dy) * grid.spacing;
      const double up = moved.down ? own->height - f.height : f.height - own->height;
      if (up - slope * distance > most) {
        most = up - slope * distance;
        rise = up;
        run = distance;
        other = f.sample;
      }
    }
    const double needed = rise / run;
    if (!(needed > slope)) {
      break;
    }
    steep = moved.down ? SteepPair{other, moved.at, needed} : SteepPair{moved.at, other, needed};
    slope = needed;
    made = heights;
    moved = lead(grid, fixed, slope, made);
  }
  return false;
}

double slope_that_does(double needed)
{
  return std::ceil(needed * 100) / 100;
}

} // namespace ubertopo::terrain
