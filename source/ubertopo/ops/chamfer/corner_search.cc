#include "ubertopo/ops/chamfer/corner_search.h"

#include <algorithm>
#include <optional>

#include "ubertopo/ops/chamfer/corner_fill.h"

namespace ubertopo::ops::corner_detail {

namespace {

/** The loops of a partition. False if one of them has a single corner. */
bool list_loops(const Partition &part, int n, Vector<Loop> &out)
{
  Vector<int> before; /* the member of the block before this one */
  before.resize(n);
  for (const Vector<int> &b : part) {
    for (int i = 0; i < int(b.size()); i++) {
      before[b[i]] = b[i ? i - 1 : int(b.size()) - 1];
    }
  }
  Vector<bool> seen;
  seen.resize(n);
  std::fill(seen.data(), seen.data() + n, false);
  for (int p = 0; p < n; p++) {
    if (seen[p]) {
      continue;
    }
    Loop l;
    for (int q = p; !seen[q]; q = before[(q + 1) % n]) {
      seen[q] = true;
      l.append(q);
    }
    if (l.size() < 2) {
      return false;
    }
    out.append(std::move(l));
  }
  return true;
}

} // namespace

V3 end_of_edge_across(const Ring &ring, int ray)
{
  if (ring.square) {
    return ring.rays[ray].at;
  }
  /* An edge between two faces is no use farther from the middle than this. Many run at 45 degrees and end at exactly 1, so
   * the limit is a little higher. */
  constexpr double kFarthest = 1.01;
  /* positions that differ by less than this count as equal, so that rounding doesn't choose */
  constexpr double kSame = 1e-6;
  const V3 axis = ring.rays[0].dir;
  /* The position along the edge where the nearest edge inside a group meets the group's contact line. Of two equally far
   * away, the one with the smaller id counts, which is the same in a mirrored corner. */
  const auto nearest = [&](int p) -> std::optional<double> {
    const RingPlane &face = ring.planes[p];
    const Ray &contact = ring.rays[p];
    const Group &g = ring.groups[face.source];
    std::optional<double> best;
    ident::PersistentId id;
    for (int j = 0; j < int(g.inner.size()); j++) {
      const V3 u = ring.rays[g.inner[j]].dir;
      const double up = dot(u, contact.at);
      if (!(up > 0)) {
        continue;
      }
      const double at = dot(u, axis) * dot(contact.at, contact.at) / up;
      const double nearer = best ? std::fabs(*best) - std::fabs(at) : 0;
      if (std::fabs(at) <= kFarthest && (!best || nearer > kSame || (nearer >= -kSame && g.inner_ids[j] < id))) {
        best = at;
        id = g.inner_ids[j];
      }
    }
    return best;
  };
  const bool chamfer = ring.planes[ray].name.is_chamfer();
  const int own = chamfer ? ring.next(ray) : ray;
  const int other = ring.next(ring.next(own));
  std::optional<double> at = nearest(own);
  if (!at) {
    at = nearest(other);
  }
  return ring.rays[ray].at + at.value_or(0) * axis;
}

bool faces_apart(const Ring &ring)
{
  /* the faces with their edges as rays from the vertex: rays have the ids of the chamfers that replace them */
  Ring plain = ring;
  for (Ray &r : plain.rays) {
    r.at = V3();
  }
  Points points;
  points.at.append(V3());
  Vector<Region> regions;
  int last = -1;
  for (int p = 0; p < ring.size(); p++) {
    if (ring.planes[p].name.is_chamfer()) {
      continue;
    }
    Region r;
    r.plane = ring.planes[p].plane;
    r.members.append(p);
    Chain c;
    c.in = p;
    c.out = last;
    c.pts.append(0);
    r.chains.append(c);
    regions.append(r);
    last = p;
  }
  regions[0].chains[0].out = last;
  Vector<Outline> outlines;
  for (const Region &r : regions) {
    outlines.append(Outline(plain, points, r));
    if (!outlines.last().simple()) {
      return false;
    }
  }
  for (int i = 0; i < int(outlines.size()); i++) {
    for (int j = 0; j < i; j++) {
      if (outlines[i].meets(outlines[j])) {
        return false;
      }
    }
  }
  return true;
}

/** find_convex() for one distance at which points become one. */
static bool find_convex_merged(const Ring &ring, Found &out)
{
  const int n = ring.size();
  /* a fan whose edges are all convex can still wind around twice: every edge has to be behind every face */
  for (int p = 0; p < n; p++) {
    if (ring.planes[p].name.is_chamfer()) {
      continue;
    }
    for (int r = 0; r < n; r++) {
      if (ring.bend * dot(ring.planes[p].plane.n, ring.rays[r].dir) > 1e-9) {
        return false;
      }
    }
  }
  Vector<Meeting> all;
  Vector<int> planes; /* three for each */
  for (int i = 0; i < n; i++) {
    for (int j = i + 1; j < n; j++) {
      for (int k = j + 1; k < n; k++) {
        const std::optional<Meeting> m = meet_planes(ring.planes[i].plane, ring.planes[j].plane, ring.planes[k].plane);
        if (!m) {
          continue;
        }
        const V3 at = m->at;
        const double off = ring.touch * std::max({1.0, std::fabs(at.x), std::fabs(at.y), std::fabs(at.z)});
        bool in = true;
        for (int p = 0; p < n && in; p++) {
          in = p == i || p == j || p == k || ring.bend * ring.planes[p].plane.height(at) <= off;
        }
        if (in) {
          all.append(*m);
          for (const int p : {i, j, k}) {
            planes.append(p);
          }
        }
      }
    }
  }
  Vector<int> ids;
  Points &points = out.points;
  merge_meetings(ring, all, points, ids);
  Vector<Vector<bool>> on; /* on[point][plane] */
  on.resize(points.at.size());
  for (Vector<bool> &o : on) {
    o.resize(n);
    std::fill(o.data(), o.data() + n, false);
  }
  for (int m = 0; m < int(planes.size()); m++) {
    on[ids[m / 3]][planes[m]] = true;
  }
  /* A face is convex, so seen along the middle of its two rays its points are in order from the left to the right. A
   * concave corner's faces are seen from inside the empty space, where the same holds. */
  for (int p = 0; p < n; p++) {
    const Plane &plane = ring.planes[p].plane;
    const V2 a = plane.flat(ring.rays[p].dir), b = plane.flat(ring.rays[ring.prev(p)].dir);
    const V2 up = (1 / length(a)) * a + (1 / length(b)) * b;
    struct Place {
      double left;
      int point;
    };
    Vector<Place> places;
    for (int q = 0; q < int(points.at.size()); q++) {
      if (on[q][p]) {
        places.append({cross(up, plane.flat(points.at[q])), q});
      }
    }
    if (places.isEmpty()) {
      return false;
    }
    std::sort(places.data(), places.data() + places.size(),
              [](const Place &x, const Place &y) { return x.left > y.left; });
    Region r;
    r.plane = plane;
    r.members.append(p);
    Chain c;
    c.in = p;
    c.out = ring.prev(p);
    for (const Place &x : places) {
      c.pts.append(x.point);
    }
    r.chains.append(c);
    if (!Outline(ring, points, r).simple()) {
      return false;
    }
    out.regions.append(r);
  }
  return one_fan_each(out.regions, int(points.at.size()));
}

bool find_convex(const Ring &exact, Found &out)
{
  /* there is only one way, so a narrow strip can't be avoided */
  Ring ring = exact;
  ring.rounding = 0;
  if (find_convex_merged(ring, out)) {
    return true;
  }
  /* Of several points close together some can become one and others not, which leaves outlines that run back along
   * themselves. Then all of them become one. */
  Ring wide = ring;
  for (const double steps : {2.0, 4.0, 8.0, 16.0}) {
    wide.merge = steps * std::max(ring.merge, ring.grid);
    out = Found();
    if (wide.merge <= kMostMerge && find_convex_merged(wide, out)) {
      return true;
    }
  }
  return false;
}

Search::Search(const Ring &ring) : ring_(ring), ends_(list_end_planes(ring))
{
  list_partitions();
}

Search::~Search() = default;

/** The points and what was tested. End faces have points of their own, so that they change nothing for the ways without
 * one. */
struct Search::Work {
  Meetings meetings;
  /** The meetings, and after them the corners of edges that go straight through. */
  Points points;
  Tested tested;

