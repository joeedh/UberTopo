#pragma once

/* ChartSet: the chart mesh of a layout (plan 2026-12-02-uv-generation §4.4,
 * §4.4a, W3a). The build doesn't cut: a chart that isn't a disk is
 * classified and reported here, and the seam pipeline cuts it (cut.h, W14).
 *
 * What build_chart_set does, in §4.4a's steps:
 *  1. Faces in scope (§4.4): the given faces, or all live faces; minus
 *     Virtual faces, Aperture faces unless included, and faces whose
 *     TessCache status isn't Ok. Each excluded face is listed with a code.
 *     A chart edge has exactly two coedges, on two different faces in scope,
 *     and in Seams mode isn't a seam; in Islands mode the two faces agree on
 *     the stored UV at both ends (bitwise, but -0 equals +0; an unset or
 *     faulty UV agrees with nothing). An edge with more than two coedges is
 *     a seam for this solve, and is listed if two or more of them are in
 *     scope. Charts are the components of a union-find over the faces in
 *     scope across chart edges, numbered by their smallest face row.
 *  2. Orientation: a breadth-first search from each chart's smallest face
 *     row gives each face a sign (+1 keeps its front). A chart edge whose
 *     faces' signs disagree with its coedges' directions is a conflict; a
 *     chart with conflicts is not orientable. An orientable chart is then
 *     flipped, if needed, so the face with the smallest persistent ID has
 *     sign +1: its orientation then doesn't depend on row order.
 *  3. UV vertices: a union-find over the corners, joining, for every chart
 *     edge, the two faces' corners at each of its ends. Each class is a UV
 *     vertex; seams, slits and non-manifold (bow-tie) vertices need no
 *     special case.
 *  4. Triangles: each T(f) triangle's corners mapped to UV vertices, wound
 *     backwards where the face's sign is -1. Two sets over the same UV
 *     vertices (P3): the judge set is T(f); the operator set is what the
 *     solver assembles. It is built as a copy of T(f); apply_overlay() puts
 *     a TessOverlay's flipped triangles in it (W10a).
 *  5. Geometry (uv/param/frame.h): each UV vertex at its source vertex, in
 *     double, centred on the chart's box midpoint rounded to a power-of-two
 *     grid (a centre that moves with the chart, so a translation by a
 *     multiple of the grid step leaves the centred positions bit for bit;
 *     W10a, replacing W3a's mean) and scaled by 2^scale_log2 so the mean edge
 *     length falls in [0.75, 1.5). Each triangle's isometric 2-D frame comes
 *     from these positions.
 *  6. Boundary and topology: a boundary edge is an unordered pair of UV
 *     vertices used by exactly one judge triangle. Boundary edges chain into
 *     loops. chi = V - E + F over UV vertices, unique edges and judge
 *     triangles; b = loops; g from chi and b; the class from those and the
 *     orientability.
 *  7. Pins: each UV vertex's coedges through resolve_pin (layout.h).
 * With ChartOptions::exclude_near_degenerate, step 1 also excludes a face
 * whose T(f) triangles are all near-degenerate (AllNearDegenerate, §4.8). 
 * (Step 8, writing UVs back, belongs to the solve: nothing writes here.)
 *
 * Storage (§4.4a): one structure for every chart, struct-of-arrays, with
 * per-chart ranges (CSR). Faces, corners, UV vertices, triangles and boundary
 * loops lie chart after chart in chart-id order; a chart's faces in row order,
 * a face's corners in TessCache order (loop order), and a chart's UV vertices
 * in order of first appearance among those corners. UV vertex, corner and
 * loop indices are global (into the ChartSet's arrays).
 *
 * Size: corners, UV vertices and triangles are numbered in uint32_t, so a
 * scope with more than ChartOptions::max_corners (2^32 - 1) corners or
 * triangles is refused (TooLarge), never wrapped.
 *
 * Determinism: union-finds keep the smallest index as a class's
 * representative; the per-chart work runs in parallel over fixed chunks of
 * charts and writes only its own ranges, so the result is the same, byte for
 * byte, for any thread count. */

#include <array>
#include <cstdint>
#include <span>
#include <string_view>

#include "litestl/math/vector.h"
#include "litestl/util/vector.h"
#include "ubertopo/topo/complex.h"
#include "ubertopo/topo/tess_cache.h"
#include "ubertopo/topo/tess_overlay.h"
#include "ubertopo/ident/id.h"
#include "ubertopo/uv/layout.h"
#include "ubertopo/uv/param/defaults.h"
#include "ubertopo/uv/param/frame.h"

