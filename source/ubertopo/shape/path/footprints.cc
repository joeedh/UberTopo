#include "ubertopo/shape/path/footprints.h"

#include <algorithm>

namespace ubertopo::shape {

namespace {

struct Span {
  double low = 0, high = 0;
};

} // namespace

static Span span_along(const Footprint &f, Direction d)
{
  Span out;
  for (int i = 0; i < 4; i++) {
    const double at = f.corners[i].x * d.x + f.corners[i].y * d.y;
    out.low = i == 0 ? at : std::min(out.low, at);
    out.high = i == 0 ? at : std::max(out.high, at);
  }
  return out;
}

static bool are_apart(const Footprint &a, const Footprint &b, double gap)
{
  for (const Footprint *f : {&a, &b}) {
    for (const Direction d : f->across) {
      const Span s = span_along(a, d), t = span_along(b, d);
      if (t.low - s.high >= gap || s.low - t.high >= gap) {
        return true;
      }
    }
  }
  return false;
}

bool find_close_footprints(const Vector<Footprint> &all, bool closed, double gap, int &a, int &b)
{
  const int count = int(all.size());
  Vector<Span> x, y;
  Vector<int> order, active;
  for (int i = 0; i < count; i++) {
    x.append(span_along(all[i], Direction{1, 0}));
    y.append(span_along(all[i], Direction{0, 1}));
    order.append(i);
  }
  std::sort(order.begin(), order.end(),
            [&](int i, int j) { return x[i].low != x[j].low ? x[i].low < x[j].low : i < j; });
  for (const int i : order) {
    /* the footprints that end before this one starts are done */
    int kept = 0;
    for (const int j : active) {
      if (x[i].low - x[j].high < gap) {
        active[kept++] = j;
      }
    }
    active.resize(size_t(kept));
    for (const int j : active) {
      const int low = std::min(i, j), high = std::max(i, j);
      const bool neighbours = high == low + 1 || (closed && low == 0 && high == count - 1);
      if (!neighbours && y[i].low - y[j].high < gap && y[j].low - y[i].high < gap && !are_apart(all[i], all[j], gap)) {
        a = low;
        b = high;
        return true;
      }
    }
    active.append(i);
  }
  return false;
}

} // namespace ubertopo::shape
