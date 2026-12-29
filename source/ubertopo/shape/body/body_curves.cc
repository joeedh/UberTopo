#include "ubertopo/shape/body/body_curves.h"

#include "ubertopo/curves/pcurve.h"
#include "ubertopo/curves/surface.h"
#include "ubertopo/topo/curve_geom.h"
#include "ubertopo/topo/validate.h"

#include "litestl/util/map.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::shape {

using curves::Segment2;
using ident::PersistentId;
using litestl::attr::PoolRef;
using litestl::attr::PoolStore;
using litestl::math::double2;
using topo::CoedgeRef;
using topo::EdgeRef;
using topo::FaceRef;
using topo::LoopRef;
using Complex = topo::Complex<geom::Lattice>;

/* ---- What has curves ---- */

bool has_curved_faces(const Body &body)
{
  const Complex &k = body.k;
  bool found = false;
  k.faces.for_each_live([&](uint32_t i) { found = found || !k.faces.get<".f.surface">()[i].none(); });
  k.edges.for_each_live([&](uint32_t i) {
    const bool bends = !k.edges.get<".e.curve">()[i].none() || k.edges.get<".e.tol">()[i] != 0;
    found = found || (bends && !k.edge_coedge(EdgeRef(i)).is_none());
  });
  return found;
}

bool states_curves(const BodyParts &parts)
{
  return parts.edges.size() > 0 || parts.lines.size() > 0 || parts.skeleton_tolerance != 0 ||
         parts.edge_tolerance != 0 ||
         std::any_of(parts.faces.begin(), parts.faces.end(),
                     [](const BodyParts::Face &face) { return !face.surface.none() || face.reversed; });
}

/* ---- Into the complex ---- */

static bool fail(BodyFault &fault, const char *text)
{
  fault.kind = BodyFault::Kind::Other;
  fault.text = text;
  return false;
}
static bool fail(BodyFault &fault, uint32_t face, const char *text)
{
  fault.kind = BodyFault::Kind::Face;
  fault.faces.append(face);
  fault.text = text;
  return false;
}

/* The same line from its other end. The numbers of its ends stay as they are. */
static PoolRef turned_line(PoolStore &store, PoolRef line)
{
  const Segment2 *from = store.try_get<curves::Segment2Pool>(line);
  Segment2 to;
  if (!from || Segment2::make(from->p[2], from->p[3], from->p[0], from->p[1], to)) {
    return line; /* a graph has no direction */
  }
  return store.intern<curves::Segment2Pool>(curves::pool_id(curves::segment2_kind()), to);
}

static uint64_t pair_key(uint32_t a, uint32_t b)
{
  return uint64_t(std::min(a, b)) << 32 | std::max(a, b);
}

/* The place in BodyParts::vertices, by vertex of the complex. */
static Vector<uint32_t> vertex_places(const Complex &k, const BodyParts &parts)
{
  litestl::util::Map<PersistentId, uint32_t> place;
  place.reserve(parts.vertices.size());
  for (uint32_t i = 0; i < parts.vertices.size(); i++) {
    place.add(parts.vertices[i].id, i);
  }
  Vector<uint32_t> out;
  out.resize(k.verts.capacity());
  k.verts.for_each_live([&](uint32_t v) { out[v] = place.lookup(k.vert_id(topo::VertRef(v))); });
  return out;
}

/* False for a tolerance that isn't one. 0 means that nobody stated it, and @p out stays. */
static bool take_tolerance(double stated, double &out)
{
  if (!std::isfinite(stated) || stated < 0) {
    return false;
  }
  out = stated > 0 ? stated : out;
  return true;
}

