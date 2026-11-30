#pragma once

/* A coedge's pcurve as geometry (plan P4c §5.3, D4).
 *
 * Every reader that evaluates a pcurve goes through coedge_pcurve. It
 * returns an evaluator, not a ref, because an implicit pcurve is not a pool
 * entry:
 *  - on a face whose surface kind stores pcurves (road3, slope3): the
 *    coedge's .c.pcurve entry, a graph2 on a curved edge and a segment2 on a
 *    straight one (plan P4b §4.1);
 *  - on a kind with implicit pcurves (heightfield, whose (u, v) is the
 *    frame's xy): the edge's own xy projection, with .c.pcurve NONE. For a
 *    curved edge that is the carrier's (x, y) over the edge's range; for a
 *    straight edge, the chord's (x, y) from vs[0] to vs[1], held as a
 *    segment2 that no store owns.
 * The pcurve shares the edge's parameter, so S(pcurve(lambda)) and the edge's
 * point at lambda agree in x and y bit for bit on an implicit kind: the same
 * evaluation gives both.
 *
 * Code that only copies or compares .c.pcurve refs (the editor, the store's
 * plumbing) reads the column directly; the static test
 * check_pcurve_readers.cmake lists those files. */

#include <memory>

#include "litestl/util/memory.h"
#include "ubertopo/curves/deviation.h"
#include "ubertopo/curves/pcurve.h"
#include "ubertopo/curves/surface.h"
#include "ubertopo/topo/complex.h"
#include "ubertopo/topo/curve_geom.h"

namespace ubertopo::topo {

/* The geometry lives in curves/deviation.h, so the daylight fit can
 * certify the edges it writes with the validator's own function. */
using PcurveComponents = curves::PcurveComponents;
using CoedgePcurve = curves::PcurveGeom;

namespace detail {
using curves::XYOfCurve;
} // namespace detail

enum class PcurveRead : uint8_t {
  Ok,
  Kind,       /* missing, dead or of the wrong kind; or stored on an implicit kind */
  Carrier,    /* the curved edge has no usable carrier (validate_curves reports it) */
  Degenerate, /* an implicit chord of zero length in xy (a vertical edge) */
};

/** Coedge c's pcurve on a face whose surface kind is @p ops. */
template <geom::CoordType C>
PcurveRead coedge_pcurve(const Complex<C> &k, CoedgeRef c, const curves::SurfaceKindOps &ops, CoedgePcurve &out)
{
  const attr::PoolStore &st = k.geom;
  const EdgeRef e = k.edge_of(c);
  const attr::PoolRef pc = k.coedges.template get<".c.pcurve">()[c.i];
  const attr::PoolRef cr = k.edges.template get<".e.curve">()[e.i];
  const bool curved = !cr.none();
  out = CoedgePcurve();
  if (ops.implicit_pcurves()) {
    if (!pc.none()) {
      return PcurveRead::Kind;
    }
    out.implicit = true;
    if (curved) {
      const auto rg = k.edges.template get<".e.range">()[e.i];
      auto carrier = edge_carrier(st, cr, rg[0], rg[1]);
      if (!carrier) {
        return PcurveRead::Carrier;
      }
      out.eval = litestl::util::UniquePtr<curves::Curve2>(
          litestl::alloc::New<detail::XYOfCurve>("topo::XYOfCurve", carrier.release()));
    }
    else {
      const auto vs = k.edge_verts(e);
      const auto p0 = geom::to_double3<C>(k.pos(vs[0])), p1 = geom::to_double3<C>(k.pos(vs[1]));
      out.chord = std::make_unique<curves::Segment2>();
      if (curves::Segment2::make(p0[0], p0[1], p1[0], p1[1], *out.chord)) {
        return PcurveRead::Degenerate;
      }
      out.segment = out.chord.get();
      out.eval = out.chord->evaluator();
    }
    out.pe = out.eval->eval_error();
    return PcurveRead::Ok;
  }
  const curves::KindOps *want = curved ? &curves::graph2_kind() : &curves::segment2_kind();
  if (pc.none() || !st.live(pc) || curves::kind_of(pc) != want) {
    return PcurveRead::Kind;
  }
  out.eval = curves::curve2(st, pc);
  if (curved) {
    out.graph = st.try_get<curves::Graph2Pool>(pc);
  }
  else {
    out.segment = st.try_get<curves::Segment2Pool>(pc);
  }
  if (!out.eval || !(out.graph || out.segment)) {
    return PcurveRead::Kind;
  }
  out.pe = out.eval->eval_error();
  return PcurveRead::Ok;
}

/** True if coedge c stores a pcurve ref (for a face without a surface,
 * where every coedge must store none). */
template <geom::CoordType C> bool stores_pcurve(const Complex<C> &k, CoedgeRef c)
{
  return !k.coedges.template get<".c.pcurve">()[c.i].none();
}

} // namespace ubertopo::topo
