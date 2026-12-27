/* The face-box grid (face_grid.h; plan P3b W5, C6, C7). */

#include "ubertopo/topo/face_grid.h"

#include <algorithm>
#include <cmath>
#include <tuple>

#include "ubertopo/topo/face_skeleton.h"

namespace ubertopo::topo {

namespace util = litestl::util;

namespace {

/* the box of face f's corners in its cache entry (its refined skeleton and
 * interior points; plan P4b §12 D, P4c §5.4), grown by skeleton_tol where
 * one of them isn't a vertex, so it covers the carriers. Sets @p curved so.
 * False if the entry has no corners. */
template <geom::CoordType C>
bool face_box(const Complex<C> &k, const TessFace<C> &e, FaceGrid::Box &b, bool &curved)
{
  for (int i = 0; i < 3; i++) {
    b.lo[i] = INFINITY;
    b.hi[i] = -INFINITY;
  }
  curved = false;
  for (uint32_t j = 0; j < uint32_t(e.pts.size()); j++) {
    const auto d = geom::to_double3<C>(e.pts[j]);
    curved = curved || !e.is_vertex(j);
    for (int i = 0; i < 3; i++) {
      b.lo[i] = std::min(b.lo[i], d[i]);
      b.hi[i] = std::max(b.hi[i], d[i]);
    }
  }
  if (curved) {
    const double g = 2 * k.global.template get<".g.skeleton_tol">()[0] + (std::is_same_v<C, geom::Lattice> ? 1.0 : 0.0);
    for (int i = 0; i < 3; i++) {
      b.lo[i] -= g;
      b.hi[i] += g;
    }
  }
  return e.pts.size() > 0;
}

template <geom::CoordType C> FaceGrid::Box corners_box(std::span<const geom::Point<C>> pts, const geom::Triangle &t)
{
  FaceGrid::Box b;
  for (int i = 0; i < 3; i++) {
    b.lo[i] = INFINITY;
    b.hi[i] = -INFINITY;
  }
  for (const uint32_t c : t) {
    const auto d = geom::to_double3<C>(pts[c]);
    for (int i = 0; i < 3; i++) {
      b.lo[i] = std::min(b.lo[i], d[i]);
      b.hi[i] = std::max(b.hi[i], d[i]);
    }
  }
  return b;
}

template <geom::CoordType C> FaceGrid::Box points_box(const Skeleton<C> &k, std::span<const uint32_t> vs)
{
  FaceGrid::Box b;
  for (int i = 0; i < 3; i++) {
    b.lo[i] = INFINITY;
    b.hi[i] = -INFINITY;
  }
  for (uint32_t v : vs) {
    const auto d = geom::to_double3<C>(k.pos(v));
    for (int i = 0; i < 3; i++) {
      b.lo[i] = std::min(b.lo[i], d[i]);
      b.hi[i] = std::max(b.hi[i], d[i]);
    }
  }
  return b;
}

void sort_unique(util::Vector<FaceGrid::LevelCell, 8> &cells)
{
  std::sort(cells.begin(), cells.end(), [](const FaceGrid::LevelCell &a, const FaceGrid::LevelCell &b) {
    return std::tie(a.level, a.key.x, a.key.y, a.key.z) < std::tie(b.level, b.key.x, b.key.y, b.key.z);
  });
  cells.resize(int(std::unique(cells.begin(), cells.end()) - cells.begin()));
}

} // namespace

void FaceGrid::grow_bounds(const Box &b)
{
  if (!bounds_set_) {
    bounds_ = b;
    bounds_set_ = true;
    return;
  }
  for (int i = 0; i < 3; i++) {
    bounds_.lo[i] = std::min(bounds_.lo[i], b.lo[i]);
    bounds_.hi[i] = std::max(bounds_.hi[i], b.hi[i]);
  }
}

void FaceGrid::add_entry(const LevelCell &at, const Entry &x)
{
  if (at.level >= levels_.size()) {
    levels_.resize(size_t(at.level) + 1);
  }
  Cells &cells = levels_[at.level];
  if (auto *v = cells.lookup_ptr(at.key)) {
    v->append(x);
    return;
  }
  util::Vector<Entry, 4> v;
  v.append(x);
  cells.insert(at.key, std::move(v));
}

void FaceGrid::drop(util::Map<uint32_t, Rec> &recs, uint32_t elem, bool face)
{
  Rec *r = recs.lookup_ptr(elem);
  if (!r) {
    return;
  }
  for (const LevelCell &at : r->cells) {
    Cells &cells = levels_[at.level];
    auto *v = cells.lookup_ptr(at.key);
    if (!v) {
      continue;
    }
    for (int i = v->size(); i-- > 0;) {
      const Entry &x = (*v)[i];
      if (x.elem == elem && (x.kind == Kind::Wire) != face) {
        (*v)[i] = v->last();
        v->resize(v->size() - 1);
      }
    }
    if (v->size() == 0) {
      cells.remove(at.key);
    }
  }
  recs.remove(elem);
}

template <geom::CoordType C> void FaceGrid::update_face(const Complex<C> &k, const TessCache<C> &tess, uint32_t f)
{
  drop(faces_, f, true);
  if (f >= k.faces.capacity() || !k.faces.live(f)) {
    return;
  }
  Rec r;
  const TessFace<C> e = tess.face(f);
  if (!face_box<C>(k, e, r.box, r.curved) || !finite(r.box)) {
    return;
  }
  auto add_cells = [&](const Box &b, const Entry &x) {
    const uint32_t l = level_of(b);
    for_cells(l, b, [&](const CellKey &key) {
      add_entry({key, l}, x);
      r.cells.append({key, l});
    });
  };
  bool by_tris = false;
  if (level_of(r.box) > 0 && e.status != TessFaceStatus::NoTess && e.status != TessFaceStatus::Unbuilt) {
    by_tris = true;
    for (uint32_t t = 0; t < uint32_t(e.tris.size()); t++) {
      const Box tb = corners_box<C>(e.pts, e.tris[t]);
      add_cells(tb, Entry{f, t, Kind::FaceTri});
      r.tri_boxes.append(tb);
    }
  }
  if (!by_tris) {
    add_cells(r.box, Entry{f, NONE, Kind::Face});
  }
  sort_unique(r.cells);
  grow_bounds(r.box);
  faces_.insert(f, std::move(r));
}

template <geom::CoordType C> void FaceGrid::update_wire(const Complex<C> &k, uint32_t e)
{
  drop(wires_, e, false);
  if (e >= k.edges.capacity() || !k.edges.live(e) || k.edge_coedge(EdgeRef(e))) {
    return;
  }
  Rec r;
  Skeleton<C> sk(k);
  const auto chain = wire_chain<C>(k, sk, e);
  r.box = points_box<C>(sk, std::span<const uint32_t>(chain.data(), chain.size()));
  if (!finite(r.box)) {
    return;
  }
  r.curved = chain.size() > 2;
  double len = 0; /* the longest segment's largest extent */
  for (int j = 0; j + 1 < chain.size(); j++) {
    const auto p = geom::to_double3<C>(sk.pos(chain[j])), q = geom::to_double3<C>(sk.pos(chain[j + 1]));
    const double pd[3] = {p[0], p[1], p[2]}, qd[3] = {q[0], q[1], q[2]};
    len = std::max(len, max_extent(pd, qd));
  }
  int64_t lo[3], hi[3];
  uint32_t level = 0; /* at most kLargeCells pieces a segment */
  while (len > level_cell(level) * kLargeCells || !cell_range(level, r.box, lo, hi)) {
    level++;
  }
  for (int j = 0; j + 1 < chain.size(); j++) {
    const auto p = geom::to_double3<C>(sk.pos(chain[j])), q = geom::to_double3<C>(sk.pos(chain[j + 1]));
    const double pd[3] = {p[0], p[1], p[2]}, qd[3] = {q[0], q[1], q[2]};
    segment_boxes(pd, qd, level_cell(level), [&](const Box &b) {
      for_cells(level, b, [&](const CellKey &key) { r.cells.append({key, level}); });
    });
  }
  sort_unique(r.cells);
  for (const LevelCell &at : r.cells) {
    add_entry(at, Entry{e, NONE, Kind::Wire});
  }
  grow_bounds(r.box);
  wires_.insert(e, std::move(r));
}

template <geom::CoordType C>
void FaceGrid::build_with_cell(const Complex<C> &k, const TessCache<C> &tess, double cell)
{
  if (!tess.current(k)) {
    build_with_cell(k, cell); /* a private cache */
    return;
  }
  invalidate();
  cell_ = cell;
  for (uint32_t f = 0; f < k.faces.capacity(); f++) {
    if (k.faces.live(f)) {
      update_face(k, tess, f);
    }
  }
  for (uint32_t e = 0; e < k.edges.capacity(); e++) {
    if (k.edges.live(e) && !k.edge_coedge(EdgeRef(e))) {
      update_wire(k, e);
    }
  }
  valid_ = true;
}

template <geom::CoordType C> void FaceGrid::build_with_cell(const Complex<C> &k, double cell)
{
  TessCache<C> tess;
  tess.build(k);
  build_with_cell(k, tess, cell);
}

template <geom::CoordType C> double FaceGrid::choose_cell(const Complex<C> &k, const TessCache<C> &tess)
{
  /* the cell: the smallest power of two >= the median face-box extent */
  util::Vector<double> ext;
  for (uint32_t f = 0; f < k.faces.capacity(); f++) {
    Box b;
    bool curved = false;
    if (k.faces.live(f) && face_box<C>(k, tess.face(f), b, curved)) {
      ext.append(std::max({b.hi[0] - b.lo[0], b.hi[1] - b.lo[1], b.hi[2] - b.lo[2]}));
    }
  }
  if (ext.size() == 0) {
    Skeleton<C> sk(k);
    for (uint32_t e = 0; e < k.edges.capacity(); e++) {
      if (k.edges.live(e) && !k.edge_coedge(EdgeRef(e))) {
        const auto chain = wire_chain<C>(k, sk, e);
        const Box b = points_box<C>(sk, std::span<const uint32_t>(chain.data(), chain.size()));
        ext.append(std::max({b.hi[0] - b.lo[0], b.hi[1] - b.lo[1], b.hi[2] - b.lo[2]}));
      }
    }
  }
  double cell = 1.0;
  if (ext.size()) {
    std::nth_element(ext.begin(), ext.begin() + ext.size() / 2, ext.end());
    const double m = ext[ext.size() / 2];
    if (m > 0 && std::isfinite(m)) {
      cell = std::exp2(std::ceil(std::log2(m)));
    }
  }
  return cell;
}

template <geom::CoordType C> void FaceGrid::build(const Complex<C> &k, const TessCache<C> &tess)
{
  if (!tess.current(k)) {
    build(k); /* a private cache */
    return;
  }
  build_with_cell(k, tess, choose_cell(k, tess));
}

template <geom::CoordType C> void FaceGrid::build(const Complex<C> &k)
{
  TessCache<C> tess;
  tess.build(k);
  build(k, tess);
}

bool FaceGrid::same_as(const FaceGrid &o) const
{
  if (cell_ != o.cell_) {
    return false;
  }
  auto same_recs = [](const util::Map<uint32_t, Rec> &a, const util::Map<uint32_t, Rec> &b) {
    uint32_t na = 0, nb = 0;
    for (auto &pr : a) {
      na++;
      const Rec *r = b.lookup_ptr(pr.key);
      if (!r || r->cells.size() != pr.value.cells.size() || r->tri_boxes.size() != pr.value.tri_boxes.size() ||
          r->curved != pr.value.curved)
      {
        return false;
      }
      for (int i = 0; i < r->cells.size(); i++) {
        if (!(r->cells[i] == pr.value.cells[i])) {
          return false;
        }
      }
      for (int i = 0; i < r->tri_boxes.size(); i++) {
        for (int j = 0; j < 3; j++) {
          if (r->tri_boxes[i].lo[j] != pr.value.tri_boxes[i].lo[j] || r->tri_boxes[i].hi[j] != pr.value.tri_boxes[i].hi[j]) {
            return false;
          }
        }
      }
      for (int i = 0; i < 3; i++) {
        if (r->box.lo[i] != pr.value.box.lo[i] || r->box.hi[i] != pr.value.box.hi[i]) {
          return false;
        }
      }
    }
    for (auto &pr : b) {
      (void)pr;
      nb++;
    }
    return na == nb;
  };
  if (!same_recs(faces_, o.faces_) || !same_recs(wires_, o.wires_)) {
    return false;
  }
  auto key_of = [](const Entry &x) { return std::array<uint32_t, 3>{uint32_t(x.kind), x.elem, x.tri}; };
  const Cells none;
  for (size_t l = 0; l < std::max(levels_.size(), o.levels_.size()); l++) {
    const Cells &cells = l < levels_.size() ? levels_[l] : none;
    const Cells &other = l < o.levels_.size() ? o.levels_[l] : none;
    if (cells.size() != other.size()) {
      return false;
    }
    for (auto &pr : cells) {
      const auto *v = other.lookup_ptr(pr.key);
      if (!v || v->size() != pr.value.size()) {
        return false;
      }
      util::Vector<std::array<uint32_t, 3>> a, b;
      for (const Entry &x : pr.value) {
        a.append(key_of(x));
      }
      for (const Entry &x : *v) {
        b.append(key_of(x));
      }
      std::sort(a.begin(), a.end());
      std::sort(b.begin(), b.end());
      for (int i = 0; i < a.size(); i++) {
        if (a[i] != b[i]) {
          return false;
        }
      }
    }
  }
  return true;
}

#define UT_GRID_INST(C)                                                                                               \
  template double FaceGrid::choose_cell<C>(const Complex<C> &, const TessCache<C> &);                                 \
  template void FaceGrid::build<C>(const Complex<C> &);                                                               \
  template void FaceGrid::build<C>(const Complex<C> &, const TessCache<C> &);                                         \
  template void FaceGrid::build_with_cell<C>(const Complex<C> &, double);                                             \
  template void FaceGrid::build_with_cell<C>(const Complex<C> &, const TessCache<C> &, double);                       \
  template void FaceGrid::update_face<C>(const Complex<C> &, const TessCache<C> &, uint32_t);                         \
  template void FaceGrid::update_wire<C>(const Complex<C> &, uint32_t);
UT_GRID_INST(double)
UT_GRID_INST(float)
UT_GRID_INST(geom::Lattice)
#undef UT_GRID_INST

} // namespace ubertopo::topo
