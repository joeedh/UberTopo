#include "ubertopo/ops/chamfer/corner.h"

#include <algorithm>

#include "ubertopo/ops/chamfer/corner_divide.h"
#include "ubertopo/ops/chamfer/corner_log.h"
#include "ubertopo/ops/chamfer/corner_ring.h"
#include "ubertopo/ops/chamfer/corner_search.h"

namespace ubertopo::ops {

using namespace corner_detail;

namespace {

/** Lengths and volumes that differ by less than this part count as equal. */
constexpr double kSame = 1e-6;

CornerPlanePair pair_of(CornerPlane a, CornerPlane b)
{
  return a < b ? CornerPlanePair{a, b} : CornerPlanePair{b, a};
}

template <typename T, int N> void sort_unique(Vector<T, N> &v)
{
  std::sort(v.data(), v.data() + v.size());
  v.resize(size_t(std::unique(v.data(), v.data() + v.size()) - v.data()));
}

/** The smallest name in a region. */
CornerPlane region_name(const Ring &ring, const Region &r)
{
  CornerPlane name = ring.planes[r.members[0]].name;
  for (const int m : r.members) {
    name = std::min(name, ring.planes[m].name);
  }
  return name;
}

/** A side of a region between two points, once for each face beside it. */
struct Half {
  int a, b;
  int face;