static bool set_edges(Complex &k, const BodyParts &parts, const Vector<uint32_t> &place, double most, BodyFault &fault)
{
  litestl::util::Map<uint64_t, uint32_t> at;
  at.reserve(parts.edges.size());
  for (uint32_t i = 0; i < parts.edges.size(); i++) {
    const BodyParts::Edge &edge = parts.edges[i];
    if (edge.from >= parts.vertices.size() || edge.to >= parts.vertices.size() ||
        !at.add(pair_key(edge.from, edge.to), i))
    {
      return fail(fault, "an edge is stated twice, or has a point that isn't there");
    }
    if (!std::isfinite(edge.tolerance) || edge.tolerance < 0 || edge.tolerance > most) {
      return fail(fault, "the tolerance of an edge is negative, or larger than the body's largest one");
    }
    if (edge.curve.none()) {
      continue;
    }
    if (!topo::edge_curve_kind_ok(k.geom, edge.curve)) {
      return fail(fault, "the curve of an edge isn't a curve in space");
    }
    if (!std::isfinite(edge.t0) || !std::isfinite(edge.t1) || edge.t0 == edge.t1) {
      return fail(fault, "an edge has no part of its curve");
    }
  }
  size_t found = 0;
  k.edges.for_each_live([&](uint32_t e) {
    const auto ends = k.edge_verts(EdgeRef(e));
    const uint32_t *i = at.lookup_ptr(pair_key(place[ends[0].i], place[ends[1].i]));
    if (!i) {
      return;
    }
    found++;
    const BodyParts::Edge &edge = parts.edges[*i];
    k.edges.get<".e.tol">().set(e, edge.tolerance);
    if (!edge.curve.none()) {
      /* the edge may run the other way */
      const bool same_way = place[ends[0].i] == edge.from;
      k.edges.get<".e.curve">().set(e, edge.curve);
      k.edges.get<".e.range">().set(e, same_way ? double2(edge.t0, edge.t1) : double2(edge.t1, edge.t0));
    }
  });
  return found == parts.edges.size() || fail(fault, "a curve or a tolerance is stated for an edge that no face has");
}

/* Why a face can't have @p line for an edge. Null if it can. @p stored tells whether its surface wants lines. */
static const char *line_fault(PoolRef line, bool stored, bool curved)
{
  if (!stored) {
    return line.none() ? nullptr : "has a line for an edge, but no surface that takes one";
  }
  if (line.none()) {
    return "has a surface that needs a line for each of its edges, but one of them has none";
  }
  const curves::KindOps &wanted = curved ? curves::graph2_kind() : curves::segment2_kind();
  if (curves::kind_of(line) != &wanted) {
    return curved ? "has a straight line on its surface for an edge that is a curve" :
                    "has a curve on its surface for an edge that is straight";
  }
  return nullptr;
}

static bool set_faces(Complex &k, const BodyParts &parts, const FacePlaces &places, const Vector<uint32_t> &place,
                      BodyFault &fault)
{
  if (parts.lines.size() > 0 && parts.lines.size() != parts.corners.size()) {
    return fail(fault, "there have to be as many lines on surfaces as corners of faces");
  }
  Vector<uint32_t> first; /* by face: its first corner */
  uint32_t corner = 0, loop = 0;
  for (const BodyParts::Face &face : parts.faces) {
    first.append(corner);
    for (const uint32_t end = loop + face.loops; loop < end; loop++) {
      corner += parts.loop_sizes[loop];
    }
  }
  first.append(corner);
  Vector<uint32_t> corner_of; /* by place of a vertex, for one face, which has each only once */
  corner_of.resize(parts.vertices.size());
  /* asking for the kind of a road takes 4 ms, and many faces have the same one */
  litestl::util::Map<uint64_t, const curves::SurfaceKindOps *> kinds;
  const auto kind_of = [&](PoolRef surface) {
    const uint64_t key = uint64_t(surface.pool) << 32 | surface.slot;
    if (const auto *known = kinds.lookup_ptr(key)) {
      return *known;
    }
    const curves::SurfaceKindOps *kind = curves::surface_kind_of(k.geom, surface);
    kinds.add(key, kind);
    return kind;
  };
  bool good = true;
  k.faces.for_each_live([&](uint32_t f) {
    const uint32_t at = places.lookup(k.face_id(FaceRef(f)));
    const BodyParts::Face &face = parts.faces[at];
    const curves::SurfaceKindOps *kind = face.surface.none() ? nullptr : kind_of(face.surface);
    if (!good) {
      return;
    }
    if (!kind && (!face.surface.none() || face.reversed)) {
      good = fail(fault, at, face.reversed ? "is said to be on the back of a surface, but has none" :
                                             "has a surface that isn't one");
      return;
    }
    if (kind) {
      k.faces.get<".f.surface">().set(f, face.surface);
      if (face.reversed) {
        k.faces.get<".f.flags">().set(f, uint8_t(k.face_flags(FaceRef(f)) | topo::face_flags::Reversed));
      }
    }
    for (uint32_t c = first[at]; c < first[at + 1]; c++) {
      corner_of[parts.corners[c]] = c;
    }
    k.for_each_loop(FaceRef(f), [&](LoopRef l) {
      k.for_each_coedge(l, [&](CoedgeRef c) {
        const topo::VertRef start = k.start_vert(c);
        const PoolRef line = parts.lines.size() > 0 ? parts.lines[corner_of[place[start.i]]] : PoolRef();
        const EdgeRef e = k.edge_of(c);
        const char *text = line_fault(line, kind && !kind->implicit_pcurves(), !k.edges.get<".e.curve">()[e.i].none());
        if (text || !good) {
          good = good && fail(fault, at, text);
          return;
        }
        if (!line.none()) {
          k.coedges.get<".c.pcurve">().set(c.i, k.edge_verts(e)[0] == start ? line : turned_line(k.geom, line));
        }
      });
    });
  });
  return good;
}