  Work(const Ring &ring, const Vector<EndPlane> &meet, const Vector<EndPlane> &all)
      : meetings(ring, meet), points(meetings.points()), tested(ring, points, all)
  {
  }
};

Search::Work &Search::work(bool with_end)
{
  std::unique_ptr<Work> &w = work_[with_end];
  if (!w) {
    w = std::make_unique<Work>(ring_, with_end ? ends_ : Vector<EndPlane>(), ends_);
  }
  return *w;
}

void Search::list_partitions()
{
  const int n = ring_.size();
  Partition now;
  const auto crosses = [&](const Vector<int> &b, int i) {
    const int l = b[int(b.size()) - 1];
    for (const Vector<int> &c : now) {
      if (&c == &b) {
        continue;
      }
      bool in = false, out = false;
      for (const int x : c) {
        in = in || (x > l && x < i);
        out = out || x < l;
      }
      if (in && out) {
        return true;
      }
    }
    return false;
  };
  const auto place = [&](auto &&self, int i) -> void {
    if (i == n) {
      partitions_.append(now);
      return;
    }
    for (int q = 0; q < int(now.size()); q++) {
      const int l = now[q].last();
      if (!ring_.same_plane(l, i) || l == i - 1 || (now[q][0] == 0 && i == n - 1) || crosses(now[q], i)) {
        continue;
      }
      now[q].append(i);
      self(self, i + 1);
      now[q].pop_back();
    }
    Vector<int> alone;
    alone.append(i);
    now.append(alone);
    self(self, i + 1);
    now.pop_back();
  };
  place(place, 0);
  std::stable_sort(partitions_.data(), partitions_.data() + partitions_.size(),
                   [](const Partition &a, const Partition &b) { return a.size() > b.size(); });
}

void Search::run(const Partition &part, int end, Vector<Found> &out)
{
  const int n = ring_.size();
  Vector<Loop> loops;
  if (!list_loops(part, n, loops)) {
    return;
  }
  const int count = int(loops.size());
  Work &w = work(end != kNoEnd);
  Points &here = w.points;
  Tested &tested = w.tested;

  /* the ways to join each loop without an end face */
  Vector<Vector<Filling>> plain;
  Vector<std::unique_ptr<Filler>> fillers;
  int empty = 0;
  for (const Loop &l : loops) {
    plain.append(Vector<Filling>());
    fillers.append(nullptr);
    if (l.size() == 2) {
      /* two planes with an edge that goes straight through. It gets a corner where it is closest to the vertex, so that
       * both of its rays end somewhere. */
      const Ray &a = ring_.rays[l[0]], &b = ring_.rays[l[1]];
      if (!here.same(ring_, a.at, b.at) || dot(a.dir, b.dir) > 0 || length(cross(a.dir, b.dir)) > ring_.merge) {
        return;
      }
      const int at = here.add(ring_, ring_.straight() ? end_of_edge_across(ring_, l[0]) : a.at);
      Filling f;
      for (int t = 0; t < 2; t++) {
        Chain c;
        c.in = l[1 - t];
        c.out = l[t];
        c.pts.append(at);
        f.chains.append(tested.chain(c));
      }
      plain.last().append(f);
    }
    else {
      fillers.last() = std::make_unique<Filler>(tested, w.meetings, ring_, l);
      fillers.last()->plain(plain.last());
    }
    empty += plain.last().isEmpty();
  }
  if (empty > (end == kNoEnd ? 0 : 1)) {
    return;
  }

  /* put the loops together */
  Vector<int> by_ray; /* the chain that comes in along each ray */
  by_ray.resize(n);
  int cap = -1; /* the end face's chain */
  const auto finish = [&]() {
    Vector<int> regions;
    const auto add = [&](int r) {
      if (r < 0) {
        return false;
      }
      for (const int o : regions) {
        if (tested.meets(o, r)) {
          return false;
        }
      }
      regions.append(r);
      return true;
    };
    for (const Vector<int> &block : part) {
      Vector<int> chains;
      int member = block[0];
      do {
        chains.append(by_ray[member]);
        member = ring_.next(tested[by_ray[member]].out);
      } while (member != block[0] && chains.size() <= block.size());
      if (chains.size() != block.size() || !add(tested.region(chains))) {
        return;
      }
    }
    if (cap >= 0 && !add(tested.region(cap))) {
      return;
    }
    Found f;
    for (const int r : regions) {
      f.regions.append(tested(r));
    }
    if (!one_fan_each(f.regions, int(here.at.size()))) {
      return;
    }
    /* only the points that it uses */
    Vector<int> number;
    number.resize(here.at.size());
    std::fill(number.data(), number.data() + number.size(), -1);
    for (Region &r : f.regions) {
      for (Chain &c : r.chains) {
        for (int &p : c.pts) {
          if (number[p] < 0) {
            number[p] = int(f.points.at.size());
            f.points.at.append(here.at[p]);
          }
          p = number[p];
        }
      }
    }
    if (cap >= 0) {
      f.end = -1 - tested[cap].in;
      f.end_face = f.regions.pop_back();
    }
    out.append(std::move(f));
  };
  const auto choose = [&](auto &&self, int loop, const Vector<Vector<Filling>> &fillings) -> void {
    if (loop == count) {
      finish();
      return;
    }
    const Loop &l = loops[loop];
    for (const Filling &f : fillings[loop]) {
      for (int t = 0; t < int(l.size()); t++) {
        by_ray[l[(t + 1) % int(l.size())]] = f.chains[t];
      }
      cap = f.end >= 0 ? f.end : cap;
      self(self, loop + 1, fillings);
    }
  };
  if (end == kNoEnd) {
    choose(choose, 0, plain);
    return;
  }
  /* an end face in one of the loops */
  for (int l = 0; l < count; l++) {
    if (!fillers[l] || (empty && !plain[l].isEmpty())) {
      continue;
    }
    Vector<Vector<Filling>> with = plain;
    with[l].clear();
    for (int e = 0; e < int(ends_.size()); e++) {
      if (end == kAnyEnd || end == e) {
        fillers[l]->with_end(e, with[l]);
      }
    }
    choose(choose, 0, with);
  }
}

} // namespace ubertopo::ops::corner_detail
