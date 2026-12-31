/* The repair of a mesh that was rounded to the grid.
 *
 * Each step makes one change near one fault. A change is only made if fewer faults are left, so it always ends. All
 * decisions are made in whole numbers. */

#include "ubertopo/implicit/mesh/repair.h"

#include <algorithm>
#include <cmath>

#include "litestl/math/wideint.h"
#include "litestl/util/map.h"
#include "litestl/util/set.h"

namespace ubertopo::implicit {

using litestl::math::Int128;
using topo::NONE;
using util::Vector;
using Box = topo::TriangleTree::Box;

bool round_to_grid(const ContourMesh &from, const CellGrid &grid, TriangleMesh &out)
{
  out.vertices.resize(from.vertices.size());
  for (size_t v = 0; v < size_t(from.vertices.size()); v++) {
    for (int k = 0; k < 3; k++) {
      const double steps = std::round(grid.corner[k] + from.vertices[v].at[k] * grid.cell);
      if (!(std::fabs(steps) <= double(geom::TileFrame::kLatticeLimit))) {
        return false;
      }
      out.vertices[v][k] = geom::Lattice(int64_t(steps));
    }
  }
  out.corners = from.corners;
  out.vertex_keys = from.vertex_keys;
  out.face_keys = from.face_keys;
  out.owner = from.owner;
  return true;
}

namespace {

/** Collapsed triangles count more than pairs, because a collapsed triangle hides its pairs. */
struct FaultCount {
  int64_t collapsed = 0, pairs = 0;
  auto operator<=>(const FaultCount &) const = default;
};

struct Change {
  uint32_t kept, joined; /* joined: the vertex that becomes the same as `kept`, or NONE if that one only moves */
  GridPoint to;
  Int128 swept;    /* 6 times the volume that the surface sweeps */
  int64_t length2; /* the squared length of the move or of the side */
  uint32_t order;
};

bool cheaper(const Change &a, const Change &b)
{
  if (a.swept != b.swept) {
    return a.swept < b.swept;
  }
  return a.length2 != b.length2 ? a.length2 < b.length2 : a.order < b.order;
}

int64_t distance2(const GridPoint &a, const GridPoint &b)
{
  int64_t sum = 0;
  for (int k = 0; k < 3; k++) {
    sum += (a[k].raw - b[k].raw) * (a[k].raw - b[k].raw);
  }
  return sum;
}

/** 6 times the volume between a triangle and a point. Differences are at most 2^27, so the normal fits in 64 bits. */
Int128 volume_to(const GridPoint &a, const GridPoint &b, const GridPoint &c, const GridPoint &p)
{
  int64_t u[3], v[3];
  for (int k = 0; k < 3; k++) {
    u[k] = b[k].raw - a[k].raw;
    v[k] = c[k].raw - a[k].raw;
  }
  Int128 sum = Int128::from(0);
  for (int k = 0; k < 3; k++) {
    const int i = (k + 1) % 3, j = (k + 2) % 3;
    sum += litestl::math::mul_wide(p[k].raw - a[k].raw, u[i] * v[j] - u[j] * v[i]);
  }
  return sum.is_negative() ? -sum : sum;
}

void grow(Box &box, const Box &other)
{
  for (int k = 0; k < 3; k++) {
    box.lo[k] = std::min(box.lo[k], other.lo[k]);
    box.hi[k] = std::max(box.hi[k], other.hi[k]);
  }
}

void sort_unique(Vector<uint32_t, 16> &list)
{
  std::sort(list.begin(), list.end());
  list.resize(std::unique(list.begin(), list.end()) - list.begin());
}

class Repairer {
public:
  Repairer(TriangleMesh &mesh, double cell, const Pieces &pieces, Vector<uint8_t> &gone, RepairReport &report)
      : mesh_(mesh), pieces_(pieces), gone_(gone), report_(report), cell_(cell)
  {
  }

  bool run(FaultPlace &left);

private:
  /* ---- faults */
  void add_pair(uint32_t a, uint32_t b);
  void remove_faults(uint32_t triangle);
  void list_faults(MeshFaults &out) const;
  bool is_bad(const BadPair &pair) const;
  FaultCount connected(uint32_t a, uint32_t b, const FaultCount &most);

