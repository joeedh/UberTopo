/* What is added to a line is a smooth function of its own, the lift. So the raised line is the sum of two lines of cubic
 * pieces, and is one itself, with the ends of the pieces of both.
 *
 * The lift is made in three steps:
 * 1. From each place that is too low, a straight ramp goes down on both sides. The highest of them counts.
 * 2. Each value becomes the mean over a window. That rounds the corners.
 * 3. Where the line is still too low, the ramps begin higher, and the steps are done again.
 *
 * The order of the operations is part of the results, so a change of it changes hashes. */

#include "ubertopo/shape/path/raise.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::shape {

/* A ramp has so many cells. The lift is a cubic in each. */
constexpr int kCells = 16;
/* Half of the window of the mean, in cells. */
constexpr int kHalfWindow = 2;
/* A straight ramp ends after so many cells. Places up to a window and a cell beside a span ask for the height of its end,
 * so that a level line gets level. Behind the ramp there is up to a cell to the first place without one, and the mean
 * needs another window. The rest is for the part, which can end a little early (at_row_nearby()). */
constexpr double kStraight = kCells - 2 * kHalfWindow - 2.5;
/* The line may be this much too low in the end. */
constexpr double kCloseEnough = 1e-5;
constexpr int kMostRounds = 100;

/* Two rows of a raised line are at least this far apart, if they weren't closer before. */
static double least_gap(double ramp)
{
  return ramp / kCells / 4;
}

/* ---- Lines of cubic pieces ---- */

/* The least value of a cubic between two places. */
static double lowest_of(const double c[4], double from, double to)
{
  const auto value = [&](double t) { return c[0] + t * (c[1] + t * (c[2] + t * c[3])); };
  double out = std::min(value(from), value(to));
  /* where 3 c3 t^2 + 2 c2 t + c1 is 0 */
  const double inside = c[2] * c[2] - 3 * c[3] * c[1];
  if (inside >= 0) {
    const double q = -(c[2] + (c[2] < 0 ? -1 : 1) * std::sqrt(inside));
    for (const double t : {q / (3 * c[3]), c[1] / q}) {
      if (t > from && t < to) { /* false for NaN and infinity */
        out = std::min(out, value(t));
      }
    }
  }
  return out;
}

/* The last row that isn't behind a distance, but never the last one of all. */
static int row_before(const Vector<HeightRow> &rows, double distance)
{
  int low = 0, high = int(rows.size()) - 1;
  while (high - low > 1) {
    const int middle = (low + high) / 2;
    (rows[middle].distance <= distance ? low : high) = middle;
  }
  return low;
}

/* The height and the grade of a line at a distance, as a row. That of a row is the row itself. */
static HeightRow row_at(const Vector<HeightRow> &rows, double distance)
{
  const int i = row_before(rows, distance);
  for (const HeightRow &row : {rows[i], rows[i + 1]}) {
    if (row.distance == distance) {
      return row;
    }
  }
  double c[4];
  cubic_between(rows[i], rows[i + 1], c);
  const double t = distance - rows[i].distance;
  return {distance, c[0] + t * (c[1] + t * (c[2] + t * c[3])), c[1] + t * (2 * c[2] + t * 3 * c[3])};
}

double lowest_between(const Vector<HeightRow> &rows, double from, double to)
{
  double out = HUGE_VAL;
  for (int i = row_before(rows, from); i + 1 < int(rows.size()); i++) {
    const double begin = rows[i].distance, end = rows[i + 1].distance;
    double c[4];
    cubic_between(rows[i], rows[i + 1], c);
    out = std::min(out, lowest_of(c, std::max(from - begin, 0.0), std::min(to, end) - begin));
    if (end >= to) {
      break;
    }
  }
  return out;
}

/* ---- The lift ---- */

namespace {

/* A part of the line that gets a lift, with the spans in it. It ends where the lift is 0, or with the line. */
struct Part {
  double from = 0, to = 0;
  Vector<RaisedSpan> spans;
};

class Lift {
public:
  Lift(const Vector<HeightRow> &rows, const Part &part, double ramp)
      : part_(part), cell_(ramp / kCells), least_(least_gap(ramp))
  {
    find_places(rows);
    find_needs();
    for (int round = 1;; round++) {
      add_ramps();
      take_means();
      if (!ask_for_more(round < kMostRounds)) {
        break;
      }
    }
  }
  /* The rows of the raised line in this part. */
  const Vector<HeightRow> &raised() const
  {
    return raised_;
  }

private:
  int size() const
  {
    return int(line_.size());
  }
  double at(int i) const
  {
    return line_[i].distance;
  }

