#pragma once

/* Everything that small_site gives, as the triangles that a host draws, and distances between them. Without a tree: the
 * site has a few hundred parts, and boxes sort out most pairs. */

#include "site_bench.h"

#include <functional>

namespace ubertopo::test {

using Vec = std::array<double, 3>;
inline Vec minus(const Vec &a, const Vec &b)
{
  return {a[0] - b[0], a[1] - b[1], a[2] - b[2]};
}
inline double dot(const Vec &a, const Vec &b)
{
  return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}
inline Vec cross(const Vec &a, const Vec &b)
{
  return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}
inline Vec along(const Vec &a, const Vec &d, double t)
{
  return {a[0] + d[0] * t, a[1] + d[1] * t, a[2] + d[2] * t};
}

struct Triangle {
  Vec v[3];
  /** A number in Piece::materials. */
  int material = 0;
};
struct Box {
  Vec lo = {1e30, 1e30, 1e30}, hi = {-1e30, -1e30, -1e30};
  void add(const Vec &p)
  {
    for (int c = 0; c < 3; c++) {
      lo[c] = std::min(lo[c], p[c]);
      hi[c] = std::max(hi[c], p[c]);
    }
  }
  bool near(const Box &b, double room = 0) const
  {
    for (int c = 0; c < 3; c++) {
      if (lo[c] > b.hi[c] + room || b.lo[c] > hi[c] + room) {
        return false;
      }
    }
    return true;
  }
};
inline Box box_of(const Triangle &t)
{
  Box b;
  for (const Vec &p : t.v) {
    b.add(p);
  }
  return b;
}

/** One placed body. */
struct Piece {
  /** The table that it is in, and the place that it belongs to: "arms", "l3". */
  std::string table, key;
  PersistentId id;
  Vec at = {0, 0, 0};
  std::vector<Triangle> triangles;
  std::vector<std::string> materials;
  Box box;

