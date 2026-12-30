#pragma once

/* Editor<C>::apply_op: redo re-executes a journaled operation (split out of
 * editor_impl_txn.h to keep it under the source-size limit). Included only
 * by editor.cc. */

#include "ubertopo/topo/edit/editor.h"

namespace ubertopo::topo {

template <geom::CoordType C> EditCode Editor<C>::apply_op(const OpRecord<C> &op)
{
  const auto &u = op.u;
  switch (op.kind) {
    case OpKind::MakeVertex:
      return make_vertex(op.pts[0], op.ids[0]);
    case OpKind::KillVertex:
      return kill_vertex(VertRef(u[0]));
    case OpKind::MakeEdge:
      return make_edge(VertRef(u[0]), VertRef(u[1]), op.ids[0], nullptr, EmbedTarget{EmbedTarget::Kind(u[2]), u[3]});
    case OpKind::KillEdge:
      return kill_edge(EdgeRef(u[0]));
    case OpKind::SetPosition:
      return set_position(VertRef(u[0]), op.pts[0]);
    case OpKind::SetPositions: { /* u: the vertices; pts: their positions */
      litestl::util::Vector<VertRef, 32> vs;
      for (const uint32_t v : u) {
        vs.append(VertRef(v));
      }
      return set_positions(std::span<const VertRef>(vs.data(), vs.size()),
                           std::span<const Point>(op.pts.data(), op.pts.size()));
    }
    case OpKind::EmbedVertex:
      return embed_vertex(VertRef(u[0]), EmbedTarget{EmbedTarget::Kind(u[1]), u[2]});
    case OpKind::EmbedEdge:
      return embed_edge(EdgeRef(u[0]), EmbedTarget{EmbedTarget::Kind(u[1]), u[2]});
    case OpKind::SplitEdge:
      return split_edge(EdgeRef(u[0]), op.pts[0]);
    case OpKind::SplitEdges: { /* u: six words a cut; ids: the keys given */
      std::vector<EdgeCut> cuts(u.size() / 6);
      for (size_t i = 0; i < cuts.size(); i++) {
        const uint32_t *w = u.data() + 6 * i;
        cuts[i] = {EdgeRef(w[0]), edit_detail::get_f64(w + 2), int(w[1]) - 1, edit_detail::get_f64(w + 4)};
      }
      return split_edges(cuts, nullptr, std::span<const ident::PersistentId>(op.ids.data(), op.ids.size()));
    }
    case OpKind::JoinEdge:
      return join_edge(VertRef(u[0]));
    case OpKind::MakeFace: {
      /* u: flags, nloops, sizes..., verts... ; ids: face, front, back */
      const uint32_t nl = u[1];
      litestl::util::Vector<VertRef, 32> vs;
      for (uint32_t i = 2 + nl; i < uint32_t(u.size()); i++) {
        vs.append(VertRef(u[i]));
      }
      return make_face(std::span<const VertRef>(vs.data(), vs.size()),
                       std::span<const uint32_t>(u.data() + 2, nl),
                       op.ids[0],
                       uint8_t(u[0]),
                       op.ids[1],
                       op.ids[2]);
    }
    case OpKind::KillFace:
      return kill_face(FaceRef(u[0]));
    case OpKind::SplitFace:
      return split_face(FaceRef(u[0]), VertRef(u[1]), VertRef(u[2]));
    case OpKind::JoinFaces:
      return join_faces(EdgeRef(u[0]));
    case OpKind::FlipFace:
      return flip_face(FaceRef(u[0]));
    case OpKind::SetSideHint:
      return set_side_hint(FaceRef(u[0]), u[1], op.ids[0]);
    case OpKind::SetAttr:
      return set_attr(Grp(u[0]), u[1], u[2], std::span<const uint8_t>(op.bytes.data(), op.bytes.size()));
    case OpKind::SetAttrBulk: /* u: group, column, then the rows */
      return set_attr_bulk(Grp(u[0]),
                           u[1],
                           std::span<const uint32_t>(u.data() + 2, u.size() - 2),
                           std::span<const uint8_t>(op.bytes.data(), op.bytes.size()));
    case OpKind::Imprint:
    case OpKind::AddHole: {
      litestl::util::Vector<EdgeRef, 32> es;
      for (uint32_t i = 0; i < u[1]; i++) {
        es.append(EdgeRef(u[2 + i]));
      }
      const std::span<const EdgeRef> chain(es.data(), es.size());
      return op.kind == OpKind::Imprint ? imprint(FaceRef(u[0]), chain) : add_hole(FaceRef(u[0]), chain);
    }
    case OpKind::Unimprint:
      return unimprint(EdgeRef(u[0]));
    case OpKind::ConnectLoops: {
      litestl::util::Vector<VertRef, 8> vs;
      for (uint32_t i = 1; i < op.u.size(); i++) {
        vs.append(VertRef(u[i]));
      }
      return connect_loops(FaceRef(u[0]), std::span<const VertRef>(vs.data(), vs.size()));
    }
    case OpKind::DisconnectLoops:
      return disconnect_loops(EdgeRef(u[0]));
    case OpKind::RemoveHole:
      return remove_hole(FaceRef(u[0]), LoopRef(u[1]));
    case OpKind::Weld: {
      litestl::util::Vector<std::pair<VertRef, VertRef>, 8> ps;
      for (uint32_t i = 0; i < u[0]; i++) {
        ps.append({VertRef(u[1 + 2 * i]), VertRef(u[2 + 2 * i])});
      }
      return weld(std::span<const std::pair<VertRef, VertRef>>(ps.data(), ps.size()));
    }
    case OpKind::SetEdgeCurve:
      return set_edge_curve(EdgeRef(u[0]),
                            litestl::attr::PoolRef{u[1], u[2]},
                            edit_detail::get_f64(u.data() + 3),
                            edit_detail::get_f64(u.data() + 5));
    case OpKind::SplitEdgeAt:
      return split_edge_at(EdgeRef(u[0]), edit_detail::get_f64(u.data() + 1));
    case OpKind::SetFaceSurface: {
      litestl::util::Vector<std::pair<CoedgeRef, litestl::attr::PoolRef>, 16> pcs;
      for (uint32_t i = 4; i + 2 < uint32_t(u.size()); i += 3) {
        pcs.append({CoedgeRef(u[i]), litestl::attr::PoolRef{u[i + 1], u[i + 2]}});
      }
      return set_face_surface(FaceRef(u[0]),
                              litestl::attr::PoolRef{u[1], u[2]},
                              u[3] != 0,
                              std::span<const std::pair<CoedgeRef, litestl::attr::PoolRef>>(pcs.data(), pcs.size()));
    }
    case OpKind::SetCoedgePcurve:
      return set_coedge_pcurve(CoedgeRef(u[0]), litestl::attr::PoolRef{u[1], u[2]});
    case OpKind::SetMayCross: {
      litestl::util::Vector<FaceRef, 32> fs;
      for (uint32_t i = 1; i < u.size(); i++) {
        fs.append(FaceRef(u[i]));
      }
      return set_may_cross(std::span<const FaceRef>(fs.data(), fs.size()), u[0] != 0);
    }
    case OpKind::SetSideRegions:
      return set_side_regions(FaceRef(u[0]), U32x2{u[1], u[2]});
    case OpKind::SetEdgeTol:
      return set_edge_tol(EdgeRef(u[0]), edit_detail::get_f64(u.data() + 1));
    case OpKind::RebuildRegions:
    case OpKind::Compact:
    case OpKind::EditColumns:
      return EditCode::OpenTransaction; /* barriers are replayed on their own (redo) */
  }
  return EditCode::BadArgument;
}

} // namespace ubertopo::topo
