/* curve.stations: places at regular distances along a path (docs/plans/2026-12-24-barriers-and-power-lines/ops.md).
 *
 * All lengths are measured in plan. The order of the operations is part of the result, so a change of it changes
 * hashes. */

#include "ubertopo/shape/path/path_ops.h"

#include "ubertopo/proc/nodes/columns/column_call.h"
#include "ubertopo/proc/nodes/place/placement.h"
#include "ubertopo/shape/path/measured.h"
#include "ubertopo/shape/profile/corner_checks.h"
#include "ubertopo/shape/units.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::shape {

using namespace proc;

/* Inputs. */
constexpr int kCurve = 0, kSpacing = 1, kAnchor = 2;

constexpr int64_t kMaxStations = 1 << 20;

/* Rounding may not decide how many stations there are, so lengths count as equal if they differ by up to 0.5 mm, but no
 * more than a hundredth of the spacing. layout.grid does the same. */
constexpr double kShortage = 0.0005, kShortagePart = 0.01;

/* ---- The table of stations ---- */

class Stations {
public:
  Stations(OpCall &call, const Measured &along, int count)
      : call_(call), along_(along), count_(count), rows_(count), frames_(CellType::Frame, count),
        next_(CellType::Ref, count), is_last_(CellType::Bool, count), distances_(CellType::Float, count),
        numbers_(CellType::Int, count), corners_(CellType::String, count)
  {
  }

  void on_run(PersistentId id, Hash128 draw_key, int64_t number, int run, double part, double distance)
  {
    add(id, draw_key, number, along_.on_run(run, part), distance, "");
  }
  /* The call fails, and the result is false, if the corner has no bisector. */
  bool at_corner(PersistentId id, Hash128 draw_key, int64_t number, int corner)
  {
    const std::string_view key = along_.path.key(along_.point_of(corner));
    Frame frame;
    if (!along_.at_corner(corner, frame)) {
      string message = op_says(call_) + "the path turns by 180 degrees at the corner ";
      append_excerpt(message, key);
      append(message, ", so the station there has no direction");
      call_.fail(std::move(message), kCurve);
      return false;
    }
    add(id, draw_key, number, frame, along_.start(corner), key);
    return true;
  }

  void give()
  {
    /* one station on a closed path isn't its own neighbour */
    const bool around = along_.path.closed() && count_ > 1;
    for (int i = 0; i < count_; i++) {
      next_.add_ref(i + 1 < count_ ? ids_[i + 1] : around ? ids_[0] : ident::kNoId);
      is_last_.add_bool(i + 1 == count_);
    }
    string why;
    Collection out(std::move(rows_));
    out.set(kFrameColumn, frames_.finish(why));
    out.set("number", numbers_.finish(why));
    out.set("next", next_.finish(why));
    out.set("is_last", is_last_.finish(why));
    out.set("distance", distances_.finish(why));
    CellsPtr corners = corners_.finish(why);
    if (!corners) {
      return call_.fail(op_says(call_) + why); /* very long keys */
    }
    out.set("corner", std::move(corners));
    call_.give(0, make_object(std::move(out)));
  }

private:
  void add(PersistentId id, Hash128 draw_key, int64_t number, const Frame &frame, double distance,
           std::string_view corner)
  {
    ids_.append(id);
    rows_.add(id, draw_key);
    add_frame(frames_, frame);
    numbers_.add_int(number);
    distances_.add_float(distance);
    corners_.add_text(corner);
  }

  OpCall &call_;
  const Measured &along_;
  int count_;
  Rows rows_;
  Vector<PersistentId> ids_;
  CellsBuilder frames_, next_, is_last_, distances_, numbers_, corners_;
};

/* Whether a path may have that many stations. If not, the call fails. */
static bool check_count(OpCall &call, double count)
{
  if (count > double(kMaxStations)) {
    string message = op_says(call) + "there would be ";
    append_float(message, count);
    append(message, " stations, which is more than 1048576");
    call.fail(std::move(message), kSpacing);
    return false;
  }
  return check_row_count(call, int64_t(count));
}

/* ---- exact ---- */

