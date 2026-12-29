#pragma once

/* Validator (design 01 §8, plan P2 W8). Returns a structured report and never
 * asserts.
 *
 * P2a implements the combinatorial layer. Region checks (invariant W, shell
 * partition, the unbounded region) run only when regions are current
 * (!regions_dirty). The embedding and global layers, and the Euler-Poincare
 * cross-check, land in P2b. */

#include <algorithm>
#include <cstdint>
#include <utility>
#include <vector>

#include "litestl/util/vector.h"
#include "ubertopo/geom/predicates.h"
#include "ubertopo/ident/id.h"
#include "ubertopo/ident/ref.h"
#include "ubertopo/topo/complex.h"

namespace ubertopo::topo {

enum class ValidateCode : uint16_t {
  DeadReference,        /* a link to a freed or out-of-range slot */
  EdgeEndpoints,        /* .e.vs NONE or both ends equal */
  CoedgeNextPrev,       /* prev(next(c)) != c */
  CoedgeChain,          /* end_vert(c) != start_vert(next(c)) */
  CoedgeStartVertex,    /* .c.v disagrees with .e.vs and the sense flag */
  LoopNotClosed,        /* the next-walk doesn't return within .l.size, or leaves the loop */
  LoopSize,             /* .l.size != number of coedges in the loop */
  LoopFace,             /* a loop's .l.f doesn't own it, or a face's loop list is broken */
  LooplessFace,         /* planar faces need a loop */
  FaceEdgeTwice,        /* a face uses one edge twice */
  RadialNotClosed,      /* radial walk broken or prev/next not inverse */
  RadialMembership,     /* radial cycle members don't all use the edge, or miss some */
  EdgeCoedge,           /* .e.c NONE although coedges use the edge (or the reverse) */
  DiskNotClosed,        /* disk walk broken or leaves the vertex */
  DiskInverse,          /* disk prev/next not inverse */
  DiskMembership,       /* disk cycle size != vertex degree */
  VertexEdge,           /* .v.e NONE although edges use the vertex */
  ContainerInvalid,     /* bad kind, index, or freed target */
  ContainerOnFaceVertex, /* a vertex with face (non-embedded) edges has a container */
  DuplicateId,          /* two live elements of one domain share a persistent ID */
  WedgeInvariant,       /* invariant W */
  ShellPartition,       /* a face side in no shell, in two shells, or with the wrong .f.shell */
  ShellRegion,          /* .f.region[side] != the shell's region, or region shell chain broken */
  UnboundedRegion,      /* not exactly one unbounded region, at index 0 */
  VertexLink,           /* Euler-Poincare at a vertex: sector count inconsistent with a planar link */
  /* embedding layer */
  NonPlanarFace,        /* an unflagged face is not exactly planar */
  SpuriousProjection,   /* a projected flag on a planar face without a heightfield, or an invalid axis */
  ProjectionNotAllowed, /* a projected face in a complex built without the opt-in */
  NotProjectable,       /* a projected face is not projectable along its stored axis */
  HoleWinding,          /* a planar face's hole winds like its outer loop */
  RadialOrder,          /* the stored radial order differs from the geometric one */
  ContainerGeometry,    /* an included vertex or wire is not inside its container */
  CurveKind,            /* .e.curve is not live, or not a kind edges accept (P4a) */
  CurveRange,           /* .e.range outside the domain, equal ends, across an offset fold,
                         * or non-zero with no carrier */
  CurveEndpoint,        /* an end vertex lies off the carrier (beyond the §2 tolerance) */
  GeometryUnsupported,  /* non-zero .e.geom_flags (reserved; plan P4b §4.1) */
  /* global layer */
  LoopIntersection,     /* a loop self-intersects, or two loops of a face meet */
  HoleOutside,          /* a hole is not inside its face's outer loop */
  FaceIntersection,     /* two faces meet away from shared vertices and edges */
  WireCrossesFace,      /* a wire meets a face other than at a shared endpoint (P3b C5) */
  RegionsStale,         /* stored regions differ from a fresh build_regions() */
  SkeletonDegenerate,   /* a curved edge's refined skeleton touches its own loop or another
                         * edge of the face, or the edge doesn't flatten (P4b §4.3) */
  /* surfaces and pcurves (plan P4b §4.2; embedding layer) */
  SurfaceKind,          /* .f.surface is not a live, valid surface of an accepted kind */
  PcurveKind,           /* a pcurve of the wrong kind for its edge, one on a coedge of an
                         * unsurfaced face, or one missing on a surfaced face */
  PcurveRange,          /* the pcurve's domain doesn't cover the edge's range, or it leaves
                         * the surface's u domain */
  PcurveVertex,         /* S(pcurve) misses the coedge's end vertex beyond the tolerance */
  PcurveDeviation,      /* the edge leaves S(pcurve) beyond the tolerance, or the bound is
                         * inconclusive within the subdivision cap */
  SurfaceLink,          /* no single piece (road3 link) holds all of the face's pcurves */
  SurfaceOrientation,   /* .f.flags Reversed disagrees with the surface normal */
  EdgeTol,              /* .e.tol not finite, negative, or over .g.max_edge_tol (P4c) */
  HeightfieldFace,      /* a heightfield face not projected along z, or a vertex outside the grid */
  SurfaceGap,           /* a vertex or edge of a heightfield face off the surface (certified) */
};

const char *validate_code_name(ValidateCode c);
/** What is wrong and, where it isn't plain, what to do about it: a sentence for
 * people and scripts, for the faults that building or editing a shape can
 * cause. Empty for the others: faults in how the complex is stored, and those
 * of curves and surfaces. */
const char *validate_code_text(ValidateCode c);

/** For a FaceIntersection: what the message about it depends on. After a refused edit the faces may be gone, so the
 * validators write it down. */
struct CrossingNote {
  bool bound_nothing = false; /* neither face bounds a solid: with the mark on both they could cross */
  bool marked = false;        /* the face with the smaller index has face_flags::MayCross */
  bool other_marked = false;  /* the other one has */
  /** Found by Editor::rebuild_regions: one of the two bounded nothing before and bounds a solid now. */
  bool now_solid = false;
  friend constexpr bool operator==(const CrossingNote &, const CrossingNote &) = default;
};

struct ValidationIssue {
  ValidateCode code;
  ident::ElemKind kind;
  uint32_t index;
  /** A second face involved, or NONE: the other face of a FaceIntersection
   * (the one with the larger index), the face a wire crosses. */
  uint32_t other_face = ident::NONE;
  CrossingNote crossing = {};
};

struct ValidationReport {
  litestl::util::Vector<ValidationIssue> issues;
  uint32_t total = 0;                  /* including issues past the cap */
  static constexpr uint32_t kCap = 256; /* issues recorded */