  /* ---- the mesh and its triangles */
  void index_vertices();
  util::span<const uint32_t> around(uint32_t vertex) const;
  void replace_around(uint32_t vertex, uint32_t triangle, bool add);
  void find_near(const Box &box);

  /* ---- changes */
  bool attempt(uint32_t a, uint32_t b);
  bool allowed(uint32_t vertex, const GridPoint &to) const;
  Int128 swept(uint32_t vertex, const GridPoint &to) const;
  void add_moves(uint32_t vertex);
  void add_joins(uint32_t a, uint32_t b);
  bool stays_manifold(uint32_t a, uint32_t b);
  FaultCount judge(const Change &change, Vector<BadPair> *found = nullptr);
  void make(const Change &change);

  TriangleMesh &mesh_;
  const Pieces &pieces_;
  Vector<uint8_t> &gone_;
  RepairReport &report_;
  double cell_;

  util::Set<uint32_t> collapsed_;
  util::Map<uint32_t, Vector<uint32_t>> partners_; /* of each triangle in a bad pair: the others */

  Vector<uint32_t> first_around_, around_;               /* the triangles at each vertex, before all changes */
  util::Map<uint32_t, Vector<uint32_t>> changed_around_; /* the same for vertices where they are others now */
  Vector<GridPoint> original_;                           /* the vertices before all changes */
  util::Map<uint32_t, Vector<uint32_t>> joined_;         /* the vertices that became a part of this one */

  /* The tree can't be updated, so triangles that were changed stand beside it. */
  struct Changed {
    Box box;
    uint32_t triangle;
  };
  topo::TriangleTree tree_;
  Vector<Changed> changed_;
  Vector<uint32_t> place_in_changed_; /* of each triangle, or NONE */

  /* Marks for triangles: one is marked if its number here is mark_. */
  Vector<uint32_t> marks_;
  uint32_t mark_ = 0;

  int hopeless_ = 0; /* how many times attempt() found nothing that helps */

