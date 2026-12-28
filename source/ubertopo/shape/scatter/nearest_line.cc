#include "ubertopo/shape/scatter/nearest_line.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace ubertopo::shape {

constexpr int kLeafLines = 4;

/* Three subtractions give the direction and the two ends as seen from the point. Their rounding is relative, so a place
 * far from the origin loses nothing that its coordinates have. */
static double square_from(LevelPoint p, const LevelLine &line)
{
  const double x = line.b.x - line.a.x, y = line.b.y - line.a.y;
  const double ax = p.x - line.a.x, ay = p.y - line.a.y, bx = p.x - line.b.x, by = p.y - line.b.y;
  /* written so that a line without a length ends here */
  if (!(ax * x + ay * y > 0)) {
    return ax * ax + ay * ay;
  }
  if (!(bx * x + by * y < 0)) {
    return bx * bx + by * by;
  }
  const double across = x * ay - y * ax;
  return across * across / (x * x + y * y);
}

NearestLine::NearestLine(const Vector<LevelLine> &lines)
{
  Vector<Entry, 1> entries;
  entries.reserve_exact(lines.size());
  for (int i = 0; i < int(lines.size()); i++) {
    const LevelLine &l = lines[i];
    entries.append(Entry{l, {l.a.x / 2 + l.b.x / 2, l.a.y / 2 + l.b.y / 2}, i});
  }
  if (entries.size() > 0) {
    lines_.reserve_exact(lines.size());
    build(entries.data(), 0, int(entries.size()));
  }
}

int NearestLine::build(Entry *entries, int first, int count)
{
  const int at = int(nodes_.size());
  Node node;
  double low[2] = {INFINITY, INFINITY}, high[2] = {-INFINITY, -INFINITY}, longest = 0;
  for (int c = 0; c < 2; c++) {
    node.low[c] = INFINITY;
    node.high[c] = -INFINITY;
  }
  for (int i = first; i < first + count; i++) {
    const Entry &e = entries[i];
    const double a[2] = {e.line.a.x, e.line.a.y}, b[2] = {e.line.b.x, e.line.b.y};
    for (int c = 0; c < 2; c++) {
      node.low[c] = std::min({node.low[c], a[c], b[c]});
      node.high[c] = std::max({node.high[c], a[c], b[c]});
      low[c] = std::min(low[c], e.middle[c]);
      high[c] = std::max(high[c], e.middle[c]);
      longest = std::max(longest, std::fabs(b[c] - a[c]));
    }
  }
  /* The calculated distance from a line can be less than the true one by a few parts in 2^52 of the line's length. */
  for (int c = 0; c < 2; c++) {
    node.low[c] -= longest * 0x1p-46;
    node.high[c] += longest * 0x1p-46;
  }
  if (count <= kLeafLines) {
    node.first = int(lines_.size());
    node.count = count;
    for (int i = first; i < first + count; i++) {
      lines_.append(entries[i].line);
    }
    nodes_.append(node);
    return at;
  }
  nodes_.append(node);
  const int axis = high[1] - low[1] > high[0] - low[0] ? 1 : 0, half = count / 2;
  std::nth_element(entries + first, entries + first + half, entries + first + count,
                   [axis](const Entry &a, const Entry &b) {
                     return a.middle[axis] != b.middle[axis] ? a.middle[axis] < b.middle[axis] : a.number < b.number;
                   });
  build(entries, first, half);
  const int second = build(entries, first + half, count - half);
  nodes_[at].second = second;
  return at;
}

double NearestLine::square(LevelPoint p, double most) const
{
  if (nodes_.size() == 0) {
    return most;
  }
  /* less than the distance from the box, so that rounding never leaves the nearest line out */
  const auto least = [&](int node) {
    const Node &n = nodes_[node];
    const double x = std::max({n.low[0] - p.x, p.x - n.high[0], 0.0});
    const double y = std::max({n.low[1] - p.y, p.y - n.high[1], 0.0});
    return (x * x + y * y) * (1 - 0x1p-46);
  };
  struct Waiting {
    int node;
    double least;
  };
  /* halves of at most 2^31 lines */
  Waiting waiting[64];
  int count = 0;
  waiting[count++] = {0, least(0)};
  double best = most;
  while (count > 0) {
    const Waiting w = waiting[--count];
    if (!(w.least < best)) {
      continue;
    }
    const Node &n = nodes_[w.node];
    if (n.count > 0) {
      for (int i = n.first; i < n.first + n.count; i++) {
        best = std::min(best, square_from(p, lines_[i]));
      }
      continue;
    }
    Waiting near = {w.node + 1, least(w.node + 1)}, far = {n.second, least(n.second)};
    if (far.least < near.least) {
      std::swap(near, far);
    }
    waiting[count++] = far;
    waiting[count++] = near;
  }
  return best;
}

} // namespace ubertopo::shape
