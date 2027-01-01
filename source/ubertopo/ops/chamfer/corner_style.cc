#include "ubertopo/ops/chamfer/corner_style.h"

#include <array>
#include <limits>

#include "ubertopo/ops/chamfer/corner_search.h"
#include "ubertopo/ops/chamfer/corner_way.h"

namespace ubertopo::ops {

using namespace corner_detail;

namespace {

/** Two rays have no meeting if the sine of their angle is less than this. */
constexpr double kParallelRays = 1e-9;
/** Meetings behind the vertex that are farther away than this count less, and from twice as far on they are at the
 * vertex. A hard limit would make the surface jump at edges that are nearly straight. */
constexpr double kFadeFrom = 5;
/** Lengths of diagonals are compared as multiples of this. Whole numbers can be added in any order, so ties stay ties. */
constexpr double kLengthStep = 1e-6;
/** A triangle has no area if it is flatter than this, for a longest side of 1. */
constexpr double kNoArea = 1e-9;
constexpr double kNone = -std::numeric_limits<double>::infinity();

/** Where the two rays of a face cross, as positions on the ray after it and on the one before it. A position is measured
 * along the ray from the point that is closest to the vertex. */
struct Meet {
  bool known = false;
  double after = 0, before = 0;
};

Meet meet_rays(const Plane &plane, const Ray &after, const Ray &before)
{
  const V2 u = plane.flat(after.dir), v = plane.flat(before.dir), w = plane.flat(before.at - after.at);
  const double d = cross(u, v);
  if (std::fabs(d) < kParallelRays) {
    return {};
  }
  Meet m{true, cross(w, v) / d, cross(w, u) / d};
  if (m.after > 0 && m.before > 0) {
    return m;
  }
  const double far = std::max(std::fabs(m.after), std::fabs(m.before));
  const double weight = std::clamp(2 - far / kFadeFrom, 0.0, 1.0);
  m.after *= weight;
  m.before *= weight;
  return m;
}

/** The position at which each ray of the ring ends. The rules have the numbers of the plan. */
Vector<double> end_positions(const Ring &ring, const Vector<Ray> &rays, CornerPatchStyle style)
{
  const int n = ring.size();
  const auto chamfer = [&](int p) { return ring.planes[p].name.is_chamfer(); };
  const auto kept = [&](int r) { return !chamfer(r) && !chamfer(ring.next(r)); };
  Vector<Meet> meets; /* for each face; a chamfer has none */
  Vector<double> ends;
  for (int p = 0; p < n; p++) {
    meets.append(chamfer(p) ? Meet() : meet_rays(ring.planes[p].plane, rays[p], rays[ring.prev(p)]));
    ends.append(0);
  }

  /* rule 2 of flat, which square shares */
  for (int r = 0; r < n; r++) {
    if (!kept(r)) {
      continue;
    }
    const int after = ring.next(r);
    double most = kNone;
    if (!kept(ring.prev(r)) && meets[r].known) {
      most = std::max(most, meets[r].after);
    }
    if (!kept(after) && meets[after].known) {
      most = std::max(most, meets[after].before);
    }
    ends[r] = most == kNone ? 0 : most;
  }
  /* An edge that ends behind the vertex has a selected edge beside it, so at most one of its faces has two kept edges, and
   * the order of the faces doesn't matter. */
  for (int p = 0; p < n; p++) {
    const int q = ring.prev(p);
    if (kept(p) && kept(q) && ends[p] < 0 && ends[q] < 0) {
      ends[p] = ends[q] = 0;
    }
  }

  for (int c = 0; c < n; c++) {
    if (!chamfer(c)) {
      continue;
    }
    /* its two contact lines, each with the face beside it and that face's other ray */
    const int before = ring.prev(c), after = ring.next(c);
    const Meet &a = meets[before], &b = meets[after];
    const double at_a = a.after, at_b = b.before; /* 0 without a meeting */
    if (style == CornerPatchStyle::Square) {
      ends[before] = ends[c] = std::max(at_a, at_b);
      continue;
    }
    /* rules 1, 3 and 4: @p beyond is how much farther out than the meeting the edge ends */
    const auto go_on = [](double at, double other, double beyond) {
      return beyond > 0 && other > at ? std::min(at + beyond, other) : at;
    };
    const int edge_a = ring.prev(before), edge_b = after;
    ends[before] = go_on(at_a, at_b, a.known && kept(edge_a) ? ends[edge_a] - a.before : 0);
    ends[c] = go_on(at_b, at_a, b.known && kept(edge_b) ? ends[edge_b] - b.after : 0);
  }
  return ends;
}

V3 end_of(const Ray &ray, double position)
{
  return ray.at + position * ray.dir;
}

/** The rays of the same corner with all distances equal to 1. */
Vector<Ray> level_rays(const Ring &ring)
{
  Vector<Ray> out;
  for (int r = 0; r < ring.size(); r++) {
    Ray ray = ring.rays[r];
    const double distance = length(ray.at);
    if (distance > 0) {
      ray.at = (1 / distance) * ray.at;
    }
    out.append(ray);
  }
  return out;
}

/** The polygon of a patch, and its division into triangles. */
class Patch {
public:
  /** @param faces the outlines of all faces and chamfers. */
  Patch(const Ring &ring, const Points &points, const Vector<int> &ends, const Vector<Outline> &faces);