  /* What attempt() works with, kept here only for its memory. */
  struct Near {
    GridTriangle triangle;
    uint32_t number;
  };
  Vector<Near> near_, fresh_;    /* triangles that a change could meet, and those that it makes */
  Vector<uint32_t> old_, close_; /* triangles that it replaces, and places in near_ */
  Vector<Change> options_;
  Vector<uint32_t, 16> corners_, vertices_, link_a_, link_b_, opposite_, common_;
};

/* ---- faults ---- */

void Repairer::add_pair(uint32_t a, uint32_t b)
{
  partners_[a].append(b);
  partners_[b].append(a);
}

void Repairer::remove_faults(uint32_t triangle)
{
  collapsed_.remove(triangle);
  if (!partners_.contains(triangle)) {
    return;
  }
  const Vector<uint32_t> others = partners_.lookup(triangle);
  partners_.remove(triangle);
  for (const uint32_t other : others) {
    Vector<uint32_t> &list = partners_.lookup(other);
    list.remove(triangle, true);
    if (list.size() == 0) {
      partners_.remove(other);
    }
  }
}

void Repairer::list_faults(MeshFaults &out) const
{
  out.collapsed.clear();
  out.pairs.clear();
  for (const uint32_t t : collapsed_) {
    out.collapsed.append(t);
  }
  for (const auto &pair : partners_) {
    for (const uint32_t other : pair.value) {
      if (pair.key < other) {
        out.pairs.append({pair.key, other});
      }
    }
  }
  std::sort(out.collapsed.begin(), out.collapsed.end());
  std::sort(out.pairs.begin(), out.pairs.end());
}

bool Repairer::is_bad(const BadPair &pair) const
{
  const Vector<uint32_t> *others = partners_.lookup_ptr(pair.first);
  return others && others->contains(pair.second);
}

/** How many faults are joined to this one by common triangles. It stops where there are more than @p most, since no
 * change can clear them all then. */
FaultCount Repairer::connected(uint32_t a, uint32_t b, const FaultCount &most)
{
  FaultCount count;
  int64_t ends = 0; /* each pair has two */
  mark_++;
  Vector<uint32_t, 16> waiting;
  const auto add = [&](uint32_t t) {
    if (marks_[t] != mark_) {
      marks_[t] = mark_;
      waiting.append(t);
    }
  };
  add(a);
  add(b);
  while (waiting.size() && count.collapsed <= most.collapsed && ends <= 2 * most.pairs) {
    const uint32_t t = waiting.pop_back();
    count.collapsed += collapsed_.contains(t);
    if (const Vector<uint32_t> *others = partners_.lookup_ptr(t)) {
      ends += others->size();
      for (const uint32_t other : *others) {
        add(other);
      }
    }
  }
  count.pairs = (ends + 1) / 2;
  return count;
}

/* ---- the mesh and its triangles ---- */

void Repairer::index_vertices()
{
  const size_t triangles = mesh_.triangle_count(), vertices = mesh_.vertices.size();
  first_around_.resize(vertices + 1);
  std::fill(first_around_.begin(), first_around_.end(), 0u);
  for (size_t t = 0; t < triangles; t++) {
    for (int i = 0; i < 3 && !gone_[t]; i++) {
      first_around_[mesh_.corners[3 * t + i] + 1]++;
    }
  }
  for (size_t v = 0; v < vertices; v++) {
    first_around_[v + 1] += first_around_[v];
  }
  around_.resize(first_around_[vertices]);
  Vector<uint32_t> next = first_around_;
  for (size_t t = 0; t < triangles; t++) {
    for (int i = 0; i < 3 && !gone_[t]; i++) {
      around_[next[mesh_.corners[3 * t + i]]++] = uint32_t(t);
    }
  }
}

util::span<const uint32_t> Repairer::around(uint32_t vertex) const
{
  if (const Vector<uint32_t> *changed = changed_around_.lookup_ptr(vertex)) {
    return {changed->data(), size_t(changed->size())};
  }
  const uint32_t from = first_around_[vertex];
  return {around_.data() + from, size_t(first_around_[vertex + 1] - from)};
}

void Repairer::replace_around(uint32_t vertex, uint32_t triangle, bool add)
{
  if (!changed_around_.contains(vertex)) {
    Vector<uint32_t> copy;
    for (const uint32_t t : around(vertex)) {
      copy.append(t);
    }
    changed_around_.add(vertex, copy);
  }
  Vector<uint32_t> &list = changed_around_.lookup(vertex);
  if (add) {
    list.append(triangle);
  }
  else {
    list.remove(triangle, true);
  }
}

void Repairer::find_near(const Box &box)
{
  near_.clear();
  tree_.query(box, NONE, [&](uint32_t t, uint32_t) {
    if (!gone_[t] && place_in_changed_[t] == NONE) {
      near_.append({GridTriangle(mesh_, t), t});
    }
  });
  for (const Changed &c : changed_) {
    if (!gone_[c.triangle] && box.overlaps(c.box)) {
      near_.append({GridTriangle(mesh_, c.triangle), c.triangle});
    }
  }
}

/* ---- changes ---- */

/** No part of the surface may end up further than half a cell from where it was. */
bool Repairer::allowed(uint32_t vertex, const GridPoint &to) const
{
  const auto close = [&](uint32_t v) {
    return double(distance2(to, original_[v])) <= cell_ * cell_ / 4;
  };
  if (!geom::TileFrame::in_range(to) || !close(vertex)) {
    return false;
  }
  if (const Vector<uint32_t> *others = joined_.lookup_ptr(vertex)) {
    for (const uint32_t v : *others) {
      if (!close(v)) {
        return false;
      }
    }
  }
  return true;
}

Int128 Repairer::swept(uint32_t vertex, const GridPoint &to) const
{
  Int128 sum = Int128::from(0);
  for (const uint32_t t : around(vertex)) {
    const uint32_t *c = &mesh_.corners[3 * t];
    sum += volume_to(mesh_.vertices[c[0]], mesh_.vertices[c[1]], mesh_.vertices[c[2]], to);
  }
  return sum;
}

void Repairer::add_moves(uint32_t vertex)
{
  for (int step = 0; step < 27; step++) {
    const int by[3] = {step / 9 - 1, step / 3 % 3 - 1, step % 3 - 1};
    if (step == 13) {
      continue; /* no move */
    }
    GridPoint to = mesh_.vertices[vertex];
    for (int k = 0; k < 3; k++) {
      to[k] += geom::Lattice(by[k]);
    }
    if (allowed(vertex, to)) {
      options_.append({vertex, NONE, to, swept(vertex, to), distance2(to, mesh_.vertices[vertex]),
                       uint32_t(options_.size())});
    }
  }
}

/** Whether the mesh stays manifold if the side from @p a to @p b becomes one vertex. The vertices that both have as
 * neighbors must be the two opposite to the side, and the mesh there must be more than a tetrahedron. */
bool Repairer::stays_manifold(uint32_t a, uint32_t b)
{
  const auto neighbors = [&](uint32_t v, Vector<uint32_t, 16> &out) {
    out.clear();
    for (const uint32_t t : around(v)) {
      for (int i = 0; i < 3; i++) {
        if (mesh_.corners[3 * t + i] != v) {
          out.append(mesh_.corners[3 * t + i]);
        }
      }
    }
    sort_unique(out);
  };
  neighbors(a, link_a_);
  neighbors(b, link_b_);
  common_.clear();
  for (const uint32_t v : link_a_) {
    if (std::binary_search(link_b_.begin(), link_b_.end(), v)) {
      common_.append(v);
    }
  }
  opposite_.clear();
  int shared = 0;
  for (const uint32_t t : around(a)) {
    const uint32_t *c = &mesh_.corners[3 * t];
    if (c[0] == b || c[1] == b || c[2] == b) {
      shared++;
      opposite_.append(c[0] != a && c[0] != b ? c[0] : c[1] != a && c[1] != b ? c[1] : c[2]);
    }
  }
  sort_unique(opposite_);
  return shared == 2 && opposite_.size() == 2 &&
         std::equal(common_.begin(), common_.end(), opposite_.begin(), opposite_.end()) &&
         !(around(a).size() == 3 && around(b).size() == 3);
}

void Repairer::add_joins(uint32_t a, uint32_t b)
{
  if (!stays_manifold(a, b)) {
    return;
  }
  const GridPoint &p = mesh_.vertices[a], &q = mesh_.vertices[b];
  GridPoint middle;
  for (int k = 0; k < 3; k++) {
    middle[k] = geom::Lattice((p[k].raw + q[k].raw) >> 1);
  }
  for (const GridPoint &to : {p, q, middle}) {
    if (allowed(a, to) && allowed(b, to)) {
      options_.append({a, b, to, swept(a, to) + swept(b, to), distance2(p, q), uint32_t(options_.size())});
    }
  }
}

/** How many faults there would be more after the change, so fewer if it is negative. Fills fresh_ and old_. The bad
 * pairs that it would bring go to @p found. */
FaultCount Repairer::judge(const Change &change, Vector<BadPair> *found)
{
  mark_++;
  old_.clear();
  fresh_.clear();
  FaultCount more;
  for (const uint32_t v : {change.kept, change.joined}) {
    if (v == NONE) {
      continue;
    }
    for (const uint32_t t : around(v)) {
      if (marks_[t] == mark_) {
        continue;
      }
      marks_[t] = mark_;
      old_.append(t);
      uint32_t corner[3];
      GridPoint at[3];
      int moved = 0;
      for (int i = 0; i < 3; i++) {
        corner[i] = mesh_.corners[3 * t + i];
        at[i] = mesh_.vertices[corner[i]];
        if (corner[i] == change.kept || corner[i] == change.joined) {
          corner[i] = change.kept;
          at[i] = change.to;
          moved++;
        }
      }
      if (moved == 1) { /* 2: it lies at the side that becomes one vertex, and goes */
        fresh_.append({GridTriangle(at[0], at[1], at[2], corner), t});
        more.collapsed += fresh_.last().triangle.collapsed;
      }
    }
  }
  for (const uint32_t t : old_) {
    more.collapsed -= collapsed_.contains(t);
    if (const Vector<uint32_t> *others = partners_.lookup_ptr(t)) {
      for (const uint32_t other : *others) {
        more.pairs -= marks_[other] != mark_ || t < other;
      }
    }
  }

  Box all = fresh_[0].triangle.box;
  for (const Near &f : fresh_) {
    grow(all, f.triangle.box);
  }
  close_.clear();
  for (uint32_t i = 0; i < uint32_t(near_.size()); i++) {
    if (all.overlaps(near_[i].triangle.box) && marks_[near_[i].number] != mark_) {
      close_.append(i);
    }
  }
  const auto test = [&](const Near &a, const Near &b) {
    if (a.triangle.box.overlaps(b.triangle.box) && meet_wrongly(a.triangle, b.triangle)) {
      more.pairs++;
      if (found) {
        found->append({a.number, b.number});
      }
    }
  };
  for (uint32_t i = 0; i < uint32_t(fresh_.size()); i++) {
    for (uint32_t j = i + 1; j < uint32_t(fresh_.size()); j++) {
      test(fresh_[i], fresh_[j]);
    }
    for (const uint32_t j : close_) {
      test(fresh_[i], near_[j]);
    }
  }
  return more;
}

void Repairer::make(const Change &change)
{
  Vector<BadPair> found;
  judge(change, &found);

  for (const uint32_t t : old_) {
    remove_faults(t);
  }

  mesh_.vertices[change.kept] = change.to;
  if (change.joined == NONE) {
    report_.moved++;
  }
  else {
    report_.joined++;
    Vector<uint32_t> now = joined_.contains(change.kept) ? joined_.lookup(change.kept) : Vector<uint32_t>();
    if (const Vector<uint32_t> *others = joined_.lookup_ptr(change.joined)) {
      for (const uint32_t v : *others) {
        now.append(v);
      }
    }
    now.append(change.joined);
    joined_.add_overwrite(change.kept, now);
    /* The two triangles at the side go, and the others of the joined vertex come to the kept one. */
    for (const uint32_t t : old_) {
      uint32_t *c = &mesh_.corners[3 * t];
      const bool at_kept = c[0] == change.kept || c[1] == change.kept || c[2] == change.kept;
      const bool at_joined = c[0] == change.joined || c[1] == change.joined || c[2] == change.joined;
      if (at_kept && at_joined) {
        gone_[t] = 1;
        for (int i = 0; i < 3; i++) {
          replace_around(c[i], t, false);
        }
      }
      else if (at_joined) {
        replace_around(change.kept, t, true);
        std::replace(c, c + 3, change.joined, change.kept);
      }
    }
  }
  for (const Near &f : fresh_) {
    uint32_t &place = place_in_changed_[f.number];
    if (place == NONE) {
      place = uint32_t(changed_.size());
      changed_.append({f.triangle.box, f.number});
    }
    else {
      changed_[place].box = f.triangle.box;
    }
    if (f.triangle.collapsed) {
      collapsed_.add(f.number);
    }
  }
  for (const BadPair &p : found) {
    add_pair(p.first, p.second);
  }
}

/* So many faults for which no change helps end the repair. Repairs that succeeded in the tests had met 8 at most. A formula
 * whose waves are as small as the cells has thousands, and each costs about a millisecond in every round. */
constexpr int kMostHopeless = 1000;

/* The same for the changes that helped, since each takes about 3 ms. The test models needed 28 at most. */
constexpr uint32_t kMostChanges = 2000;

/** Makes the best change for the fault of triangle @p a, or of @p a and @p b. False if none leaves fewer faults. */
bool Repairer::attempt(uint32_t a, uint32_t b)
{
  corners_.clear();
  for (const uint32_t t : {a, b}) {
    for (int i = 0; i < 3; i++) {
      corners_.append(mesh_.corners[3 * t + i]);
    }
  }
  sort_unique(corners_);

  /* The sides to join are all that begin at a corner. */
  Vector<BadPair, 32> sides;
  vertices_ = corners_;
  for (const uint32_t v : corners_) {
    for (const uint32_t t : around(v)) {
      for (int i = 0; i < 3; i++) {
        const uint32_t w = mesh_.corners[3 * t + i];
        if (w != v) {
          vertices_.append(w);
          sides.append({std::min(v, w), std::max(v, w)});
        }
      }
    }
  }
  sort_unique(vertices_);
  std::sort(sides.begin(), sides.end());
  sides.resize(std::unique(sides.begin(), sides.end()) - sides.begin());

  options_.clear();
  for (const uint32_t v : corners_) {
    add_moves(v);
  }
  for (const BadPair &side : sides) {
    add_joins(side.first, side.second);
  }
  if (options_.size() == 0) {
    return false;
  }
  std::sort(options_.begin(), options_.end(), cheaper);

  /* All that a change can touch: the triangles at these vertices, moved by one step, or drawn together. */
  Box box = GridTriangle(mesh_, a).box;
  FaultCount most;
  mark_++;
  for (const uint32_t v : vertices_) {
    for (const uint32_t t : around(v)) {
      if (marks_[t] == mark_) {
        continue;
      }
      marks_[t] = mark_;
      grow(box, GridTriangle(mesh_, t).box);
      most.collapsed += collapsed_.contains(t);
      const Vector<uint32_t> *others = partners_.lookup_ptr(t);
      most.pairs += others ? others->size() : 0;
    }
  }
  for (int k = 0; k < 3; k++) {
    box.lo[k] -= 1;
    box.hi[k] += 1;
  }
  find_near(box);

  /* The cheapest change that clears all faults connected with this one, or else the one that leaves the fewest. */
  const FaultCount all = connected(a, b, most);
  const Change *best = nullptr;
  FaultCount best_more;
  for (const Change &option : options_) {
    const FaultCount more = judge(option);
    if (more.collapsed <= -all.collapsed && more.pairs <= -all.pairs) {
      best = &option;
      best_more = more;
      break;
    }
    if (!best || more < best_more) {
      best = &option;
      best_more = more;
    }
  }
  if (!(best_more < FaultCount())) {
    hopeless_++;
    return false;
  }
  make(*best);
  return true;
}

bool Repairer::run(FaultPlace &left)
{
  MeshFaults faults;
  find_faults(mesh_, gone_, tree_, faults);
  report_.collapsed = uint32_t(faults.collapsed.size());
  report_.bad_pairs = uint32_t(faults.pairs.size());
  if (faults.none()) {
    return true;
  }
  for (const uint32_t t : faults.collapsed) {
    collapsed_.add(t);
  }
  for (const BadPair &p : faults.pairs) {
    add_pair(p.first, p.second);
  }
  index_vertices();
  original_ = mesh_.vertices;
  place_in_changed_.resize(mesh_.triangle_count());
  std::fill(place_in_changed_.begin(), place_in_changed_.end(), NONE);
  marks_.resize(mesh_.triangle_count());
  std::fill(marks_.begin(), marks_.end(), 0u);

  const auto too_many = [&] {
    return hopeless_ >= kMostHopeless || report_.moved + report_.joined >= kMostChanges;
  };
  /* A change can bring new faults, and can help where nothing helped before. So it goes on as long as there are any. */
  while (!faults.none()) {
    bool changed = false;
    for (const uint32_t t : faults.collapsed) {
      while (!too_many() && collapsed_.contains(t) && attempt(t, t)) {
        changed = true;
      }
    }
    for (const BadPair &p : faults.pairs) {
      while (!too_many() && is_bad(p) && attempt(p.first, p.second)) {
        changed = true;
      }
    }
    list_faults(faults);
    const bool give_up = too_many() && !faults.none();
    if (changed && !give_up) {
      continue;
    }
    const uint32_t dropped = give_up ? 0 : drop_flat_and_inverted(mesh_, pieces_, gone_, report_.widest);
    if (!dropped) {
      left = first_place(mesh_, faults, cell_);
      return false;
    }
    report_.dropped += dropped;
    for (const uint32_t t : faults.collapsed) {
      if (gone_[t]) {
        remove_faults(t);
      }
    }
    for (const BadPair &p : faults.pairs) {
      for (const uint32_t t : {p.first, p.second}) {
        if (gone_[t]) {
          remove_faults(t);
        }
      }
    }
    list_faults(faults);
  }
  return true;
}

} // namespace

bool repair_mesh(TriangleMesh &mesh, double cell, const Pieces &pieces, util::Vector<uint8_t> &gone,
                 RepairReport &report, FaultPlace &left)
{
  return Repairer(mesh, cell, pieces, gone, report).run(left);
}

} // namespace ubertopo::implicit
