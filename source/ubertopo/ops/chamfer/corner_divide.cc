#include "ubertopo/ops/chamfer/corner_divide.h"

#include <algorithm>
#include <limits>

namespace ubertopo::ops::corner_detail {

namespace {

constexpr double kFar = std::numeric_limits<double>::infinity();
/** Of two segments whose lengths differ by less than this part, the first one is taken, so that rounding doesn't choose. */
constexpr double kSameLength = 1e-9;

/** The points from one place in a chain to another, both included. */
void append_part(Chain &to, const Chain &from, int begin, int end)
{
  for (int i = begin; i < end; i++) {
    to.pts.append(from.pts[i]);
  }
}

} // namespace

bool cut_joined(const Ring &ring, const Points &points, Vector<Region> &regions, double &total)
{
  for (int r = 0; r < int(regions.size()); r++) {
    while (regions[r].members.size() > 1) {
      const Region now = regions[r];
      const Outline outline(ring, points, now);
      struct {
        double len = kFar;
        int c = 0, i = 0, d = 0, j = 0;
      } best;
      const int parts = int(now.chains.size());
      for (int c = 0; c < parts; c++) {
        for (int d = c + 1; d < parts; d++) {
          for (int i = 0; i < int(now.chains[c].pts.size()); i++) {
            for (int j = 0; j < int(now.chains[d].pts.size()); j++) {
              const int p = now.chains[c].pts[i], q = now.chains[d].pts[j];
              const double len = length(points.at[p] - points.at[q]);
              if (len < best.len * (1 - kSameLength) && outline.clear(p, q)) {
                best = {len, c, i, d, j};
              }
            }
          }
        }
      }
      if (best.len == kFar) {
        return false;
      }
      total += best.len;
      const Chain &c = now.chains[best.c], &d = now.chains[best.d];
      /* one side has the members after chain c up to chain d, the other one the rest */
      Region one, two;
      one.plane = two.plane = now.plane;
      for (int m = best.c + 1; m <= best.d; m++) {
        one.members.append(now.members[m]);
        if (m < best.d) {
          one.chains.append(now.chains[m]);
        }
      }
      Chain x;
      x.in = d.in;
      x.out = c.out;
      append_part(x, d, 0, best.j + 1);
      append_part(x, c, best.i, int(c.pts.size()));
      one.chains.append(x);
      for (int m = best.d + 1; m <= best.c + parts; m++) {
        two.members.append(now.members[m % parts]);
        if (m < best.c + parts) {
          two.chains.append(now.chains[m % parts]);
        }
      }
      Chain y;
      y.in = c.in;
      y.out = d.out;
      append_part(y, c, 0, best.i + 1);
      append_part(y, d, best.j, int(d.pts.size()));
      two.chains.append(y);
      regions[r] = one;
      regions.append(two);
    }
  }
  return true;
}

namespace {

class Divider {
public:
  Divider(const Ring &ring, Points &points, Vector<Piece> &out) : ring_(ring), points_(points), out_(out) {}

  bool divide(int at, const Group &group);

private:
  const Ring &ring_;
  Points &points_;
  Vector<Piece> &out_;

