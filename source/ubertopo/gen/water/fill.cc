/* The nodes that a lake covers. */

#include "ubertopo/gen/water/fill.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::water {

using terrain::kSteps;

Filling::Filling(const terrain::Terrain &terrain, const FineGround &ground, Vector<uint16_t> marks)
    : field_(&terrain.field()), rows_(ground.fine_rows()), columns_(ground.fine_columns()),
      first_(terrain.margin() * kFine), last_row_(rows_ - 1 - first_), last_column_(columns_ - 1 - first_),
      heights_(ground.heights()), marks_(std::move(marks))
{
  if (marks_.size() == 0) {
    marks_.reserve_exact(heights_.size());
    marks_.resize(heights_.size());
    std::fill(marks_.begin(), marks_.end(), uint16_t(0));
  }
}

PlaceInSteps Filling::place(int node) const
{
  return {field_->x0 + node % columns_ * (field_->h / kFine), field_->y0 + node / columns_ * (field_->h / kFine)};
}

bool Filling::is_outside(int node) const
{
  const int row = node / columns_, column = node % columns_;
  return row <= first_ || column <= first_ || row >= last_row_ || column >= last_column_;
}

/* ---- The start ---- */

int Filling::start(PlaceInSteps place, double level) const
{
  constexpr int kReach = 2;
  const double gap = field_->h / kFine;
  const int row = std::clamp(int(std::floor((place.y - field_->y0) / gap)), 0, rows_ - 2);
  const int column = std::clamp(int(std::floor((place.x - field_->x0) / gap)), 0, columns_ - 2);
  struct Candidate {
    double square;
    int node;
  };
  Vector<Candidate> candidates;
  for (int r = std::max(row - kReach, 0); r <= std::min(row + 1 + kReach, rows_ - 1); r++) {
    for (int c = std::max(column - kReach, 0); c <= std::min(column + 1 + kReach, columns_ - 1); c++) {
      const int node = r * columns_ + c;
      if (heights_[node] < level - kWetBelow) {
        const PlaceInSteps to = this->place(node);
        const double dx = to.x - place.x, dy = to.y - place.y;
        candidates.append({dx * dx + dy * dy, node});
      }
    }
  }
  std::sort(candidates.data(), candidates.data() + candidates.size(), [](const Candidate &a, const Candidate &b) {
    return a.square != b.square ? a.square < b.square : a.node < b.node;
  });
  const curves::HeightfieldView ground(field_);
  for (const Candidate &candidate : candidates) {
    const PlaceInSteps to = this->place(candidate.node);
    /* at most 1/16 of a gap apart, as the farthest candidate is 3 sqrt(2) gaps away */
    constexpr int kChecks = 72;
    bool wet = true;
    for (int i = 0; i < kChecks && wet; i++) {
      const double t = double(i) / kChecks;
      wet = ground.height(place.x + t * (to.x - place.x), place.y + t * (to.y - place.y)) < level - kWetBelow;
    }
    if (wet) {
      return candidate.node;
    }
  }
  return -1;
}

/* ---- Filling ---- */

/* Calls @p visit for the neighbours of a node. */
template <typename Visit> static void each_neighbour(int node, int rows, int columns, Visit &&visit)
{
  const int row = node / columns, column = node % columns;
  if (row > 0) {
    visit(node - columns);
  }
  if (column > 0) {
    visit(node - 1);
  }
  if (column + 1 < columns) {
    visit(node + 1);
  }
  if (row + 1 < rows) {
    visit(node + columns);
  }
}

Filling::Filled Filling::fill(int start, double level, int mark)
{
  const double below = level - kWetBelow;
  Filled out;
  Vector<int> open, met;
  const auto visit = [&](int node) {
    if (marks_[node] == mark || !(heights_[node] < below)) {
      return;
    }
    if (marks_[node] != 0) {
      out.met_at = out.met_at < 0 ? node : std::min(out.met_at, node);
      return;
    }
    marks_[node] = uint16_t(mark);
    out.leaves = out.leaves || is_outside(node);
    open.append(node);
  };
  visit(start);
  while (open.size() > 0) {
    each_neighbour(open.pop_back(), rows_, columns_, visit);
  }
  out.met = out.met_at < 0 ? 0 : marks_[out.met_at];
  return out;
}

