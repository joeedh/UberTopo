#include "ubertopo/ops/bands.h"

#include <algorithm>

#include "ubertopo/ops/bands_find.h"
#include "ubertopo/ops/bands_planes.h"
#include "ubertopo/ops/op_support.h"
#include "ubertopo/topo/face_geom.h"
#include "ubertopo/topo/face_tess.h"

namespace ubertopo::ops {

using ident::ElemKind;
using ident::PersistentId;
using topo::CoedgeRef;
using topo::EdgeRef;
using topo::EditCode;
using topo::FaceRef;
using topo::VertRef;

namespace {

using namespace bands_detail;

/** Why the editor refused a step, in words; null leaves the editor's own. */
const char *step_detail(EditCode c)
{
  switch (c) {
  case EditCode::InclusionOnChord:
    return "a point or a wire on the face lies on a cut";
  case EditCode::EdgeExists:
    return "a wire lies on a cut";
  case EditCode::NonPlanarFace:
    return "a band of the face isn't flat enough; use fewer bands, or split this face into triangles first";
  case EditCode::SurfacedFace:
    return "a cut crosses the edge of a face with a curved surface";
  case EditCode::NotOnEdge:
    return "the coordinates can't hold a new corner on this edge exactly";
  default:
    return nullptr;
  }
}

/** One call: the levels of the corners, and the steps in the order they run. */
template <geom::CoordType C> class BandCutter {
public:
  BandCutter(topo::Editor<C> &ed, std::span<const FaceRef> faces, CutBandsResult &out)
      : ed_(ed), k_(ed.complex()), faces_(faces), out_(out)
  {
  }

  /** Reads the faces and works out the cuts. Changes nothing. */
  EditCode plan(const BandCuts &cuts);
  /** Whether plan() found something to cut. */
  bool any() const
  {
    return !crossed_.empty();
  }
  /** Gives every edge that a cut crosses its corners there. */
  EditCode split_edges();
  /** Divides the faces. */
  EditCode split_faces();
  /** Fills in the lists of the result. */
  void finish();

private:
  /** A face and the lowest and highest level of its corners. */
  struct Span {
    uint32_t face, lo, hi;
  };
  struct Piece {
    uint32_t source; /* the place in crossed_ */
    uint32_t band;
    PersistentId id;
    uint32_t row;
  };

  EditCode refuse(EditCode c, ElemKind kind, PersistentId id, const char *detail)
  {
    out_.pieces.issue = OpIssue{c, kind, id, detail};
    return c;
  }
  EditCode refuse(std::string message)
  {
    out_.message = std::move(message);
    return refuse(EditCode::BadArgument, ElemKind::Face, ident::kNoId, nullptr);
  }
  /** The editor's refusal of a step on @p source, named by what existed before the cuts if it can be. */
  EditCode step_failed(EditCode c, PersistentId source)
  {
    const topo::EditReport &rep = ed_.report();
    OpIssue i = issue_of(k_, c, rep);
    i.detail = step_detail(c) ? step_detail(c) : rep.detail;
    if (source != ident::kNoId && !(c == EditCode::InclusionOnChord || c == EditCode::EdgeExists)) {
      i.kind = ElemKind::Face, i.id = source;
    }
    out_.pieces.issue = i;
    return c;
  }
  EditCode check_face(FaceRef f, topo::Skeleton<C> &sk);
  void set_level(VertRef v, uint32_t level)
  {
    if (v.i >= level_.size()) {
      level_.resize(size_t(v.i) + 1, 0);
    }
    level_[v.i] = level;
  }

  topo::Editor<C> &ed_;
  const topo::Complex<C> &k_;
  std::span<const FaceRef> faces_;
  CutBandsResult &out_;
  Along along_;
  Planes planes_;
  std::vector<uint32_t> level_; /* by vertex row */
  std::vector<Span> crossed_;   /* the faces that a cut crosses */
  std::vector<PersistentId> source_ids_;
  std::vector<Piece> pieces_;
};

template <geom::CoordType C> EditCode BandCutter<C>::plan(const BandCuts &cuts)
{
  if (faces_.empty()) {
    return refuse("no faces to cut");
  }
  std::vector<uint32_t> rows;
  for (const FaceRef f : faces_) {
    if (f.i >= k_.faces.capacity() || !k_.faces.live(f.i)) {
      return refuse(EditCode::DeadElement, ElemKind::Face, ident::kNoId, "a face isn't live");
    }
    rows.push_back(f.i);
  }
  std::sort(rows.begin(), rows.end());
  if (const auto it = std::adjacent_find(rows.begin(), rows.end()); it != rows.end()) {
    return refuse(EditCode::BadArgument, ElemKind::Face, k_.face_id(FaceRef(*it)), "a face is given twice");
  }

  if (!along_.set(cuts.along)) {
    return refuse("`along` has no length");
  }
  if (!topo::kFlatTolerance<C> && along_.axis < 0) {
    return refuse("a mesh with float or quantized coordinates can only be cut square to an axis: a slanted cut has "
                  "almost no corners that such coordinates can hold");
  }
  if (!cuts.at.empty() && (cuts.count || cuts.from || cuts.to)) {
    return refuse("`at` can't be combined with `count`, `from` or `to`");
  }
  if (cuts.at.empty() && !cuts.count) {
    return refuse("give `count`, the number of bands, or `at`, a list of places");
  }
  for (const double p : cuts.at) {
    if (!std::isfinite(p)) {
      return refuse("a place in `at` isn't a finite number");
    }
  }
  if (!std::isfinite(cuts.from.value_or(0)) || !std::isfinite(cuts.to.value_or(0))) {
    return refuse("`from` and `to` must be finite numbers");
  }

  /* how far the faces reach; a curved edge can reach further than its ends */
  topo::Skeleton<C> sk(k_);
  topo::FacePoints<C> fp;
  double lo = std::numeric_limits<double>::infinity(), hi = -lo, largest = 0;
  for (const FaceRef f : faces_) {
    fp.gather(k_, f, sk);
    for (const auto &q : fp.pts) {
      const double3 p = geom::to_double3<C>(q);
      const double h = along_.height(p);
      lo = std::min(lo, h);
      hi = std::max(hi, h);
      largest = std::max({largest, std::fabs(p[0]), std::fabs(p[1]), std::fabs(p[2])});
    }
  }
  out_.reach[0] = lo;
  out_.reach[1] = hi;
  if (std::string wrong = planes_.template set<C>(cuts, along_, lo, hi, largest); !wrong.empty()) {
    return refuse(std::move(wrong));
  }

  /* the levels, the faces that a cut crosses, and the cuts that met one */
  const uint32_t ends[2] = {planes_.level(lo), planes_.level(hi)};
  std::vector<uint8_t> met(planes_.at.size(), 0);
  for (const FaceRef f : faces_) {
    fp.gather(k_, f, sk);
    Span s{f.i, UINT32_MAX, 0};
    for (size_t i = 0; i < fp.pts.size(); i++) {
      const uint32_t level = planes_.level(along_.height(geom::to_double3<C>(fp.pts[i])));
      if (fp.ids[i] < k_.verts.capacity()) {
        set_level(VertRef(fp.ids[i]), level);
      }
      s.lo = std::min(s.lo, level);
      s.hi = std::max(s.hi, level);
      if (on_cut(level) && level != ends[0] && level != ends[1]) {
        met[level / 2] = 1;
      }
    }
    for (uint32_t c = s.lo + 1 + (s.lo & 1); c < s.hi; c += 2) { /* the cuts between them */
      met[c / 2] = 1;
    }
    if (cut_between(s.lo, s.hi)) {
      crossed_.push_back(s);
      source_ids_.push_back(k_.face_id(f));
      if (const EditCode c = check_face(f, sk); c != EditCode::Ok) {
        return c;
      }
    }
  }
  out_.cuts = uint32_t(std::count(met.begin(), met.end(), 1));
  if (out_.cuts == 0) {
    return refuse("no cut meets these faces; along this direction the faces reach from " + number(lo) + " to " +
                  number(hi));
  }
  return EditCode::Ok;
}

template <geom::CoordType C> EditCode BandCutter<C>::check_face(FaceRef f, topo::Skeleton<C> &sk)
{
  if (!k_.faces.template get<".f.surface">()[f.i].none()) {
    return refuse(EditCode::SurfacedFace, ElemKind::Face, k_.face_id(f), "the face has a curved surface");
  }
  PersistentId curved = ident::kNoId;
  k_.for_each_loop(f, [&](topo::LoopRef l) {
    k_.for_each_coedge(l, [&](CoedgeRef c) {
      const EdgeRef e = k_.edge_of(c);
      if (!k_.edges.template get<".e.curve">()[e.i].none() && (curved == ident::kNoId || k_.edge_id(e) < curved)) {
        curved = k_.edge_id(e);
      }
    });
  });
  if (curved != ident::kNoId) {
    return refuse(EditCode::CurvedEdge, ElemKind::Edge, curved, "a face that a cut crosses has a curved edge");
  }
  if (topo::face_is_bent<C>(k_, f, sk)) {
    return refuse(EditCode::NonPlanarFace, ElemKind::Face, k_.face_id(f),
                  "the face is bent; split it into triangles first");
  }
  return EditCode::Ok;
}

template <geom::CoordType C> EditCode BandCutter<C>::split_edges()
{
  std::vector<uint32_t> edges;
  for (const Span &s : crossed_) {
    k_.for_each_loop(FaceRef(s.face), [&](topo::LoopRef l) {
      k_.for_each_coedge(l, [&](CoedgeRef c) { edges.push_back(k_.edge_of(c).i); });
    });
  }
  std::sort(edges.begin(), edges.end());
  edges.erase(std::unique(edges.begin(), edges.end()), edges.end());

  std::vector<topo::EdgeCut> cuts;
  std::vector<uint32_t> levels;
  for (const uint32_t e : edges) {
    const auto vs = k_.edge_verts(EdgeRef(e));
    const uint32_t la = level_[vs[0].i], lb = level_[vs[1].i], lo = std::min(la, lb), hi = std::max(la, lb);
    const double a = along_.height(geom::to_double3<C>(k_.pos(vs[0])));
    const double b = along_.height(geom::to_double3<C>(k_.pos(vs[1])));
    const size_t first = cuts.size();
    for (uint32_t c = lo + 1 + (lo & 1); c < hi; c += 2) {
      const double p = planes_.at[c / 2];
      topo::EdgeCut cut{EdgeRef(e), (p - a) / (b - a)};
      if (along_.axis >= 0) {
        cut.axis = along_.axis;
        cut.at = p * along_.n[along_.axis];
      }
      cuts.push_back(cut);
      levels.push_back(c);
    }
    if (lb < la) { /* the fractions have to rise */
      std::reverse(cuts.begin() + first, cuts.end());
      std::reverse(levels.begin() + first, levels.end());
    }
  }
  if (cuts.empty()) {
    return EditCode::Ok;
  }
  litestl::util::Vector<VertRef> made;
  if (const EditCode c = ed_.split_edges(cuts, &made); c != EditCode::Ok) {
    return step_failed(c, ident::kNoId);
  }
  for (size_t i = 0; i < levels.size(); i++) {
    set_level(made[i], levels[i]);
    out_.vert_ids.append(k_.vert_id(made[i]));
  }
  return EditCode::Ok;
}

template <geom::CoordType C> EditCode BandCutter<C>::split_faces()
{
  struct Work {
    uint32_t face, source;
  };
  /* A list, not a recursion: a face can need thousands of steps. All faces are halved before any is quartered: where
   * each split sorts its cycles (cut_sorting_once), it looks at the whole neighbors, which are small sooner this way. */
  std::vector<Work> work;
  topo::FacePoints<C> fp;
  std::vector<uint32_t> level, path;
  std::vector<PersistentId> ids;
  std::vector<VertRef> verts;
  for (uint32_t s = 0; s < crossed_.size(); s++) {
    work.push_back({crossed_[s].face, s});
  }
  for (size_t at = 0; at < work.size(); at++) {
    const Work w = work[at];
    const FaceRef f(w.face);
    fp.gather(k_, f);
    level.clear();
    ids.clear();
    for (const uint32_t v : fp.ids) {
      level.push_back(level_[v]);
      ids.push_back(k_.vert_id(VertRef(v)));
    }
    const FaceView<C> view{fp.view(), level, ids};
    const Found found = PathFinder<C>(view, along_.n).find(path);
    if (found == Found::Stuck) {
      return refuse(EditCode::ChainNotSimple, ElemKind::Face, source_ids_[w.source],
                    "no way was found to cut round its holes; split this face into triangles first");
    }
    if (found == Found::Nothing) {
      const uint32_t lowest = *std::min_element(level.begin(), level.end());
      pieces_.push_back({w.source, lowest, k_.face_id(f), w.face});
      continue;
    }
    verts.clear();
    for (const uint32_t i : path) {
      verts.push_back(VertRef(fp.ids[i]));
    }
    FaceRef other;
    const EditCode c = verts.size() == 2 ? ed_.split_face(f, verts[0], verts[1], &other) :
                                           ed_.connect_loops(f, {verts.data(), verts.size()}, &other);
    if (c != EditCode::Ok) {
      return step_failed(c, source_ids_[w.source]);
    }
    work.push_back({f.i, w.source});
    work.push_back({other.i, w.source});
  }
  return EditCode::Ok;
}

template <geom::CoordType C> void BandCutter<C>::finish()
{
  std::sort(pieces_.begin(), pieces_.end(), [](const Piece &x, const Piece &y) {
    return std::tie(x.source, x.band, x.id) < std::tie(y.source, y.band, y.id);
  });
  for (const Piece &p : pieces_) {
    out_.pieces.face_ids.append(p.id);
    out_.pieces.source_ids.append(source_ids_[p.source]);
    out_.pieces.rows.emplace_back(p.row, crossed_[p.source].face);
  }
  std::sort(out_.pieces.rows.begin(), out_.pieces.rows.end());
}

/* cut_bands for cut_sorting_once */
template <geom::CoordType C>
EditCode cut_once(topo::Editor<C> &ed, std::span<const FaceRef> faces, const BandCuts &cuts, CutBandsResult &out,
                  bool &again)
{
  out = CutBandsResult{};
  const auto refused = [&](EditCode c) { /* only why, and how far the faces reach */
    CutBandsResult why;
    why.pieces.issue = out.pieces.issue;
    why.message = std::move(out.message);
    why.reach[0] = out.reach[0];
    why.reach[1] = out.reach[1];
    out = std::move(why);
    return c;
  };
  BandCutter<C> cutter(ed, faces, out);
  if (const EditCode c = cutter.plan(cuts); c != EditCode::Ok) {
    return refused(c);
  }
  if (!cutter.any()) {
    return EditCode::Ok;
  }
  OnCommitScope<C> mode(ed);
  if (const EditCode c = ed.begin("cut bands"); c != EditCode::Ok) {
    out.pieces.issue.code = c;
    return refused(c);
  }
  EditCode c = cutter.split_edges();
  c = c == EditCode::Ok ? cutter.split_faces() : c;
  again = ed.sort_cycles() != EditCode::Ok;
  if (again || c != EditCode::Ok) {
    ed.rollback();
    return refused(c);
  }
  cutter.finish();
  if (c = ed.commit(); c != EditCode::Ok) {
    /* the validation's, at the outermost commit, which rolled back */
    topo::EditReport rep = ed.report();
    name_sources(rep, out.pieces);
    out.pieces.issue = issue_of(ed.complex(), c, rep);
    return refused(c);
  }
  return EditCode::Ok;
}

} // namespace

template <geom::CoordType C>
EditCode cut_bands(topo::Editor<C> &ed, std::span<const FaceRef> faces, const BandCuts &cuts, CutBandsResult &out)
{
  return cut_sorting_once(ed, [&](bool &again) { return cut_once(ed, faces, cuts, out, again); });
}

template EditCode cut_bands<double>(topo::Editor<double> &, std::span<const FaceRef>, const BandCuts &,
                                    CutBandsResult &);
template EditCode cut_bands<float>(topo::Editor<float> &, std::span<const FaceRef>, const BandCuts &,
                                   CutBandsResult &);
template EditCode cut_bands<geom::Lattice>(topo::Editor<geom::Lattice> &, std::span<const FaceRef>, const BandCuts &,
                                           CutBandsResult &);

} // namespace ubertopo::ops
