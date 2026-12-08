#pragma once

/* Topology cuts (plan 2026-12-02-uv-generation §4.4; W14, plan
 * docs/plans/2026-12-07-uv-w14-cuts-feedback.md): the edges to cut a chart
 * along so that it becomes a disk or a disk with holes.
 *
 *  - Closed (a sphere): one shortest path between two far-apart UV vertices
 *    (Dijkstra from the vertex with the smallest persistent ID, a = the
 *    farthest, Dijkstra from a, b = the farthest). A path of one edge is
 *    extended by one more edge from b, since a one-edge slit's sides share
 *    their UV vertices and change nothing.
 *  - Handles (tree-cotree, Eppstein): T is a shortest-path tree over the
 *    chart's UV edges; C a breadth-first spanning tree of the dual graph,
 *    faces plus one node per boundary loop (the chart treated as capped),
 *    over the edges not in T; the cut graph is T plus the edges in neither,
 *    pruned of degree-1 vertices until none is left. Its chart edges are
 *    cut. Not shortened beyond the pruning. A face with holes is one dual
 *    node, which can add a few extra cuts (harmless).
 *  - Non-orientable: every orientation-conflict edge of the chart set's
 *    breadth-first signs. The tree edges stay, so the chart stays connected
 *    and becomes orientable (it may then need one of the cuts above).
 *
 * A chart edge is a mesh edge with exactly two coedges, on two different
 * faces of the chart, that is neither a seam of the layout nor in
 * @p added (the definition build_chart_set's Seams mode uses). Only chart
 * edges are returned. Lengths are 3-D, from the chart set's positions. Ties
 * break by the UV vertices' persistent IDs, then by index.
 *
 * The caller marks the edges as seams (ChartOptions::added_seams), rebuilds
 * the chart set and checks the pieces again. */

#include <cstdint>
#include <span>

#include "litestl/util/vector.h"
#include "ubertopo/topo/complex.h"
#include "ubertopo/uv/chart/chart_set.h"
#include "ubertopo/uv/layout.h"

namespace ubertopo::uv {

enum class CutKind : uint8_t {
  None,     /* a disk or a disk with holes, or nothing to cut */
  Path,     /* closed: a shortest path */
  CutGraph, /* handles: a tree-cotree cut graph */
  Orient,   /* not orientable: the conflict edges */
};
const char *cut_kind_name(CutKind k);

/** Whether coedge @p c's edge is a chart edge of chart set @p cs (see the
 * header comment), seen from @p c. */
bool is_chart_edge(const topo::ComplexBase &k, const LayoutView &view, std::span<const uint8_t> added,
                   const ChartSet &cs, uint32_t c);

/** The edges (rows, ascending, unique) to cut chart @p c of @p cs along, by
 * its class; appended to @p edges. Returns what kind of cut it is, None if
 * the chart needs none or no chart edge could be found. */
CutKind plan_cut(const topo::ComplexBase &k, const LayoutView &view, std::span<const uint8_t> added,
                 const ChartSet &cs, uint32_t c, litestl::util::Vector<uint32_t> &edges);

} // namespace ubertopo::uv
