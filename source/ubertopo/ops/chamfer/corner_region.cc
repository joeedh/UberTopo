#include "ubertopo/ops/chamfer/corner_region.h"

#include <algorithm>
#include <limits>

namespace ubertopo::ops::corner_detail {

namespace {

constexpr double kFar = std::numeric_limits<double>::infinity();
/** Directions closer than this are parallel. */
constexpr double kParallel = 1e-13;

double from_segment(V2 x, V2 p, V2 u, double len)
{
  const double t = std::clamp(dot(x - p, u), 0.0, len);
  return length(x - (p + t * u));
}

/** A strip of an outline that is wider than this, for a corner of size 1, is never taken for rounding. */
constexpr double kWidestStrip = 0.01;

} // namespace

bool Points::same(const Ring &ring, V3 p, V3 q) const
{
  const V3 d = p - q;
  if (std::max({std::fabs(d.x), std::fabs(d.y), std::fabs(d.z)}) <= ring.merge) {
    return true;
  }
  const auto cell = [&](double a, double b) { return std::nearbyint(a / ring.grid) == std::nearbyint(b / ring.grid); };
  return ring.grid > 0 && cell(p.x, q.x) && cell(p.y, q.y) && cell(p.z, q.z);
}

int Points::add(const Ring &ring, V3 p)
{
  for (int i = 0; i < int(at.size()); i++) {
    if (same(ring, at[i], p)) {
      return i;
    }
  }
  at.append(p);
  return int(at.size()) - 1;
}

double distance(V2 x, const Side &s)
{
  return from_segment(x, s.p, s.u, s.len);
}

bool touching(const Side &s, const Side &t, double touch)
{
  const V2 w = t.p - s.p;
  const double d = cross(s.u, t.u);
  if (std::fabs(d) > kParallel) {
    const double a = cross(w, t.u) / d, b = cross(w, s.u) / d;
    if (a >= 0 && a <= s.len && b >= 0 && b <= t.len) {
      return true;
    }
  }
  if (distance(s.p, t) <= touch || distance(t.p, s) <= touch) {
    return true;
  }
  return (s.ray < 0 && distance(s.p + s.len * s.u, t) <= touch) ||
         (t.ray < 0 && distance(t.p + t.len * t.u, s) <= touch);
}

Outline::Outline(const Ring &ring, const Points &points, const Region &region)
    : ring_(&ring), points_(&points), plane_(region.plane)
{
  const auto ray = [&](int r, int point) {
    Side s;
    s.ray = r;
    s.p = plane_.flat(points.at[point]);
    const V2 u = plane_.flat(ring.rays[r].dir);
    s.u = (1 / length(u)) * u;
    s.len = kFar;
    return s;
  };
  closed_ = region.chains[0].closed();
  for (const Chain &c : region.chains) {
    const int last = c.last();
    if (!closed_) {
      Side in = ray(c.in, c.pts[0]);
      in.b = c.pts[0];
      sides_.append(in);
    }
    for (int i = 0; i < c.sides(); i++) {
      Side s;
      s.a = c.pts[i];
      s.b = c.after(i);
      s.p = plane_.flat(points.at[s.a]);
      const V2 w = plane_.flat(points.at[s.b]) - s.p;
      s.len = length(w);
      s.u = (1 / s.len) * w;
      sides_.append(s);
    }
    if (!closed_) {
      Side out = ray(c.out, last);
      out.a = last;
      sides_.append(out);
    }
  }
  if (closed_) {
    open_ = {1, 0};
    narrow_ = true;
    return;
  }
  /* the first part: it starts at the last side and ends at the first */
  const Side &start = sides_.last(), &end = sides_[0];
  const double turn = cross(start.u, end.u), along = dot(start.u, end.u);
  strip_ = along > 0 && std::fabs(turn) <= 1e-12;
  if (strip_) {
    open_ = end.u;
  }
  else if (std::fabs(turn) <= 1e-9) {
    open_ = {-start.u.y, start.u.x};
  }
  else {
    const V2 sum = start.u + end.u;
    open_ = (turn > 0 ? 1 / length(sum) : -1 / length(sum)) * sum;
  }
  right_ = across(start.p);
  left_ = across(end.p);
  narrow_ = region.chains.size() == 1 && (strip_ || turn > 1e-9);
}

bool Outline::simple() const
{
  if (plane_.rim) {
    return true;
  }
  const int n = int(sides_.size());
  /* The second of two neighbours runs back along the first. What is between them is at least a rounding step wide, since
   * rounding could turn anything narrower inside out. That happens where two faces lie in one plane but for rounding. */
  const double step = std::min(ring_->rounding, kWidestStrip);
  const auto turns_back = [step](const Side &s, const Side &t, double touch) {
    const V2 back = s.ray >= 0 ? s.u : -1.0 * s.u;
    const double reach = std::min(s.len, t.len);
    return dot(back, t.u) > 0 &&
           std::fabs(cross(back, t.u)) * (reach == kFar ? 1 : reach) <= (reach == kFar ? touch : std::max(touch, step));
  };
  if (closed_ && n < 3) {
    return false;
  }
  for (int i = 0; i < n; i++) {
    const Side &s = sides_[i];
    for (int j = i + 1; j < n; j++) {
      const Side &t = sides_[j];
      const double touch = std::max(tolerance(s.p), tolerance(t.p));
      if (j == i + 1 && s.b >= 0 && s.b == t.a) {
        if (turns_back(s, t, touch)) {
          return false;
        }
      }
      else if (closed_ && i == 0 && j == n - 1) {
        if (turns_back(t, s, touch)) {
          return false;
        }
      }
      else if (touching(s, t, touch)) {
        return false;
      }
    }
  }
  if (closed_) {
    /* counter-clockwise */
    double area = 0;
    for (const Side &s : sides_) {
      area += s.len * cross(s.p - sides_[0].p, s.u);
    }
    return area > 0;
  }
  return !strip_ || right_ < left_;
}

int Outline::where(V2 x, int *side) const
{
  const double touch = tolerance(x);
  for (int i = 0; i < int(sides_.size()); i++) {
    if (distance(x, sides_[i]) <= touch) {
      if (side) {
        *side = i;
      }
      return 1;
    }
  }
  const double lx = across(x), hx = dot(open_, x);
  /* the same comparisons as for the sides below, so that a point in line with a contact line counts once */
  bool in = !closed_ && (!strip_ || (right_ > lx) != (left_ > lx));
  for (const Side &s : sides_) {
    const double la = across(s.p), ha = dot(open_, s.p);
    double hit;
    if (s.ray >= 0) {
      const double slope = cross(open_, s.u);
      if (std::fabs(slope) <= kParallel || (la > lx) == (slope > 0)) {
        continue;
      }
      hit = ha + (lx - la) / slope * dot(open_, s.u);
    }
    else {
      const V2 b = plane_.flat(points_->at[s.b]);
      const double lb = across(b);
      if ((la > lx) == (lb > lx)) {
        continue;
      }
      /* between the ends, even if the side is parallel to `open_` and la and lb differ by rounding only */
      hit = ha + (lx - la) / (lb - la) * (dot(open_, b) - ha);
    }
    in = in != (hit > hx);
  }
  return in ? 2 : 0;
}

bool Outline::clear(int from, int to) const
{
  Side s;
  s.a = from;
  s.b = to;
  s.p = plane_.flat(points_->at[from]);
  const V2 w = plane_.flat(points_->at[to]) - s.p;
  s.len = length(w);
  s.u = (1 / s.len) * w;
  for (const Side &t : sides_) {
    const double touch = std::max(tolerance(s.p), tolerance(t.p));
    const bool at_from = t.has(from), at_to = t.has(to);
    if (at_from && at_to) {
      return false;
    }
    if (at_from || at_to) {
      /* they leave a common point: not in the same direction */
      const V2 a = at_from ? s.u : -1.0 * s.u;
      const V2 b = t.ray >= 0 || t.a == (at_from ? from : to) ? t.u : -1.0 * t.u;
      const double reach = std::min(s.len, t.len);
      if (dot(a, b) > 0 && std::fabs(cross(a, b)) * reach <= touch) {
        return false;
      }
      continue;
    }
    if (touching(s, t, touch)) {
      return false;
    }
  }
  return where(s.p + 0.5 * w) == 2;
}

/** True if @p x is so close to a corner or side of both that points merged into one can explain it. */
bool Outline::shared_near(const Outline &o, V3 x, double angle) const
{
  const V2 p = plane_.flat(x);
  /* the line in which two planes meet is known less exactly the smaller the angle between them is */
  double near = 4 * std::max(ring_->merge, tolerance(p) / angle);
  if (ring_->grid > 0) {
    near = std::max(near, 2 * ring_->grid);
  }
  for (const Side &s : sides_) {
    if (distance(p, s) > near) {
      continue;
    }
    for (const Side &t : o.sides_) {
      if (s.same_edge(t)) {
        return true;
      }
      for (const int v : {s.a, s.b}) {
        if (t.has(v) && length(x - points_->at[v]) <= near) {
          return true;
        }
      }
    }
  }
  return false;
}

bool Outline::meets_in_plane(const Outline &o) const
{
  /* both in the frame of this plane */
  Vector<Side> other;
  for (const Side &t : o.sides_) {
    Side s = t;
    const auto place = [&](V2 q) { return plane_.flat(q.x * o.plane_.x + q.y * o.plane_.y + o.plane_.d * o.plane_.n); };
    s.p = place(t.p);
    const V2 u = place(t.p + t.u) - s.p;
    s.u = (1 / length(u)) * u;
    other.append(s);
  }
  for (const Side &s : sides_) {
    for (const Side &t : other) {
      const double touch = std::max(tolerance(s.p), tolerance(t.p));
      if (s.same_edge(t)) {
        continue;
      }
      const int v = t.has(s.a) ? s.a : t.has(s.b) ? s.b : -1;
      if (v < 0) {
        if (touching(s, t, touch)) {
          return true;
        }
        continue;
      }
      const auto away = [&](const Side &e) { return e.ray >= 0 || e.a == v ? e.u : -1.0 * e.u; };
      const V2 a = away(s), b = away(t);
      const double reach = std::min(s.len, t.len);
      if (dot(a, b) > 0 && std::fabs(cross(a, b)) * (reach == kFar ? 1 : reach) <= touch) {
        return true;
      }
    }
  }
  /* neither may lie inside the other */
  for (const Side &t : other) {
    const V2 mid = t.p + (t.ray >= 0 ? 1.0 : 0.5 * t.len) * t.u;
    if (where(mid) == 2) {
      return true;
    }
  }
  for (const Side &s : sides_) {
    const V2 mid = s.p + (s.ray >= 0 ? 1.0 : 0.5 * s.len) * s.u;
    const V3 at = mid.x * plane_.x + mid.y * plane_.y + plane_.d * plane_.n;
    if (o.where(o.plane_.flat(at)) == 2) {
      return true;
    }
  }
  return false;
}

bool Outline::meets(const Outline &o) const
{
  if (plane_.rim || o.plane_.rim) {
    return false;
  }
  const V3 cut = cross(plane_.n, o.plane_.n);
  const double l = length(cut);
  if (l <= 1e-9) {
    const double d = dot(plane_.n, o.plane_.n) > 0 ? o.plane_.d : -o.plane_.d;
    return std::fabs(plane_.d - d) <= ring_->merge && meets_in_plane(o);
  }
  const V3 u = (1 / l) * cut;

  /* where the sides of one reach the plane of the other */
  struct Event {
    double t;
    V3 x;
  };
  Vector<Event, 16> events;
  for (const auto &[f, g] : {std::pair(this, &o), std::pair(&o, this)}) {
    double low = kFar, high = -kFar;
    const int first = int(events.size());
    for (const Side &s : f->sides_) {
      const int near = s.ray >= 0 ? std::max(s.a, s.b) : s.a;
      const V3 p = points_->at[near];
      const double touch = tolerance(s.p);
      const double h = g->plane_.height(p);
      double end;
      if (s.ray >= 0) {
        const double rate = dot(g->plane_.n, ring_->rays[s.ray].dir);
        end = std::fabs(rate) <= kParallel ? h : rate > 0 ? kFar : -kFar;
      }
      else {
        end = g->plane_.height(points_->at[s.b]);
      }
      low = std::min({low, h, end});
      high = std::max({high, h, end});
      if (std::fabs(h) <= touch) {
        events.append({dot(u, p), p});
        continue;
      }
      if (s.ray < 0 && std::fabs(end) <= touch) {
        continue; /* it is the start of another side */
      }
      if ((h > 0) != (end > 0)) {
        const V3 q = s.ray >= 0 ? p - (h / dot(g->plane_.n, ring_->rays[s.ray].dir)) * ring_->rays[s.ray].dir
                                : p + (h / (h - end)) * (points_->at[s.b] - p);
        events.append({dot(u, q), q});
      }
    }
    const double touch = 4 * ring_->touch;
    if (int(events.size()) == first && f->narrow_ && (low > touch || high < -touch)) {
      return false; /* all of it lies on one side */
    }
  }
  for (const Event &e : events) {
    if (where(plane_.flat(e.x)) && o.where(o.plane_.flat(e.x)) && !shared_near(o, e.x, l)) {
      return true;
    }
  }
  /* the line in which the planes meet, between the events */
  const double c = dot(plane_.n, o.plane_.n), det = 1 - c * c;
  const V3 base = ((plane_.d - c * o.plane_.d) / det) * plane_.n + ((o.plane_.d - c * plane_.d) / det) * o.plane_.n;
  const auto bad = [&](double t) {
    const V3 x = base + t * u;
    return where(plane_.flat(x)) && o.where(o.plane_.flat(x)) && !shared_near(o, x, l);
  };
  if (events.isEmpty()) {
    return bad(0);
  }
  std::sort(events.data(), events.data() + events.size(), [](const Event &a, const Event &b) { return a.t < b.t; });
  if (bad(events[0].t - 1) || bad(events.last().t + 1)) {
    return true;
  }
  for (int i = 0; i + 1 < int(events.size()); i++) {
    if (events[i + 1].t - events[i].t > 4 * ring_->touch && bad(0.5 * (events[i].t + events[i + 1].t))) {
      return true;
    }
  }
  return false;
}

bool one_fan_each(const Vector<Region> &regions, int points)
{
  /* a face's corner at a point: it comes in along one side and leaves along another. Sides have a number that is the
   * same from both faces, except for the sign. */
  struct At {
    int64_t in, out;
    int point;
  };
  Vector<At> corners;
  const int64_t n = points + 1;
  const auto key = [&](int a, int b) { return a < b ? 1 + a * n + b : -(1 + b * n + a); };
  const auto ray_key = [&](int r) { return 1 + n * n + r; };
  for (const Region &r : regions) {
    for (const Chain &c : r.chains) {
      for (int i = 0; i < int(c.pts.size()); i++) {
        const int64_t in = i            ? key(c.pts[i - 1], c.pts[i])
                           : c.closed() ? key(c.last(), c.pts[0])
                                        : ray_key(c.in);
        const int64_t out = i < c.sides() ? key(c.pts[i], c.after(i)) : -ray_key(c.out);
        corners.append({in, out, c.pts[i]});
      }
    }
  }
  std::sort(corners.data(), corners.data() + corners.size(), [](const At &a, const At &b) {
    return a.point != b.point ? a.point < b.point : a.in < b.in;
  });
  for (int from = 0, to; from < int(corners.size()); from = to) {
    for (to = from + 1; to < int(corners.size()) && corners[to].point == corners[from].point; to++) {
      if (corners[to].in == corners[to - 1].in) {
        return false;
      }
    }
    int at = from, steps = 0;
    do {
      int next = -1;
      for (int i = from; i < to; i++) {
        if (corners[i].in == -corners[at].out) {
          next = i;
        }
      }
      if (next < 0) {
        return false;
      }
      at = next;
      steps++;
    } while (at != from && steps <= to - from);
    if (steps != to - from) {
      return false;
    }
  }
  return true;
}

} // namespace ubertopo::ops::corner_detail