  /* The rows of the line in this part, and more so that none are farther apart than a cell. */
  void find_places(const Vector<HeightRow> &rows)
  {
    for (int i = row_before(rows, part_.from); i < int(rows.size()) && rows[i].distance <= part_.to; i++) {
      if (rows[i].distance >= part_.from) {
        line_.append(rows[i]);
      }
      if (i + 1 == int(rows.size())) {
        break;
      }
      const double begin = std::max(rows[i].distance, part_.from), end = std::min(rows[i + 1].distance, part_.to);
      const int count = std::max(int(std::ceil((end - begin) / cell_)), 1);
      for (int k = 0; k <= count; k++) {
        const double place = begin + (end - begin) * k / count;
        if (place - rows[i].distance >= least_ && rows[i + 1].distance - place >= least_) {
          line_.append(row_at(rows, place));
        }
      }
    }
    raised_ = line_;
  }

  /* How much higher the ramps begin at each place. */
  void find_needs()
  {
    needs_.resize(size());
    std::fill(needs_.begin(), needs_.end(), 0.0);
    const double beside = (kHalfWindow + 1) * cell_;
    for (const RaisedSpan &span : part_.spans) {
      for (int i = 0; i < size(); i++) {
        if (at(i) >= span.from - beside && at(i) <= span.to + beside) {
          const double low = row_at(line_, std::clamp(at(i), span.from, span.to)).height;
          needs_[i] = std::max(needs_[i], span.height - low);
        }
      }
    }
  }

  void add_ramps()
  {
    const double length = kStraight * cell_;
    ramps_.resize(size());
    std::fill(ramps_.begin(), ramps_.end(), 0.0);
    for (int i = 0; i < size(); i++) {
      if (!(needs_[i] > 0)) {
        continue;
      }
      const auto add = [&](int j) {
        const double off = std::fabs(at(j) - at(i));
        ramps_[j] = std::max(ramps_[j], needs_[i] * (1 - off / length));
        return off < length;
      };
      for (int j = i; j < size() && add(j); j++) {
      }
      for (int j = i - 1; j >= 0 && add(j); j--) {
      }
    }
  }

  /* The ramps at any place, and their integral from the first place on. Beyond both ends they stay. */
  void ramps_at(double place, double &value, double &sum) const
  {
    if (place <= at(0)) {
      value = ramps_[0];
      sum = (place - at(0)) * value;
      return;
    }
    const int i = row_before(line_, place);
    const double t = place - at(i), length = at(i + 1) - at(i);
    if (t >= length) {
      value = ramps_[i + 1];
      sum = sums_[i + 1] + (t - length) * value;
      return;
    }
    value = ramps_[i] + (ramps_[i + 1] - ramps_[i]) * (t / length);
    sum = sums_[i] + t * (ramps_[i] + value) / 2;
  }

  void take_means()
  {
    sums_.resize(size());
    sums_[0] = 0;
    for (int i = 1; i < size(); i++) {
      sums_[i] = sums_[i - 1] + (at(i) - at(i - 1)) * (ramps_[i - 1] + ramps_[i]) / 2;
    }
    const double half = kHalfWindow * cell_;
    Vector<double> lift, grade;
    for (int i = 0; i < size(); i++) {
      double before = 0, behind = 0, sum_before = 0, sum_behind = 0;
      ramps_at(at(i) - half, before, sum_before);
      ramps_at(at(i) + half, behind, sum_behind);
      lift.append(std::max((sum_behind - sum_before) / (2 * half), 0.0));
      grade.append((behind - before) / (2 * half));
    }
    for (int i = 0; i < size(); i++) {
      /* so that the lift goes only up or only down between two places, and never below 0 */
      double least = -HUGE_VAL, most = HUGE_VAL;
      for (const int j : {i - 1, i}) {
        if (j >= 0 && j + 1 < size()) {
          const double limit = 3 * (lift[j + 1] - lift[j]) / (at(j + 1) - at(j));
          least = std::max(least, std::min(limit, 0.0));
          most = std::min(most, std::max(limit, 0.0));
        }
      }
      raised_[i].height = line_[i].height + lift[i];
      raised_[i].grade = line_[i].grade + std::clamp(grade[i], least, most);
    }
  }

