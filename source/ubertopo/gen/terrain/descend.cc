/* The op ground.descend. */

#include "ubertopo/gen/terrain/follow.h"

#include "ubertopo/proc/nodes/columns/column_call.h"
#include "ubertopo/shape/units.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::terrain {

using namespace proc;
using shape::HeightRow;
using shape::Measured;

/* The least `spacing`, in metres. */
constexpr double kLeastRowGap = 1;
/* The ground is read this many times in each gap between two samples, along the line and across it. */
constexpr int kReads = 4;
/* Across the line, at most this many places on each side. */
constexpr int kMostAcross = 256;
/* The line may stand this many metres too high while its rows are adjusted. Afterwards all of it is moved down by
 * what is left. */
constexpr double kCloseEnough = 0.001;
constexpr int kMostRounds = 40;

namespace {

/* The highest that the river may be at a place of its line. */
struct Limit {
  double distance = 0, height = 0;
};

struct Descent {
  enum : int { kTerrain, kCurve, kWidth, kSpacing, kBelow, kLeastFall };
  OpCall &call;
  const Terrain &terrain;
  const Measured along;
  const curves::HeightfieldView ground;
  const double half_width, spacing, below, least_fall;
  Crossing part;
  Vector<Limit> limits;
  Vector<HeightRow> rows;

  explicit Descent(OpCall &c)
      : call(c), terrain(c.object<Terrain>(kTerrain)), along(c.object<shape::Path>(kCurve)), ground(&terrain.field()),
        half_width(c.number(kWidth) / 2), spacing(c.number(kSpacing)), below(c.number(kBelow)),
        least_fall(c.number(kLeastFall))
  {
  }

  bool check_number(int input, const char *what, double value, double least)
  {
    if (value >= least) {
      return true;
    }
    string message = op_says(call) + "the ";
    append(message, what);
    append(message, " is ");
    append_float(message, call.number(input));
    append(message, ", but has to be at least ");
    append_float(message, least);
    call.fail(std::move(message), input);
    return false;
  }

  /* The lowest ground on a line across the river, which goes `reach` to both sides of a place that lies `ahead` of the
   * frame. Places beyond the samples don't count. */
  double lowest(const Frame &frame, double ahead, double reach) const
  {
    const curves::Heightfield &field = terrain.field();
    const FrameMatrix m = matrix_of(frame);
    const double ux = m.m[0][0], uy = m.m[1][0];
    const double x = frame.at[0] + ahead * ux, y = frame.at[1] + ahead * uy;
    const int count = int(std::min(std::ceil(reach * kReads / terrain.spacing()), double(kMostAcross)));
    double out = HUGE_VAL;
    for (int i = -count; i <= count; i++) {
      const double side = count == 0 ? 0 : reach * i / count;
      const double px = (x - side * uy) * kSteps, py = (y + side * ux) * kSteps;
      if (std::fabs(px) <= -field.x0 && std::fabs(py) <= -field.y0) {
        out = std::min(out, ground.height(px, py) / kSteps);
      }
    }
    return out;
  }

  /* What the ground allows, at places close to each other. Nothing upstream counts for a place yet. */
  void find_limits()
  {
    const double step = terrain.spacing() / kReads, length = part.leave - part.enter;
    const int count = std::max(int(std::ceil(length / step)), 1);
    for (int i = 0; i <= count; i++) {
      const double at = i == count ? part.leave : part.enter + length * i / count;
      const Frame frame = along.at_distance(at);
      double low = lowest(frame, 0, half_width);
      /* where the line ends on the samples, the bed goes on in half a circle */
      if (i == 0 || i == count) {
        for (int k = 1; k * step < half_width; k++) {
          const double ahead = k * step;
          low = std::min(low, lowest(frame, i == 0 ? -ahead : ahead,
                                     std::sqrt(half_width * half_width - ahead * ahead)));
        }
      }
      limits.append({at, low - below});
    }
  }

  /* No row is higher than the fall from the one before allows. */
  void let_fall()
  {
    for (int i = 1; i < int(rows.size()); i++) {
      const double gap = rows[i].distance - rows[i - 1].distance;
      rows[i].height = std::min(rows[i].height, rows[i - 1].height - least_fall * gap);
    }
  }

  /* Grades with which the line never rises between two rows: at most twice the smaller of the slopes on both sides. */
  void find_grades()
  {
    const int last = int(rows.size()) - 1;
    const auto slope = [&](int gap) {
      return (rows[gap + 1].height - rows[gap].height) / (rows[gap + 1].distance - rows[gap].distance);
    };
    rows[0].grade = slope(0);
    rows[last].grade = slope(last - 1);
    for (int i = 1; i < last; i++) {
      const double a = slope(i - 1), b = slope(i);
      rows[i].grade = a < 0 && b < 0 ? 2 * a * b / (a + b) : 0;
    }
  }