/* ---- The rim ---- */

/* The nodes are visited in the order of the lowest height that the water needs to get there. */
double Filling::way_out(int start, int &highest) const
{
  struct Entry {
    double needs;
    int node, highest;
  };
  const auto later = [](const Entry &a, const Entry &b) {
    return a.needs != b.needs ? a.needs > b.needs : a.node > b.node;
  };
  Vector<uint8_t> seen;
  seen.reserve_exact(heights_.size());
  seen.resize(heights_.size());
  std::fill(seen.begin(), seen.end(), uint8_t(0));
  Vector<Entry> heap;
  heap.append({heights_[start], start, start});
  seen[start] = 1;
  while (heap.size() > 0) {
    std::pop_heap(heap.data(), heap.data() + heap.size(), later);
    const Entry entry = heap.pop_back();
    if (is_outside(entry.node)) {
      highest = entry.highest;
      return entry.needs;
    }
    each_neighbour(entry.node, rows_, columns_, [&](int next) {
      if (seen[next]) {
        return;
      }
      seen[next] = 1;
      const bool higher = heights_[next] > entry.needs;
      heap.append({higher ? heights_[next] : entry.needs, next, higher ? next : entry.highest});
      std::push_heap(heap.data(), heap.data() + heap.size(), later);
    });
  }
  highest = start; /* not reached: the edge of the tile is among the nodes */
  return heights_[start];
}

bool Filling::find_rim(PlaceInSteps place, double level, Rim &out) const
{
  /* A lower level can begin at another node, whose way out is another one. So the level that was found is tried. */
  constexpr int kTries = 16;
  for (int i = 0; i < kTries; i++) {
    const int from = start(place, level);
    if (from < 0) {
      return false;
    }
    int highest = -1;
    const double needs = way_out(from, highest);
    if (i > 0 && !(needs < level - kWetBelow)) {
      return true;
    }
    out.level = std::floor(needs / kSteps * 100) / 100;
    out.node = highest;
    level = out.level * kSteps;
  }
  return false;
}

/* ---- Lakes beside each other ---- */

bool find_close_lakes(const Vector<uint16_t> &marks, int columns, const Vector<double> &levels, CloseLakes &out)
{
  bool several = false;
  for (const double level : levels) {
    several = several || level != levels[0];
  }
  if (!several) {
    return false;
  }
  const int rows = int(marks.size()) / columns;
  out.gaps = kLeastGap;
  for (int row = 0; row < rows; row++) {
    for (int column = 0; column < columns; column++) {
      const int node = row * columns + column, mark = marks[node];
      if (mark == 0) {
        continue;
      }
      bool at_shore = false;
      each_neighbour(node, rows, columns, [&](int next) { at_shore = at_shore || marks[next] != mark; });
      if (!at_shore) {
        continue;
      }
      /* the nodes after this one: those before it have looked here */
      const int reach = out.gaps - 1;
      for (int r = row; r <= std::min(row + reach, rows - 1); r++) {
        for (int c = std::max(column - reach, 0); c <= std::min(column + reach, columns - 1); c++) {
          const int other = marks[r * columns + c];
          const int gaps = std::max(r - row, std::abs(c - column));
          if (other == 0 || gaps >= out.gaps || levels[other - 1] == levels[mark - 1]) {
            continue;
          }
          const bool lower = levels[mark - 1] < levels[other - 1];
          out = CloseLakes{lower ? mark : other, lower ? other : mark, lower ? node : r * columns + c, gaps};
        }
      }
    }
  }
  return out.node >= 0;
}

/* ---- The heights of dry samples ---- */

/* The nearest wet node of each row of samples in each column of the fine grid, or -1. Of two that are equally near it is
 * the southern one. */