  /** With fewer than three corners there is no patch. */
  int size() const
  {
    return int(corners_.size());
  }
  CornerMisfit fill(CornerPatchStyle style, bool triangles, Vector<Region> &out);

private:
  const Ring &ring_;
  const Points &points_;
  const Vector<int> &ends_;
  const Vector<Outline> &faces_;
  /** Points, counter-clockwise. */
  Vector<int> corners_;

  /** A diagonal, as the ranks of its two ends, the smaller one first. */
  using Diagonal = std::array<int, 2>;
  /** The best triangles between corner a and a later corner b for one choice of the triangle at the side a-b. The side itself
   * doesn't count. */
  struct Part {
    int64_t length = 0;
    /** Sorted. They decide if lengths are equal. */
    Vector<Diagonal> diagonals;
    /** The triangle at a-b and its third corner. */
    Region triangle;
    int middle = -1;
    /** Which of the parts from a to `middle` and from there to b it goes with. */
    std::array<int, 2> beyond = {0, 0};

    friend bool operator<(const Part &a, const Part &b)
    {
      return a.length != b.length ? a.length < b.length :
                                    std::lexicographical_compare(a.diagonals.begin(), a.diagonals.end(),
                                                                 b.diagonals.begin(), b.diagonals.end());
    }
  };