/* The stations are at anchor + n * spacing, for every whole number n for which that lies on the path. */
static void spread_exact(OpCall &call, const Measured &along)
{
  const double spacing = call.number(kSpacing), anchor = call.number(kAnchor), length = along.length();
  const double tolerance = std::min(kShortage, spacing * kShortagePart);
  const double almost_one = std::min(kShortage / spacing, kShortagePart); /* the same, in spacings */
  const double first = -std::floor(anchor / spacing + almost_one);
  const double last = std::floor((length - anchor) / spacing + almost_one);
  double count = last - first + 1;
  if (count < 1) {
    string message = op_says(call) + "no station lies on the path, which is ";
    append_float(message, length);
    append(message, " m long");
    return call.fail(std::move(message));
  }
  if (along.path.closed() && count > 1 && (last - first) * spacing >= length - tolerance) {
    count -= 1; /* the last one is where the first one is */
  }
  if (!check_count(call, count)) {
    return;
  }
  Stations out(call, along, int(count));
  int run = 0;
  for (int i = 0; i < int(count); i++) {
    const int64_t n = int64_t(first) + i;
    const double distance = std::min(std::max(anchor + double(n) * spacing, 0.0), length);
    while (run + 1 < along.runs() && along.start(run + 1) <= distance) {
      run++;
    }
    const PersistentId id = call.make_id(n);
    const Hash128 draw_key = ident::derive(ident::tag::ProcDraw, "station", n);
    /* only beside a bend can a run be so short that both of its ends are that close */
    const bool at_start = distance - along.start(run) <= tolerance;
    if (at_start || along.start(run + 1) - distance <= tolerance) {
      if (!out.at_corner(id, draw_key, n, at_start ? run : run + 1)) {
        return;
      }
    }
    else {
      out.on_run(id, draw_key, n, run, (distance - along.start(run)) / along.length(run), distance);
    }
  }
  out.give();
}

/* ---- even ---- */

/* A station at every corner, and equal gaps of at most the spacing in each run. */
static void spread_even(OpCall &call, const Measured &along)
{
  if (call.number(kAnchor) != 0) {
    string message = op_says(call) + "anchor is ";
    append_float(message, call.number(kAnchor));
    append(message, ", but has to be 0 with the spread even");
    return call.fail(std::move(message), kAnchor);
  }
  const double spacing = call.number(kSpacing), almost_one = std::min(kShortage / spacing, kShortagePart);
  Vector<double> gaps;
  double count = along.path.closed() ? 0 : 1;
  for (int run = 0; run < along.runs(); run++) {
    gaps.append(std::max(-std::floor(almost_one - along.length(run) / spacing), 1.0)); /* rounded up */
    count += gaps.last();
  }
  if (!check_count(call, count)) {
    return;
  }
  Stations out(call, along, int(count));
  int64_t number = 0;
  /* the end of an open path is a corner without a run */
  for (int corner = 0; corner < along.path.size(); corner++) {
    const std::string_view key = along.path.key(corner);
    const int64_t stations = corner < along.runs() ? int64_t(gaps[corner]) : 1;
    for (int64_t i = 0; i < stations; i++, number++) {
      const PersistentId id = call.make_id(key, i);
      const Hash128 draw_key = ident::derive(ident::tag::ProcDraw, "station", key, i);
      if (i > 0) {
        const double part = double(i) / gaps[corner];
        out.on_run(id, draw_key, number, corner, part, along.start(corner) + along.length(corner) * part);
      }
      else if (!out.at_corner(id, draw_key, number, corner)) {
        return;
      }
    }
  }
  out.give();
}

/* ---- The op ---- */

void curve_stations(OpCall &call)
{
  if (call.number(kSpacing) < kLeastLength) {
    string message = op_says(call) + "spacing is ";
    append_float(message, call.number(kSpacing));
    append(message, ", but has to be at least 0.01 m");
    return call.fail(std::move(message), kSpacing);
  }
  /* beyond it, the numbers near the path would be too coarse */
  if (std::fabs(call.number(kAnchor)) > kMaxCoordinate) {
    string message = op_says(call) + "anchor is ";
    append_float(message, call.number(kAnchor));
    append(message, ", but can't be more than 67108864 m from the start");
    return call.fail(std::move(message), kAnchor);
  }
  const Measured along(call.object<Path>(kCurve));
  Spread(call.param(0).i) == Spread::Exact ? spread_exact(call, along) : spread_even(call, along);
}

} // namespace ubertopo::shape