  struct Hit {
    double t = -kFar;
    int side = -1;
  };
  /** The place where a line through the vertex, coming from t = @p from down to @p to, first meets the outline. */
  Hit first_hit(const Outline &o, V2 u, double from, double to) const;
  /** The corner of the outline that a line from t = kFar to 0 misses by so little that rounding can explain it, or -1. The
   * line's first hit is @p hit. */
  int near_corner(const Outline &o, V2 u, const Hit &hit) const;
  /** Makes the hit a corner of piece @p at and of the face beyond it. Returns the corner's place in the chain. */
  int corner_at(int at, const Side &side, V3 p);
  /** The place of a point in the chain of a piece, or -1. */
  int place(int at, int point) const;
};

Divider::Hit Divider::first_hit(const Outline &o, V2 u, double from, double to) const
{
  Hit best;
  for (int i = 0; i < int(o.sides().size()); i++) {
    const Side &s = o.sides()[i];
    const double touch = o.tolerance(s.p);
    const auto take = [&](double t) {
      if (t <= from && t >= to && t > best.t) {
        best = {t, i};
      }
    };
    /* its ends */
    if (std::fabs(cross(u, s.p)) <= touch) {
      take(dot(u, s.p));
    }
    const double d = cross(u, s.u);
    if (std::fabs(d) > 1e-13) {
      const double along = cross(s.p, u) / d;
      if (along >= 0 && along <= s.len) {
        take(cross(s.p, s.u) / d);
      }
    }
  }
  return best;
}

int Divider::near_corner(const Outline &o, V2 u, const Hit &hit) const
{
  /* On a lattice, `merge` can grow to 16 steps if the edit has failed before. That is too far to move an edge. */
  const double near = 2 * (ring_.grid > 0 ? ring_.grid : ring_.merge);
  double first = near; /* the vertex itself can be a corner too, and every line comes close to that */
  int best = -1;
  for (const Side &s : o.sides()) {
    const int corner = s.a >= 0 ? s.a : s.b; /* the one at s.p */
    const double t = dot(u, s.p);
    if (t > first && std::fabs(cross(u, s.p)) <= near && (t >= hit.t || o.sides()[hit.side].has(corner))) {
      first = t;
      best = corner;
    }
  }
  return best;
}

int Divider::place(int at, int point) const
{
  const Chain &c = out_[at].chain;
  for (int i = 0; i < int(c.pts.size()); i++) {
    if (c.pts[i] == point) {
      return i;
    }
  }
  return -1;
}

int Divider::corner_at(int at, const Side &side, V3 p)
{
  for (const int v : {side.a, side.b}) {
    if (v >= 0 && points_.same(ring_, points_.at[v], p)) {
      return place(at, v);
    }
  }
  const int point = int(points_.at.size());
  points_.at.append(p);
  for (Piece &q : out_) {
    Vector<int, 8> &pts = q.chain.pts;
    int before = -1; /* insert before this one */
    if (side.ray >= 0) {
      before = q.chain.in == side.ray ? 0 : q.chain.out == side.ray ? int(pts.size()) : -1;
    }
    else {
      for (int i = 0; i < q.chain.sides(); i++) {
        const int a = pts[i], b = q.chain.after(i);
        if ((a == side.a && b == side.b) || (a == side.b && b == side.a)) {
          before = i + 1;
        }
      }
    }
    if (before < 0) {
      continue;
    }
    pts.append(point);
    std::rotate(pts.data() + before, pts.data() + pts.size() - 1, pts.data() + pts.size());
  }
  return place(at, point);
}

bool Divider::divide(int at, const Group &group)
{
  const Plane plane = ring_.planes[out_[at].chain.in].plane;
  const int count = int(group.inner.size());
  const auto outline = [&](int piece) {
    Region r;
    r.plane = plane;
    r.chains.append(out_[piece].chain);
    return Outline(ring_, points_, r);
  };
  /* The piece that is left is that of face `low`, counted in the group, and up to `high`. Edge e is between face e and
   * face e + 1. */
  int low = 0, high = count;
  /* cuts off the faces on one side of an edge that ends at place i of the chain */
  const auto split = [&](int piece, int edge, int i) {
    Piece after = out_[piece]; /* the faces after the edge: they start at it */
    Chain &c = out_[piece].chain;
    after.chain.pts.resize(i + 1);
    after.chain.out = group.inner[edge];
    Chain rest;
    rest.in = group.inner[edge];
    rest.out = c.out;
    append_part(rest, c, i, int(c.pts.size()));
    c = rest;
    out_.append(after);
    return int(out_.size()) - 1;
  };
  Vector<int> piece_of; /* the piece of each face */
  piece_of.resize(count + 1);
  std::fill(piece_of.data(), piece_of.data() + count + 1, at);

  /* which edges get to the vertex, inside the face */
  const double none = ring_.merge;
  Vector<int> arrive;
  /* For each edge the corner that it is moved to, or -1. All are found before the first cut, because a cut along a moved
   * edge isn't quite where the edge was. */
  Vector<int> corners;
  {
    const Outline whole = outline(at);
    for (int e = 0; e < count; e++) {
      const V2 u = plane.flat(ring_.rays[group.inner[e]].dir);
      const Hit hit = first_hit(whole, u, kFar, -none);
      if (hit.side < 0) {
        arrive.append(e);
      }
      corners.append(ring_.straight() && hit.side >= 0 ? near_corner(whole, u, hit) : -1);
    }
  }
  /* The other edges, from both ends, so that the faces of `arrive` are left in one piece. */
  const int first = arrive.isEmpty() ? count : arrive[0], last = arrive.isEmpty() ? count - 1 : arrive.last();
  for (int j = 0; j < count; j++) {
    const int e = j < first ? j : count - 1 - (j - first);
    if (e >= first && e <= last) {
      break;
    }
    int i = -1;
    if (corners[e] >= 0) {
      i = place(at, corners[e]);
    }
    else {
      const V3 dir = ring_.rays[group.inner[e]].dir;
      const Outline o = outline(at);
      const Hit hit = first_hit(o, plane.flat(dir), kFar, -none);
      if (hit.side < 0) {
        return false;
      }
      /* exactly the vertex if the outline still goes through it: an edge between two old faces can do that */
      i = corner_at(at, o.sides()[hit.side], hit.t <= ring_.merge ? V3() : hit.t * dir);
    }
    if (i < 0) {
      return false;
    }
    const int after = split(at, e, i);
    if (e < first) {
      /* face e keeps `at`; the rest goes on in the new piece, which takes over */
      std::swap(out_[at], out_[after]);
      piece_of[e] = after;
      low = e + 1;
    }
    else {
      piece_of[e + 1] = after;
      high = e;
    }
  }
  if (!arrive.isEmpty()) {
    if (int(arrive.size()) != high - low) {
      return false;
    }
    const Outline o = outline(at);
    const V3 dir = ring_.rays[group.inner[first]].dir;
    Hit on;
    if (arrive.size() == 1) {
      on = first_hit(o, plane.flat(dir), -none, -kFar);
    }
    if (on.side >= 0) {
      const int i = corner_at(at, o.sides()[on.side], on.t * dir);
      if (i < 0) {
        return false;
      }
      piece_of[high] = split(at, first, i);
    }
    else {
      /* the vertex stays */
      const int vertex = points_.add(ring_, V3());
      int best = -1;
      double len = kFar;
      const Chain chain = out_[at].chain;
      for (int i = 0; i < int(chain.pts.size()); i++) {
        const double l = length(points_.at[chain.pts[i]]);
        if (l < len * (1 - kSameLength) && o.clear(vertex, chain.pts[i])) {
          best = i;
          len = l;
        }
      }
      if (best < 0) {
        return false;
      }
      piece_of[high] = split(at, last, best);
      out_[piece_of[high]].chain.pts.append(vertex);
      Chain &c = out_[at].chain; /* the first face: in along the first edge */
      c.in = group.inner[first];
      c.pts.prepend(vertex);
      for (int f = first + 1; f <= last; f++) {
        Piece middle = out_[at];
        middle.chain = Chain();
        middle.chain.in = group.inner[f];
        middle.chain.out = group.inner[f - 1];
        middle.chain.pts.append(vertex);
        out_.append(middle);
        piece_of[f] = int(out_.size()) - 1;
      }
    }
  }
  for (int f = 0; f <= count; f++) {
    out_[piece_of[f]].source = group.faces[f];
  }
  return true;
}

} // namespace

bool divide_groups(const Ring &ring, Points &points, const Vector<Region> &regions, const Vector<Piece> &more,
                   Vector<Piece> &out)
{
  /* in the order of the ring */
  for (int p = 0; p < ring.size(); p++) {
    for (const Region &r : regions) {
      if (r.members[0] == p) {
        out.append({ring.planes[p].name, ring.planes[p].source, r.chains[0]});
      }
    }
  }
  if (int(out.size()) != ring.size()) {
    return false;
  }
  for (const Piece &p : more) {
    out.append(p);
  }
  Divider d(ring, points, out);
  for (int p = 0; p < ring.size(); p++) {
    if (ring.planes[p].name.is_chamfer()) {
      continue;
    }
    const Group &g = ring.groups[ring.planes[p].source];
    if (g.inner.isEmpty()) {
      out[p].source = g.faces[0];
    }
    else if (!d.divide(p, g)) {
      return false;
    }
  }
  return true;
}

} // namespace ubertopo::ops::corner_detail