namespace ubertopo::uv {

using litestl::math::double3;

enum class ChartMode : uint8_t {
  Seams,   /* charts from the layout's seams */
  Islands, /* islands of the input UVs; the seam column is not read */
  Faces,   /* every face in scope is its own chart (the fallback chain's step 4, W13) */
};

/** Why a face in the given scope is not in any chart (§4.8). */
enum class ExcludeCode : uint8_t {
  NotLive,    /* a dead row among the given faces */
  Virtual,    /* face_flags::Virtual */
  Aperture,   /* face_flags::Aperture, and ChartOptions::include_apertures is off */
  Unbuilt,    /* the cache has no entry for the face */
  NoTess,     /* FaceTess failed: ExcludedFace::reason says why (D2) */
  CurvedEdge, /* an edge of the face is curved */
  Surfaced,   /* the face has a surface */
  BadTess,    /* an Ok entry whose corners aren't the face's coedges, one to one (an internal error) */
  AllNearDegenerate, /* every T(f) triangle is near-degenerate (§4.8; ChartOptions::exclude_near_degenerate) */
};
const char *exclude_code_name(ExcludeCode c);

struct ExcludedFace {
  uint32_t face = topo::NONE;
  ExcludeCode code = ExcludeCode::NotLive;
  topo::TessStatus reason = topo::TessStatus::Ok; /* for NoTess */
  uint16_t pad = 0;
};
static_assert(sizeof(ExcludedFace) == 8);

/** A corner in scope whose input UV is not set (Islands mode only). */
struct UvIssue {
  uint32_t coedge = topo::NONE;
  UvState state = UvState::Unset; /* Unset or Fault */
  uint8_t pad[3] = {0, 0, 0};
};
static_assert(sizeof(UvIssue) == 8);

/** §4.4's classes. Non-orientable comes first: a non-orientable chart is
 * that whatever its chi and b. */
enum class ChartClass : uint8_t {
  Disk,          /* orientable, g = 0, b = 1 */
  DiskWithHoles, /* orientable, g = 0, b > 1 */
  Closed,        /* orientable, g = 0, b = 0 (a sphere) */
  Handles,       /* orientable, g > 0, any b */
  NonOrientable,
};
const char *chart_class_name(ChartClass c);

/** A chart's summary. */
struct ChartInfo {
  double3 centre;          /* world position that maps to the origin of uv_pos */
  int32_t chi = 0;         /* V - E + F */
  uint32_t b = 0;          /* boundary loops */
  int32_t g = 0;           /* orientable: handles, (2 - chi - b) / 2; else crosscaps, 2 - chi - b */
  uint32_t conflicts = 0;  /* chart edges whose faces' signs disagree with their coedges */
  int32_t scale_log2 = 0;  /* uv_pos is world minus centre, scaled by 2^scale_log2 */
  /* UV edges used by more than two judge triangles, plus boundary vertices
   * with other than two boundary edges, plus chains that didn't close: 0 on
   * every chart a manifold mesh gives */
  uint32_t irregular = 0;
  uint32_t pins_hard = 0;    /* UV vertices with a Hard pin */
  uint32_t pins_soft = 0;    /* UV vertices whose pinned coedges disagreed (a soft target) */
  uint32_t pins_ignored = 0; /* pinned coedges whose target is unset or a fault */
  ChartClass cls = ChartClass::Disk;
  uint8_t orientable = 1;
  uint8_t pad[2] = {0, 0};
};
static_assert(sizeof(ChartInfo) == 64);

/** One triangle set, struct-of-arrays. A chart's triangles are
 * [chart_off[c], chart_off[c + 1]), its faces' in its face order, each face's
 * in T(f) order. */
struct ChartTris {
  litestl::util::Vector<std::array<uint32_t, 3>> verts; /* UV vertices, wound with the chart's front */
  litestl::util::Vector<uint32_t> face;                 /* owning face row */
  litestl::util::Vector<TriFrame> frame;
  litestl::util::Vector<uint32_t> chart_off; /* charts + 1 */

