#pragma once

/* uvlab's Blender comparison (plan 2026-12-02-uv-generation §8.1, P4, W7).
 * Blender's unwrap is context, never a target: its numbers are shown next to
 * ours, measured with our metrics.
 *
 * The round trip has three steps; tools/uv/blender_compare.mjs runs them all:
 *  1. `ut_uvlab --export-blender=DIR` writes each selected case point as an
 *     interchange file (export.json plus one <key>.bin per case; the format
 *     is below). A case Blender can't represent (P4: CaseOut::blender) is
 *     listed as "n/a" with the registry's reason, and nothing else is written
 *     for it.
 *  2. tools/uv/blender_compare.py, in headless Blender, builds each mesh,
 *     sets its seams, pins and input UVs, unwraps it with Angle Based,
 *     Conformal and Minimum Stretch, and writes the per-corner UVs (the
 *     results format, below).
 *  3. The methods blender-abf, blender-conformal and blender-minstretch read
 *     the results back (BlenderMethod). Generated cases read
 *     source/ubertopo/tests/data/uv/blender/ (in the repository); .blend
 *     meshes read <blend dir>/blender/ (local only: the corpus is private,
 *     OI-UV-1).
 *
 * Keys: a case point is named by its uvlab slug ("S1-p0", "T7-p0-s1",
 * "blend-nami-plane"). Corners are the UvTestMesh's corners in order, which
 * are Blender's loops in order: polygon p is Blender polygon p, and its
 * corners keep their order, so no index map is stored.
 *
 * The export format ("ubertopo-uv-blender-export-1"), all little-endian:
 *   export.json: { format, source, cases: [ { key, label, status ("export" or
 *     "n/a" or "skipped"), reason, file, hash (mesh_hash as 16 hex digits), positions,
 *     polygons, corners, unselected, offsets: { positions, loop_start,
 *     corner_vert, select }, layouts: [ { name, uvs_set, pins, seams, uv,
 *     pin, seam } ] } ] }
 *   <key>.bin, at the offsets given (bytes):
 *     positions    float64 x 3 per position (Blender rounds them to float32)
 *     loop_start   uint32 per polygon + 1 (each polygon is one loop: a case
 *                  with holes is n/a)
 *     corner_vert  uint32 per corner
 *     select       uint8 per polygon, padded to 4 bytes: 1 to unwrap; 0 for
 *                  Virtual and Aperture faces, which no chart takes
 *     per layout:
 *       uv         float32 x 2 per corner (unset UVs are NaN)
 *       pin        uint8 per corner, padded to 4 bytes; only corners with a
 *                  finite UV are pinned (a pin without a target is ignored,
 *                  as resolve_pin does)
 *       seam       uint32 x 2 per seam: position pairs
 *
 * The results format ("ubertopo-uv-blender-1"):
 *   manifest.json: { format, blender: { version, hash }, settings, methods,
 *     cases: [ { key, label, status ("ok", "n/a", "skipped" or "error"), reason, file,
 *     hash, polygons, corners, layouts: [ { name, roundtrip, methods: {
 *     abf|conformal|minstretch: { status ("ok" or "error"), error, offset,
 *     pins, pins_kept, warnings } } } ] } ] }
 *   <key>.bin: float32 x 2 per corner for each method that is "ok", at its
 *     offset (bytes).
 *
 * Import: for each layout L of a case and each Blender method M whose result
 * is ok and whose case hash matches the mesh (else the data is stale), the
 * mesh gains a layout "L@blender-M" holding Blender's UVs, with L's pins and
 * seams, before it is built (add_imported_layouts). The method is measured
 * per island of that layout (ChartMode::Islands), like `reference`, and as
 * packed output: Blender packs its islands into the unit square, so overlaps
 * between islands count. A run without data is Refused with a reason from
 * ImportCode; P4's n/a and skipped points are shown as "no input" (grey),
 * the rest as refusals.
 *
 * Blender's failures (plan 2026-12-02-uv-generation §15 item 1, W8b). A run
 * with data is Failed, rather than measured as if Blender had solved it:
 *  - when Blender warned that it failed to solve islands ("Unwrap failed to
 *    solve 1 of 1 island(s)"): those islands keep whatever UVs they were
 *    reset to. The warning doesn't say which islands, so every chart fails,
 *    with the warning as the reason;
 *  - when an island has zero UV area: A, the sum of |A_uv| over its judge
 *    triangles, is 0, so every triangle is collinear in float (Angle Based
 *    and Conformal collapse P1 kind=2's island to a point and warn
 *    nothing). That chart fails, with the reason "zero-area island".
 * The UVs are still measured and drawn.
 *
 * Size: the stored data for the generated cases is kept small (W7: well
 * under 5 MB), so the export skips a case point with more than
 * kStoredCornerLimit corners (summed over its layouts) unless told
 * otherwise; the .blend meshes' results are local and have no limit. */

