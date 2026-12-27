#include "ubertopo/ops/triangulate.h"

#include <algorithm>
#include <unordered_map>

#include "ubertopo/ops/diagonals.h"
#include "ubertopo/ops/op_support.h"
#include "ubertopo/topo/face_geom.h"
#include "ubertopo/topo/face_tess.h"

namespace ubertopo::ops {

using ident::ElemKind;
using ident::PersistentId;
using topo::CoedgeRef;
using topo::EditCode;
using topo::FaceRef;
using topo::LoopRef;
using topo::VertRef;

namespace {

/** Validation at the commit, pieces included (EditorOptions::flat_at_commit). */
template <geom::CoordType C> struct CutScope {
  OnCommitScope<C> mode;
  explicit CutScope(topo::Editor<C> &ed) : mode(ed)
  {
    ed.options().flat_at_commit = true;
  }
  ~CutScope()
  {
    mode.ed.options().flat_at_commit = false;
  }
};

/** A triangle by its corners' vertex rows. */
struct Tri {
  uint32_t v[3];
  uint32_t from(int i) const
  {
    return v[i];
  }
  uint32_t to(int i) const
  {
    return v[(i + 1) % 3];
  }
};

/** An edge between two vertices, in either direction. */
uint64_t between(uint32_t a, uint32_t b)
{
  return (uint64_t(std::min(a, b)) << 32) | std::max(a, b);
}

/** Splits a face along the sides of its triangles, one cut at a time. */
template <geom::CoordType C> class Cutter {
public:
  /** The rows of the triangles made. */
  std::vector<FaceRef> done;

  explicit Cutter(topo::Editor<C> &ed) : ed_(ed), k_(ed.complex())
  {
  }

  /** Face @p f, which @p tris cover. */
  EditCode cut(FaceRef f, const std::vector<Tri> &tris)
  {
    std::vector<std::vector<uint32_t>> loops;
    k_.for_each_loop(f, [&](LoopRef l) {
      loops.emplace_back();
      k_.for_each_coedge(l, [&](CoedgeRef c) { loops.back().push_back(k_.start_vert(c).i); });
    });
    std::unordered_map<uint32_t, Place> place;
    std::unordered_map<uint64_t, bool> sides;
    for (uint32_t l = 0; l < loops.size(); l++) {
      const std::vector<uint32_t> &loop = loops[l];
      for (uint32_t i = 0; i < loop.size(); i++) {
        place[loop[i]] = {l, i};
        sides[between(loop[i], loop[i + 1 < loop.size() ? i + 1 : 0])] = true;
      }
    }
    std::vector<Diagonal> diagonals;
    for (const Tri &t : tris) {
      for (int i = 0; i < 3; i++) {
        /* each is in two triangles, once in each direction */
        if (t.from(i) < t.to(i) && !sides.count(between(t.from(i), t.to(i)))) {
          diagonals.emplace_back(t.from(i), t.to(i));
        }
      }
    }
    if (loops.size() == 1) {
      for (Diagonal &d : diagonals) {
        const uint32_t a = place[d.first].at, b = place[d.second].at;
        d = {std::min(a, b), std::max(a, b)};
      }
      std::sort(diagonals.begin(), diagonals.end());
      return cut_loop(f, std::move(loops[0]), std::move(diagonals));
    }
    topo::FacePoints<C> fp;
    fp.gather(k_, f);
    const uint32_t outer = geom::outer_loop_proj<C>(fp.view(), geom::project_axis_canonical<C>(fp.view()));
    std::sort(diagonals.begin(), diagonals.end());
    /* a diagonal between two corners of the outline first, then a cut through holes */
    std::vector<VertRef> path;
    FaceRef other;
    EditCode c = EditCode::Ok;
    for (const auto &[a, b] : diagonals) {
      if (place[a].loop == outer && place[b].loop == outer) {
        path = {VertRef(a), VertRef(b)};
        c = ed_.split_face(f, path[0], path[1], &other);
        break;
      }
    }
    if (path.empty()) {
      if (!find_path(loops, place, diagonals, outer, path)) {
        return EditCode::ChainNotSimple;
      }
      c = ed_.connect_loops(f, {path.data(), path.size()}, &other);
    }
    if (c != EditCode::Ok) {
      return c;
    }
    std::vector<Tri> part[2];
    if (!share(tris, path, f, other, part)) {
      return EditCode::ChainNotSimple;
    }
    c = cut(f, part[0]);
    return c == EditCode::Ok ? cut(other, part[1]) : c;
  }

private:
  using Diagonal = std::pair<uint32_t, uint32_t>;
  struct Place {
    uint32_t loop, at;
  };

  /** A face of one loop. @p diagonals are positions in it, first < second. */
  EditCode cut_loop(FaceRef f, std::vector<uint32_t> loop, std::vector<Diagonal> diagonals)
  {
    if (diagonals.empty()) {
      done.push_back(f);
      return EditCode::Ok;
    }
    const uint32_t n = uint32_t(loop.size());
    /* the one nearest to halving the loop, so that long loops don't cost their square */
    size_t best = 0;
    uint32_t most = 0;
    for (size_t x = 0; x < diagonals.size(); x++) {
      const uint32_t len = diagonals[x].second - diagonals[x].first, less = std::min(len, n - len);
      if (less > most) {
        most = less, best = x;
      }
    }
    const uint32_t i = diagonals[best].first, j = diagonals[best].second;
    FaceRef other;
    if (const EditCode c = ed_.split_face(f, VertRef(loop[i]), VertRef(loop[j]), &other); c != EditCode::Ok) {
      return c;
    }
    /* other: i .. j. f, which has the coedge i -> j: j .. n, 0 .. i */
    std::vector<uint32_t> in(loop.begin() + i, loop.begin() + j + 1), rest(loop.begin() + j, loop.end());
    rest.insert(rest.end(), loop.begin(), loop.begin() + i + 1);
    std::vector<Diagonal> d_in, d_rest;
    const auto after_j = [&](uint32_t p) { return p >= j ? p - j : p + n - j; };
    for (size_t x = 0; x < diagonals.size(); x++) {
      const auto [a, b] = diagonals[x];
      if (x == best) {
        continue;
      }
      if (a >= i && b <= j) {
        d_in.emplace_back(a - i, b - i);
      }
      else {
        d_rest.emplace_back(std::min(after_j(a), after_j(b)), std::max(after_j(a), after_j(b)));
      }
    }
    const EditCode c = cut_loop(other, std::move(in), std::move(d_in));
    return c == EditCode::Ok ? cut_loop(f, std::move(rest), std::move(d_rest)) : c;
  }

  /** A cut from the outline through as few holes as possible back to it, as
   * Editor::connect_loops takes it. The outline has no diagonal of its own. */
  bool find_path(const std::vector<std::vector<uint32_t>> &loops, std::unordered_map<uint32_t, Place> &place,
                 const std::vector<Diagonal> &diagonals, uint32_t outer, std::vector<VertRef> &path) const
  {
    std::unordered_map<uint32_t, std::vector<uint32_t>> across; /* a vertex -> the other ends of its diagonals */
    for (const auto &[a, b] : diagonals) {
      across[a].push_back(b);
      across[b].push_back(a);
    }
    std::vector<uint8_t> seen(loops.size(), 0);
    size_t steps = 0; /* a limit on the search, which could take very long in a face made for that */
    const auto go = [&](const auto &self, uint32_t v, uint32_t holes) -> bool {
      for (const uint32_t u : across[v]) {
        const uint32_t l = place[u].loop;
        if (l == outer) {
          if (path.size() >= 3 && u != path[0].i) {
            path.push_back(VertRef(u));
            return true;
          }
          continue;
        }
        if (seen[l] || l == place[v].loop || holes == 0 || ++steps > 1000000) {
          continue;
        }
        seen[l] = 1;
        path.push_back(VertRef(u));
        for (const uint32_t w : loops[l]) {
          if (w != u && across.count(w)) {
            path.push_back(VertRef(w));
            if (self(self, w, holes - 1)) {
              return true;
            }
            path.pop_back();
          }
        }
        path.pop_back();
        seen[l] = 0;
      }
      return false;
    };
    for (uint32_t holes = 1; holes < loops.size(); holes++) {
      for (const uint32_t s : loops[outer]) {
        path.assign(1, VertRef(s));
        if (across.count(s) && go(go, s, holes)) {
          return true;
        }
      }
    }
    return false;
  }

  /** @p tris shared out to the two faces that the chords of @p path made. */
  bool share(const std::vector<Tri> &tris, const std::vector<VertRef> &path, FaceRef f, FaceRef other,
             std::vector<Tri> (&part)[2]) const
  {
    std::unordered_map<uint64_t, bool> cut;
    for (size_t i = 0; i < path.size(); i += 2) {
      cut[between(path[i].i, path[i + 1].i)] = true;
    }
    std::unordered_map<uint64_t, int> of; /* a directed side -> its triangle */
    const auto directed = [](uint32_t a, uint32_t b) { return (uint64_t(a) << 32) | b; };
    for (int t = 0; t < int(tris.size()); t++) {
      for (int i = 0; i < 3; i++) {
        of[directed(tris[t].from(i), tris[t].to(i))] = t;
      }
    }
    std::vector<uint8_t> taken(tris.size(), 0);
    size_t total = 0;
    for (int side = 0; side < 2; side++) {
      const CoedgeRef c = k_.first_coedge(LoopRef(k_.faces.template get<".f.l">()[(side ? other : f).i]));
      const auto first = of.find(directed(k_.start_vert(c).i, k_.end_vert(c).i));
      if (first == of.end() || taken[first->second]) {
        return false;
      }
      std::vector<int> todo(1, first->second);
      taken[first->second] = 1;
      while (!todo.empty()) {
        const Tri &t = tris[todo.back()];
        todo.pop_back();
        part[side].push_back(t);
        for (int i = 0; i < 3; i++) {
          const auto next = of.find(directed(t.to(i), t.from(i)));
          if (next != of.end() && !taken[next->second] && !cut.count(between(t.from(i), t.to(i)))) {
            taken[next->second] = 1;
            todo.push_back(next->second);
          }
        }
      }
      total += part[side].size();
    }
    return total == tris.size();
  }

  topo::Editor<C> &ed_;
  const topo::Complex<C> &k_;
};

/** Why a cut of a face was refused, in words. */
const char *cut_detail(EditCode c)
{
  switch (c) {
  case EditCode::InclusionOnChord:
    return "a point or a wire on the face is in the way of a cut";
  case EditCode::EdgeExists:
    return "two of its corners that a cut would join have an edge between them already";
  case EditCode::ChainNotSimple:
    return "no cut goes through its holes";
  default:
    return nullptr;
  }
}

template <geom::CoordType C> bool has_curved_edge(const topo::Complex<C> &k, FaceRef f)
{
  bool curved = false;
  k.for_each_loop(f, [&](LoopRef l) {
    k.for_each_coedge(
        l, [&](CoedgeRef c) { curved = curved || !k.edges.template get<".e.curve">()[k.edge_of(c).i].none(); });
  });
  return curved;
}

} // namespace

void name_sources(topo::EditReport &rep, const TriangulateResult &r)
{
  const auto named = [&](uint32_t &row) {
    const auto it = std::lower_bound(r.rows.begin(), r.rows.end(), std::pair<uint32_t, uint32_t>(row, 0));
    if (it != r.rows.end() && it->first == row) {
      row = it->second;
    }
  };
  if (rep.kind == ElemKind::Face) {
    named(rep.index);
  }
  for (topo::ValidationIssue &i : rep.validation.issues) {
    if (i.kind == ElemKind::Face) {
      named(i.index);
    }
    named(i.other_face);
  }
}

template <geom::CoordType C>
EditCode triangulate(topo::Editor<C> &ed, std::span<const FaceRef> faces, TriangulateResult &out)
{
  const topo::Complex<C> &k = ed.complex();
  out = TriangulateResult{};
  const auto refuse = [&](EditCode c, PersistentId id, const char *detail) {
    out = TriangulateResult{};
    out.issue = OpIssue{c, ElemKind::Face, id, detail};
    return c;
  };
  std::vector<uint32_t> rows;
  for (const FaceRef f : faces) {
    if (f.i >= k.faces.capacity() || !k.faces.live(f.i)) {
      return refuse(EditCode::DeadElement, ident::kNoId, "a face isn't live");
    }
    rows.push_back(f.i);
  }
  std::sort(rows.begin(), rows.end());
  if (const auto it = std::adjacent_find(rows.begin(), rows.end()); it != rows.end()) {
    return refuse(EditCode::BadArgument, k.face_id(FaceRef(*it)), "a face is given twice");
  }

  CutScope<C> mode(ed);
  if (const EditCode c = ed.begin("triangulate"); c != EditCode::Ok) {
    return c;
  }
  topo::Skeleton<C> sk(k);
  topo::FaceTess<C> tess;
  std::vector<geom::Triangle> tris;
  std::vector<Tri> by_row;
  std::vector<FaceRef> kept; /* pieces of faces whose surface doesn't change */
  Cutter<C> cutter(ed);
  for (const FaceRef f : faces) {
    const PersistentId id = k.face_id(f);
    EditCode c = EditCode::Ok;
    const char *detail = nullptr;
    if (!k.faces.template get<".f.surface">()[f.i].none()) {
      c = EditCode::SurfacedFace, detail = "the face has a curved surface";
    }
    else if (has_curved_edge(k, f)) {
      c = EditCode::CurvedEdge, detail = "the face has a curved edge";
    }
    else if (const topo::TessStatus st = tess.build(k, f, sk); st != topo::TessStatus::Ok) {
      c = EditCode::NotProjectable, detail = topo::tess_status_name(st);
    }
    if (c == EditCode::Ok && tess.points().pts.size() > 3) {
      const bool bent = topo::face_is_bent<C>(k, f, sk), exact = k.face_proj_axis(f) < 0;
      tris.assign(tess.triangles().begin(), tess.triangles().end());
      if (!bent) {
        set_diagonals(tess, tris);
      }
      by_row.clear();
      for (const geom::Triangle &t : tris) {
        const geom::Triangle v = tess.ids(t);
        by_row.push_back({{v[0], v[1], v[2]}});
      }
      cutter.done.clear();
      c = cutter.cut(f, by_row);
      detail = cut_detail(c) ? cut_detail(c) : ed.report().detail;
      for (const FaceRef t : cutter.done) {
        out.face_ids.append(k.face_id(t));
        out.source_ids.append(id);
        out.rows.emplace_back(t.i, f.i);
        if (bent || exact) {
          kept.push_back(t);
        }
      }
    }
    if (c != EditCode::Ok) {
      ed.rollback();
      return refuse(c, id, detail);
    }
  }
  std::sort(out.rows.begin(), out.rows.end());
  ed.surface_kept({kept.data(), kept.size()});
  if (const EditCode c = ed.commit(); c != EditCode::Ok) {
    /* the validation's, at the outermost commit, which rolled back */
    topo::EditReport rep = ed.report();
    name_sources(rep, out);
    out = TriangulateResult{};
    out.issue = issue_of(k, c, rep);
    return c;
  }
  return EditCode::Ok;
}

template <geom::CoordType C>
EditCode set_positions_split(topo::Editor<C> &ed, std::span<const VertRef> verts,
                             std::span<const typename topo::Editor<C>::Point> positions, TriangulateResult &out)
{
  using Point = typename topo::Editor<C>::Point;
  const topo::Complex<C> &k = ed.complex();
  out = TriangulateResult{};
  /* the faces that the move bends. What isn't valid here, set_positions refuses */
  std::unordered_map<uint32_t, Point> to;
  std::vector<uint32_t> near;
  for (size_t i = 0; i < verts.size() && i < positions.size(); i++) {
    Point p = positions[i];
    if (verts[i].i < k.verts.capacity() && k.verts.live(verts[i].i) && geom::to_input<C>(p)) {
      to[verts[i].i] = p;
      k.for_each_edge_at(verts[i], [&](topo::EdgeRef e) {
        k.for_each_radial(e, [&](CoedgeRef c) { near.push_back(k.face_of(c).i); });
      });
    }
  }
  std::sort(near.begin(), near.end());
  near.erase(std::unique(near.begin(), near.end()), near.end());
  std::vector<FaceRef> bent;
  topo::FacePoints<C> fp;
  for (const uint32_t f : near) {
    if (!fp.gather(k, FaceRef(f)) || fp.pts.size() <= 3 || !k.faces.template get<".f.surface">()[f].none()) {
      continue;
    }
    for (size_t i = 0; i < fp.pts.size(); i++) {
      if (const auto it = to.find(fp.ids[i]); it != to.end()) {
        fp.pts[i] = it->second;
      }
    }
    bool degenerate = false;
    if (!topo::face_points_planar<C>(fp.view(), &degenerate) && !degenerate &&
        !topo::face_flat_enough<C>(fp.view(), fp.view()))
    {
      bent.push_back(FaceRef(f));
    }
  }

  OnCommitScope<C> mode(ed);
  if (const EditCode c = ed.begin("set positions"); c != EditCode::Ok) {
    return c;
  }
  if (const EditCode c = triangulate<C>(ed, {bent.data(), bent.size()}, out); c != EditCode::Ok) {
    ed.rollback();
    return c;
  }
  EditCode c = ed.set_positions(verts, positions);
  topo::EditReport rep = ed.report();
  if (c == EditCode::Ok) {
    c = ed.commit();
    rep = ed.report();
  }
  else {
    ed.rollback();
  }
  if (c != EditCode::Ok) {
    name_sources(rep, out);
    out = TriangulateResult{};
    out.issue = issue_of(k, c, rep);
  }
  return c;
}

template EditCode triangulate<double>(topo::Editor<double> &, std::span<const FaceRef>, TriangulateResult &);
template EditCode set_positions_split<double>(topo::Editor<double> &, std::span<const VertRef>,
                                              std::span<const topo::Editor<double>::Point>, TriangulateResult &);

} // namespace ubertopo::ops
