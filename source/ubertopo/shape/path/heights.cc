/* Every height is a short sum of products, in an order that is written down, so the bits are the same on every machine. */

#include "ubertopo/shape/path/heights.h"

#include "ubertopo/shape/profile/corner_checks.h"
#include "ubertopo/shape/units.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::shape {

using namespace proc;

void cubic_between(const HeightRow &a, const HeightRow &b, double c[4])
{
  const double length = b.distance - a.distance, slope = (b.height - a.height) / length;
  c[0] = a.height;
  c[1] = a.grade;
  c[2] = (3 * slope - 2 * a.grade - b.grade) / length;
  c[3] = (a.grade + b.grade - 2 * slope) / (length * length);
}

HeightLine::HeightLine(const Vector<HeightRow> &rows)
{
  CellsBuilder cells(CellType::Vec3, int(rows.size()));
  for (const HeightRow &r : rows) {
    const double v[3] = {r.distance + 0.0, r.height + 0.0, r.grade + 0.0}; /* no -0 */
    cells.add_vector(v);
  }
  string why;
  cells_ = cells.finish(why);
}

double HeightLine::at(double distance) const
{
  /* the last row that isn't behind the distance */
  int low = 0, high = size();
  while (high - low > 1) {
    const int middle = (low + high) / 2;
    (cells_->number(middle, 0) <= distance ? low : high) = middle;
  }
  const HeightRow a = row(low);
  if (low + 1 == size() || distance <= a.distance) {
    return a.height;
  }
  double c[4];
  cubic_between(a, row(low + 1), c);
  const double t = distance - a.distance;
  return c[0] + t * (c[1] + t * (c[2] + t * c[3])) + 0.0;
}

Steepest steepest(const HeightLine &heights)
{
  Steepest out;
  for (int i = 0; i + 1 < heights.size(); i++) {
    const HeightRow a = heights.row(i), b = heights.row(i + 1);
    double c[4];
    cubic_between(a, b, c);
    const double length = b.distance - a.distance;
    /* the grade is a parabola, so it is largest at an end or where its own slope is 0 */
    const double top = c[3] != 0 ? -c[2] / (3 * c[3]) : 0;
    const double places[3] = {0, top > 0 && top < length ? top : 0, length};
    for (const double t : places) {
      const double grade = t == length ? b.grade : c[1] + t * (2 * c[2] + t * 3 * c[3]);
      if (std::fabs(grade) > out.grade) {
        out = {std::fabs(grade), a.distance + t, i};
      }
    }
  }
  return out;
}

string grade_text(const Steepest &at)
{
  const auto rounded = [](double v, double parts) { return std::floor(v * parts + 0.5) / parts; };
  string out = "the grade is ";
  append_float(out, std::max(rounded(at.grade * 100, 10), 25.1)); /* never "25%, and can't be more than 25%" */
  append(out, "% at the distance ");
  append_float(out, rounded(at.distance, 100));
  append(out, " m, and can't be more than 25%");
  return out;
}

void set_grades(Vector<HeightRow> &rows)
{
  const int last = int(rows.size()) - 1;
  const auto length = [&](int gap) { return rows[gap + 1].distance - rows[gap].distance; };
  const auto slope = [&](int gap) { return (rows[gap + 1].height - rows[gap].height) / length(gap); };
  for (int i = 0; i <= last; i++) {
    if (i == 0 || i == last) {
      rows[i].grade = slope(i == 0 ? 0 : last - 1);
      continue;
    }
    /* the nearer neighbour counts for more */
    const double before = length(i - 1), after = length(i);
    rows[i].grade = (slope(i - 1) * after + slope(i) * before) / (before + after);
  }
}

bool check_heights(const HeightLine &heights, double length, string &why)
{
  const int size = heights.size();
  if (size < 2) {
    why = "a profile needs at least two heights";
    return false;
  }
  for (int i = 0; i < size; i++) {
    const HeightRow r = heights.row(i);
    if (!(std::fabs(r.height) <= kMaxCoordinate)) {
      why = "a height of the profile is more than 67108864 m from 0";
      return false;
    }
    if (i > 0 && !(r.distance - heights.row(i - 1).distance >= kLeastLength - kNearly)) {
      why = "two heights of the profile are less than 1 cm apart along the path, or not in their order";
      return false;
    }
  }
  if (heights.row(0).distance != 0 || heights.row(size - 1).distance != length) {
    why = "the heights of the profile don't begin and end with the path";
    return false;
  }
  const Steepest most = steepest(heights);
  if (!(most.grade <= kMostGrade)) {
    why = grade_text(most);
    return false;
  }
  return true;
}

} // namespace ubertopo::shape
