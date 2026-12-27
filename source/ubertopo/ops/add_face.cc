#include "ubertopo/ops/add_face.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "ubertopo/ops/op_support.h"
#include "ubertopo/topo/face_geom.h"

namespace ubertopo::ops {

using ident::ElemKind;
using ident::PersistentId;
using topo::CoedgeRef;
using topo::EdgeRef;
using topo::EditCode;
using topo::FaceRef;
using topo::Grp;
using topo::VertRef;

PersistentId added_face_id(std::string_view seed, std::span<const PersistentId> corners)
{
  std::vector<PersistentId> sorted(corners.begin(), corners.end());
  std::sort(sorted.begin(), sorted.end());
  ident::Hasher128 h(ident::tag::GeneratorEmit);
  for (const PersistentId &id : sorted) {
    ident::detail::put(h, id);
  }
  return ident::derive(ident::tag::GeneratorEmit, std::string_view("ubertopo.complex.addFace"), seed, h.finish());
}

namespace {

/* The corners as loops one after another, and their positions. */
template <geom::CoordType C> struct Outline {
  std::vector<VertRef> verts;
  std::vector<uint32_t> sizes, start; /* start: sizes.size() + 1 entries */
  std::vector<geom::Point<C>> pts;

  Outline(const topo::Complex<C> &k, std::span<const VertRef> vs, std::span<const uint32_t> loop_sizes)
      : verts(vs.begin(), vs.end()), sizes(loop_sizes.begin(), loop_sizes.end()), start{0}
  {
    for (const uint32_t m : sizes) {
      start.push_back(start.back() + m);
    }
    for (const VertRef v : verts) {
      pts.push_back(k.pos(v));
    }
  }
  geom::PolyView<C> view() const
  {
    return {std::span<const geom::Point<C>>(pts.data(), pts.size()), std::span<const uint32_t>(start.data(), start.size())};
  }
  void reverse(size_t loop)
  {
    std::reverse(verts.begin() + start[loop], verts.begin() + start[loop + 1]);
    std::reverse(pts.begin() + start[loop], pts.begin() + start[loop + 1]);
  }
  /* f(from, to) for each side */
  template <typename F> void for_each_side(F &&f) const
  {
    for (size_t l = 0; l < sizes.size(); l++) {
      for (uint32_t j = 0; j < sizes[l]; j++) {
        f(verts[start[l] + j], verts[start[l] + (j + 1) % sizes[l]]);
      }
    }
  }
  /* loop l goes first */
  void put_first(uint32_t l)
  {
    std::rotate(verts.begin(), verts.begin() + start[l], verts.begin() + start[l + 1]);
    std::rotate(pts.begin(), pts.begin() + start[l], pts.begin() + start[l + 1]);
    std::rotate(sizes.begin(), sizes.begin() + l, sizes.begin() + l + 1);
    for (size_t i = 0; i < sizes.size(); i++) {
      start[i + 1] = start[i] + sizes[i];
    }
  }
  /* the outer loop first, and the holes against it */
  void order_loops()
  {
    const int axis = sizes.size() > 1 ? geom::project_axis<C>(view()) : -1;
    if (axis < 0) {
      return;
    }
    put_first(geom::outer_loop_proj<C>(view(), axis));
    const int so = geom::loop_orientation_proj<C>(view().loop(0), axis);
    for (uint32_t l = 1; l < sizes.size(); l++) {
      if (geom::loop_orientation_proj<C>(view().loop(l), axis) == so) {
        reverse(l);
      }
    }
  }
  /* the first corner that isn't in the plane of most others, which three corners in a row span: the first 64 are tried */
  size_t off_plane() const
  {
    if constexpr (topo::kFlatTolerance<C>) {
      /* a corner of a rectangle can be off the plane of the other three by 4 tolerances */
      const double most = 4 * topo::points_flatness(places()).tolerance;
      const size_t i = most > 0 ? most_off([&](size_t t, size_t x) {
        const geom::Point<C> three[3] = {pts[t], pts[(t + 1) % pts.size()], pts[(t + 2) % pts.size()]};
        const uint32_t off[2] = {0, 3};
        const topo::FaceFlatness plane = topo::face_flatness<C>(geom::PolyView<C>{three, off});
        return !plane.known || std::fabs(plane.height(geom::to_double3<C>(pts[x]))) > most;
      }) : pts.size();
      if (i < pts.size()) {
        return i;
      }
    }
    const size_t i = most_off([&](size_t t, size_t x) {
      return geom::CoordTraits<C>::orient3d(pts[t], pts[(t + 1) % pts.size()], pts[(t + 2) % pts.size()], pts[x]) != 0;
    });
    return i < pts.size() ? i : 0;
  }
  std::vector<litestl::math::double3> places() const
  {
    std::vector<litestl::math::double3> out;
    for (const geom::Point<C> &p : pts) {
      out.push_back(geom::to_double3<C>(p));
    }
    return out;
  }
  /* the corners are in one plane, except for rounding: if they make no face, their order is wrong */
  bool flat() const
  {
    return topo::kFlatTolerance<C> && topo::points_flatness(places()).flat();
  }
  /* off_plane(), where is_off(t, x) says whether corner x is off the plane of corners t to t + 2; pts.size(): there is none */
  template <typename F> size_t most_off(F &&is_off) const
  {
    const size_t n = pts.size();
    size_t found = n, least = n;
    for (size_t t = 0; t < std::min<size_t>(n, 64); t++) {
      size_t off = 0, first = 0;
      for (size_t i = 0; i < n && off < least; i++) {
        if (is_off(t, i)) {
          first = off++ ? first : i;
        }
      }
      if (off > 0 && off < least) { /* 0: the three are on one line */
        found = first, least = off;
      }
    }
    return found;
  }
  /* the first corner of a loop whose corners are on one line; NONE if there is no such loop */
  uint32_t on_a_line() const
  {
    for (uint32_t l = 0; l < sizes.size(); l++) {
      const uint32_t off[2] = {0, sizes[l]};
      geom::Point<C> p[3];
      if (!topo::face_base_triple<C>({std::span<const geom::Point<C>>(pts.data() + start[l], sizes[l]), off}, p)) {
        return start[l];
      }
    }
    return topo::NONE;
  }
};

/* The face whose edges are exactly the outline's sides, if there is one. */
template <geom::CoordType C> FaceRef same_face(topo::Editor<C> &ed, const Outline<C> &o)
{
  const topo::Complex<C> &k = ed.complex();
  FaceRef found;
  const EdgeRef first = ed.find_edge(o.verts[0], o.verts[1]);
  if (!first) {
    return found;
  }
  k.for_each_radial(first, [&](CoedgeRef c) {
    const FaceRef f = k.face_of(c);
    size_t corners = 0;
    k.for_each_loop(f, [&](topo::LoopRef l) { corners += k.loop_size(l); });
    bool all = corners == o.verts.size();
    o.for_each_side([&](VertRef a, VertRef b) {
      const EdgeRef e = all ? ed.find_edge(a, b) : EdgeRef();
      bool on = false;
      if (e) {
        k.for_each_radial(e, [&](CoedgeRef x) { on = on || k.face_of(x) == f; });
      }
      all = on;
    });
    found = all ? f : found;
  });
  return found;
}

} // namespace

template <geom::CoordType C>
OpIssue commit_issue(const topo::Complex<C> &k, EditCode c, const topo::EditReport &rep, VertRef corner)
{
  OpIssue out = issue_of(k, c, rep);
  if (out.id == ident::kNoId) {
    out.kind = ElemKind::Vertex, out.id = k.vert_id(corner);
    if (c == EditCode::Invalid && rep.validation.issues.size()) {
      out.detail = topo::validate_code_text(rep.validation.issues[0].code);
    }
  }
  return out;
}

template <geom::CoordType C>
EditCode add_face(topo::Editor<C> &ed,
                  std::span<const VertRef> verts,
                  std::span<const uint32_t> loop_sizes,
                  std::string_view seed,
                  AddFaceResult &out)
{
  const topo::Complex<C> &k = ed.complex();
  out = AddFaceResult{};
  const auto refuse = [&](EditCode c, ElemKind kind, PersistentId id, const char *detail) {
    out.issue = OpIssue{c, kind, id, detail};
    return c;
  };
  size_t total = 0;
  for (const uint32_t m : loop_sizes) {
    total += m;
  }
  for (const VertRef v : verts) {
    if (v.i >= k.verts.capacity() || !k.verts.live(v.i)) {
      return refuse(EditCode::DeadElement, ElemKind::Vertex, ident::kNoId, "a corner isn't live");
    }
  }
  if (verts.empty() || loop_sizes.empty() || total != verts.size()) {
    return refuse(EditCode::BadArgument, ElemKind::Face, ident::kNoId, "the loops don't add up to the corners");
  }
  size_t at = 0;
  for (const uint32_t m : loop_sizes) {
    if (m < 3) {
      return refuse(EditCode::BadLoop, ElemKind::Vertex, k.vert_id(verts[std::min(at, verts.size() - 1)]),
                    "a loop needs 3 corners or more");
    }
    at += m;
  }
  std::vector<VertRef> sorted(verts.begin(), verts.end());
  std::sort(sorted.begin(), sorted.end(), [](VertRef a, VertRef b) { return a.i < b.i; });
  for (size_t i = 1; i < sorted.size(); i++) {
    if (sorted[i] == sorted[i - 1]) {
      return refuse(EditCode::BadLoop, ElemKind::Vertex, k.vert_id(sorted[i]), "a face has each corner once");
    }
  }
  Outline<C> o(k, verts, loop_sizes);
  if (const FaceRef f = same_face(ed, o)) {
    return refuse(EditCode::RadialTie, ElemKind::Face, k.face_id(f), "this face lies there already");
  }
  std::vector<PersistentId> ids;
  for (const VertRef v : verts) {
    ids.push_back(k.vert_id(v));
  }
  out.face = added_face_id(seed, std::span<const PersistentId>(ids.data(), ids.size()));
  if (ed.find_id(Grp::Faces, out.face).count != 0) {
    return refuse(EditCode::DuplicateId, ElemKind::Face, out.face,
                  "a face made from these corners before has the key: give another seed");
  }

  const Outline<C> given = o; /* refusals name corners in the caller's order */
  o.order_loops();
  int same = 0;
  o.for_each_side([&](VertRef a, VertRef b) {
    const EdgeRef e = ed.find_edge(a, b);
    const CoedgeRef c = e ? k.edge_coedge(e) : CoedgeRef();
    if (c && k.radial_next(c) == c) {
      same += k.start_vert(c) == a ? 1 : -1;
    }
  });
  out.turned = same > 0;
  for (size_t l = 0; out.turned && l < o.sizes.size(); l++) {
    o.reverse(l);
  }

  OnCommitScope<C> mode(ed);
  if (const EditCode c = ed.begin("add face"); c != EditCode::Ok) {
    return c;
  }
  const auto fail = [&](EditCode c) {
    const topo::EditReport rep = ed.report();
    ed.rollback();
    out.issue = issue_of(k, c, rep);
    const auto corner = [&](size_t i, const char *detail) {
      out.issue = OpIssue{c, ElemKind::Vertex, k.vert_id(given.verts[i]), detail};
    };
    const auto crosses = [&] {
      if (const uint32_t i = given.on_a_line(); i != topo::NONE) {
        corner(i, "the corners of the loop that starts here are on one line");
      }
      else {
        corner(0, "the outline crosses itself, or two corners in a row are at one place: give the corners in order round "
                  "the face, and as further loops only holes inside it");
      }
    };
    switch (c) {
      case EditCode::NonPlanarFace:
        if (given.flat()) {
          crosses();
          break;
        }
        corner(given.off_plane(), "this corner isn't in the plane of the others: close the hole with several faces, such as "
                              "triangles, which may have sides between any two corners");
        break;
      case EditCode::NotProjectable:
        if (given.flat()) {
          crosses();
          break;
        }
        corner(given.off_plane(), "the corners aren't in one plane, and the outline crosses itself from every side: use "
                              "several faces");
        break;
      case EditCode::DegenerateLoop:
        crosses();
        break;
      case EditCode::HoleOrientation:
        corner(0, "the loops don't lie inside one outer loop");
        break;
      case EditCode::RadialTie:
        out.issue.detail = "another face leaves this edge in the same direction, so the two would overlap";
        break;
      case EditCode::ContainedElement:
        out.issue.detail = "it is embedded in a face or a space";
        break;
      default:
        break;
    }
    if (out.issue.id == ident::kNoId) {
      out.issue.kind = ElemKind::Vertex, out.issue.id = k.vert_id(given.verts[0]);
    }
    return c;
  };
  EditCode made = EditCode::Ok;
  o.for_each_side([&](VertRef a, VertRef b) {
    if (made == EditCode::Ok && !ed.find_edge(a, b)) {
      made = ed.make_edge(a, b);
    }
  });
  if (made != EditCode::Ok) {
    return fail(made);
  }
  if (const EditCode c = ed.make_face(std::span<const VertRef>(o.verts.data(), o.verts.size()),
                                      std::span<const uint32_t>(o.sizes.data(), o.sizes.size()), out.face);
      c != EditCode::Ok)
  {
    return fail(c);
  }
  if (const EditCode c = ed.commit(); c != EditCode::Ok) {
    /* the validation's, at the outermost commit, which rolled back */
    out.issue = commit_issue(k, c, ed.report(), given.verts[0]);
    return c;
  }
  return EditCode::Ok;
}

template OpIssue commit_issue<double>(const topo::Complex<double> &, EditCode, const topo::EditReport &, VertRef);
template EditCode add_face<double>(topo::Editor<double> &,
                                   std::span<const VertRef>,
                                   std::span<const uint32_t>,
                                   std::string_view,
                                   AddFaceResult &);

} // namespace ubertopo::ops
