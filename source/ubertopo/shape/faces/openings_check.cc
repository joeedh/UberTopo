/* Whether openings are too close to each other or to other faces. Everything is in steps. */

#include "ubertopo/shape/faces/openings.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::shape {

/* ---- In the plane of a wall ---- */

namespace {

/* An opening, or a hole that is there already. */
struct Rect {
  int wall = 0, opening = -1;
  double left = 0, right = 0, low = 0, high = 0;
};

} // namespace

/* The rectangle around a hole, in the wall's plane. */
static Rect hole_rect(const Shape &s, const WallFrame &wall, int loop)
{
  Rect out;
  for (int i = 0; i < s.loops()->size(loop); i++) {
    const StepPoint &p = (*s.places())[s.loops()->points(loop)[i]];
    const double at = (double(p.x) - wall.x) * wall.along[0] + (double(p.y) - wall.y) * wall.along[1];
    const double up = double(p.z) - wall.low;
    out.left = i == 0 ? at : std::min(out.left, at);
    out.right = i == 0 ? at : std::max(out.right, at);
    out.low = i == 0 ? up : std::min(out.low, up);
    out.high = i == 0 ? up : std::max(out.high, up);
  }
  return out;
}

bool find_close(const Shape &s, const Vector<WallFrame> &walls, const Vector<Opening> &openings, OpeningClash &out)
{
  constexpr double kGap = kLeastGap * 0x1p13 - kGapSlack;
  Vector<Rect> rects;
  for (int i = 0; i < int(walls.size()); i++) {
    const int first = s.loops()->first_loop(walls[i].face);
    for (int loop = first + 1; loop < first + s.loops()->loops_of(walls[i].face); loop++) {
      rects.append(hole_rect(s, walls[i], loop));
      rects.last().wall = i;
    }
  }
  for (int i = 0; i < int(openings.size()); i++) {
    const Opening &o = openings[i];
    rects.append(Rect{o.wall, i, o.left, o.right, o.low, o.high});
  }
  std::sort(rects.begin(), rects.end(), [](const Rect &a, const Rect &b) {
    return a.wall != b.wall ? a.wall < b.wall : a.left != b.left ? a.left < b.left : a.opening < b.opening;
  });
  /* only those that begin before the end of this one can be close; the search stops at the first fault */
  for (int i = 0; i < int(rects.size()); i++) {
    const Rect &a = rects[i];
    for (int j = i + 1; j < int(rects.size()) && rects[j].wall == a.wall && rects[j].left < a.right + kGap; j++) {
      const Rect &b = rects[j];
      const double x = std::max(b.left - a.right, 0.0), y = std::max({b.low - a.high, a.low - b.high, 0.0});
      if ((a.opening >= 0 || b.opening >= 0) && x * x + y * y < kGap * kGap) {
        out.opening = std::max(a.opening, b.opening);
        out.other = std::min(a.opening, b.opening);
        out.distance = std::sqrt(x * x + y * y);
        return true;
      }
    }
  }
  return false;
}

/* ---- In space ---- */

namespace {

struct Axis {
  double x = 0, y = 0, z = 0;
};
struct Span {
  double low = 0, high = 0;
};

/* The box of an opening, or a face. */
struct Solid {
  int opening = -1, face = -1;
  /* along x, y and z */
  Span at[3];
  /* of a face; 0 if it has none */
  Axis normal;
};

/* The openings that share heights, and all faces there. In a building this is a storey: an opening keeps its distance
 * from the floor above and below, so those of two storeys share none. */
struct Layer {
  Span heights;
  Vector<Solid> solids;
};

class Meeting {
public:
  Meeting(const Shape &s, const Vector<WallFrame> &walls, const Vector<Opening> &openings)
      : s_(s), walls_(walls), openings_(openings)
  {
  }
  bool find(OpeningClash &out);

private:
  void make_layers();
  void add_face(int face);
  bool search(Layer &layer, OpeningClash &out) const;
  Span along(const Solid &solid, Axis axis) const;
  bool apart(const Solid &a, const Solid &b, Axis axis) const;
  bool meets(const Solid &opening, const Solid &other) const;
  bool beside(const Solid &opening, const Solid &face) const;
  bool surrounds(int face, int inner) const;

  const Shape &s_;
  const Vector<WallFrame> &walls_;
  const Vector<Opening> &openings_;
  Vector<Layer> layers_; /* from below */
};

} // namespace