  void add(ValidateCode c, ident::ElemKind k, uint32_t index, uint32_t other_face = ident::NONE, CrossingNote crossing = {})
  {
    if (issues.size() < kCap) {
      issues.append({c, k, index, other_face, crossing});
    }
    total++;
  }
  bool ok() const
  {
    return total == 0;
  }
  uint32_t count(ValidateCode c) const
  {
    uint32_t n = 0;
    for (const ValidationIssue &i : issues) {
      n += i.code == c;
    }
    return n;
  }
  void print(FILE *out) const;
};

/** Combinatorial (cheap), + Embedding (geometry on topology), + Global
 * (expensive: loop simplicity, face-face intersections, regions recompute). */
enum class ValidateLevel : uint8_t { Combinatorial, Embedding, Global };

/** Which faces the global layer lets cross. */
enum class CrossingRule : uint8_t {
  Marked, /* sheets with the mark face_flags::MayCross may cross each other (may_cross.h) */
  /** No faces may. For callers that take a valid complex to be one in which nothing crosses, as the exact Booleans do. */
  Never,
};

/** The crossings that the rule allows, for a caller that wants to know them. An unfiltered validate_global with
 * CrossingRule::Marked fills it by a search of its own among the faces that may cross, since the check for faults never looks
 * at such pairs. That takes an exact test for each two of them close to each other. The search goes from face to face and
 * ends once `most` pairs are listed and one more is found, so a mesh with many crossings costs little. */
struct AllowedCrossings {
  uint32_t most = 256;
  std::vector<std::pair<uint32_t, uint32_t>> pairs; /* rows of faces, the smaller first, ascending */
  bool more = false;
  uint32_t searched = 0; /* for tests: the faces whose neighbours were looked for */
  uint64_t tested = 0;   /* for tests: the pairs of faces with boxes that meet */