  std::string name() const
  {
    return table + (key.empty() ? "" : " \"" + key + "\"");
  }
  /** For tests that move a part on purpose. */
  void move(const Vec &by)
  {
    box = Box();
    for (Triangle &t : triangles) {
      for (Vec &p : t.v) {
        p = along(p, by, 1);
        box.add(p);
      }
    }
    at = along(at, by, 1);
  }
};

inline Piece piece_of(const Placements &placed, int row, const std::string &table, const std::string &key)
{
  Piece out;
  out.table = table;
  out.key = key;
  out.id = placed.id(row);
  const Frame f = placed.frame(row);
  out.at = {f.at[0], f.at[1], f.at[2]};
  shape::PlacedBody one;
  one.body = placed.prototype(row).content().shared_object();
  one.id = out.id;
  one.matrix = placed.matrix(row);
  one.mirrored = placed.is_mirrored(row);
  one.scale = placed.scale(row);
  shape::PlacedMesh mesh;
  string why;
  if (!shape::build_placed_mesh(std::span(&one, 1), shape::MeshLimits(), mesh, why)) {
    fprintf(stderr, "%s: %s\n", out.name().c_str(), why.c_str());
    UT_CHECK(false);
  }
  for (const string &m : mesh.materials) {
    out.materials.push_back(m.c_str());
  }
  for (size_t p = 0; p < mesh.parts.size(); p++) {
    for (uint32_t i = mesh.parts[int(p)].first_index; i < mesh.index_end(p); i += 3) {
      Triangle t;
      t.material = int(mesh.parts[int(p)].material);
      for (int c = 0; c < 3; c++) {
        const float *v = mesh.positions.data() + 3 * size_t(mesh.indices[int(i) + c]);
        t.v[c] = {v[0], v[1], v[2]};
        out.box.add(t.v[c]);
      }
      out.triangles.push_back(t);
    }
  }
  return out;
}

/* ---- Distances ---- */

inline double between(const Vec &a, const Vec &b)
{
  const Vec d = minus(a, b);
  return std::sqrt(dot(d, d));
}
inline Vec nearest_on_segment(const Vec &p, const Vec &a, const Vec &b)
{
  const Vec d = minus(b, a);
  const double l = dot(d, d);
  return along(a, d, l > 0 ? std::clamp(dot(minus(p, a), d) / l, 0.0, 1.0) : 0);
}
inline double between_segments(const Vec &a, const Vec &b, const Vec &c, const Vec &d)
{
  const Vec u = minus(b, a), v = minus(d, c), w = minus(a, c);
  const double uu = dot(u, u), uv = dot(u, v), vv = dot(v, v), uw = dot(u, w), vw = dot(v, w), det = uu * vv - uv * uv;
  double least = std::min({between(a, nearest_on_segment(a, c, d)), between(b, nearest_on_segment(b, c, d)),
                           between(c, nearest_on_segment(c, a, b)), between(d, nearest_on_segment(d, a, b))});
  if (det > 1e-12 * uu * vv) {
    const double s = (uv * vw - vv * uw) / det, t = (uu * vw - uv * uw) / det;
    if (s > 0 && s < 1 && t > 0 && t < 1) {
      least = std::min(least, between(along(a, u, s), along(c, v, t)));
    }
  }
  return least;
}
/** Where the segment crosses the triangle, from 0 to 1, or -1. */
inline double crosses(const Vec &a, const Vec &b, const Triangle &t)
{
  const Vec d = minus(b, a), e = minus(t.v[1], t.v[0]), f = minus(t.v[2], t.v[0]), h = cross(d, f);
  const double det = dot(e, h);
  if (std::fabs(det) < 1e-14) {
    return -1;
  }
  const Vec s = minus(a, t.v[0]), q = cross(s, e);
  const double u = dot(s, h) / det, v = dot(d, q) / det, at = dot(f, q) / det;
  return u >= 0 && v >= 0 && u + v <= 1 && at >= 0 && at <= 1 ? at : -1;
}
inline bool cross_each_other(const Triangle &a, const Triangle &b)
{
  for (int i = 0; i < 3; i++) {
    if (crosses(a.v[i], a.v[(i + 1) % 3], b) >= 0 || crosses(b.v[i], b.v[(i + 1) % 3], a) >= 0) {
      return true;
    }
  }
  return false;
}
inline bool contains(const Piece &piece, const Vec &p)
{
  /* a direction that is along no wall */
  const Vec far = along(p, {0.3141, 0.2718, 1}, 1000);
  int count = 0;
  for (const Triangle &t : piece.triangles) {
    count += crosses(p, far, t) >= 0;
  }
  return count % 2 == 1;
}
/** Whether two closed bodies share some space. */
inline bool overlap(const Piece &a, const Piece &b)
{
  if (!a.box.near(b.box)) {
    return false;
  }
  std::vector<const Triangle *> close;
  for (const Triangle &t : b.triangles) {
    if (box_of(t).near(a.box)) {
      close.push_back(&t);
    }
  }
  for (const Triangle &t : a.triangles) {
    const Box box = box_of(t);
    if (!box.near(b.box)) {
      continue;
    }
    for (const Triangle *u : close) {
      if (box.near(box_of(*u)) && cross_each_other(t, *u)) {
        return true;
      }
    }
  }
  return contains(a, b.triangles[0].v[0]) || contains(b, a.triangles[0].v[0]);
}
/** The least distance of two bodies that don't overlap. For small ones: it looks at all pairs. */
inline double distance(const Piece &a, const Piece &b)
{
  double least = 1e30;
  const auto to_triangle = [](const Vec &p, const Triangle &t) {
    const Vec n = cross(minus(t.v[1], t.v[0]), minus(t.v[2], t.v[0]));
    const double l = dot(n, n);
    if (l > 0) {
      const Vec foot = along(p, n, -dot(minus(p, t.v[0]), n) / l);
      bool inside = true;
      for (int i = 0; i < 3; i++) {
        inside = inside && dot(cross(minus(t.v[(i + 1) % 3], t.v[i]), minus(foot, t.v[i])), n) >= 0;
      }
      if (inside) {
        return between(p, foot);
      }
    }
    return 1e30;
  };
  for (const Triangle &t : a.triangles) {
    for (const Triangle &u : b.triangles) {
      for (int i = 0; i < 3; i++) {
        least = std::min({least, to_triangle(t.v[i], u), to_triangle(u.v[i], t)});
        for (int j = 0; j < 3; j++) {
          least = std::min(least, between_segments(t.v[i], t.v[(i + 1) % 3], u.v[j], u.v[(j + 1) % 3]));
        }
      }
    }
  }
  return least;
}
/** Whether the box of a triangle alone, seen from above, is farther from (x, y) than @p than. */
inline bool plan_farther(double x, double y, const Triangle &t, double than)
{
  for (int axis = 0; axis < 2; axis++) {
    const double p = axis == 0 ? x : y, a = t.v[0][axis], b = t.v[1][axis], c = t.v[2][axis];
    if (std::min(a, std::min(b, c)) - p > than || p - std::max(a, std::max(b, c)) > than) {
      return true;
    }
  }
  return false;
}
/** How far (x, y) is from a triangle, seen from above. 0 if it is above or below it. */
inline double plan_distance(double x, double y, const Triangle &t)
{
  const Vec p = {x, y, 0};
  double least = 1e30;
  int left = 0, right = 0;
  for (int i = 0; i < 3; i++) {
    const Vec a = {t.v[i][0], t.v[i][1], 0}, b = {t.v[(i + 1) % 3][0], t.v[(i + 1) % 3][1], 0};
    least = std::min(least, between(p, nearest_on_segment(p, a, b)));
    const double side = cross(minus(b, a), minus(p, a))[2];
    left += side > 0;
    right += side < 0;
  }
  return left == 3 || right == 3 ? 0 : least;
}
/** The same for a whole body, or its triangles of some materials. Not looked at any closer if it is farther than
 * @p farthest, which is the result then. */
inline double plan_distance(double x, double y, const Piece &piece, double farthest,
                            const std::function<bool(const std::string &)> &material = nullptr)
{
  if (x < piece.box.lo[0] - farthest || x > piece.box.hi[0] + farthest || y < piece.box.lo[1] - farthest ||
      y > piece.box.hi[1] + farthest)
  {
    return farthest;
  }
  double least = farthest;
  for (const Triangle &t : piece.triangles) {
    if (!plan_farther(x, y, t, least) && (!material || material(piece.materials[size_t(t.material)]))) {
      least = std::min(least, plan_distance(x, y, t));
    }
  }
  return least;
}

/* ---- The ground ---- */

/** The triangles of the ground's body from above, in squares of 2 m. */
class DrawnGround {
public:
  explicit DrawnGround(Piece piece) : piece_(std::move(piece))
  {
    for (size_t i = 0; i < piece_.triangles.size(); i++) {
      const Triangle &t = piece_.triangles[i];
      if (cross(minus(t.v[1], t.v[0]), minus(t.v[2], t.v[0]))[2] <= 0) {
        continue; /* the sides and the bottom */
      }
      const Box b = box_of(t);
      for (int row = cell(b.lo[1]); row <= cell(b.hi[1]); row++) {
        for (int column = cell(b.lo[0]); column <= cell(b.hi[0]); column++) {
          cells_[{row, column}].push_back(int(i));
        }
      }
    }
  }
  /** Of the highest triangle there. A material that is empty means that there is none. */
  OnTop at(double x, double y) const
  {
    OnTop out;
    const auto found = cells_.find({cell(y), cell(x)});
    if (found == cells_.end()) {
      return out;
    }
    for (const int i : found->second) {
      const Triangle &t = piece_.triangles[size_t(i)];
      if (plan_farther(x, y, t, 1e-7) || plan_distance(x, y, t) > 1e-7) {
        continue;
      }
      const Vec n = cross(minus(t.v[1], t.v[0]), minus(t.v[2], t.v[0]));
      const double z = t.v[0][2] - (n[0] * (x - t.v[0][0]) + n[1] * (y - t.v[0][1])) / n[2];
      if (z > out.z) {
        out = {z, piece_.materials[size_t(t.material)]};
      }
    }
    return out;
  }
  const Piece &piece() const
  {
    return piece_;
  }

private:
  static int cell(double at)
  {
    return int(std::floor(at / 2));
  }
  Piece piece_;
  std::map<std::pair<int, int>, std::vector<int>> cells_;
};

/* ---- The whole site ---- */

struct SiteScene {
  DrawnGround ground;
  /** The parts of the three assemblies, by table and row. The key is its own, or its row in the table. */
  std::vector<Piece> parts;
  std::vector<Piece> trees, shrubs;

