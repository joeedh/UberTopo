/* A tree over all places that halves them again and again across their longer side. Only circles that stay are put into
 * it: each node has the box round those below it, the whole circles and not only their centers. So a few large circles
 * among many small ones make only the boxes round themselves larger. */

#include "ubertopo/proc/nodes/scatter/spacing.h"

#include "ubertopo/proc/nodes/scatter/number_order.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>

namespace ubertopo::proc {

using litestl::util::Vector;

namespace {

constexpr int kLeafSize = 32;
constexpr double kInfinite = std::numeric_limits<double>::infinity();

struct Box {
  double low[2] = {kInfinite, kInfinite};
  double high[2] = {-kInfinite, -kInfinite};
};

/* While the tree is made: all circles in the order of x and in that of y, and room for dividing a list. */
struct Sorted {
  Vector<int, 1> by[2];
  Vector<uint8_t, 1> is_second;
  Vector<int, 1> other;
};

class SpacingTree {
public:
  explicit SpacingTree(std::span<const Circle> circles);
  /* Whether a circle that was added is too close to circle @p i. Counts its work in steps(). */
  bool is_blocked(int i);
  void add(int i);
  int64_t steps() const
  {
    return steps_;
  }

private:
  void divide(Sorted &sorted, int node, int from, int to);
  bool leaf_blocks(int leaf, const Circle &c);
  bool subtree_blocks(int top, const Circle &c);

