#include "ubertopo/ops/chamfer/chamfer_planner.h"
#include "ubertopo/topo/flat_enough.h"
#include "ubertopo/topo/occupancy.h"

namespace ubertopo::ops::chamfer_detail {

template <geom::CoordType C> EditCode Planner<C>::read()
{
  for (const auto step : {&Planner::read_edges, &Planner::check_material, &Planner::read_faces, &Planner::check_sides,
                          &Planner::read_rings, &Planner::read_lines, &Planner::finish_chamfers})
  {
    if (const EditCode c = (this->*step)(); c != EditCode::Ok) {
      return c;
    }
  }
  return EditCode::Ok;
}

/* An edge at a corner has to be straight and have two faces, or one if it @p can_be_rim. */
template <geom::CoordType C> EditCode Planner<C>::check_edge(EdgeRef e, bool can_be_rim)
{
  if (!k_.edges.template get<".e.curve">()[e.i].none()) {
    return no_edge(ChamferRefusal::CurvedEdge, e, "an edge at a corner of the chamfer is curved", EditCode::CurvedEdge);
  }
  int n = 0;
  k_.for_each_radial(e, [&](CoedgeRef) { n++; });
  switch (n) {
    case 0:
      return no_edge(ChamferRefusal::WireEdge, e, "an edge at a corner of the chamfer has no faces");
    case 1:
      return can_be_rim ? EditCode::Ok :
                          no_edge(ChamferRefusal::OpenEdge, e, "an edge to chamfer has a face on one side only");
    case 2:
      return EditCode::Ok;
    default:
      return no_edge(ChamferRefusal::ManyFaces, e, "an edge at a corner of the chamfer has more than two faces");
  }
}

template <geom::CoordType C> EditCode Planner<C>::read_edges()
{
  if (in_.edges.empty()) {
    return no(ChamferRefusal::NoEdges, ElemKind::Edge, ident::kNoId, "no edges to chamfer");
  }
  for (uint32_t i = 0; i < in_.edges.size(); i++) {
    const ChamferEdge &e = in_.edges[i];
    if (e.edge.i >= k_.edges.capacity() || !k_.edges.live(e.edge.i)) {
      return no(ChamferRefusal::DeadEdge, ElemKind::Edge, ident::kNoId, "an edge doesn't exist",
                EditCode::DeadElement);
    }
    if (!chamfer_at_.emplace(e.edge.i, i).second) {
      return no_edge(ChamferRefusal::EdgeTwice, e.edge, "an edge is given twice");
    }
    for (const double d : e.distance) {
      if (!(d > 0) || !std::isfinite(d)) {
        return no_edge(ChamferRefusal::BadDistance, e.edge, "a distance has to be larger than 0");
      }
    }
    if (const EditCode c = check_edge(e.edge, false); c != EditCode::Ok) {
      return c;
    }
  }
  std::vector<std::pair<PersistentId, uint32_t>> order;
  for (uint32_t i = 0; i < in_.edges.size(); i++) {
    order.emplace_back(k_.edge_id(in_.edges[i].edge), i);
  }
  std::sort(order.begin(), order.end());
  std::vector<std::pair<PersistentId, uint32_t>> verts;
  for (const auto &[id, i] : order) {
    PlanChamfer c;
    c.input = i;
    c.edge = in_.edges[i].edge;
    c.edge_id = id;
    c.face_id = ident::derive_generator(root_, "chamfer", id.hi, id.lo);
    const auto vs = k_.edge_verts(c.edge);
    const bool swap = k_.vert_id(vs[1]) < k_.vert_id(vs[0]);
    c.ends[0] = vs[swap];
    c.ends[1] = vs[!swap];
    const double3 a = at(c.ends[0]), b = at(c.ends[1]);
    c.length = length(sub(b, a));
    c.dir = unit(sub(b, a));
    for (int x = 0; x < 3; x++) {
      c.level[x] = a[x] == b[x];
    }
    for (int s = 0; s < 2; s++) {
      c.distance[s] = in_.edges[i].distance[s];
    }
    for (const VertRef v : c.ends) {
      verts.emplace_back(k_.vert_id(v), v.i);
    }
    chamfer_at_[c.edge.i] = uint32_t(p_.chamfers.size());
    p_.chamfers.push_back(c);
  }
  std::sort(verts.begin(), verts.end());
  verts.erase(std::unique(verts.begin(), verts.end()), verts.end());
  for (const auto &[id, v] : verts) {
    read_corner(VertRef(v), id);
  }
  return EditCode::Ok;
}

/* The edges of a fan: those at @p v that are connected with @p e by faces at the vertex. */
template <geom::CoordType C> std::vector<EdgeRef> Planner<C>::fan_of(VertRef v, EdgeRef e) const
{
  std::vector<EdgeRef> out = {e};
  std::set<uint32_t> found = {e.i};
  for (size_t i = 0; i < out.size(); i++) {
    k_.for_each_radial(out[i], [&](CoedgeRef c) {
      /* the face's other edge at the vertex */
      const EdgeRef other = k_.edge_of(k_.start_vert(c) == v ? k_.prev(c) : k_.next(c));
      if (found.insert(other.i).second) {
        out.push_back(other);
      }
    });
  }
  return out;
}

template <geom::CoordType C> PersistentId Planner<C>::smallest_face(const std::vector<EdgeRef> &fan) const
{
  PersistentId out = ident::kNoId;
  for (const EdgeRef e : fan) {
    k_.for_each_radial(e, [&](CoedgeRef c) {
      const PersistentId id = k_.face_id(k_.face_of(c));
      out = out == ident::kNoId || id < out ? id : out;
    });
  }
  return out;
}

/* Finds the fans with a chamfered edge at an end of a chamfer. read_rings() reads their faces. */
template <geom::CoordType C> void Planner<C>::read_corner(VertRef v, PersistentId id)
{
  size_t all = 0, mine = 0;
  std::vector<std::pair<PersistentId, std::vector<EdgeRef>>> fans;
  std::set<uint32_t> found;
  k_.for_each_edge_at(v, [&](EdgeRef e) {
    all++;
    if (chamfer_at_.count(e.i) && !found.count(e.i)) {
      std::vector<EdgeRef> fan = fan_of(v, e);
      for (const EdgeRef x : fan) {
        found.insert(x.i);
      }
      mine += fan.size();
      const PersistentId face = smallest_face(fan);
      fans.emplace_back(face, std::move(fan));
    }
  });
  std::sort(fans.begin(), fans.end(), [](const auto &a, const auto &b) { return a.first < b.first; });
  corners_at_[v.i] = {uint32_t(p_.corners.size()), uint32_t(fans.size())};
  for (const auto &[face, fan] : fans) {
    for (const EdgeRef e : fan) {
      ring_at_[{v.i, e.i}] = uint32_t(p_.corners.size());
    }
    PlanCornerRing r;
    r.vert = v;
    r.id = id;
    r.stays = mine < all;
    r.several = r.stays || fans.size() > 1;
    p_.corners.push_back(std::move(r));
  }
}

template <geom::CoordType C> EditCode Planner<C>::check_material()
{
  const EditCode c = follow_.check(corners_at_, out_);
  p_.material = follow_.column();
  return c;
}

/* All faces and edges of the fans with a chamfered edge. An edge without faces is in no fan, but it would hang in the air. */
template <geom::CoordType C> EditCode Planner<C>::read_faces()
{
  std::set<std::pair<PersistentId, uint32_t>> faces, edges;
  for (const PlanCornerRing &r : p_.corners) {
    EditCode bad = EditCode::Ok;
    k_.for_each_edge_at(r.vert, [&](EdgeRef e) {
      if (!ring_at(r.vert, e) && k_.edge_coedge(e)) {
        return;
      }
      if (bad != EditCode::Ok || (bad = check_edge(e, true)) != EditCode::Ok) {
        return;
      }
      k_.for_each_radial(e, [&](CoedgeRef c) { faces.emplace(k_.face_id(k_.face_of(c)), k_.face_of(c).i); });
      if (!chamfer_at_.count(e.i)) {
        edges.emplace(k_.edge_id(e), e.i);
      }
    });
    if (bad != EditCode::Ok) {
      return bad;
    }
  }
  for (const auto &[id, e] : edges) {
    const auto vs = k_.edge_verts(EdgeRef(e));
    PlanEdge pe;
    pe.edge = EdgeRef(e);
    pe.id = id;
    pe.tol = k_.edges.template get<".e.tol">()[e];
    for (int s = 0; s < 2; s++) {
      pe.ends[s] = vs[s];
      pe.now[s] = {false, vs[s].i};
    }
    p_.edges.push_back(pe);
  }
  for (const auto &[id, f] : faces) {
    PlanFace pf;
    pf.face = FaceRef(f);
    pf.id = id;
    double off = 0;
    switch (read_face(pf, off)) {
      case ChamferRefusal::None:
        break;
      case ChamferRefusal::SurfacedFace:
        return no(ChamferRefusal::SurfacedFace, ElemKind::Face, id, "a face at a corner of the chamfer is curved",
                  EditCode::SurfacedFace);
      case ChamferRefusal::VirtualFace:
        return no(ChamferRefusal::VirtualFace, ElemKind::Face, id,
                  "a face at a corner of the chamfer is virtual or fills an opening");
      default:
        no(ChamferRefusal::BentFace, ElemKind::Face, id, "a face at a corner of the chamfer isn't flat",
           EditCode::NonPlanarFace);
        out_.issue.off = off;
        return EditCode::NonPlanarFace;
    }
    face_at_[f] = uint32_t(p_.faces.size());
    p_.faces.push_back(std::move(pf));
  }
  return EditCode::Ok;
}

/* None, or why there can't be chamfers beside the face: it is SurfacedFace, VirtualFace, or BentFace. Then @p off says how
 * far its corners are from a plane. */
template <geom::CoordType C> ChamferRefusal Planner<C>::read_face(PlanFace &pf, double &off)
{
  const FaceRef f = pf.face;
  const uint8_t flags = k_.face_flags(f);
  if (!k_.faces.template get<".f.surface">()[f.i].none()) {
    return ChamferRefusal::SurfacedFace;
  }
  if (flags & (topo::face_flags::Virtual | topo::face_flags::Aperture)) {
    return ChamferRefusal::VirtualFace;
  }
  pf.flags = topo::with_proj_axis(flags, -1);
  pf.regions = k_.faces.template get<".f.region">()[f.i];
  for (uint32_t s = 0; s < 2; s++) {
    pf.hint[s] = k_.side_hint(f, s);
  }
  topo::FacePoints<C> points;
  points.gather(k_, f, skeleton_);
  const geom::PolyView<C> view = points.view();
  const topo::FaceFlatness flat = topo::face_flatness<C>(view);
  pf.normal = flat.normal;
  double largest = 0, twice_area = 0;
  double3 lo = geom::to_double3<C>(view.pts[0]), hi = lo;
  for (uint32_t l = 0; l < view.loop_count(); l++) {
    const auto pts = view.loop(l);
    for (size_t i = 0; i < pts.size(); i++) {
      const double3 a = geom::to_double3<C>(pts[i]), b = geom::to_double3<C>(pts[i + 1 < pts.size() ? i + 1 : 0]);
      twice_area += dot(cross(sub(a, flat.origin), sub(b, flat.origin)), flat.normal);
      largest = std::max(largest, largest_of(a));
      for (int x = 0; x < 3; x++) {
        lo[x] = std::min(lo[x], a[x]);
        hi[x] = std::max(hi[x], a[x]);
      }
    }
  }
  pf.area = twice_area / 2;
  for (int x = 0; x < 3; x++) {
    pf.level[x] = lo[x] == hi[x];
  }
  const double step = step_at<C>(largest);
  pf.rounding = 2 * std::max(flat.off(), step) * length(sub(hi, lo)) / pf.area;
  if (k_.face_proj_axis(f) >= 0) {
    /* A corner that was rounded to a lattice is less than a step from the plane it should be in. */
    if (!flat.known || (topo::kFlatTolerance<C> ? !flat.flat() : flat.off() > 2 * step)) {
      off = flat.off();
      return ChamferRefusal::BentFace;
    }
    pf.unsure = pf.rounding;
  }
  return ChamferRefusal::None;
}

/* Whether the solid is behind the front of a face or in front of it, as far as it is known. */
template <geom::CoordType C>
CornerMaterial Planner<C>::material(std::span<const uint32_t> faces, const std::vector<bool> &turned) const
{
  if (std::find(faces.begin(), faces.end(), NONE) != faces.end()) {
    return CornerMaterial::None; /* the rim of a sheet */
  }
  const auto *column = topo::occupancy_column(k_);
  bool solid[2] = {false, false}, both_sides = false;
  for (size_t i = 0; i < faces.size(); i++) {
    const PlanFace &f = face_of(faces[i]);
    both_sides = both_sides || (f.regions[0] == f.regions[1] && f.regions[0] != NONE);
    for (int s = 0; s < 2 && column; s++) {
      const uint32_t r = f.regions[s];
      if (r != NONE && r != 0 && r < column->size() && topo::occupancy_value((*column)[r]) == topo::Occupancy::Solid) {
        solid[turned[i] ? 1 - s : s] = true;
      }
    }
  }
  if (solid[0] != solid[1]) {
    return solid[0] ? CornerMaterial::InFront : CornerMaterial::Behind;
  }
  return solid[0] || both_sides ? CornerMaterial::None : CornerMaterial::Behind;
}

/* A side A that is given has to be one of the edge's faces. */
template <geom::CoordType C> EditCode Planner<C>::check_sides()
{
  for (const PlanChamfer &c : p_.chamfers) {
    const FaceRef side_a = in_.edges[c.input].side_a;
    bool found = !side_a;
    k_.for_each_radial(c.edge, [&](CoedgeRef x) { found = found || k_.face_of(x) == side_a; });
    if (!found) {
      return no_edge(ChamferRefusal::NotASide, c.edge, "side A isn't one of the edge's two faces");
    }
  }
  return EditCode::Ok;
}

/* The contact lines, and the face that each chamfer follows. */
template <geom::CoordType C> EditCode Planner<C>::finish_chamfers()
{
  for (PlanChamfer &c : p_.chamfers) {
    k_.for_each_radial(c.edge, [&](CoedgeRef x) {
      const uint32_t f = face_at_.at(k_.face_of(x).i);
      const int s = f == c.face[0] ? 0 : 1;
      /* seen from its front, the face is on the left of its coedge */
      const double3 along = scaled(c.dir, k_.start_vert(x) == c.ends[0] ? 1 : -1);
      c.off[s] = scaled(unit(cross(p_.faces[f].normal, along)), c.distance[s]);
    });
    c.normal = unit(cross(c.dir, sub(c.off[1], c.off[0])));
    follow_.set(c);
  }
  return EditCode::Ok;
}

/* The faces of the fan that has the edge @p any, counter-clockwise seen from the front of the one with the smallest id. At a
 * rim, the gap has a place too. Every edge of the fan has to have one or two faces. */
template <geom::CoordType C> void Planner<C>::read_ring(PlanCornerRing &r, EdgeRef any) const
{
  CoedgeRef start; /* leaves the vertex */
  const std::vector<EdgeRef> fan = fan_of(r.vert, any);
  const size_t edges = fan.size();
  for (const EdgeRef e : fan) {
    k_.for_each_radial(e, [&](CoedgeRef c) {
      if (k_.start_vert(c) == r.vert && (!start || k_.face_id(k_.face_of(c)) < k_.face_id(k_.face_of(start)))) {
        start = c;
      }
    });
  }
  const auto add = [&](uint32_t face, bool turned, EdgeRef e) {
    r.faces.push_back(face);
    r.turned.push_back(turned);
    r.edges.push_back(e);
    const auto it = chamfer_at_.find(e.i);
    r.chamfer.push_back(it == chamfer_at_.end() ? -1 : int(it->second));
  };
  CoedgeRef c = start;
  bool turned = false; /* c is then the coedge that comes to the vertex */
  while (r.faces.size() <= edges) {
    add(face_index(k_.face_of(c)), turned, k_.edge_of(c));
    /* the face's other edge at the vertex, and the next face across it */
    const CoedgeRef far = turned ? k_.next(c) : k_.prev(c);
    c = k_.radial_next(far);
    if (c == far) {
      r.open = int(r.faces.size());
      add(NONE, false, k_.edge_of(far));
      break;
    }
    turned = k_.start_vert(c) != r.vert;
    if (k_.edge_of(c) == r.edges[0]) {
      break;
    }
  }
  if (r.open >= 0) {
    /* the faces from the start to the other rim edge, the other way around */
    std::vector<std::pair<CoedgeRef, bool>> back;
    CoedgeRef first = start;
    while (r.faces.size() + back.size() <= edges) {
      const CoedgeRef over = k_.radial_next(first);
      if (over == first) {
        break;
      }
      turned = k_.start_vert(over) == r.vert;
      first = turned ? k_.prev(over) : k_.next(over);
      back.emplace_back(first, turned);
    }
    for (size_t i = back.size(); i-- > 0;) {
      add(face_index(k_.face_of(back[i].first)), back[i].second, k_.edge_of(back[i].first));
    }
  }
}

template <geom::CoordType C> EditCode Planner<C>::read_rings()
{
  for (const PlanChamfer &c : p_.chamfers) {
    for (const VertRef v : c.ends) {
      PlanCornerRing &r = *ring_at(v, c.edge);
      if (r.faces.empty()) {
        read_ring(r, c.edge);
      }
    }
  }
  return EditCode::Ok;
}

template EditCode Planner<double>::read();
template EditCode Planner<float>::read();
template EditCode Planner<geom::Lattice>::read();
template CornerMaterial Planner<double>::material(std::span<const uint32_t>, const std::vector<bool> &) const;
template CornerMaterial Planner<float>::material(std::span<const uint32_t>, const std::vector<bool> &) const;
template CornerMaterial Planner<geom::Lattice>::material(std::span<const uint32_t>, const std::vector<bool> &) const;
template void Planner<double>::read_ring(PlanCornerRing &, EdgeRef) const;
template void Planner<float>::read_ring(PlanCornerRing &, EdgeRef) const;
template void Planner<geom::Lattice>::read_ring(PlanCornerRing &, EdgeRef) const;
template std::vector<EdgeRef> Planner<double>::fan_of(VertRef, EdgeRef) const;
template std::vector<EdgeRef> Planner<float>::fan_of(VertRef, EdgeRef) const;
template std::vector<EdgeRef> Planner<geom::Lattice>::fan_of(VertRef, EdgeRef) const;
template ChamferRefusal Planner<double>::read_face(PlanFace &, double &);
template ChamferRefusal Planner<float>::read_face(PlanFace &, double &);
template ChamferRefusal Planner<geom::Lattice>::read_face(PlanFace &, double &);

} // namespace ubertopo::ops::chamfer_detail