  /** A face with these corners, in the plane that fits them best. @p off is how far they are from it. */
  Region face(const Vector<int> &at, double &off) const;
  /** False if a face isn't simple, or touches a face, a chamfer or a corner that isn't its own. */
  bool usable(const Region &r) const;
  bool covers_corner(const Region &r, const Outline &o) const;
  bool folded(const Outline &o, const Outline &f) const;
  Vector<int> ranks() const;
  bool divide(CornerPatchStyle style, Vector<Region> &out) const;
};

Patch::Patch(const Ring &ring, const Points &points, const Vector<int> &ends, const Vector<Outline> &faces)
    : ring_(ring), points_(points), ends_(ends), faces_(faces)
{
  for (const int p : ends) {
    if (corners_.isEmpty() || corners_.last() != p) {
      corners_.append(p);
    }
  }
  while (corners_.size() > 1 && corners_[0] == corners_.last()) {
    corners_.resize(corners_.size() - 1);
  }
}

Region Patch::face(const Vector<int> &at, double &off) const
{
  const int m = int(at.size());
  const V3 origin = points_.at[at[0]];
  V3 area;
  double longest = 0;
  for (int i = 0; i < m; i++) {
    const V3 a = points_.at[at[i]], b = points_.at[at[(i + 1) % m]];
    area = area + cross(a - origin, b - origin);
    longest = std::max(longest, length(b - a));
  }
  Region r;
  Chain c;
  c.in = c.out = -1;
  for (const int p : at) {
    c.pts.append(p);
  }
  r.chains.append(c);
  const double size = length(area);
  if (size <= kNoArea * longest * longest) {
    off = std::numeric_limits<double>::infinity();
    return r;
  }
  const V3 n = (1 / size) * area;
  double low = std::numeric_limits<double>::infinity(), high = -low;
  for (const int p : at) {
    const double h = dot(n, points_.at[p]);
    low = std::min(low, h);
    high = std::max(high, h);
  }
  r.plane = make_plane(n, 0.5 * (low + high));
  off = 0.5 * (high - low);
  return r;
}

/** True if two faces with a common side lie on each other, or are no farther apart there than rounding moves them. To
 * Outline::meets() they only share the side. */
bool Patch::folded(const Outline &o, const Outline &f) const
{
  const double close = std::max(ring_.merge, ring_.grid);
  /* across the side into the face, as long as the face is wide there, but at most 1 */
  const auto across = [&](const Outline &face, const Side &s) {
    const V3 along = points_.at[s.b] - points_.at[s.a];
    const V3 in = (1 / length(along)) * cross(face.plane().n, along);
    double wide = 0;
    for (const Side &t : face.sides()) {
      wide = std::max(wide, t.ray >= 0 ? 1 : dot(in, points_.at[t.a] - points_.at[s.a]));
    }
    return std::min(wide, 1.0) * in;
  };
  for (const Side &s : o.sides()) {
    for (const Side &t : f.sides()) {
      if (s.ray < 0 && s.same_edge(t)) {
        const V3 a = across(o, s), b = across(f, t);
        if (dot(a, b) > 0 && length(cross(a, b)) <= close * std::max(length(a), length(b))) {
          return true;
        }
      }
    }
  }
  return false;
}

/** True if @p o, made from @p r, lies on a corner of the patch that isn't one of its own, or one of its sides runs over a
 * corner. That happens because several rays can lie in one line or plane. The faces around that corner would then lie on @p o.
 * Rounding hides that from Outline::meets(), so the corner has to be farther away than rounding moves it. */
bool Patch::covers_corner(const Region &r, const Outline &o) const
{
  const double close = std::max(ring_.merge, ring_.grid);
  const auto &own = r.chains[0].pts;
  for (const int p : corners_) {
    if (std::fabs(o.plane().height(points_.at[p])) > close) {
      continue;
    }
    const V2 at = o.plane().flat(points_.at[p]);
    const bool mine = std::find(own.begin(), own.end(), p) != own.end();
    if (!mine && o.where(at) != 0) {
      return true;
    }
    for (const Side &s : o.sides()) {
      /* a triangle's own corner is near the side across from it only if it is narrow, which simple() decides about */
      if (!s.has(p) && !(mine && own.size() == 3) && distance(at, s) <= close) {
        return true;
      }
    }
  }
  return false;
}

bool Patch::usable(const Region &r) const
{
  const Outline o(ring_, points_, r);
  if (!o.simple() || covers_corner(r, o)) {
    return false;
  }
  for (const Outline &f : faces_) {
    if (!f.plane().rim && (o.meets(f) || folded(o, f))) {
      return false;
    }
  }
  return true;
}

/** For each point the place of its first ray when the rays are sorted by the names of their planes. */
Vector<int> Patch::ranks() const
{
  const int n = ring_.size();
  struct Named {
    CornerPlanePair name;
    int ray;
  };
  Vector<Named> rays;
  for (int r = 0; r < n; r++) {
    rays.append({pair_of(ring_.planes[r].name, ring_.planes[ring_.next(r)].name), r});
  }
  std::sort(rays.data(), rays.data() + n, [](const Named &a, const Named &b) { return a.name < b.name; });
  Vector<int> out;
  out.resize(points_.at.size());
  for (int i = n - 1; i >= 0; i--) {
    out[ends_[rays[i].ray]] = i;
  }
  return out;
}

/** The usual dynamic programming: the best triangles for a stretch of the polygon are one triangle and the best ones for
 * the two stretches beside it. */
bool Patch::divide(CornerPatchStyle style, Vector<Region> &out) const
{
  const int m = size();
  /* The diagonals are measured where all distances are equal, so that they don't change with the distances. */
  const Vector<Ray> level = level_rays(ring_);
  const Vector<double> positions = end_positions(ring_, level, style);
  Vector<V3> places;
  Vector<int> many;
  places.resize(points_.at.size());
  many.resize(points_.at.size());
  for (int p = 0; p < int(places.size()); p++) {
    places[p] = V3();
    many[p] = 0;
  }
  for (int r = 0; r < ring_.size(); r++) {
    places[ends_[r]] = places[ends_[r]] + end_of(level[r], positions[r]);
    many[ends_[r]]++;
  }
  const auto place = [&](int corner) { return (1.0 / many[corners_[corner]]) * places[corners_[corner]]; };
  const Vector<int> rank = ranks();

  /* All choices for the triangle at a side are kept, the best first: the best one may lie on the triangle on the other side. */
  Vector<Vector<Part>> parts;
  parts.resize(size_t(m) * size_t(m));
  const auto part = [&](int a, int b) -> Vector<Part> & { return parts[a * m + b]; };
  for (int a = 0; a + 1 < m; a++) {
    part(a, a + 1).append(Part());
  }
  for (int width = 2; width < m; width++) {
    for (int a = 0; a + width < m; a++) {
      const int b = a + width;
      for (int c = a + 1; c < b; c++) {
        if (part(a, c).isEmpty() || part(c, b).isEmpty()) {
          continue;
        }
        Vector<int> at;
        for (const int i : {a, c, b}) {
          at.append(corners_[i]);
        }
        double off;
        Part p;
        p.middle = c;
        p.triangle = face(at, off);
        bool good = off < std::numeric_limits<double>::infinity() && usable(p.triangle);
        for (int s = 0; s < 2 && good; s++) {
          const int from = s ? c : a, to = s ? b : c;
          const Vector<Part> &tries = part(from, to);
          int &q = p.beyond[s];
          if (to - from > 1) {
            const Outline o(ring_, points_, p.triangle);
            while (q < int(tries.size()) && folded(o, Outline(ring_, points_, tries[q].triangle))) {
              q++;
            }
            good = q < int(tries.size());
            const int x = rank[corners_[from]], y = rank[corners_[to]];
            p.length += std::llround(length(place(from) - place(to)) / kLengthStep);
            p.diagonals.append({std::min(x, y), std::max(x, y)});
          }
          if (good) {
            p.length += tries[q].length;
            for (const Diagonal &d : tries[q].diagonals) {
              p.diagonals.append(d);
            }
          }
        }
        if (good) {
          std::sort(p.diagonals.data(), p.diagonals.data() + p.diagonals.size());
          part(a, b).append(std::move(p));
        }
      }
      std::sort(part(a, b).data(), part(a, b).data() + part(a, b).size());
    }
  }
  if (part(0, m - 1).isEmpty()) {
    return false;
  }
  Vector<std::array<int, 3>> todo;
  todo.append({0, m - 1, 0});
  while (!todo.isEmpty()) {
    const auto [a, b, q] = todo.last();
    todo.resize(todo.size() - 1);
    if (b - a < 2) {
      continue;
    }
    const Part &p = part(a, b)[q];
    out.append(p.triangle);
    todo.append({p.middle, b, p.beyond[1]});
    todo.append({a, p.middle, p.beyond[0]});
  }
  return true;
}

CornerMisfit Patch::fill(CornerPatchStyle style, bool triangles, Vector<Region> &out)
{
  for (int i = 0; i < size(); i++) {
    for (int j = 0; j < i; j++) {
      if (corners_[i] == corners_[j]) {
        return CornerMisfit::PatchCrosses;
      }
    }
  }
  double off;
  const Region whole = face(corners_, off);
  /* on a lattice, points that will be joined can still be far from one plane */
  if (off <= (ring_.grid > 0 ? 1e-9 : ring_.merge) && (!triangles || size() == 3)) {
    if (!usable(whole)) {
      return CornerMisfit::PatchCrosses;
    }
    out.append(whole);
    return CornerMisfit::None;
  }
  if (!divide(style, out)) {
    return CornerMisfit::PatchCrosses;
  }
  Vector<Outline> made;
  for (const Region &r : out) {
    made.append(Outline(ring_, points_, r));
    for (int i = 0; i + 1 < int(made.size()); i++) {
      if (made.last().meets(made[i])) {
        return CornerMisfit::PatchCrosses;
      }
    }
  }
  return CornerMisfit::None;
}

/** Fills CornerWay::Point::rays. @p numbers are the way's numbers of the points in @p ends. */
void name_rays(const ChamferCorner &corner, const Ring &ring, const Vector<int> &ends, const Vector<int> &numbers,
               CornerWay &way)
{
  const int k = int(corner.faces.size());
  const auto face = [&](int i) { return plane_of_face(corner, i); };
  const auto before = [&](int edge) { return face((edge + k - 1) % k); };
  for (int r = 0; r < ring.size(); r++) {
    const RingPlane &a = ring.planes[r], &b = ring.planes[ring.next(r)];
    const CornerPlanePair name =
        a.name.is_chamfer() ? pair_of(a.name, face(a.source)) :
        b.name.is_chamfer() ? pair_of(before(b.source), b.name) :
                              pair_of(before(ring.groups[b.source].faces[0]), face(ring.groups[b.source].faces[0]));
    way.points[numbers[ends[r]]].rays.append(name);
  }
  for (const Group &g : ring.groups) {
    for (int j = 1; j < int(g.faces.size()); j++) {
      const int i = g.faces[j]; /* also the number of the edge before the face */
      way.points[way.faces[i].last()].rays.append(pair_of(before(i), face(i)));
    }
  }
  for (CornerWay::Point &p : way.points) {
    sort_unique(p.rays);
  }
}

/** Divides triangles that have more points on their sides, so that none has. @p more has the patch as it was without those
 * points. A new piece is a new face of the patch in the plane of the old one. */
void divide_triangles(const Vector<Piece> &more, Vector<Piece> &pieces, CornerWay &way)
{
  const int count = int(pieces.size());
  for (int p = 0; p < count; p++) {
    if (!pieces[p].name.is_patch()) {
      continue;
    }
    const uint32_t number = pieces[p].name.number;
    Vector<int> corners;
    for (const int q : more[number].chain.pts) {
      corners.append(q);
    }
    /* each has three corners and the points on its sides */
    struct Part {
      Vector<int> pts, corners;
    };
    Vector<Part> todo;
    todo.append({{}, corners});
    for (const int q : pieces[p].chain.pts) {
      todo[0].pts.append(q);
    }
    bool first = true;
    while (!todo.isEmpty()) {
      const Part part = todo.last();
      todo.resize(todo.size() - 1);
      const int m = int(part.pts.size());
      const auto corner = [&](int i) {
        return std::find(part.corners.begin(), part.corners.end(), part.pts[i % m]) != part.corners.end();
      };
      int from = 0;
      while (from < m && corner(from)) {
        from++;
      }
      if (from == m) {
        Piece made = pieces[p];
        made.chain.pts.resize(0);
        for (const int q : part.pts) {
          made.chain.pts.append(q);
        }
        if (first) {
          pieces[p] = made;
          first = false;
          continue;
        }
        made.name.number = uint32_t(way.patch.size());
        const CornerWay::PatchFace same_plane = way.patch[number];
        way.patch.append(same_plane);
        pieces.append(made);
        continue;
      }
      /* from a point on a side to the corner across from it, which is the second corner after the point */
      int to = from;
      for (int passed = 0; passed < 2;) {
        passed += corner(++to);
      }
      for (const auto &[a, b] : {std::pair(to, from + m), std::pair(from, to)}) {
        Part half;
        for (int i = a; i <= b; i++) {
          half.pts.append(part.pts[i % m]);
          if (i == a || i == b || corner(i)) {
            half.corners.append(part.pts[i % m]);
          }
        }
        todo.append(half);
      }
    }
  }
}

/** Finds the ends of the rays, checks what they give, and fills the patch. */
CornerMisfit solve_ends(const ChamferCorner &corner, const Ring &ring, CornerPatchStyle style, bool triangles,
                        CornerWay &way)
{
  const int n = ring.size();
  Points points;
  Vector<int> ends;
  const Vector<double> positions = end_positions(ring, ring.rays, style);
  for (int r = 0; r < n; r++) {
    ends.append(points.add(ring, end_of(ring.rays[r], positions[r])));
    const V3 at = points.at[ends[r]];
    if (ring.too_far(at, r) || ring.too_far(at, ring.next(r))) {
      return CornerMisfit::FaceNotSimple; /* only after joining, so nobody sees this reason */
    }
  }

  Vector<Region> regions;
  Vector<Outline> outlines;
  for (int p = 0; p < n; p++) {
    Region r;
    r.plane = ring.planes[p].plane;
    r.members.append(p);
    Chain c;
    c.in = p;
    c.out = ring.prev(p);
    c.pts.append(ends[c.in]);
    if (ends[c.out] != ends[c.in]) {
      c.pts.append(ends[c.out]);
    }
    r.chains.append(c);
    regions.append(r);
    outlines.append(Outline(ring, points, r));
    if (!outlines.last().simple()) {
      return CornerMisfit::FaceNotSimple;
    }
  }
  for (int p = 0; p < n; p++) {
    for (int q = 0; q < p; q++) {
      if (outlines[p].meets(outlines[q])) {
        return CornerMisfit::FacesCross;
      }
    }
  }
  Patch patch(ring, points, ends, outlines);
  Vector<Region> filled;
  if (patch.size() > 2) {
    const CornerMisfit misfit = patch.fill(style, triangles, filled);
    if (misfit != CornerMisfit::None) {
      return misfit;
    }
  }
  Vector<Region> all = regions;
  for (const Region &r : filled) {
    all.append(r);
  }
  if (!one_fan_each(all, int(points.at.size()))) {
    return CornerMisfit::NoFan;
  }

  for (const V3 &p : points.at) {
    way.reach = std::max(way.reach, length(p) * ring.unit);
  }
  Vector<Piece> pieces, more;
  for (const Region &r : filled) {
    CornerWay::PatchFace f;
    f.normal[0] = r.plane.n.x;
    f.normal[1] = r.plane.n.y;
    f.normal[2] = r.plane.n.z;
    more.append({{ident::kNoId, CornerPlaneKind::Patch, uint32_t(way.patch.size())}, -1, r.chains[0]});
    way.patch.append(f);
  }
  /* false only if neighbouring faces in one plane can't be divided, which would be a mistake here */
  Vector<int> numbers;
  if (!divide_groups(ring, points, regions, more, pieces)) {
    return CornerMisfit::FaceNotSimple;
  }
  if (triangles) {
    divide_triangles(more, pieces, way);
  }
  if (!write_pieces(corner, ring, points, pieces, way, &numbers)) {
    return CornerMisfit::FaceNotSimple;
  }
  name_rays(corner, ring, ends, numbers, way);
  return CornerMisfit::None;
}

} // namespace

const char *corner_misfit_name(CornerMisfit misfit)
{
  switch (misfit) {
  case CornerMisfit::None:
    return "none";
  case CornerMisfit::FacesCross:
    return "faces-cross";
  case CornerMisfit::FaceNotSimple:
    return "face-not-simple";
  case CornerMisfit::PatchCrosses:
    return "patch-crosses";
  case CornerMisfit::NoFan:
    return "no-fan";
  }
  return "unknown";
}

CornerStyleSolution solve_corner_style(const ChamferCorner &corner, CornerPatchStyle style, bool triangles)
{
  CornerStyleSolution out;
  const auto refuse = [&](CornerCode code, ident::PersistentId id, std::string message) {
    out.code = code;
    out.id = id;
    out.message = std::move(message);
    return out;
  };
  Ring ring;
  const Refusal bad = make_ring(corner, ring);
  if (bad.code != CornerCode::Ok) {
    return refuse(bad.code, bad.id, bad.message);
  }
  int selected = 0;
  for (const ChamferCorner::Edge &e : corner.edges) {
    selected += e.selected;
  }
  if (selected < 2) {
    return refuse(CornerCode::BadInput, corner.vertex, "a patch needs at least two selected edges");
  }
  if (!faces_apart(ring)) {
    return refuse(CornerCode::FacesCross, corner.vertex, "the faces at the vertex cross or touch each other");
  }
  const auto solve = [&](const Ring &with) {
    out.way = CornerWay();
    const CornerMisfit misfit = solve_ends(corner, with, style, triangles, out.way);
    if (misfit != CornerMisfit::None) {
      out.way = CornerWay();
    }
    return misfit;
  };
  out.misfit = solve(ring);
  if (out.misfit == CornerMisfit::None) {
    return out;
  }
  /* A narrow strip is better than another style. If points close to each other are the reason, all of them become one, as in
   * find_convex(). */
  ring.rounding = 0;
  Ring wide = ring;
  bool fits = solve(ring) == CornerMisfit::None;
  for (const double steps : {2.0, 4.0, 8.0, 16.0}) {
    wide.merge = steps * std::max(ring.merge, ring.grid);
    fits = fits || (ring.grid > 0 && wide.merge <= kMostMerge && solve(wide) == CornerMisfit::None);
  }
  out.misfit = fits ? CornerMisfit::None : out.misfit;
  return out;
}

} // namespace ubertopo::ops