bool set_curves(Complex &k, const BodyParts &parts, const FacePlaces &places, BodyFault &fault)
{
  if (!states_curves(parts)) {
    return true;
  }
  if (parts.wires.size() > 0) {
    return fail(fault, "a body can't have wires and curved faces, as each needs another tolerance for the whole body. "
                       "Make two bodies");
  }
  double skeleton = topo::SkeletonTol::default_value(), most = topo::MaxEdgeTol::default_value();
  if (!take_tolerance(parts.skeleton_tolerance, skeleton) || !take_tolerance(parts.edge_tolerance, most)) {
    return fail(fault, "a tolerance of the body is negative or isn't a number");
  }
  k.global.get<".g.skeleton_tol">().set(0, skeleton);
  k.global.get<".g.max_edge_tol">().set(0, most);
  if (parts.geometry.pool_count() > 0) {
    k.geom = parts.geometry;
  }
  const Vector<uint32_t> place = vertex_places(k, parts);
  return set_edges(k, parts, place, most, fault) && set_faces(k, parts, places, place, fault);
}

/* ---- Out of it ---- */

void curves_of(const Complex &k, const Vector<uint32_t> &number, BodyParts &out)
{
  /* wires have a tolerance of their own, which build_body() knows */
  if (out.wires.size() == 0) {
    const double skeleton = k.global.get<".g.skeleton_tol">()[0], most = k.global.get<".g.max_edge_tol">()[0];
    out.skeleton_tolerance = skeleton == topo::SkeletonTol::default_value() ? 0 : skeleton;
    out.edge_tolerance = most == topo::MaxEdgeTol::default_value() ? 0 : most;
  }
  k.edges.for_each_live([&](uint32_t e) {
    BodyParts::Edge edge;
    edge.curve = k.edges.get<".e.curve">()[e];
    edge.tolerance = k.edges.get<".e.tol">()[e];
    if (k.edge_coedge(EdgeRef(e)).is_none() || (edge.curve.none() && edge.tolerance == 0)) {
      return;
    }
    const auto ends = k.edge_verts(EdgeRef(e));
    const double2 range = k.edges.get<".e.range">()[e];
    edge.from = number[ends[0].i];
    edge.to = number[ends[1].i];
    edge.t0 = range[0];
    edge.t1 = range[1];
    out.edges.append(edge);
  });
  bool surfaces = false, lines = false;
  int face = 0;
  k.faces.for_each_live([&](uint32_t f) {
    BodyParts::Face &to = out.faces[face++];
    to.surface = k.faces.get<".f.surface">()[f];
    to.reversed = (k.face_flags(FaceRef(f)) & topo::face_flags::Reversed) != 0;
    surfaces = surfaces || !to.surface.none();
  });
  k.coedges.for_each_live([&](uint32_t c) { lines = lines || !k.coedges.get<".c.pcurve">()[c].none(); });
  if (!surfaces && !lines && out.edges.size() == 0) {
    return;
  }
  out.geometry = k.geom;
  if (!lines) {
    return;
  }
  k.faces.for_each_live([&](uint32_t f) {
    k.for_each_loop(FaceRef(f), [&](LoopRef l) {
      k.for_each_coedge(l, [&](CoedgeRef c) {
        const PoolRef line = k.coedges.get<".c.pcurve">()[c.i];
        const bool same_way = k.edge_verts(k.edge_of(c))[0] == k.start_vert(c);
        out.lines.append(line.none() || same_way ? line : turned_line(out.geometry, line));
      });
    });
  });
}