#include <cstdint>
#include <span>
#include <string_view>

#include "litestl/math/vector.h"
#include "litestl/util/string.h"
#include "litestl/util/vector.h"
#include "support/json.h"
#include "support/uv_mesh.h"
#include "ubertopo/uv/param/method.h"

namespace ubertopo::test::uvlab {

namespace util = litestl::util;

inline constexpr uint32_t kStoredCornerLimit = 16384;

enum class BlenderKind : uint8_t { Abf, Conformal, MinStretch };
inline constexpr int kBlenderKinds = 3;
/** The results' key for @p k: "abf", "conformal", "minstretch". */
const char *blender_kind_key(BlenderKind k);

/** Whether a blender-* run has Blender's UVs, and if not, why. */
enum class ImportCode : uint8_t {
  Ok,
  Missing,       /* no results for the case, layout or method */
  NotApplicable, /* P4: Blender can't represent the case */
  Skipped,       /* not stored: the case point is above the export's size limit */
  Failed,        /* Blender failed on the case (an error, or a topology change) */
  Stale,         /* the case's mesh changed since the results were made */
};
/** The refusal reason for @p c (a string literal; null for Ok). */
const char *import_reason(ImportCode c);

/** The reason of a chart with zero UV area (see the header comment). */
inline constexpr const char *kZeroAreaIsland = "zero-area island";

/** True if Blender's @p warnings say it failed to solve some island. */
bool blender_failed_to_solve(std::string_view warnings);

/** blender-abf, blender-conformal, blender-minstretch. uvlab binds a fresh
 * one per run, with the run's ImportCode and, if Blender failed to solve
 * islands, its warning (failed_warning(); it must outlive the run's output,
 * whose reason points at it); the prototypes (blender_methods()) carry
 * Missing. */
class BlenderMethod final : public uv::Method {
public:
  explicit BlenderMethod(BlenderKind kind, ImportCode code = ImportCode::Missing, const char *failed = nullptr)
      : kind_(kind), code_(code), failed_(failed)
  {
  }
  const char *name() const override;
  const char *description() const override;
  uv::MethodTraits traits() const override
  {
    return {uv::ChartMode::Islands, true};
  }
  /** With ImportCode::Ok: Blender's UVs from in.layout (an imported layout),
   * bit for bit; a chart with an unset UV is Refused. Then, with a failed
   * warning, every other chart is Failed with it as the reason; without
   * one, a chart of zero UV area is Failed (kZeroAreaIsland). Otherwise
   * every chart is Refused with import_reason(code), and n/a sets
   * no_input. */
  void run(const uv::MethodInput &in, uv::MethodOutput &out) const override;
  BlenderKind kind() const
  {
    return kind_;
  }

private:
  BlenderKind kind_;
  ImportCode code_;
  const char *failed_; /* Blender's "failed to solve" warning, or null */
};

/** The three prototypes, in BlenderKind order. */
std::span<const BlenderMethod *const> blender_methods();
/** The prototype named @p name, or nullptr. */
const BlenderMethod *find_blender_method(std::string_view name);
/** @p m as a Blender prototype, or nullptr. */
const BlenderMethod *as_blender_method(const uv::Method *m);

/** "L@blender-abf": the layout holding Blender's UVs for layout @p layout. */
util::string imported_layout_name(std::string_view layout, BlenderKind k);

/* ---- the stored results ---- */

struct StoredRun {
  bool ok = false;
  util::string error, warnings;
  uint64_t offset = 0;
  uint32_t pins = 0, pins_kept = 0;
};

struct StoredLayout {
  util::string name, roundtrip;
  StoredRun run[kBlenderKinds];
};

struct StoredCase {
  util::string key, label, status, reason, file;
  uint64_t hash = 0;
  uint32_t polygons = 0, corners = 0;
  util::Vector<StoredLayout> layouts;
};

struct BlenderStore {
  util::string dir;
  util::string error; /* why it couldn't be read; empty if it was */
  util::string version, build_hash;
  util::Vector<StoredCase> cases;

