#pragma once

/* The UV API (plan 2026-12-02-uv-generation §4.8, P5; W17, plan
 * docs/plans/2026-12-08-uv-w17-api.md): unwrap a layout of a complex, or of
 * an editor's complex, and write the result.
 *
 * Stages. unwrap() runs charting and parameterization (unwrap_auto,
 * seam_pipeline.h; Seams mode is W14's unwrap_seams), then packing (pack(),
 * pack/pack.h) unless the pack mode is None, then builds the write set
 * (UnwrapPlan) and applies it. The single stages of §4.8 are the existing
 * functions: charts = build_chart_set (and auto_chart), parameterize
 * (param/chain.h) and pack (pack/pack.h).
 *
 * What is written (the plan's "Stages" and "The seam rule"):
 *  - coord: every corner of the final chart set gets its UV vertex's UV;
 *    corners of excluded faces and of faces outside the scope are left
 *    (clear_unplaced unsets the first);
 *  - chart (write_chart_ids): offset + chart index on each charted face of
 *    the scope, NONE on an excluded one; offset is 1 + the largest non-NONE
 *    id on a live face outside the scope (0 if none), so ids never collide;
 *  - page: the chart's page number (first_page + index; the UDIM tile index
 *    in UDIM mode), or NONE (not placed, pack mode None, excluded). Created
 *    only when packing runs; under None written only if it exists. Its
 *    default is 0, so a face never written reads page 0;
 *  - seam (write_added_seams): the added seams (cuts, splits, face pieces,
 *    automatic charts) are set. In Auto mode the layout's seams were
 *    ignored, so every edge whose coedges all lie on charted faces loses its
 *    bit first; an edge touching a face outside the final set keeps it. An
 *    edge between a charted face and a live face outside the scope (a
 *    partial unwrap) is set: the unwrap treated it as a chart boundary. Only
 *    bits that change are written;
 *  - a chart with a non-finite UV (never expected: the pipeline gives finite
 *    UVs) writes no coord, chart id or page, and is counted.
 * Rebuilding the chart set from the written layout (Seams mode) gives the
 * result's charts, except in Auto mode with write_added_seams off.
 *
 * Two write paths (P5), applying one UnwrapPlan:
 *  - bulk (a Complex): direct column writes; an outside write, which moves
 *    k.version(), unfreezes the complex, and, for an editor holding it,
 *    drops its caches and journal at its next operation;
 *  - editor: one transaction ("unwrap") of set_attr_bulk calls, one undo
 *    step, after one barrier transaction for all the columns the unwrap had
 *    to add (seam, chart, page; UnwrapReport::undo_steps counts both). A
 *    refusal after the barrier undoes it (when the editor has a journal).
 * Both create the same columns in the same order, so the complexes come out
 * byte for byte equal (content_hash).
 *
 * Caches: the editor path reads ed.tess(), which the editor keeps by the
 * rows its edits mark (§2's update lesson). The bulk path reads @p cache if
 * it is current for k, and otherwise builds a private one. Neither writes
 * the client's cache; UV columns aren't stamped (tess_stamps), so a cache
 * current before the write is current after it.
 *
 * Guarantees (§4.8): never throws (any exception gives Internal; the editor
 * path then takes back what it did, but an exception in the middle of a bulk
 * write can leave a partial write, and
 * the editor's own abort paths, a write outside a transaction or a locked
 * write guard, aren't exceptions; built with exceptions off, as forgedcc
 * builds, nothing is caught and Internal is never returned); never writes
 * a non-finite UV other than unset_uv() (clear_unplaced); never
 * writes the client's cache; deterministic (P1). Determinism::Relaxed is
 * accepted and behaves as Strict: no stage has a relaxed mode yet. */

#include <cstdint>
#include <span>
#include <string_view>
#include <type_traits>

#include "litestl/math/vector.h"
#include "litestl/util/vector.h"
#include "ubertopo/topo/complex.h"
#include "ubertopo/topo/edit/editor.h"
#include "ubertopo/topo/tess_cache.h"
#include "ubertopo/uv/chart/chart_set.h"
#include "ubertopo/uv/pack/pack.h"
#include "ubertopo/uv/param/chain.h"
#include "ubertopo/uv/seam_pipeline.h"

namespace ubertopo::uv {

enum class Determinism : uint8_t { Strict, Relaxed };

enum class UnwrapCode : uint8_t {
  Ok,
  NoLayout,    /* no such layout: nothing written */
  TooLarge,    /* the scope numbers too many corners: nothing written */
  BadFace,     /* a face in the scope isn't a live row: nothing written */
  EditRefused, /* the editor refused, see UnwrapReport::edit. Wrote nothing */
  Internal,    /* an exception was caught */
};
const char *unwrap_code_name(UnwrapCode c);

struct UnwrapOptions {
  std::string_view layout; /* the layout's name (no default layout, P7) */
  /* the charting mode (Seams by default), automatic charting, merging and
   * the seam pipeline with its method chain */
  AutoOptions charting;
  bool include_apertures = false;
  Determinism determinism = Determinism::Strict;
  PackOptions pack; /* PackMode::None: no packing */
  bool write_added_seams = true;
  bool write_chart_ids = true;
  /* Unset the UVs of the scope's faces that end without a place: the excluded
   * ones and, when packing, those of charts pack() couldn't place. Off, an
   * excluded face keeps its UVs and an unplaced chart gets unpacked ones.
   * Pinned corners keep theirs, which are the pins' targets. */
  bool clear_unplaced = false;