static bool is_apart(Span a, Span b)
{
  return b.low - a.high >= kClear || a.low - b.high >= kClear;
}

static void include(Span &span, double v, bool first)
{
  span.low = first ? v : std::min(span.low, v);
  span.high = first ? v : std::max(span.high, v);
}

void Meeting::make_layers()
{
  Vector<int> order;
  for (int i = 0; i < int(openings_.size()); i++) {
    order.append(i);
  }
  std::sort(order.begin(), order.end(), [&](int a, int b) {
    return openings_[a].bottom != openings_[b].bottom ? openings_[a].bottom < openings_[b].bottom : a < b;
  });
  for (const int i : order) {
    const Opening &o = openings_[i];
    if (layers_.size() == 0 || o.bottom - layers_.last().heights.high >= kClear) {
      layers_.append(Layer{Span{double(o.bottom), double(o.top)}, {}});
    }
    layers_.last().heights.high = std::max(layers_.last().heights.high, double(o.top));
    Solid solid;
    solid.opening = i;
    for (int c = 0; c < 4; c++) {
      include(solid.at[0], o.x[c], c == 0);
      include(solid.at[1], o.y[c], c == 0);
    }
    solid.at[2] = Span{double(o.bottom), double(o.top)};
    layers_.last().solids.append(solid);
  }
}

/* Its outer loop is enough, as kClear is more than the holes are beside its plane. */
void Meeting::add_face(int face)
{
  const int loop = s_.loops()->first_loop(face), count = s_.loops()->size(loop);
  const int *points = s_.loops()->points(loop);
  Solid solid;
  solid.face = face;
  for (int i = 0; i < count; i++) {
    const StepPoint &p = (*s_.places())[points[i]];
    include(solid.at[0], p.x, i == 0);
    include(solid.at[1], p.y, i == 0);
    include(solid.at[2], p.z, i == 0);
  }
  /* the first layer that isn't below the face */
  int first = 0;
  for (int end = int(layers_.size()); first < end;) {
    const int middle = (first + end) / 2;
    const bool below = solid.at[2].low - layers_[middle].heights.high >= kClear;
    first = below ? middle + 1 : first;
    end = below ? end : middle;
  }
  if (first == int(layers_.size()) || is_apart(layers_[first].heights, solid.at[2])) {
    return;
  }
  Axis n;
  const StepPoint &from = (*s_.places())[points[0]];
  for (int i = 0; i < count; i++) {
    const StepPoint &p = (*s_.places())[points[i]], &q = (*s_.places())[points[i + 1 < count ? i + 1 : 0]];
    const Axis a{double(p.x) - from.x, double(p.y) - from.y, double(p.z) - from.z};
    const Axis b{double(q.x) - from.x, double(q.y) - from.y, double(q.z) - from.z};
    n = Axis{n.x + (a.y * b.z - a.z * b.y), n.y + (a.z * b.x - a.x * b.z), n.z + (a.x * b.y - a.y * b.x)};
  }
  const double size = std::sqrt(n.x * n.x + n.y * n.y + n.z * n.z);
  if (size > 0) {
    solid.normal = Axis{n.x / size, n.y / size, n.z / size};
  }
  for (int i = first; i < int(layers_.size()); i++) {
    if (is_apart(layers_[i].heights, solid.at[2])) {
      break;
    }
    layers_[i].solids.append(solid);
  }
}

Span Meeting::along(const Solid &solid, Axis axis) const
{
  Span out;
  if (solid.opening >= 0) {
    const Opening &o = openings_[solid.opening];
    for (int c = 0; c < 4; c++) {
      include(out, o.x[c] * axis.x + o.y[c] * axis.y, c == 0);
    }
    const double a = o.bottom * axis.z, b = o.top * axis.z;
    return Span{out.low + std::min(a, b), out.high + std::max(a, b)};
  }
  const int loop = s_.loops()->first_loop(solid.face);
  for (int i = 0; i < s_.loops()->size(loop); i++) {
    const StepPoint &p = (*s_.places())[s_.loops()->points(loop)[i]];
    include(out, p.x * axis.x + p.y * axis.y + p.z * axis.z, i == 0);
  }
  return out;
}

bool Meeting::apart(const Solid &a, const Solid &b, Axis axis) const
{
  return is_apart(along(a, axis), along(b, axis));
}

