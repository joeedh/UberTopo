#pragma once

/* Marked rows to the faces and wires they belong to, from the current state
 * (plan P3b W5; plan 2026-11-26-bvh-stage-b W11b, §3.3). Shared by the
 * editor's face-box grid (editor_grid.h) and its face BVH (editor_bvh.h).
 *
 *  - a vertex: the faces around its edges, and its edges as wires;
 *  - an edge: its faces, and itself as a wire;
 *  - a coedge: its loop's face and its edge;
 *  - a loop: its face;
 *  - a face, or a face side: that face, even if it is dead or beyond the
 *    faces' capacity (an append rolled back or undone), so its entries go;
 *  - a Global row: every face, through *global.
 * Rows of other groups, and vertex, edge, coedge and loop rows that are dead
 * or beyond their capacity, map to nothing: what they belonged to was marked
 * too when it changed. The lists come out sorted and unique; the marks are
 * sorted and made unique in place. */

#include <algorithm>
#include <cstdint>
#include <utility>
#include <vector>

#include "litestl/util/vector.h"
#include "ubertopo/topo/complex.h"
#include "ubertopo/topo/edit/edit_types.h"

namespace ubertopo::topo {

using RowMarks = std::vector<std::pair<uint8_t, uint32_t>>;

template <geom::CoordType C>
void rows_to_faces(const Complex<C> &k, RowMarks &dirty, litestl::util::Vector<uint32_t, 32> &faces,
                   litestl::util::Vector<uint32_t, 32> &wires, bool *global = nullptr)
{
  std::sort(dirty.begin(), dirty.end());
  dirty.erase(std::unique(dirty.begin(), dirty.end()), dirty.end());
  auto radial_faces = [&](EdgeRef e) {
    k.for_each_radial(e, [&](CoedgeRef c) {
      const LoopRef l = k.loop_of(c);
      if (l.i < k.loops.capacity() && k.loops.live(l.i)) {
        faces.append(k.face_of(l).i);
      }
    });
  };
  for (const auto &[g, row] : dirty) {
    switch (Grp(g)) {
      case Grp::Verts:
        if (row < k.verts.capacity() && k.verts.live(row)) {
          k.for_each_edge_at(VertRef(row), [&](EdgeRef e) {
            wires.append(e.i);
            radial_faces(e);
          });
        }
        break;
      case Grp::Edges:
        wires.append(row);
        if (row < k.edges.capacity() && k.edges.live(row)) {
          radial_faces(EdgeRef(row));
        }
        break;
      case Grp::Coedges:
        if (row < k.coedges.capacity() && k.coedges.live(row)) {
          const CoedgeRef c(row);
          wires.append(k.edge_of(c).i);
          const LoopRef l = k.loop_of(c);
          if (l.i < k.loops.capacity() && k.loops.live(l.i)) {
            faces.append(k.face_of(l).i);
          }
        }
        break;
      case Grp::Loops:
        if (row < k.loops.capacity() && k.loops.live(row)) {
          faces.append(k.face_of(LoopRef(row)).i);
        }
        break;
      case Grp::Faces:
        faces.append(row);
        break;
      case Grp::Sides:
        faces.append(row / 2);
        break;
      case Grp::Global:
        if (global) {
          *global = true;
        }
        break;
      default:
        break;
    }
  }
  auto uniq = [](litestl::util::Vector<uint32_t, 32> &v) {
    std::sort(v.begin(), v.end());
    v.resize(int(std::unique(v.begin(), v.end()) - v.begin()));
  };
  uniq(faces);
  uniq(wires);
}

} // namespace ubertopo::topo