  std::span<const Circle> circles_;
  /* The nodes are numbered as in a heap: 1 is the root, and node n has the children 2n and 2n + 1. The leaves come
   * last, from leaves_ on. */
  int leaves_;
  Vector<Box, 1> boxes_;
  /* by circle */
  Vector<int, 1> leaf_of_;
  /* By leaf: where its circles are in kept_, and how many were added. */
  Vector<int, 1> starts_, counts_;
  Vector<Circle, 1> kept_;
  int64_t steps_ = 0;
};

template <typename T> void set_size(Vector<T, 1> &v, size_t size)
{
  v.reserve_exact(size);
  v.resize(size);
}

} // namespace

SpacingTree::SpacingTree(std::span<const Circle> circles) : circles_(circles)
{
  const size_t count = circles.size();
  leaves_ = int(std::bit_ceil(std::max<size_t>((count + kLeafSize - 1) / kLeafSize, 1)));
  set_size(boxes_, 2 * size_t(leaves_));
  set_size(leaf_of_, count);
  set_size(starts_, size_t(leaves_));
  set_size(counts_, size_t(leaves_));
  set_size(kept_, count);
  Sorted sorted;
  sorted.by[0] = order_by_number(int(count), [&](int i) { return circles[size_t(i)].x; });
  sorted.by[1] = order_by_number(int(count), [&](int i) { return circles[size_t(i)].y; });
  set_size(sorted.is_second, count);
  set_size(sorted.other, count);
  divide(sorted, 1, 0, int(count));
}

/* The circles of a node are in the same part of both lists. The list along the longer side is halved as it is, and the
 * other one is divided in the same way, without changing the order in its halves. */
void SpacingTree::divide(Sorted &sorted, int node, int from, int to)
{
  const int *by_x = sorted.by[0].data(), *by_y = sorted.by[1].data();
  if (node >= leaves_) {
    starts_[node - leaves_] = from;
    for (int i = from; i < to; i++) {
      leaf_of_[by_x[i]] = node - leaves_;
    }
    return;
  }
  const double width = circles_[by_x[to - 1]].x - circles_[by_x[from]].x;
  const double height = circles_[by_y[to - 1]].y - circles_[by_y[from]].y;
  const int side = height > width ? 1 : 0;
  const int middle = from + (to - from) / 2;
  const int *halved = sorted.by[side].data();
  uint8_t *is_second = sorted.is_second.data();
  for (int i = from; i < to; i++) {
    is_second[halved[i]] = i >= middle;
  }
  int *list = sorted.by[1 - side].data(), *other = sorted.other.data();
  int first = from, second = 0;
  for (int i = from; i < to; i++) {
    /* written to both, so that the processor doesn't have to guess */
    const int circle = list[i], is = is_second[circle];
    list[first] = circle;
    other[second] = circle;
    first += 1 - is;
    second += is;
  }
  std::copy_n(other, second, list + first);
  divide(sorted, 2 * node, from, middle);
  divide(sorted, 2 * node + 1, middle, to);
}

void SpacingTree::add(int i)
{
  const Circle &c = circles_[i];
  const int leaf = leaf_of_[i];
  kept_[starts_[leaf] + counts_[leaf]++] = c;
  Box box{{c.x, c.y}, {c.x, c.y}};
  if (c.radius > 0) {
    /* the next number outwards, as the sums are rounded */
    box = Box{{std::nextafter(c.x - c.radius, -kInfinite), std::nextafter(c.y - c.radius, -kInfinite)},
              {std::nextafter(c.x + c.radius, kInfinite), std::nextafter(c.y + c.radius, kInfinite)}};
  }
  for (int node = leaves_ + leaf; node > 0; node /= 2) {
    Box &of = boxes_[node];
    if (of.low[0] <= box.low[0] && of.low[1] <= box.low[1] && of.high[0] >= box.high[0] && of.high[1] >= box.high[1]) {
      return; /* and so do all above it */
    }
    for (int k = 0; k < 2; k++) {
      of.low[k] = std::min(of.low[k], box.low[k]);
      of.high[k] = std::max(of.high[k], box.high[k]);
    }
  }
}

bool SpacingTree::leaf_blocks(int leaf, const Circle &c)
{
  const Circle *kept = kept_.data() + starts_[leaf];
  const int count = counts_[leaf];
  steps_ += count;
  for (int i = 0; i < count; i++) {
    if (too_close(kept[i], c)) {
      return true;
    }
  }
  return false;
}

/* About how far @p box is from the center of @p c, or infinity if no circle in the box can be too close.
 *
 * - Its rounding doesn't matter: a circle that is too close reaches into c by a millionth of c's radius or more.
 * - The squares can be 0 or infinite for very small or large radii. The comparison of x and y alone still holds then.
 * - If c has no radius, its center has to be inside the box and not on a side. So many circles without a radius in one
 *   place don't look at each other. */
static inline double reach(const Box &box, const Circle &c)
{
  const double r = c.radius;
  const double x = std::max(std::max(box.low[0] - c.x, c.x - box.high[0]), 0.0);
  const double y = std::max(std::max(box.low[1] - c.y, c.y - box.high[1]), 0.0);
  const bool reaches = r > 0 ? x <= r && y <= r && x * x + y * y <= r * r :
                               box.low[0] < c.x && c.x < box.high[0] && box.low[1] < c.y && c.y < box.high[1];
  return reaches ? std::max(x, y) : kInfinite;
}

/* Whether a circle below @p top is too close to @p c. */
bool SpacingTree::subtree_blocks(int top, const Circle &c)
{
  int stack[64];
  int size = 0;
  stack[size++] = top;
  while (size > 0) {
    const int node = stack[--size];
    steps_++;
    if (node >= leaves_) {
      if (leaf_blocks(node - leaves_, c)) {
        return true;
      }
      continue;
    }
    const int left = 2 * node;
    const double a = reach(boxes_[left], c), b = reach(boxes_[left + 1], c);
    /* the nearer one first */
    const int far = a <= b ? left + 1 : left;
    if (std::max(a, b) < kInfinite) {
      stack[size++] = far;
    }
    if (std::min(a, b) < kInfinite) {
      stack[size++] = far ^ 1;
    }
  }
  return false;
}

/* From the circle's own leaf upwards: most of those that go have their stronger one near, and most nodes beside the way
 * up are too far. */
bool SpacingTree::is_blocked(int i)
{
  const Circle &c = circles_[i];
  steps_++;
  if (leaf_blocks(leaf_of_[i], c)) {
    return true;
  }
  for (int node = leaves_ + leaf_of_[i]; node > 1; node /= 2) {
    steps_++;
    if (reach(boxes_[node ^ 1], c) < kInfinite && subtree_blocks(node ^ 1, c)) {
      return true;
    }
  }
  return false;
}

bool keep_spaced(std::span<const Circle> circles, int64_t most_steps, Vector<uint8_t, 1> &stays)
{
  set_size(stays, circles.size());
  SpacingTree tree(circles);
  for (int i = 0; i < int(circles.size()); i++) {
    const bool free = !tree.is_blocked(i);
    if (tree.steps() > most_steps) {
      return false;
    }
    stays[i] = free;
    if (free) {
      tree.add(i);
    }
  }
  return true;
}

} // namespace ubertopo::proc