  void add(uint32_t f, uint32_t g)
  {
    if (pairs.size() < most) {
      pairs.push_back({f, g});
    }
    else {
      more = true;
    }
  }
};

/** The vertex columns the non-template checks need. */
struct VertexTopoView {
  const attr::Column<uint32_t> &e;
  const attr::Column<ident::ContainerRef> &container;
  const attr::Column<ident::PersistentId> &id;
  const attr::BoolColumn &live;
  uint32_t capacity;
};

/** Combinatorial layer over the coordinate-independent domains. */
void validate_combinatorial(const ComplexBase &k, const VertexTopoView &v, ValidationReport &rep);
/** The part of the combinatorial layer that reads what build_regions writes
 * (plan 2026-11-22 §8): vertex and edge containers (live; none on a face
 * vertex), unique region IDs, and the shell and region structure with
 * invariant W (skipped while regions are dirty, as in the full layer). It
 * assumes nothing about links: coedges it can't follow are skipped, never
 * read out of range. It reports at least the region issues the full layer
 * reports, and may report more where the full layer stops at a broken link.
 * For rebuild_regions barriers, whose other topology earlier commits
 * validated. A flat, parallel pre-check (validate_regions.cc) settles the
 * usual clean case; otherwise the walk runs, and reports. */
void validate_regions(const ComplexBase &k, const VertexTopoView &v, ValidationReport &rep);

/** Restricts the embedding and global layers to some elements (sorted,
 * unique index lists; plan P3 §3.6). Face-face contact is checked for every
 * pair with at least one listed face; containers for listed vertices and
 * edges; radial order for listed edges. RegionsStale runs only if
 * @p regions is set. */
class FaceGrid;

/** Counts live elements holding a persistent ID (the editor's index): lets
 * the local combinatorial layer check ID uniqueness without a scan. */
struct IdOracle {
  virtual ~IdOracle() = default;
  /** @p kind: Vertex, Edge or Face. */
  virtual uint32_t count(ident::ElemKind kind, ident::PersistentId id) const = 0;
};

/** What the check for crossing faces did, for tests: a count is the same on
 * every machine, unlike a time. It adds to the counts. The comments are about
 * validate_global_grid. In an unfiltered validate_global `pairs` are pairs of
 * faces, `full` the exact tests of an edge or a wire's segment with a triangle,
 * and `trees` stays 0. */
struct CrossingWork {
  uint64_t faces = 0; /* listed faces whose surroundings were searched, but for those with nothing to search in */
  uint64_t trees = 0; /* trees over the mesh's triangles that were built: two if some faces may cross and others may not */
  uint64_t candidates = 0; /* what lay in the grid's cells or the tree's leaves that were searched */
  uint64_t pairs = 0; /* pairs of triangles with boxes that meet */
  uint64_t full = 0;  /* the pairs of these that the cheap test left open (triangle_pair.h) */
};

/** How the check for crossing faces finds the triangles near one: in the
 * grid, or in a tree that it builds for this one check (triangle_tree.h). The
 * reports are the same. */
enum class CrossingSearch : uint8_t {
  Auto, /* the tree if it pays for being built (validate_grid.cc, tree_pays) */
  Grid,
  Tree,
};

struct ValidateFilter {
  litestl::util::Vector<uint32_t> faces, edges, verts;
  /** Listed faces whose surface an edit didn't change (sorted; Editor::
   * surface_kept): the filtered global layer doesn't look for what they cross.
   * A pair with a listed face that isn't here is checked from that face. */
  litestl::util::Vector<uint32_t> kept;
  bool regions = false;
  /** The editor's face-box grid, flushed (else a filtered global layer
   * builds one: O(N)). */
  const FaceGrid *grid = nullptr;
  /** The editor's ID index (else the combinatorial layer runs in full). */
  const IdOracle *ids = nullptr;
  /** The editor's TessCache<C> (EditTess), current: T(f) is read from it,
   * not made again (plan 2026-12-02-uv-generation W1c), and a grid's large
   * faces' triangles are read from it by index. Untyped, as the filter is
   * coordinate-independent; vdetail::filter_tess<C> reads it. Null: a
   * filtered pass with a grid builds a private cache. */
  const void *tess = nullptr;
  /** Counts what the check for crossing faces does, if set. */
  CrossingWork *work = nullptr;
  /** For tests: anything but Auto forces one way of searching. */
  CrossingSearch search = CrossingSearch::Auto;

