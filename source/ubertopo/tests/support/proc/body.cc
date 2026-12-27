/* A body as flat arrays and back: how a rename and body.place make a body again. */

#include "spike_ops.h"

#include "ubertopo/topo/regions.h"

namespace ubertopo::proc_spike {

using litestl::attr::AttrGroup;
using topo::CoedgeRef;
using topo::EdgeRef;
using topo::FaceRef;
using topo::LoopRef;
using topo::VertRef;

namespace {

/* What the arrays have no place for; null if there is nothing. */
const char *not_carried(const topo::Complex<double> &k)
{
  const AttrGroup *groups[] = {&k.verts.group(),         &k.edges.group(),  &k.coedges.group(),
                               &k.loops.group(),         &k.faces.group(),  &k.faces.sides().group(),
                               &k.shells.group(),        &k.regions.group(), &k.global.group()};
  for (const AttrGroup *g : groups) {
    if (g->column_count() > g->builtin_count()) {
      return "an attribute column";
    }
  }
  const geom::TileFrame frame;
  bool same_origin = true;
  for (int c = 0; c < 3; c++) {
    same_origin = same_origin && k.frame.origin[c] == frame.origin[c];
  }
  if (!same_origin || k.frame.quantum_log2 != frame.quantum_log2 || k.frame.frame_id != frame.frame_id) {
    return "a tile frame that isn't the default";
  }
  if (k.allows_projectable()) {
    return "the permission for faces that aren't planar";
  }
  if (k.global.get<".g.curve_tol">()[0] != topo::CurveTol::default_value() ||
      k.global.get<".g.skeleton_tol">()[0] != topo::SkeletonTol::default_value() ||
      k.global.get<".g.max_edge_tol">()[0] != topo::MaxEdgeTol::default_value())
  {
    return "a tolerance that isn't the default";
  }

  const char *found = nullptr;
  auto note = [&](bool is, const char *what) {
    if (is && !found) {
      found = what;
    }
  };
  k.verts.for_each_live([&](uint32_t i) { note(!k.vert_edge(VertRef(i)), "a vertex without edges"); });
  const auto &curve = k.edges.get<".e.curve">();
  const auto &range = k.edges.get<".e.range">();
  const auto &geom_flags = k.edges.get<".e.geom_flags">();
  const auto &tol = k.edges.get<".e.tol">();
  k.edges.for_each_live([&](uint32_t i) {
    const EdgeRef e(i);
    note(!k.edge_coedge(e), "a wire");
    note(!curve[i].none() || range[i][0] != 0 || range[i][1] != 0 || geom_flags[i] != 0, "a curved edge");
    note(tol[i] != 0, "an edge with a tolerance");
    const auto ends = k.edge_verts(e);
    note(!(k.edge_id(e) == ident::edge_id(k.vert_id(ends[0]), k.vert_id(ends[1]))),
         "an edge whose id doesn't follow from its vertices");
  });
  const auto &pcurve = k.coedges.get<".c.pcurve">();
  k.coedges.for_each_live([&](uint32_t i) { note(!pcurve[i].none(), "a curve on a surface"); });
  const auto &surface = k.faces.get<".f.surface">();
  k.faces.for_each_live([&](uint32_t i) {
    const FaceRef f(i);
    note(!surface[i].none(), "a face with a surface");
    /* the builder makes the projection mark again, which rounding alone can cause */
    note((k.face_flags(f) & ~topo::face_flags::ProjAxisMask) != 0, "a face with flags");
    note(!(k.side_hint(f, 0) == ident::kNoId && k.side_hint(f, 1) == ident::kNoId), "a face with a side hint");
  });
  return found;
}

} // namespace

bool read_body(const topo::Complex<double> &k, BodyArrays &out, string &why)
{
  if (const char *what = not_carried(k)) {
    why = string("the body has ") + what + ", which would be lost when its ids change";
    return false;
  }
  out = BodyArrays();
  Vector<uint32_t> at;
  at.resize(k.verts.capacity());
  out.vert_ids.reserve_exact(k.verts.live_count());
  out.mesh.positions.reserve_exact(3 * size_t(k.verts.live_count()));
  k.verts.for_each_live([&](uint32_t i) {
    at[i] = uint32_t(out.vert_ids.size());
    out.vert_ids.append(k.vert_id(VertRef(i)));
    for (int c = 0; c < 3; c++) {
      out.mesh.positions.append(k.pos(VertRef(i))[c]);
    }
  });
  bool closed = true;
  k.faces.for_each_live([&](uint32_t i) {
    out.face_ids.append(k.face_id(FaceRef(i)));
    uint32_t loops = 0;
    closed = k.for_each_loop(FaceRef(i), [&](LoopRef l) {
      loops++;
      out.mesh.loop_sizes.append(k.loop_size(l));
      closed = k.for_each_coedge(l, [&](CoedgeRef c) { out.mesh.loops.append(at[k.start_vert(c).i]); }) && closed;
    }) && closed;
    out.mesh.face_loops.append(loops);
  });
  if (!closed) {
    why = "the body has a loop that doesn't close";
  }
  return closed;
}

bool build_body(const BodyArrays &a, topo::Complex<double> &out, string &why)
{
  const std::span<const PersistentId> verts(a.vert_ids.data(), a.vert_ids.size());
  const std::span<const PersistentId> faces(a.face_ids.data(), a.face_ids.size());
  const ops::ArraysIssue issue = ops::check_arrays(a.mesh, verts, faces);
  if (!issue.ok()) {
    why = string("the body can't be built: ") + ops::arrays_code_name(issue.code);
    return false;
  }
  topo::BuildReport report;
  if (!ops::build_from_arrays<double>(a.mesh, verts, faces, topo::BuildPolicy(), out, report)) {
    why = "the body can't be built";
    for (const topo::BuildIssue &i : report.issues) {
      if (topo::build_code_is_error(i.code)) {
        why = why + ": " + topo::build_code_name(i.code) + ", id ";
        proc::append_hash(why, i.id);
        break;
      }
    }
    return false;
  }
  /* the builder makes one vertex of two with one id and one position */
  if (out.verts.live_count() != a.vert_ids.size()) {
    why = "two vertices of the body have one id";
    return false;
  }
  topo::RegionReport regions;
  if (!topo::build_regions(out, regions)) {
    why = "the regions of the body can't be built";
    for (const topo::RegionIssue &i : regions.issues) {
      if (topo::region_code_is_error(i.code)) {
        why = why + ": " + topo::region_code_name(i.code);
        break;
      }
    }
    return false;
  }
  return true;
}

bool rename_body(const topo::Complex<double> &k, const proc::IdMap &map, topo::Complex<double> &out, string &why)
{
  BodyArrays a;
  if (!read_body(k, a, why)) {
    return false;
  }
  for (PersistentId &id : a.vert_ids) {
    id = map(id);
  }
  for (PersistentId &id : a.face_ids) {
    id = map(id);
  }
  return build_body(a, out, why);
}

} // namespace ubertopo::proc_spike
