#include "ubertopo/gen/road/mouth/lane_change.h"

#include "ubertopo/shape/units.h"

namespace ubertopo::road {

using shape::kNearly;

/* The last row up to a distance, or -1. */
static int row_before(const Lane &lane, double distance)
{
  int out = -1;
  while (out + 1 < int(lane.widths.size()) && lane.widths[out + 1].distance <= distance + kNearly) {
    out++;
  }
  return out;
}

bool keeps_width(const Lane &lane, double first, double last, LaneWidth &from, LaneWidth &to)
{
  for (int i = 0; i + 1 < int(lane.widths.size()); i++) {
    from = lane.widths[i];
    to = lane.widths[i + 1];
    if (from.width != to.width && from.distance < last - kNearly && to.distance > first + kNearly) {
      return false;
    }
  }
  const int row = row_before(lane, first);
  from = to = lane.widths[row >= 0 ? row : 0];
  return true;
}

void change_width(Lane &lane, double width, double lo, double hi, double first, double last)
{
  const Vector<LaneWidth, 1> rows = lane.widths;
  const int count = int(rows.size());
  /* the rows that stay: those up to `before`, and those from `after` on */
  int before = row_before(lane, first), after = count;
  while (after > 0 && rows[after - 1].distance >= last - kNearly) {
    after--;
  }
  const double was = rows[before >= 0 ? before : 0].width;
  if (was == width) {
    return;
  }
  /* rows have to be 1 cm apart, so the change begins and ends at a row that is as close as that */
  if (before >= 0 && first - rows[before].distance < shape::kLeastLength) {
    first = rows[before].distance;
    before--;
  }
  if (after < count && rows[after].distance - last < shape::kLeastLength) {
    last = rows[after].distance;
    after++;
  }
  lane.widths.clear();
  for (int i = 0; i <= before; i++) {
    lane.widths.append(rows[i]);
  }
  for (const LaneWidth &row : {LaneWidth{first, was}, LaneWidth{lo, width}, LaneWidth{hi, width}, LaneWidth{last, was}})
  {
    lane.widths.append(row);
  }
  for (int i = after; i < count; i++) {
    lane.widths.append(rows[i]);
  }
}

} // namespace ubertopo::road