  static bool has(const litestl::util::Vector<uint32_t> &v, uint32_t i)
  {
    return std::binary_search(v.begin(), v.end(), i);
  }
  bool face(uint32_t f) const
  {
    return has(faces, f);
  }
  bool edge(uint32_t e) const
  {
    return has(edges, e);
  }
  bool vert(uint32_t v) const
  {
    return has(verts, v);
  }
};

/** Embedding and global layers (validate_geom.cc); run only on complexes
 * that pass the combinatorial layer. A null filter checks everything.
 * @p rule: the crossings that validate_global leaves out. @p allowed, if set,
 * gets those; only without a filter. @p work, if set, counts what the search for
 * faults did, also only without a filter, which has its own. */
template <geom::CoordType C>
void validate_embedding(const Complex<C> &k, ValidationReport &rep, const ValidateFilter *filter = nullptr);
template <geom::CoordType C>
void validate_global(const Complex<C> &k, ValidationReport &rep, const ValidateFilter *filter = nullptr,
                     CrossingRule rule = CrossingRule::Marked, AllowedCrossings *allowed = nullptr,
                     CrossingWork *work = nullptr);

/** The embedding layer's curve checks (validate_curves.cc): CurveKind,
 * CurveRange, CurveEndpoint, GeometryUnsupported. Edges only. */
template <geom::CoordType C>
void validate_curves(const Complex<C> &k, ValidationReport &rep, const ValidateFilter *filter = nullptr);

/** The embedding layer's surface checks (validate_surfaces.cc, plan P4b
 * §4.2): SurfaceKind, PcurveKind, PcurveRange, SurfaceLink, PcurveVertex,
 * PcurveDeviation, SurfaceOrientation. With a filter: its faces and the
 * faces around its edges. */
template <geom::CoordType C>
void validate_surfaces(const Complex<C> &k, ValidationReport &rep, const ValidateFilter *filter = nullptr);

/** The global layer restricted to @p filter, over @p grid (validate_grid.cc). */
template <geom::CoordType C>
void validate_global_grid(const Complex<C> &k, ValidationReport &rep, const ValidateFilter &filter, const FaceGrid &grid,
                          CrossingRule rule = CrossingRule::Marked);

/** Combinatorial layer restricted to @p filter and its one-ring (plan P3b
 * C9; validate_local.cc). Needs filter.ids. */
void validate_combinatorial_local(const ComplexBase &k,
                                  const VertexTopoView &v,
                                  const ValidateFilter &filter,
                                  ValidationReport &rep);

/** The layers up to @p level, over the whole complex.
 *
 * At the global level a complex can be valid though faces cross: those that may (@p rule, may_cross.h). A caller that
 * needs a complex in which nothing crosses passes CrossingRule::Never.
 *
 * Which faces bound a solid is read from the stored regions. If the topology or a position changed since they were
 * built, the answer about faces with the mark is provisional: a face made since then counts as bounding nothing. Build
 * the regions first for a final one.
 *
 * @p allowed, if set, gets the crossings that @p rule allows. The global level finds them, so it stays empty if an earlier
 * one found a fault. */
template <geom::CoordType C>
ValidationReport validate(const Complex<C> &k, ValidateLevel level = ValidateLevel::Combinatorial,
                          CrossingRule rule = CrossingRule::Marked, AllowedCrossings *allowed = nullptr)
{
  ValidationReport rep;
  const VertexTopoView v{k.verts.template get<".v.e">(),
                         k.verts.template get<".v.container">(),
                         k.verts.template get<".id">(),
                         k.verts.template get<".live">(),
                         k.verts.capacity()};
  validate_combinatorial(k, v, rep);
  if (rep.ok() && level >= ValidateLevel::Embedding) {
    validate_embedding(k, rep);
  }
  if (rep.ok() && level >= ValidateLevel::Global) {
    validate_global(k, rep, nullptr, rule, allowed);
  }
  return rep;
}

/** Local validation (plan P3 §3.6, C14): the whole combinatorial layer (linear
 * and cheap), then the embedding and global layers restricted to @p filter. */
template <geom::CoordType C> ValidationReport validate_local(const Complex<C> &k, const ValidateFilter &filter)
{
  ValidationReport rep;
  const VertexTopoView v{k.verts.template get<".v.e">(),
                         k.verts.template get<".v.container">(),
                         k.verts.template get<".id">(),
                         k.verts.template get<".live">(),
                         k.verts.capacity()};
  if (filter.ids) {
    validate_combinatorial_local(k, v, filter, rep);
  }
  else {
    validate_combinatorial(k, v, rep);
  }
  if (rep.ok()) {
    validate_embedding(k, rep, &filter);
  }
  if (rep.ok()) {
    validate_global(k, rep, &filter);
  }
  return rep;
}

extern template void validate_embedding<double>(const Complex<double> &, ValidationReport &, const ValidateFilter *);
extern template void validate_embedding<float>(const Complex<float> &, ValidationReport &, const ValidateFilter *);
extern template void validate_embedding<geom::Lattice>(const Complex<geom::Lattice> &, ValidationReport &, const ValidateFilter *);
extern template void validate_global<double>(const Complex<double> &, ValidationReport &, const ValidateFilter *, CrossingRule, AllowedCrossings *,
                                             CrossingWork *);
extern template void validate_global<float>(const Complex<float> &, ValidationReport &, const ValidateFilter *, CrossingRule, AllowedCrossings *,
                                            CrossingWork *);
extern template void validate_global<geom::Lattice>(const Complex<geom::Lattice> &, ValidationReport &, const ValidateFilter *, CrossingRule, AllowedCrossings *,
                                                    CrossingWork *);
#define UT_VGRID_EXTERN(C)                                                                                            \
  extern template void validate_global_grid<C>(const Complex<C> &, ValidationReport &, const ValidateFilter &,        \
                                               const FaceGrid &, CrossingRule);
UT_VGRID_EXTERN(double)
UT_VGRID_EXTERN(float)
UT_VGRID_EXTERN(geom::Lattice)
#undef UT_VGRID_EXTERN

/** The largest .e.tol of the edges at @p v (plan P4c D3): what every check
 * at a vertex adds to its tolerance. */
template <geom::CoordType C> double vertex_edge_tol(const Complex<C> &k, VertRef v)
{
  const auto &tol = k.edges.template get<".e.tol">();
  double m = 0;
  k.for_each_edge_at(v, [&](EdgeRef e) {
    const double t = tol[e.i];
    if (t > m) {
      m = t; /* a NaN or negative value is EdgeTol's report and adds nothing */
    }
  });
  return m;
}

} // namespace ubertopo::topo