  explicit SiteScene(const SiteBench &b) : ground(piece_of(placed(b.rows(small_site::kTile)), 0, "ground", ""))
  {
    for (const int output : {small_site::kParts, small_site::kLampCopies, small_site::kMastCopies}) {
      const AssemblyTables &all = b.assembly(output);
      for (int t = 0; t < all.size(); t++) {
        add(all.items(t), all.name(t).c_str(), output == small_site::kParts, parts);
      }
    }
    add(b.rows(small_site::kTrees), "trees", true, trees);
    add(b.rows(small_site::kShrubs), "shrubs", true, shrubs);
  }
  std::vector<Piece *> table(const std::string &name)
  {
    std::vector<Piece *> out;
    for (Piece &p : parts) {
      if (p.table == name) {
        out.push_back(&p);
      }
    }
    return out;
  }
  Piece &part(const std::string &table_name, int row)
  {
    const std::vector<Piece *> all = table(table_name);
    if (row >= int(all.size())) {
      fprintf(stderr, "there is no %s %d\n", table_name.c_str(), row);
      UT_CHECK(false);
      exit(1);
    }
    return *all[size_t(row)];
  }

private:
  static Placements placed(const Collection &items)
  {
    Placements p;
    string why;
    if (!read_placements(items, "items", PlacementRows::Instances, p, why)) {
      fprintf(stderr, "%s\n", why.c_str());
      UT_CHECK(false);
      exit(1);
    }
    return p;
  }
  static void add(const Collection &items, const std::string &name, bool own_keys, std::vector<Piece> &out)
  {
    const Placements p = placed(items);
    const Cells *keys = own_keys ? items.find("key") : nullptr;
    for (int row = 0; row < p.size(); row++) {
      std::string key = keys && keys->type() == CellType::String ? std::string(keys->text(row)) : "";
      out.push_back(piece_of(p, row, name, key.empty() ? std::to_string(row) : key));
    }
  }
};

} // namespace ubertopo::test
