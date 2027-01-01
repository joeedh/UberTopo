/* curve.raise */

#include "ubertopo/shape/path/path_ops.h"
#include "ubertopo/shape/path/raise.h"

#include "ubertopo/proc/nodes/columns/column_call.h"
#include "ubertopo/shape/path/measured.h"
#include "ubertopo/shape/path/road_line.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::shape {

using namespace proc;

/* Inputs. */
constexpr int kCurve = 0, kSpans = 1, kHeights = 2, kRamp = 3;

/* For messages. */
static void append_place(string &out, double metres)
{
  append_float(out, std::floor(metres * 100 + 0.5) / 100);
}

/* The spans in the order of the table. If a row is wrong, the call fails. */
static bool read_spans(OpCall &call, double length, Vector<RaisedSpan> &out)
{
  const IdArrayPtr &ids = call.object<Collection>(kSpans).ids();
  const Cells *from = number_column(call, kSpans, "from");
  const Cells *to = from ? number_column(call, kSpans, "to") : nullptr;
  RowMap height_at;
  if (!to || !needs_numbers(call, kHeights) || !match_column(call, *ids, kSpans, kHeights, false, height_at)) {
    return false;
  }
  const Cells &heights = call.object<ColumnValues>(kHeights).cells();
  for (int row = 0; row < ids->size(); row++) {
    const RaisedSpan span{from->as_float(row), to->as_float(row), heights.as_float(height_at[row])};
    if (span.from <= span.to && span.from <= length && span.to >= 0) {
      out.append(span);
      continue;
    }
    string what = "goes from ";
    append_place(what, span.from);
    append(what, " m to ");
    append_place(what, span.to);
    if (span.from <= span.to) {
      append(what, " m, but the curve goes from 0 to ");
      append_place(what, length);
      append(what, " m");
    }
    else {
      append(what, " m, and can't end before it begins");
    }
    fail_row(call, *ids, row, view(what), kSpans);
    return false;
  }
  return true;
}

/* The line is steeper than it can be, and wasn't before. */
static void fail_too_steep(OpCall &call, const Steepest &most, const Vector<RaisedSpan> &spans)
{
  const auto off = [&](const RaisedSpan &span) {
    return std::max({span.from - most.distance, most.distance - span.to, 0.0});
  };
  int nearest = 0;
  for (int i = 1; i < int(spans.size()); i++) {
    nearest = off(spans[i]) < off(spans[nearest]) ? i : nearest;
  }
  string what = "needs the height ";
  append_place(what, spans[nearest].height);
  append(what, " m from ");
  append_place(what, spans[nearest].from);
  append(what, " m to ");
  append_place(what, spans[nearest].to);
  append(what, " m, and beside it the ramp gets too steep: ");
  append(what, view(grade_text(most)));
  append(what, ". A longer ramp is less steep");
  fail_row(call, *call.object<Collection>(kSpans).ids(), nearest, view(what), kRamp);
}

void curve_raise(OpCall &call)
{
  const Path &path = call.object<Path>(kCurve);
  if (path.closed()) {
    return call.fail(op_says(call) + "the curve is closed, and only one with a beginning and an end can have a profile",
                     kCurve);
  }
  const double ramp = call.number(kRamp);
  if (!(ramp >= kLeastRamp && ramp <= kMostRamp)) {
    string message = op_says(call) + "the ramp is ";
    append_float(message, ramp);
    append(message, " m long, and only 1 to 10000 m are possible");
    return call.fail(std::move(message), kRamp);
  }
  const double length = Measured(path).length();
  Vector<RaisedSpan> spans;
  Vector<HeightRow> rows;
  string why;
  if (!read_spans(call, length, spans)) {
    return;
  }
  if (!height_rows(path, rows, why)) {
    return call.fail(op_says(call) + why, kCurve);
  }
  if (!check_row_count(call, int64_t(std::min(double(rows.size()) + most_raised_rows(spans, ramp, length), 0x1p40)))) {
    return;
  }
  if (!raise_heights(rows, spans, ramp)) {
    return call.give(0, call.input(kCurve).shared_object());
  }
  HeightLine line(rows);
  const Steepest most = steepest(line);
  if (most.grade > kMostGrade) {
    return fail_too_steep(call, most, spans);
  }
  ObjectPtr made = make_path(waypoints_of(path), false, why, std::move(line));
  if (!made) {
    return call.fail(op_says(call) + why);
  }
  call.give(0, std::move(made));
}

} // namespace ubertopo::shape