  uint32_t size() const
  {
    return uint32_t(face.size());
  }
};

/** One chart's ranges: a view onto the ChartSet. */
struct ChartView {
  uint32_t id = topo::NONE;
  uint32_t face_begin = 0, face_end = 0;     /* face slots */
  uint32_t corner_begin = 0, corner_end = 0; /* corners */
  uint32_t uv_begin = 0, uv_end = 0;         /* UV vertices */
  uint32_t judge_begin = 0, judge_end = 0;   /* judge triangles */
  uint32_t op_begin = 0, op_end = 0;         /* operator triangles */
  uint32_t loop_begin = 0, loop_end = 0;     /* boundary loops */

  uint32_t uv_count() const
  {
    return uv_end - uv_begin;
  }
  uint32_t face_count() const
  {
    return face_end - face_begin;
  }
};

/** The most corners (and triangles) a chart set may number: uint32_t
 * indices, with NONE kept free. */
inline constexpr uint64_t kMaxChartCorners = 0xFFFFFFFFull;

struct ChartOptions {
  ChartMode mode = ChartMode::Seams;
  bool include_apertures = false;
  /* the scope's corners and triangles may not exceed this; lowered only by
   * tests of the limit */
  uint64_t max_corners = kMaxChartCorners;
  /* exclude a face whose T(f) triangles are all near-degenerate
   * (AllNearDegenerate, plan §4.8): 2A <= near_degenerate * L1^2 on its
   * corners' world positions in double, the test of uv/param/classes.h.
   * Off by default, so the chart set is the seams' (W3a); the phase-3
   * parameterizers turn it on (MethodTraits::param). */
  bool exclude_near_degenerate = false;
  double near_degenerate = defaults::kNearDegenerate;
  /* Seams mode: one byte per edge row (rows past its end read as 0); an
   * edge whose byte is non-zero is a seam, as if the layout marked it. The
   * seam pipeline's cuts and splits (uv/seam_pipeline.h, W14). Empty: none,
   * so the chart set is the layout's seams alone. */
  std::span<const uint8_t> added_seams;
  /* Seams mode: don't read the layout's seam column, so only added_seams,
   * forced seams and the scope split charts (automatic charting's Auto mode,
   * W15). Off by default. */
  bool ignore_layout_seams = false;
};

enum class ChartBuildCode : uint8_t {
  Ok,
  NoLayout, /* the complex has no such layout: nothing was built */
  TooLarge, /* the scope has more corners or triangles than max_corners: nothing was built */
};

/** The chart mesh (see the header comment). Fields are public for reading;
 * only build_chart_set writes them. */
struct ChartSet {
  ChartMode mode = ChartMode::Seams;
  /* ChartOptions::exclude_near_degenerate as built: whether a face can be
   * excluded as AllNearDegenerate (a reader can tell "no such face" from
   * "not checked") */
  bool exclude_near_degenerate = false;

  /* ---- per chart ---- */
  litestl::util::Vector<ChartInfo> info;
  litestl::util::Vector<uint32_t> face_off; /* charts + 1, into the face slots */
  litestl::util::Vector<uint32_t> uv_off;   /* charts + 1, into the UV vertices */
  litestl::util::Vector<uint32_t> loop_range_off; /* charts + 1, into the boundary loops */

  /* ---- per face slot (faces in scope, chart after chart, in row order) ---- */
  litestl::util::Vector<uint32_t> faces;           /* face row */
  litestl::util::Vector<int8_t> face_sign;         /* +1: keeps its front; -1: reversed */
  litestl::util::Vector<uint32_t> face_corner_off; /* slots + 1, into the corners */
  litestl::util::Vector<uint32_t> face_tri_off;    /* slots + 1, into the judge triangles */

  /* ---- per face row (the faces' capacity) ---- */
  litestl::util::Vector<uint32_t> chart_of_face; /* NONE: not in scope */
  litestl::util::Vector<uint32_t> slot_of_face;  /* NONE: not in scope */

  /* ---- per corner (each one coedge of a face in scope) ---- */
  litestl::util::Vector<uint32_t> corner_coedge;
  litestl::util::Vector<uint32_t> corner_uv;

  /* ---- per UV vertex ---- */
  litestl::util::Vector<double3> uv_pos;   /* centred and scaled (ChartInfo) */
  litestl::util::Vector<uint32_t> uv_vert; /* source vertex row */
  litestl::util::Vector<ident::PersistentId> uv_id; /* the source vertex's persistent ID, for tie-breaks (§4.4) */
  litestl::util::Vector<PinTarget::Kind> uv_pin;
  litestl::util::Vector<litestl::math::double2> uv_pin_target; /* in UV units; (0, 0) if unpinned */
  litestl::util::Vector<uint32_t> uv_coedge_off; /* UV vertices + 1, into uv_coedges */
  litestl::util::Vector<uint32_t> uv_coedges;    /* each UV vertex's coedges, in corner order */