/* ---- The estimate for the cache ---- */

/* What a pool takes as soon as it has an entry, besides the entries. Measured with test_shape_curved --measure. */
constexpr int64_t kPoolBytes = 10000;

int64_t geometry_bytes(const Complex &k)
{
  int64_t sum = 0;
  for (uint32_t id = 1; id <= k.geom.pool_count(); id++) {
    /* a frozen complex has the entries of a pool in its first slots */
    uint32_t slot = 0;
    for (; k.geom.live(PoolRef{id, slot}); slot++) {
      sum += int64_t(curves::entry_bytes(k.geom, PoolRef{id, slot}));
    }
    sum += slot > 0 ? kPoolBytes : 0;
  }
  return sum;
}

/* ---- The full check ---- */

/* What topo::validate_code_text() has no words for: the faults of curves and surfaces. */
static const char *curve_fault_text(topo::ValidateCode code)
{
  switch (code) {
  case topo::ValidateCode::CurveKind:
    return "the curve of an edge isn't one that an edge can have";
  case topo::ValidateCode::CurveRange:
    return "an edge goes beyond the end of its curve";
  case topo::ValidateCode::CurveEndpoint:
    return "the curve of an edge doesn't end at the points of the edge";
  case topo::ValidateCode::SurfaceKind:
    return "the surface of a face can't be calculated";
  case topo::ValidateCode::PcurveKind:
    return "a face has a line of the wrong kind on its surface, or none where it needs one";
  case topo::ValidateCode::PcurveRange:
    return "the line of an edge on a surface goes beyond the surface, or doesn't go as far as the edge";
  case topo::ValidateCode::PcurveVertex:
    return "the line of an edge on a surface doesn't end at the points of the edge";
  case topo::ValidateCode::PcurveDeviation:
    return "an edge leaves the surface of its face by more than its tolerance";
  case topo::ValidateCode::SurfaceLink:
    return "a face reaches over a bend of its surface, from one strip of a road into the next";
  case topo::ValidateCode::SurfaceOrientation:
    return "a face looks to the other side than its surface";
  case topo::ValidateCode::EdgeTol:
    return "the tolerance of an edge is larger than the body's largest one";
  case topo::ValidateCode::HeightfieldFace:
    return "a face on the ground has a corner beyond the edge of the ground, or stands upright";
  case topo::ValidateCode::SurfaceGap:
    return "an edge or a corner of a face is farther from the ground than its tolerance";
  default:
    return "";
  }
}

bool check_body(const Body &body, BodyIssue &issue)
{
  const Complex &k = body.k;
  issue = BodyIssue();
  const topo::ValidationReport report = topo::validate(k, topo::ValidateLevel::Global, topo::CrossingRule::Never);
  if (report.ok()) {
    return true;
  }
  const topo::ValidationIssue &first = report.issues[0];
  const char *text = topo::validate_code_text(first.code);
  text = *text ? text : curve_fault_text(first.code);
  issue.text = *text ? text : topo::validate_code_name(first.code);
  issue.others = report.total - 1;
  const auto add = [&](FaceRef f) {
    const PersistentId id = k.face_id(f);
    if (std::find(issue.faces.begin(), issue.faces.end(), id) == issue.faces.end()) {
      issue.faces.append(id);
    }
  };
  if (first.kind == ident::ElemKind::Face) {
    add(FaceRef(first.index));
    if (first.other_face != ident::NONE) {
      add(FaceRef(first.other_face));
    }
  }
  else if (first.kind == ident::ElemKind::Coedge) {
    add(k.face_of(CoedgeRef(first.index)));
  }
  else if (first.kind == ident::ElemKind::Edge) {
    k.for_each_radial(EdgeRef(first.index), [&](CoedgeRef c) { add(k.face_of(c)); });
  }
  return false;
}

} // namespace ubertopo::shape