  /* Rows as high as the limits allow. A round moves both ends of a gap down by as much as the line is too high between
   * them, so rounds only ever lower the line. */
  void fit_rows()
  {
    const double length = part.leave - part.enter;
    const int gaps = std::max(int(std::ceil(length / spacing)), 1);
    int next = 0;
    double low = HUGE_VAL;
    for (int i = 0; i <= gaps; i++) {
      const double at = i == gaps ? part.leave : part.enter + length * i / gaps;
      /* the lowest limit up to here: the river can't rise behind it */
      for (; next < int(limits.size()) && limits[next].distance <= at; next++) {
        low = std::min(low, limits[next].height);
      }
      rows.append({at, low, 0});
    }
    Vector<double> down;
    double left = 0;
    for (int round = 0; round < kMostRounds; round++) {
      let_fall();
      find_grades();
      down.clear();
      down.resize(rows.size());
      std::fill(down.begin(), down.end(), 0.0);
      left = 0;
      int gap = 0;
      double c[4];
      shape::cubic_between(rows[0], rows[1], c);
      for (const Limit &limit : limits) {
        while (gap + 1 < gaps && limit.distance > rows[gap + 1].distance) {
          gap++;
          shape::cubic_between(rows[gap], rows[gap + 1], c);
        }
        const double t = limit.distance - rows[gap].distance;
        const double over = c[0] + t * (c[1] + t * (c[2] + t * c[3])) - limit.height;
        if (over > 0) {
          left = std::max(left, over);
          down[gap] = std::max(down[gap], over);
          down[gap + 1] = std::max(down[gap + 1], over);
        }
      }
      if (left <= kCloseEnough) {
        break;
      }
      for (int i = 0; i < int(rows.size()); i++) {
        rows[i].height -= down[i];
      }
    }
    for (HeightRow &row : rows) {
      row.height -= left;
    }
  }

  void run()
  {
    if (!check_number(kWidth, "width", half_width, 0) || !check_number(kSpacing, "spacing", spacing, kLeastRowGap) ||
        !check_number(kLeastFall, "least fall", least_fall, 0))
    {
      return;
    }
    string why;
    if (!find_stretch(terrain, along, part, why)) {
      return call.fail(op_says(call) + why, kCurve);
    }
    /* rows less than 1 cm from an end of the path are at that end */
    const double length = along.length();
    part.enter = part.enter < shape::kLeastLength ? 0 : part.enter;
    part.leave = length - part.leave < shape::kLeastLength ? length : part.leave;
    if (!(part.leave - part.enter >= kLeastRowGap)) {
      string message = op_says(call) + "the curve is on the samples of the terrain for only ";
      append_metres(message, part.leave - part.enter);
      append(message, ", but needs at least 1 m of them");
      return call.fail(std::move(message), kCurve);
    }
    if (!check_row_count(call, int64_t(std::min(std::ceil((part.leave - part.enter) / spacing), 0x1p40)) + 3) ||
        !check_row_count(call, int64_t(std::min((part.leave - part.enter) * kReads / terrain.spacing(), 0x1p40))))
    {
      return;
    }
    find_limits();
    fit_rows();
    give();
  }

  void give()
  {
    const double length = along.length();
    /* beyond the samples the grade stays that of their edge */
    Vector<HeightRow> all;
    if (part.enter > 0) {
      const HeightRow &first = rows[0];
      all.append({0, first.height - first.grade * part.enter, first.grade});
    }
    for (const HeightRow &row : rows) {
      all.append(row);
    }
    if (part.leave < length) {
      const HeightRow last = rows.last();
      all.append({length, last.height + last.grade * (length - part.leave), last.grade});
    }
    shape::HeightLine line(all);
    const shape::Steepest most = shape::steepest(line);
    if (most.grade > shape::kMostGrade) {
      return call.fail(op_says(call) + "the ground falls too steeply for a river: " + shape::grade_text(most), kCurve);
    }
    string why;
    ObjectPtr made = shape::make_path(shape::waypoints_of(along.path), false, why, std::move(line));
    if (!made) {
      return call.fail(op_says(call) + why);
    }
    call.give(0, std::move(made));
  }
};

} // namespace

void ground_descend(OpCall &call)
{
  Descent(call).run();
}

} // namespace ubertopo::terrain