  bool ok() const
  {
    return error.size() == 0;
  }
  const StoredCase *find(std::string_view key) const;
  /** The stored run of method @p k on layout @p layout of case @p key, or
   * nullptr. */
  const StoredRun *find_run(std::string_view key, std::string_view layout, BlenderKind k) const;
};

/** Blender's warning for method @p k on layout @p layout of case @p key if
 * it says Blender failed to solve islands (blender_failed_to_solve), else
 * nullptr. The pointer is into @p s, so it lives as long as the store. */
const char *failed_warning(const BlenderStore *s, std::string_view key, std::string_view layout, BlenderKind k);

/** Reads @p dir/manifest.json. False, with s.error set, if it can't. */
bool read_store(std::string_view dir, BlenderStore &s);

/** Blender's UVs for corner layout @p layout of case @p key (one float2 per
 * corner of @p mesh, which must be the mesh the results were made from), or
 * why there are none. @p detail gets a longer explanation for reports, or
 * with Ok, Blender's warnings (such as "Unwrap failed to solve 1 of 1
 * island(s)": the island's UVs are then whatever they were reset to). */
ImportCode load_imported(const BlenderStore *s, std::string_view key, const UvTestMesh &mesh, uint32_t layout,
                         BlenderKind k, util::Vector<litestl::math::float2> &uv, util::string &detail);

/** For each of @p mesh's layouts (the first @p layouts of them) and each
 * kind in @p kinds: loads Blender's UVs and appends the imported layout to
 * @p mesh (with the source layout's pins and seams). @p codes gets one code
 * per layout and kind (layout-major). @p note gets a line for reports if any
 * run has no data, and Blender's first warning. */
void add_imported_layouts(UvTestMesh &mesh, uint32_t layouts, const BlenderStore *s, std::string_view key,
                          std::span<const BlenderKind> kinds, util::Vector<ImportCode> &codes, util::string &note);

/* ---- the export ---- */

/** One case point to export: its key and label, the mesh, and P4's verdict. */
struct ExportItem {
  std::string_view key, label;
  const UvTestMesh *mesh = nullptr;
  bool applies = true;
  std::string_view reason; /* why not, if !applies */
  /* above this many corners (summed over the layouts) the case is
   * "skipped", to keep the stored data small; 0: no limit */
  uint32_t max_corners = 0;
};

/** Writes @p item's <key>.bin into @p dir (unless n/a) and its entry into
 * @p w (inside an open array). A mesh with a polygon of several loops, or
 * with no layout, is n/a; @p exported says whether the case was written.
 * False, with @p err set, if the file can't be written. */
bool export_item(std::string_view dir, const ExportItem &item, json::Writer &w, util::string &err,
                 bool *exported = nullptr);

/** A mesh's export: the bytes of <key>.bin and the offsets of its sections,
 * as export.json gives them (tests read it back). */
struct ExportedMesh {
  util::Vector<uint8_t> bin;
  uint64_t positions = 0, loop_start = 0, corner_vert = 0, select = 0;
  struct Layout {
    uint64_t uv = 0, pin = 0, seam = 0;
    uint32_t uvs_set = 0, pins = 0, seams = 0;
  };
  util::Vector<Layout> layouts;
  uint32_t unselected = 0;
};
/** Lays out @p m's export (see the header comment). False if a polygon has
 * several loops. */
bool encode_export(const UvTestMesh &m, ExportedMesh &out);

} // namespace ubertopo::test::uvlab