  /* Whether the line is still too low somewhere. Then the ramps begin higher there. If there is no other round, the line
   * itself gets higher. */
  bool ask_for_more(bool again)
  {
    bool more = false;
    Vector<double> missing;
    missing.resize(size());
    std::fill(missing.begin(), missing.end(), 0.0);
    for (int i = 0; i + 1 < size(); i++) {
      double c[4];
      cubic_between(raised_[i], raised_[i + 1], c);
      for (const RaisedSpan &span : part_.spans) {
        const double from = std::max(span.from, at(i)), to = std::min(span.to, at(i + 1));
        const double low = from <= to ? span.height - lowest_of(c, from - at(i), to - at(i)) : 0;
        if (low > kCloseEnough) {
          missing[i] = std::max(missing[i], low);
          missing[i + 1] = std::max(missing[i + 1], low);
          more = true;
        }
      }
    }
    for (int i = 0; more && i < size(); i++) {
      (again ? needs_[i] : raised_[i].height) += missing[i];
    }
    return more && again;
  }

  const Part &part_;
  const double cell_, least_;
  Vector<HeightRow> line_, raised_;
  Vector<double> needs_, ramps_, sums_;
};

} // namespace

/* ---- All together ---- */

/* The parts of the line that need a lift, in their order. Parts that touch are one. */
static Vector<Part> find_parts(const Vector<HeightRow> &rows, const Vector<RaisedSpan> &spans, double ramp)
{
  Vector<RaisedSpan> low;
  const double length = rows[rows.size() - 1].distance;
  for (const RaisedSpan &span : spans) {
    const RaisedSpan inside{std::max(span.from, 0.0), std::min(span.to, length), span.height};
    if (inside.from <= inside.to && span.height - lowest_between(rows, inside.from, inside.to) > kCloseEnough) {
      low.append(inside);
    }
  }
  std::sort(low.begin(), low.end(), [](const RaisedSpan &a, const RaisedSpan &b) {
    return a.from != b.from ? a.from < b.from : a.to != b.to ? a.to < b.to : a.height < b.height;
  });
  Vector<Part> out;
  for (const RaisedSpan &span : low) {
    const double from = std::max(span.from - ramp, 0.0), to = std::min(span.to + ramp, length);
    if (out.size() == 0 || from > out.last().to + ramp / kCells) {
      out.append(Part{from, to, {}});
    }
    out.last().to = std::max(out.last().to, to);
    out.last().spans.append(span);
  }
  return out;
}

/* A part ends at a row if one is very close. So it always ends where the lift is 0, and not a cell before that. */
static double at_row_nearby(const Vector<HeightRow> &rows, double distance, double least)
{
  const int i = row_before(rows, distance);
  for (const HeightRow &row : {rows[i], rows[i + 1]}) {
    if (std::fabs(row.distance - distance) < least) {
      return row.distance;
    }
  }
  return distance;
}

double most_raised_rows(const Vector<RaisedSpan> &spans, double ramp, double length)
{
  double sum = 0;
  for (const RaisedSpan &span : spans) {
    sum += std::min(std::max(span.to - span.from, 0.0) + 2 * ramp, length) / (ramp / kCells) + 4;
  }
  return 2 * sum;
}

bool raise_heights(Vector<HeightRow> &rows, const Vector<RaisedSpan> &spans, double ramp)
{
  Vector<Part> parts = find_parts(rows, spans, ramp);
  if (parts.size() == 0) {
    return false;
  }
  for (Part &part : parts) {
    part.from = at_row_nearby(rows, part.from, least_gap(ramp));
    part.to = at_row_nearby(rows, part.to, least_gap(ramp));
  }
  Vector<HeightRow> out;
  int next = 0;
  for (const Part &part : parts) {
    for (; next < int(rows.size()) && rows[next].distance < part.from; next++) {
      out.append(rows[next]);
    }
    const Lift lift(rows, part, ramp);
    for (const HeightRow &row : lift.raised()) {
      out.append(row);
    }
    while (next < int(rows.size()) && rows[next].distance <= part.to) {
      next++;
    }
  }
  for (; next < int(rows.size()); next++) {
    out.append(rows[next]);
  }
  rows = std::move(out);
  return true;
}

} // namespace ubertopo::shape