static Vector<int> nearest_in_columns(const Vector<uint16_t> &marks, int rows, int columns)
{
  const int sample_rows = (rows - 1) / kFine + 1;
  Vector<int> out, last;
  out.reserve_exact(size_t(sample_rows) * size_t(columns));
  out.resize(size_t(sample_rows) * size_t(columns));
  last.resize(size_t(columns));
  std::fill(last.begin(), last.end(), -1);
  for (int row = 0; row < rows; row++) {
    for (int c = 0; c < columns; c++) {
      last[c] = marks[row * columns + c] ? row : last[c];
    }
    if (row % kFine == 0) {
      std::copy(last.data(), last.data() + columns, out.data() + size_t(row / kFine) * size_t(columns));
    }
  }
  std::fill(last.begin(), last.end(), -1);
  for (int row = rows - 1; row >= 0; row--) {
    for (int c = 0; c < columns; c++) {
      last[c] = marks[row * columns + c] ? row : last[c];
    }
    if (row % kFine == 0) {
      int *found = out.data() + size_t(row / kFine) * size_t(columns);
      for (int c = 0; c < columns; c++) {
        if (last[c] >= 0 && (found[c] < 0 || last[c] - row < row - found[c])) {
          found[c] = last[c];
        }
      }
    }
  }
  return out;
}

/* Fine columns that hold the nearest wet node of a stretch of a row, from `from` to the next one's. */
struct Stretch {
  int column = 0;
  int64_t from = 0;
};

Vector<int> nearest_wet_nodes(const Vector<uint16_t> &marks, int fine_rows, int fine_columns)
{
  const int rows = (fine_rows - 1) / kFine + 1, columns = (fine_columns - 1) / kFine + 1;
  Vector<int> out;
  out.reserve_exact(size_t(rows) * size_t(columns));
  /* The squared distance is that along y, squared, and that along x, squared. For the second one, the lower envelope of
   * a parabola for each column (Felzenszwalb and Huttenlocher), in whole numbers. */
  const Vector<int> nearest = nearest_in_columns(marks, fine_rows, fine_columns);
  Vector<Stretch> envelope;
  for (int row = 0; row < rows; row++) {
    const int *found = nearest.data() + size_t(row) * size_t(fine_columns);
    const auto square = [&](int column) {
      const int64_t d = found[column] - row * kFine;
      return d * d;
    };
    /* the first place where the later column is nearer than the earlier one */
    const auto begins = [&](int earlier, int later) {
      const int64_t rise = square(later) + int64_t(later) * later - square(earlier) - int64_t(earlier) * earlier;
      const int64_t twice = 2 * int64_t(later - earlier);
      const int64_t quotient = rise / twice - (rise % twice < 0 ? 1 : 0);
      return quotient + 1;
    };
    envelope.clear();
    for (int c = 0; c < fine_columns; c++) {
      if (found[c] < 0) {
        continue;
      }
      while (envelope.size() > 1 && begins(envelope.last().column, c) <= envelope.last().from) {
        envelope.pop_back();
      }
      envelope.append(Stretch{c, envelope.size() == 0 ? 0 : begins(envelope.last().column, c)});
    }
    int at = 0;
    for (int column = 0; column < columns; column++) {
      while (at + 1 < int(envelope.size()) && envelope[at + 1].from <= column * kFine) {
        at++;
      }
      const int c = envelope.size() > 0 ? envelope[at].column : 0;
      out.append(envelope.size() > 0 ? found[c] * fine_columns + c : -1);
    }
  }
  return out;
}

Vector<double> sample_levels(const Vector<uint16_t> &marks, int fine_rows, int fine_columns,
                             const Vector<double> &levels)
{
  const int rows = (fine_rows - 1) / kFine + 1, columns = (fine_columns - 1) / kFine + 1;
  bool several = false;
  for (const double level : levels) {
    several = several || level != levels[0];
  }
  Vector<double> out;
  out.reserve_exact(size_t(rows) * size_t(columns));
  if (!several) {
    out.resize(size_t(rows) * size_t(columns));
    std::fill(out.begin(), out.end(), levels.size() > 0 ? levels[0] : 0.0);
    return out;
  }
  for (const int node : nearest_wet_nodes(marks, fine_rows, fine_columns)) {
    out.append(levels[marks[node] - 1]);
  }
  return out;
}

} // namespace ubertopo::water