/* Two convex things are apart if they are so along some axis. For the boxes and the upright and level rectangles of a
 * building these axes are all that can matter. A sloped face or one with another outline may count as met although the
 * opening only passes near it. */
bool Meeting::meets(const Solid &a, const Solid &b) const
{
  if (is_apart(a.at[1], b.at[1]) || is_apart(a.at[2], b.at[2])) {
    return false;
  }
  const WallFrame &wall = walls_[openings_[a.opening].wall];
  if (b.face == wall.face || (b.opening >= 0 && openings_[b.opening].wall == openings_[a.opening].wall)) {
    return false; /* find_close() has compared them */
  }
  const auto frame_apart = [&](const WallFrame &w) {
    return apart(a, b, Axis{w.along[0], w.along[1], 0}) || apart(a, b, Axis{w.inward[0], w.inward[1], 0});
  };
  if (frame_apart(wall)) {
    return false;
  }
  if (b.opening >= 0) {
    return !frame_apart(walls_[openings_[b.opening].wall]);
  }
  return !apart(a, b, b.normal) && !beside(a, b) && !surrounds(b.face, wall.face);
}

/* Whether the opening is beside a side of the face, seen from above. A level reveal needs it. */
bool Meeting::beside(const Solid &opening, const Solid &face) const
{
  const int loop = s_.loops()->first_loop(face.face), count = s_.loops()->size(loop);
  const int *points = s_.loops()->points(loop);
  for (int i = 0; i < count; i++) {
    const StepPoint &p = (*s_.places())[points[i]], &q = (*s_.places())[points[i + 1 < count ? i + 1 : 0]];
    const double x = double(q.x) - p.x, y = double(q.y) - p.y, size = std::sqrt(x * x + y * y);
    if (size > 0 && apart(opening, face, Axis{y / size, -x / size, 0})) {
      return true;
    }
  }
  return false;
}

/* Whether @p inner fills a hole of @p face, or lies beside it in the same plane: then they share three points. The
 * openings of @p inner don't reach @p face. */
bool Meeting::surrounds(int face, int inner) const
{
  const Loops &loops = *s_.loops();
  const int outer = loops.first_loop(inner), *own = loops.points(outer);
  int shared = 0;
  for (int loop = loops.first_loop(face); loop < loops.first_loop(face + 1); loop++) {
    for (int i = 0; i < loops.size(loop); i++) {
      shared += std::find(own, own + loops.size(outer), loops.points(loop)[i]) != own + loops.size(outer);
    }
  }
  return shared >= 3;
}

/* Goes from left to right through one layer, with those that haven't ended yet. */
bool Meeting::search(Layer &layer, OpeningClash &out) const
{
  std::sort(layer.solids.begin(), layer.solids.end(), [](const Solid &a, const Solid &b) {
    return a.at[0].low != b.at[0].low ? a.at[0].low < b.at[0].low
           : a.opening != b.opening   ? a.opening < b.opening
                                      : a.face < b.face;
  });
  Vector<const Solid *> open[2]; /* openings, faces */
  for (const Solid &solid : layer.solids) {
    for (Vector<const Solid *> &list : open) {
      size_t kept = 0;
      for (const Solid *other : list) {
        if (solid.at[0].low - other->at[0].high < kClear) {
          list[kept++] = other;
        }
      }
      list.resize(kept);
    }
    const bool is_opening = solid.opening >= 0;
    for (int kind = 0; kind < (is_opening ? 2 : 1); kind++) {
      for (const Solid *other : open[kind]) {
        const Solid &a = is_opening ? solid : *other, &b = is_opening ? *other : solid;
        if (meets(a, b)) {
          out.opening = std::max(a.opening, b.opening);
          out.other = std::min(a.opening, b.opening);
          out.face = b.face;
          return true;
        }
      }
    }
    open[is_opening ? 0 : 1].append(&solid);
  }
  return false;
}

bool Meeting::find(OpeningClash &out)
{
  make_layers();
  for (int face = 0; face < s_.loops()->faces(); face++) {
    add_face(face);
  }
  for (Layer &layer : layers_) {
    if (search(layer, out)) {
      return true;
    }
  }
  return false;
}

bool find_meeting(const Shape &s, const Vector<WallFrame> &walls, const Vector<Opening> &openings, OpeningClash &out)
{
  return Meeting(s, walls, openings).find(out);
}

} // namespace ubertopo::shape