  int low() const
  {
    return std::min(a, b);
  }
  int high() const
  {
    return std::max(a, b);
  }
  friend bool operator<(const Half &x, const Half &y)
  {
    return x.low() != y.low() ? x.low() < y.low() : x.high() != y.high() ? x.high() < y.high() : x.a < y.a;
  }
};

/** The halves of all chains in order, so that the two of an edge follow each other. */
template <typename Each> Vector<Half> list_halves(const Each &each)
{
  Vector<Half> out;
  each([&](int face, const Chain &c) {
    for (int i = 0; i < c.sides(); i++) {
      out.append({c.pts[i], c.after(i), face});
    }
  });
  std::sort(out.data(), out.data() + out.size());
  return out;
}

bool pairs_match(const Vector<Half> &halves)
{
  if (halves.size() % 2) {
    return false;
  }
  for (int i = 0; i < int(halves.size()); i += 2) {
    if (halves[i].a != halves[i + 1].b || halves[i].b != halves[i + 1].a) {
      return false;
    }
  }
  return true;
}

/** The volume behind the fronts, up to a constant: a third of the sum of each plane's height times its face's area. The
 * planes of faces and end faces go through the vertex, so they add nothing. */
double volume_of(const Ring &ring, const Points &points, const Vector<Region> &regions)
{
  double sum = 0;
  for (const Region &r : regions) {
    if (!ring.planes[r.members[0]].name.is_chamfer()) {
      continue;
    }
    const Chain &c = r.chains[0];
    const V3 up = ring.rays[c.in].dir, right = cross(up, r.plane.n);
    double under = 0;
    for (int i = 0; i + 1 < int(c.pts.size()); i++) {
      const V3 a = points.at[c.pts[i]], b = points.at[c.pts[i + 1]];
      under += 0.5 * (dot(up, a) + dot(up, b)) * (dot(right, b) - dot(right, a));
    }
    sum -= r.plane.d * under / 3;
  }
  return sum;
}

/** Turns what the search found into a way. False if something doesn't fit together, which would be a mistake here. */
bool make_way(const ChamferCorner &corner, const Ring &ring, const Search &search, const Found &found, CornerWay &way)
{
  const int end = int(found.regions.size()); /* the end face's number */
  const auto name_of = [&](int region) {
    return region == end ? search.ends()[found.end].name : region_name(ring, found.regions[region]);
  };
  Points points = found.points;
  const Vector<Half> sides = list_halves([&](const auto &fn) {
    for (int r = 0; r < end; r++) {
      for (const Chain &c : found.regions[r].chains) {
        fn(r, c);
      }
    }
    if (found.end >= 0) {
      fn(end, found.end_face.chains[0]);
    }
  });
  if (!pairs_match(sides)) {
    return false;
  }
  double length = 0;
  for (int i = 0; i < int(sides.size()); i += 2) {
    length += corner_detail::length(points.at[sides[i].a] - points.at[sides[i].b]);
    way.name.append(pair_of(name_of(sides[i].face), name_of(sides[i + 1].face)));
  }
  for (const Region &r : found.regions) {
    const CornerPlane first = region_name(ring, r);
    for (const int m : r.members) {
      if (!(ring.planes[m].name == first)) {
        way.name.append(pair_of(first, ring.planes[m].name));
        way.joined++;
      }
    }
  }
  sort_unique(way.name);
  for (const V3 &p : points.at) {
    way.reach = std::max(way.reach, corner_detail::length(p) * ring.unit);
  }

  Vector<Region> regions = found.regions;
  if (!cut_joined(ring, points, regions, length)) {
    return false;
  }
  if (corner.material != CornerMaterial::None) {
    const double u = ring.unit, v = volume_of(ring, points, regions) * u * u * u;
    way.volume = corner.material == CornerMaterial::Behind ? v : -v;
  }
  way.length = length * ring.unit;
  Vector<Piece> pieces, ends;
  if (found.end >= 0) {
    const EndPlane &e = search.ends()[found.end];
    ends.append({e.name, -1, found.end_face.chains[0]});
    way.end_plane = e.name;
    way.end_normal[0] = e.plane.n.x;
    way.end_normal[1] = e.plane.n.y;
    way.end_normal[2] = e.plane.n.z;
  }
  if (!divide_groups(ring, points, regions, ends, pieces)) {
    return false;
  }

  /* the points, in the order in which the ring comes to them */
  const int k = int(corner.faces.size());
  way.faces.resize(k);
  way.chamfers.resize(k);
  Vector<int> number;
  number.resize(points.at.size());
  std::fill(number.data(), number.data() + number.size(), -1);
  Vector<CornerPlane> names;
  for (const Piece &p : pieces) {
    CornerPlane name = p.name;
    if (name.kind == CornerPlaneKind::Face) {
      name.id = corner.faces[p.source].id; /* not that of its group */
    }
    names.append(name);
    Vector<uint32_t> &list = name.is_end()       ? way.end
                             : name.is_chamfer() ? way.chamfers[p.source]
                                                 : way.faces[p.source];
    if (!list.isEmpty()) {
      return false;
    }
    for (const int q : p.chain.pts) {
      if (number[q] < 0) {
        number[q] = int(way.points.size());
        CornerWay::Point at;
        const V3 x = points.at[q];
        at.at[0] = x.x * ring.unit;
        at.at[1] = x.y * ring.unit;
        at.at[2] = x.z * ring.unit;
        way.points.append(at);
      }
      list.append(uint32_t(number[q]));
      way.points[number[q]].planes.append(name);
    }
  }
  for (CornerWay::Point &p : way.points) {
    sort_unique(p.planes);
  }
  const Vector<Half> edges = list_halves([&](const auto &fn) {
    for (int p = 0; p < int(pieces.size()); p++) {
      Chain c = pieces[p].chain;
      for (int &q : c.pts) {
        q = number[q];
      }
      fn(p, c);
    }
  });
  if (!pairs_match(edges)) {
    return false;
  }
  for (int i = 0; i < int(edges.size()); i += 2) {
    const Half &h = edges[i];
    way.new_edges.append({uint32_t(h.a), uint32_t(h.b), names[h.face], names[edges[i + 1].face]});
  }
  for (const Vector<uint32_t> &f : way.faces) {
    if (f.isEmpty()) {
      return false;
    }
  }
  return true;
}

bool same_name(const CornerWayName &a, const CornerWayName &b)
{
  return std::equal(a.begin(), a.end(), b.begin(), b.end());
}

/** A way, and whether it is the chosen one, at least in the sense of matches(). */
struct Made {
  CornerWay way;
  bool match = false;
};

/** Puts the ways in order, the best first. */
void rank(Vector<Made> &ways, double unit)
{
  Vector<const CornerWay *> order;
  for (const Made &m : ways) {
    order.append(&m.way);
  }
  const auto sort_part = [&](int begin, int end, const auto &less) {
    std::stable_sort(order.data() + begin, order.data() + end,
                     [&](const CornerWay *a, const CornerWay *b) { return less(*a, *b); });
  };
  const auto by_name = [](const CornerWay &a, const CornerWay &b) {
    return std::lexicographical_compare(a.name.begin(), a.name.end(), b.name.begin(), b.name.end());
  };
  /* first by name, so that the order in which they were found means nothing */
  const int n = int(ways.size());
  sort_part(0, n, by_name);
  sort_part(0, n, [](const CornerWay &a, const CornerWay &b) { return a.length < b.length; });
  const double same_volume = kSame * unit * unit * unit;
  for (int from = 0, to; from < n; from = to) {
    const double shortest = order[from]->length;
    for (to = from + 1; to < n && order[to]->length <= shortest * (1 + kSame);) {
      to++;
    }
    sort_part(from, to, [](const CornerWay &a, const CornerWay &b) { return a.volume > b.volume; });
    for (int i = from, j; i < to; i = j) {
      const double most = order[i]->volume;
      for (j = i + 1; j < to && order[j]->volume >= most - same_volume;) {
        j++;
      }
      sort_part(i, j, by_name);
    }
  }
  Vector<Made> sorted;
  for (const CornerWay *w : order) {
    for (Made &m : ways) {
      if (&m.way == w) {
        sorted.append(std::move(m));
        break;
      }
    }
  }
  ways = std::move(sorted);
}

/** The planes that a chosen way joins, and its end face. */
struct Chosen {
  Partition joins;
  int end = Search::kNoEnd;
};

/** Reads a name. False if it names other planes than this corner has. */
bool read_name(const Ring &ring, const Search &search, const CornerWayName &name, Chosen &out)
{
  const int n = ring.size();
  Vector<int> root;
  for (int p = 0; p < n; p++) {
    root.append(p);
  }
  for (const CornerPlanePair &pair : name) {
    int at[2] = {-1, -1};
    for (const int side : {0, 1}) {
      const CornerPlane &plane = side ? pair.b : pair.a;
      for (int p = 0; p < n; p++) {
        at[side] = ring.planes[p].name == plane ? p : at[side];
      }
      for (int e = 0; e < int(search.ends().size()); e++) {
        if (search.ends()[e].name == plane) {
          if (out.end >= 0 && out.end != e) {
            return false;
          }
          out.end = e;
          at[side] = n;
        }
      }
    }
    const auto [a, b] = at;
    if (a < 0 || b < 0) {
      return false;
    }
    if (a < n && b < n && ring.same_plane(a, b)) {
      const int from = std::max(root[a], root[b]), to = std::min(root[a], root[b]);
      for (int &r : root) {
        r = r == from ? to : r;
      }
    }
  }
  for (int p = 0; p < n; p++) {
    if (root[p] == p) {
      Vector<int> block;
      for (int q = p; q < n; q++) {
        if (root[q] == p) {
          block.append(q);
        }
      }
      out.joins.append(block);
    }
  }
  return true;
}

bool same_partition(const Partition &a, const Partition &b)
{
  if (a.size() != b.size()) {
    return false;
  }
  for (const Vector<int> &x : a) {
    bool found = false;
    for (const Vector<int> &y : b) {
      found = found || std::equal(x.begin(), x.end(), y.begin(), y.end());
    }
    if (!found) {
      return false;
    }
  }
  return true;
}

/** True if a way has the joins and the end face of a name, and all pairs of the name meet, at least in a point into which
 * their edge has shrunk. */
bool matches(const Ring &ring, const Found &found, const Chosen &chosen, const CornerWayName &name)
{
  Partition blocks;
  for (const Region &r : found.regions) {
    Vector<int> b = r.members;
    b.sort();
    blocks.append(b);
  }
  if (found.end != chosen.end || !same_partition(blocks, chosen.joins)) {
    return false;
  }
  const auto region_of = [&](CornerPlane p) -> const Region & {
    for (const Region &r : found.regions) {
      for (const int m : r.members) {
        if (ring.planes[m].name == p) {
          return r;
        }
      }
    }
    return found.end_face;
  };
  for (const CornerPlanePair &pair : name) {
    const Region &a = region_of(pair.a), &b = region_of(pair.b);
    bool meet = &a == &b;
    for (const Chain &c : a.chains) {
      for (const Chain &d : b.chains) {
        for (const int p : c.pts) {
          meet = meet || std::find(d.pts.begin(), d.pts.end(), p) != d.pts.end();
        }
      }
    }
    if (!meet) {
      return false;
    }
  }
  return true;
}

} // namespace

static CornerSolution solve_ring(const ChamferCorner &corner, const Ring &ring, const CornerWayName *chosen)
{
  CornerSolution out;
  const auto refuse = [&](CornerCode code, std::string message) {
    out.code = code;
    out.id = corner.vertex;
    out.message = std::move(message);
    return out;
  };

  const bool few = ring.size() <= int(kMostCornerPlanes);
  Found convex;
  const bool one_way = ring.bend != 0 && find_convex(ring, convex);
  if (!one_way) {
    if (!faces_apart(ring)) {
      return refuse(CornerCode::FacesCross, "the faces at the vertex cross or touch each other");
    }
    if (!few) {
      return refuse(CornerCode::TooManyPlanes,
                    "the vertex has convex and concave edges, and " + std::to_string(ring.size()) +
                        " faces and chamfers meet there; the most is " + std::to_string(kMostCornerPlanes));
    }
  }
  Search search(ring);
  Chosen wanted;
  const bool known = chosen && read_name(ring, search, *chosen, wanted);
  /* adds the ways that reach less than @p most */
  const auto make = [&](const Vector<Found> &found, double most, Vector<Made> &ways) {
    for (const Found &f : found) {
      Made m;
      if (make_way(corner, ring, search, f, m.way) && m.way.reach < most) {
        m.match = known && matches(ring, f, wanted, *chosen);
        ways.append(std::move(m));
      }
    }
  };
  /* the ways that join as few planes as possible */
  const auto look = [&](int end, double most) {
    Vector<Made> ways;
    const Vector<Partition> &parts = search.partitions();
    for (int p = 0; p < int(parts.size()) && (ways.isEmpty() || parts[p].size() == parts[p - 1].size()); p++) {
      Vector<Found> found;
      search.run(parts[p], end, found);
      make(found, most, ways);
    }
    rank(ways, ring.unit);
    return ways;
  };

  const double any_reach = kMostReach * ring.unit;
  Vector<Made> ways;
  if (one_way) {
    Vector<Found> only;
    only.append(std::move(convex));
    make(only, any_reach, ways);
  }
  else {
    ways = look(Search::kNoEnd, any_reach);
  }
  if (few && (ways.isEmpty() || ways[0].way.reach > kFarReach * ring.unit)) {
    Vector<Made> ends = look(Search::kAnyEnd, ways.isEmpty() ? any_reach : ways[0].way.reach * (1 - kSame));
    for (Made &m : ways) {
      ends.append(std::move(m));
    }
    ways = std::move(ends);
  }
  if (ways.isEmpty()) {
    return refuse(CornerCode::NoWay, "the faces and chamfers at the vertex can't be joined without crossing");
  }

  if (chosen) {
    /* the way with this name, or else the first that matches */
    const auto find = [&](const Vector<Made> &list) {
      int first = -1;
      for (int i = 0; i < int(list.size()); i++) {
        if (same_name(list[i].way.name, *chosen)) {
          return i;
        }
        first = first < 0 && list[i].match ? i : first;
      }
      return first;
    };
    int at = find(ways);
    if (at < 0 && known && few) {
      /* it can have joins or an end face that the listed ones don't need */
      Vector<Made> more;
      for (const Partition &p : search.partitions()) {
        if (same_partition(p, wanted.joins)) {
          Vector<Found> found;
          search.run(p, wanted.end, found);
          make(found, any_reach, more);
        }
      }
      rank(more, ring.unit);
      const int extra = find(more);
      if (extra >= 0) {
        at = int(ways.size());
        ways.append(std::move(more[extra]));
      }
    }
    out.fell_back = at < 0;
    out.chosen = uint32_t(std::max(at, 0));
  }
  for (Made &m : ways) {
    out.ways.append(std::move(m.way));
  }
  return out;
}

CornerSolution solve_corner(const ChamferCorner &corner, const CornerWayName *chosen)
{
  Ring ring;
  const Refusal bad = make_ring(corner, ring);
  if (bad.code != CornerCode::Ok) {
    CornerSolution out;
    out.code = bad.code;
    out.id = bad.id;
    out.message = bad.message;
    return out;
  }
  CornerSolution out = solve_ring(corner, ring, chosen);
  if (out.code == CornerCode::NoWay) {
    /* a way with a narrow strip is better than none: rounding rarely turns the strip inside out */
    ring.rounding = 0;
    out = solve_ring(corner, ring, chosen);
  }
  if (out.code == CornerCode::NoWay || out.code == CornerCode::TooManyPlanes) {
    log_corner(corner, out.code);
  }
  return out;
}

} // namespace ubertopo::ops