  /* ---- triangles (P3) ---- */
  ChartTris judge; /* T(f): guard rows, acceptance and metrics read these */
  ChartTris op;    /* what the solver assembles: T(f), or a TessOverlay's triangles (apply_overlay) */

  /* ---- boundary loops ---- */
  litestl::util::Vector<uint32_t> loop_off; /* loops + 1, into loop_uv */
  /* UV vertices of each loop, in order; a loop closes back to its first. On
   * an orientable chart each loop runs the way the triangles beside it wind. */
  litestl::util::Vector<uint32_t> loop_uv;

  /* ---- report ---- */
  litestl::util::Vector<ExcludedFace> excluded; /* ascending face row */
  litestl::util::Vector<uint32_t> forced_seams; /* edges with more than two coedges, two or more in scope; ascending */
  litestl::util::Vector<UvIssue> uv_issues;     /* Islands mode: by face row, then corner order */

  uint32_t chart_count() const
  {
    return uint32_t(info.size());
  }
  uint32_t uv_count() const
  {
    return uint32_t(uv_vert.size());
  }
  uint32_t corner_count() const
  {
    return uint32_t(corner_coedge.size());
  }
  uint32_t loop_count() const
  {
    return loop_off.size() == 0 ? 0 : uint32_t(loop_off.size() - 1);
  }
  ChartView chart(uint32_t c) const;
  std::span<const uint32_t> chart_faces(uint32_t c) const
  {
    return {faces.data() + face_off[int(c)], face_off[int(c) + 1] - face_off[int(c)]};
  }
  std::span<const uint32_t> loop(uint32_t l) const
  {
    return {loop_uv.data() + loop_off[int(l)], loop_off[int(l) + 1] - loop_off[int(l)]};
  }
  std::span<const uint32_t> coedges_of_uv(uint32_t u) const
  {
    return {uv_coedges.data() + uv_coedge_off[int(u)], uv_coedge_off[int(u) + 1] - uv_coedge_off[int(u)]};
  }
  /** Every array equal, byte for byte. */
  bool same_as(const ChartSet &o) const;
};

/** Builds @p out (see the header comment) for layout @p layout of @p k.
 * @p faces is the scope; empty means every live face. Reads @p cache if it
 * is current for @p k, and otherwise builds a private one; never writes it.
 * NoLayout, with @p out empty, if the layout doesn't exist; TooLarge, with
 * @p out empty, if the scope numbers too many corners or triangles. */
template <geom::CoordType C>
ChartBuildCode build_chart_set(const topo::Complex<C> &k, std::string_view layout, const ChartOptions &opt,
                               ChartSet &out, std::span<const uint32_t> faces = {},
                               const topo::TessCache<C> *cache = nullptr);

extern template ChartBuildCode build_chart_set<double>(const topo::Complex<double> &, std::string_view,
                                                       const ChartOptions &, ChartSet &, std::span<const uint32_t>,
                                                       const topo::TessCache<double> *);
extern template ChartBuildCode build_chart_set<float>(const topo::Complex<float> &, std::string_view,
                                                      const ChartOptions &, ChartSet &, std::span<const uint32_t>,
                                                      const topo::TessCache<float> *);
extern template ChartBuildCode build_chart_set<geom::Lattice>(const topo::Complex<geom::Lattice> &,
                                                              std::string_view, const ChartOptions &, ChartSet &,
                                                              std::span<const uint32_t>,
                                                              const topo::TessCache<geom::Lattice> *);

/** Rebuilds @p cs's operator set from @p ov: each face's triangles as the
 * overlay has them (its flipped triangles where it cloned the face, T(f)
 * elsewhere), mapped to UV vertices and wound like the judge set, with their
 * frames. @p ov's base must hold the entries @p cs was built from. False,
 * with the operator set a copy of the judge set, if a face's triangle count
 * differs from the chart set's. */
template <geom::CoordType C> bool apply_overlay(const topo::TessOverlay<C> &ov, ChartSet &cs);

extern template bool apply_overlay<double>(const topo::TessOverlay<double> &, ChartSet &);
extern template bool apply_overlay<float>(const topo::TessOverlay<float> &, ChartSet &);
extern template bool apply_overlay<geom::Lattice>(const topo::TessOverlay<geom::Lattice> &, ChartSet &);

} // namespace ubertopo::uv