  UnwrapOptions()
  {
    charting.mode = ChartingMode::Seams;
  }
};

struct UnwrapReport {
  UnwrapCode code = UnwrapCode::Ok;
  topo::EditReport edit; /* EditRefused: the editor's report */
  uint32_t bad_face = topo::NONE;
  SeamReport seam;
  MethodFlips flips; /* round 0's flip pass: faces cloned */
  AutoChartReport charting;
  PackReport pack;
  litestl::util::Vector<ExcludedFace> excluded; /* the final set's */
  uint32_t charts = 0;
  uint32_t chart_offset = 0;
  uint32_t corners_written = 0, faces_written = 0;
  uint32_t corners_cleared = 0; /* clear_unplaced: corners that had a UV */
  uint32_t seams_set = 0, seams_cleared = 0;
  uint32_t nonfinite_charts = 0; /* charts not written for a non-finite UV (0 expected) */
  bool private_cache = false;    /* the bulk path built its own TessCache */
  /* editor path */
  uint32_t columns_added = 0; /* in one barrier transaction, before the write */
  uint32_t undo_steps = 0;    /* transactions: the barrier, if any, and the values */
  uint64_t txn_id = 0;        /* the values' transaction */
  /* every transaction committed, oldest first (undo_steps ids); empty unless Ok */
  litestl::util::Vector<uint64_t> txns;
};

/** The columns an unwrap adds to its layout if they are missing. The layout
 * itself (coord) must exist. */
inline LayoutColumns unwrap_columns(const UnwrapOptions &opt)
{
  return {.seam = opt.write_added_seams, .chart = opt.write_chart_ids, .page = opt.pack.mode != PackMode::None};
}

/** What an unwrap writes: rows and values per column. need_* says which
 * columns the appliers create if missing. */
struct UnwrapPlan {
  litestl::util::Vector<uint32_t> coord_rows; /* coedge rows */
  litestl::util::Vector<litestl::math::float2> coord;
  litestl::util::Vector<uint32_t> chart_rows; /* face rows */
  litestl::util::Vector<uint32_t> chart;
  litestl::util::Vector<uint32_t> page_rows; /* face rows */
  litestl::util::Vector<uint32_t> page;
  litestl::util::Vector<uint32_t> seam_rows; /* edge rows */
  litestl::util::Vector<uint8_t> seam;
  bool need_seam = false, need_chart = false, need_page = false;
};

/** The stages' results, for callers and tests that read more than the
 * report. */
struct UnwrapResult {
  SeamResult seam; /* the final chart set and its UVs before packing */
  PackResult pack; /* the packed UVs (as given under PackMode::None) */
  UnwrapPlan plan;
};

/** The shared computation: charting, parameterization, packing and the
 * write set, reading @p cache (current for @p k). Writes nothing. */
template <geom::CoordType C>
UnwrapCode plan_unwrap(const topo::Complex<C> &k, const UnwrapOptions &opt, const topo::TessCache<C> &cache,
                       std::span<const uint32_t> faces, UnwrapResult &out, UnwrapReport &rep);

/** The bulk path (see the header comment). @p faces: the scope (empty:
 * every live face; duplicates are ignored). @p keep, if given, gets the
 * stages' results. */
template <geom::CoordType C>
UnwrapCode unwrap(topo::Complex<C> &k, const UnwrapOptions &opt, UnwrapReport &rep,
                  std::span<const uint32_t> faces = {}, const std::type_identity_t<topo::TessCache<C>> *cache = nullptr,
                  UnwrapResult *keep = nullptr);

/** The editor path (see the header comment). */
template <geom::CoordType C>
UnwrapCode unwrap(topo::Editor<C> &ed, const UnwrapOptions &opt, UnwrapReport &rep,
                  std::span<const uint32_t> faces = {}, UnwrapResult *keep = nullptr);

#define UT_API_EXTERN(C)                                                                                           \
  extern template UnwrapCode plan_unwrap<C>(const topo::Complex<C> &, const UnwrapOptions &,                      \
                                            const topo::TessCache<C> &, std::span<const uint32_t>,               \
                                            UnwrapResult &, UnwrapReport &);                                      \
  extern template UnwrapCode unwrap<C>(topo::Complex<C> &, const UnwrapOptions &, UnwrapReport &,                 \
                                       std::span<const uint32_t>, const std::type_identity_t<topo::TessCache<C>> *, UnwrapResult *);    \
  extern template UnwrapCode unwrap<C>(topo::Editor<C> &, const UnwrapOptions &, UnwrapReport &,                  \
                                       std::span<const uint32_t>, UnwrapResult *);
UT_API_EXTERN(double)
UT_API_EXTERN(float)
UT_API_EXTERN(geom::Lattice)
#undef UT_API_EXTERN

} // namespace ubertopo::uv
