#pragma once

/* uvlab, the UV runner (plan 2026-12-02-uv-generation §6.4, W6): runs UV
 * methods over the pathological cases (§7) and the local .blend meshes
 * (OI-UV-1), and writes a static report for people. Not a ctest: tests
 * assert on metrics; this shows them.
 *
 * For each selected case x point x coordinate type x layout x method it:
 *  1. builds the case's UvTestMesh into a complex (a .blend mesh drops the
 *     faces the builder refuses, blend_mesh.h) and its TessCache;
 *  2. builds the ChartSet in the method's chart mode (MethodTraits); for a
 *     phase-3 stage (MethodTraits::param, W10b), uv::build_method_chart_set,
 *     with the stage's exclusions and flip pass;
 *  3. runs the method (uv/param/method.h) for one UV per UV vertex;
 *  4. measures them (uv/metrics/metrics.h; overlaps between charts only for
 *     packed output);
 *  5. renders the chosen views (uv/debug/views.h) as compressed PNGs;
 *  6. grades a phase-3 stage on a generated case against the expectation
 *     table (support/uv_expect_eval.h: the entries of the method's family
 *     and the floor);
 *  7. writes the run's metrics.json and report.html.
 * Then it writes index.html, the contact sheet (a table per group: one row
 * per case, point, coordinate type and layout; per method a column of
 * thumbnails and one per metric summary; red marks on refusals, failures,
 * flips and overlaps; an empty column for phase 2's expected outcome), and
 * summary.json with every run for machines.
 *
 * Output layout (relative links only, no scripts, so the directory can be
 * zipped or published as is):
 *   index.html, summary.json, [timing.json]
 *   runs/<case>-p<point>[-s<seed>]-<coord>-L<layout>-<method>/
 *     metrics.json, report.html, <view>.png
 * Every file is a function of the options and the code: running again gives
 * the same bytes. Wall times exist only in timing.json, written with
 * --timing. */

#include <cstdint>
#include <span>
#include <string_view>

#include "blender.h"
#include "gen/uv_cases/expect.h"
#include "gen/uv_cases/registry.h"
#include "litestl/util/string.h"
#include "litestl/util/vector.h"
#include "support/blend_mesh.h"
#include "support/uv_expect_eval.h"
#include "ubertopo/uv/debug/views.h"
#include "ubertopo/uv/metrics/metrics.h"
#include "ubertopo/uv/param/method.h"
#include "ubertopo/uv/seam_pipeline.h"

namespace ubertopo::test::uvlab {

namespace util = litestl::util;

/** A rendered view: its file name (without .png) and what to render. */
struct ViewSpec {
  const char *name = nullptr;
  const char *title = nullptr;
  uv::debug::ViewKind kind = uv::debug::ViewKind::Charts;
  uv::Metric metric = uv::Metric::Angle;
};
/** Every view uvlab knows, in a fixed order. */
std::span<const ViewSpec> all_views();
const ViewSpec *find_view(std::string_view name);

struct Options {
  /* case selection: ids ("G1"), groups ("G"), "all" (every generated case),
   * "blend" (every .blend mesh in the manifest) or "blend:<id>" */
  util::Vector<util::string> select;
  util::Vector<const uv::Method *> methods;
  uint8_t coords = uvcases::kDouble;
  uvcases::Sweep sweep = uvcases::Sweep::Default;
  util::string out;
  util::string blend_dir; /* --blend-dir, else UBERTOPO_BLEND_DIR */
  /* Blender's stored results for the generated cases (--blender-data); the
   * .blend meshes' are in <blend_dir>/blender */
  util::string blender_data;
  util::string export_blender; /* --export-blender: write the Blender export and exit */
  uint32_t blender_max_corners = kStoredCornerLimit; /* --blender-max-corners; 0: no limit */
  util::Vector<const ViewSpec *> views;
  int size = 256;
  bool timing = false;
  bool quiet = false;
  bool list = false;
};

/** Parses the command line (see usage()). False with @p err set on a bad
 * argument. */
bool parse_args(int argc, const char *const *argv, Options &o, util::string &err);
void usage();

enum class Source : uint8_t { Generated, Blend };

/** One case run (a point and a seed of a generated case, or a .blend mesh). */
struct CaseInfo {
  Source source = Source::Generated;
  uvcases::CaseRun run;         /* generated */
  uint32_t blend = 0xFFFFFFFFu; /* index into the manifest */
  util::string id, group, label, title, note, status, blender;
  util::string slug; /* "G1-p0", "T7-p0-s1", "blend-nami-plane" */
};

/** What a run measured: the contact sheet's cells and summary.json. */
struct RunResult {
  util::string method;
  util::string dir; /* "runs/<slug>" */
  bool ran = false;
  util::string error; /* the run couldn't be made (no chart set) */
  uv::MethodStatus status = uv::MethodStatus::Ok;
  const char *reason = nullptr;
  bool no_input = false;
  uint32_t charts = 0, charts_ok = 0, charts_refused = 0, charts_failed = 0, charts_injective = 0;
  uint32_t charts_mirrored = 0; /* reversed as a whole: reported, not a flip */
  uint32_t excluded = 0, forced_seams = 0, uv_issues = 0;
  uv::TriCounts counts;
  uint32_t self_cross = 0, self_touch = 0, pairs_cross = 0, pairs_touch = 0, pairs_contain = 0;
  uint32_t overlap_truncated = 0; /* the overlap test stopped early: its counts are lower bounds */
  double angle_p95 = 0.0, area_p95 = 0.0, logsigma_max = 0.0, stretch_l2 = 0.0;
  uint32_t angle_count = 0;
  double seam_max = 0.0;
  uint32_t seams = 0;
  double ref_rms = -1.0; /* planar against the input UVs: mean RMS / diameter; -1 if not compared */
  uint32_t ref_charts = 0;
  util::Vector<util::string> images; /* file names, in view order */
  uint64_t ns = 0;
  /* the run's other phases (--timing; W19, OI-UV-11), nanoseconds: metrics,
   * the reference comparison and the table's grading, the views, the files */
  uint64_t measure_ns = 0, grade_ns = 0, render_ns = 0, write_ns = 0;
  /* a phase-3 stage on a generated case: graded against the table */
  bool graded = false;
  uvexpect::EvalResult grade;

  uint32_t overlaps() const
  {
    return self_cross + self_touch + pairs_cross + pairs_touch + pairs_contain;
  }
  /** Worth a red mark: a refusal (not a missing input), a failure, a flip,
   * an overlap, or a failed table entry or floor. */
  bool flagged() const
  {
    return (ran && status != uv::MethodStatus::Ok && !no_input) || counts.flipped != 0 || overlaps() != 0 ||
           (graded && !grade.ok());
  }
};

/** One row of the contact sheet: a case run in one coordinate type and one
 * layout, with a result per method. */
struct Row {
  uint32_t case_index = 0;
  uvcases::Coord coord = uvcases::Coord::Double;
  uint32_t layout = 0;
  util::string layout_name;
  util::string slug; /* case slug, coord and layout: "G1-p0-double-L0" */
  uint32_t positions = 0, polygons = 0, corners = 0;
  uint32_t faces = 0, tris = 0, notess = 0;
  uint32_t dropped = 0;  /* .blend faces the builder refused */
  util::string mesh_note; /* the .blend reader's drops, if any */
  util::string error;     /* the build failed: no runs */
  util::Vector<RunResult> runs;
};

/** A case point's mesh, as loaded (load_case). */
struct CaseMesh {
  UvTestMesh mesh;
  geom::TileFrame lattice_frame;
  uint8_t coords = uvcases::kAllCoords;
  util::string note; /* the reader's drops */
  util::string error;
  bool blender_na = false;  /* P4: Blender's comparison doesn't apply */
  util::string blender_note; /* why not */
  /* a generated case: what the generator expects (its CaseOut, without the
   * mesh), for the table's grading */
  uvcases::CaseOut gen;
  /* the mesh's own layouts; layouts after them are Blender's imported ones */
  uint32_t layouts = 0;
  /* per own layout and selected Blender method (layout-major) */
  util::Vector<ImportCode> imported;
};

struct Lab {
  Options opt;
  util::Vector<CaseInfo> cases;
  util::Vector<Row> rows;
  util::Vector<blend::ManifestEntry> manifest;
  util::string blend_dir;
  util::string blend_message; /* why .blend cases were skipped, if they were */
  util::Vector<BlenderKind> blender_kinds; /* the selected blender-* methods */
  BlenderStore blender_gen, blender_blend;  /* read only if a blender-* method is selected */
  /* wall time by phase (--timing; W19, OI-UV-11), nanoseconds: loading or
   * generating the cases, building complexes and caches (once per case and
   * coordinate type), the chart sets, and the index and summary */
  uint64_t load_ns = 0, build_ns = 0, chartset_ns = 0, index_ns = 0, total_ns = 0;
};

/** Nanoseconds on a steady clock, for the phase timers. */
uint64_t now_ns();

/** Loads case @p info's mesh into @p cm. False, with cm.error set, if it
 * can't. */
bool load_case(const Lab &lab, const CaseInfo &info, CaseMesh &cm);

/** --export-blender: writes the selected cases for Blender (blender.h); the
 * process exit code. */
int export_blender(const Lab &lab);

/** Runs the lab, which the header comment describes, and returns the exit code of the process. */
int run_lab(const Options &o);

/* ---- expectations (W8, gen/uv_cases/expect.h) ---- */

/** The expectations of a generated case's point, in table order; none for a
 * .blend mesh. They are phase 3's targets: uvlab grades a phase-3 method's
 * runs against them (tests/support/uv_expect_eval.h) and shows them to the
 * other methods as evidence, not as pass or fail. */
void case_expects(const CaseInfo &c, util::Vector<const uvcases::expect::Expect *> &out);

/** The evidence a method's runs contribute to the table: Blender for the
 * blender-* imports, Baseline for reference and planar. */
uvcases::expect::Evidence method_evidence(const uv::Method &m);

/** The table family a method is graded on (lscm: kLscm, tutte: kTutte, abf: kAbf, arap: kArap,
 * tutte-sd: kTutteSd), or 0
 * if it isn't graded (the baselines, Blender's, tutte-uniform). */
uint16_t method_family(const uv::Method &m);

/* ---- one run (run.cc) ---- */

/** What a run reads. */
struct RunInput {
  const Lab *lab = nullptr;
  const CaseInfo *info = nullptr;
  const Row *row = nullptr;
  const topo::ComplexBase *k = nullptr;
  const uv::ChartSet *cs = nullptr;
  const uv::Method *method = nullptr;
  /* the layout the method reads, if not the row's (Blender's imported one) */
  std::string_view layout;
  /* the same layout's input UVs per UV vertex of cs, for the reference
   * comparison; empty if the layout has none or they don't follow cs */
  std::span<const litestl::math::float2> ref;
  /* for grading a phase-3 stage: the flip pass of its chart set, the
   * generator's expectations (null for a .blend mesh) and the build's
   * polygon -> face rows */
  const uv::MethodFlips *flips = nullptr;
  const uvcases::CaseOut *gen = nullptr;
  std::span<const uint32_t> face_of;
  /* a pipeline run (PipelineMethod): the output to use instead of running
   * the method, the report to grade with, and UVs for the renders only (the
   * charts spread apart); all optional */
  const uv::MethodOutput *precomputed = nullptr;
  const uvexpect::RunReport *report = nullptr;
  std::span<const litestl::math::float2> display_uv;
};

/** Runs, measures, renders and writes one run into @p out (and its
 * directory under the output). */
void run_one(const RunInput &in, RunResult &out);

/* ---- the seam pipeline and automatic charting (pipeline.cc, W15) ---- */

/** A pseudo-method that runs uv::unwrap_auto in one charting mode: "unwrap"
 * (Seams, W14's pipeline) or "auto" (Auto, W15). uvlab runs the pipeline,
 * then run_one on the pipeline's final chart set with its UVs (precomputed),
 * graded with the pipeline's report (support/uv_seam_report.h; kUnwrap's
 * charts the final count, kAutoChart's the count after charting and cuts).
 * The renders draw the charts spread apart in rows by their bounding boxes,
 * so each chart shows in its colour; metrics and grading use the unspread
 * UVs. run() is never called. */
class PipelineMethod final : public uv::Method {
public:
  PipelineMethod(const char *name, uv::ChartingMode mode, uint16_t family, const char *desc)
      : name_(name), desc_(desc), mode_(mode), family_(family)
  {
  }
  const char *name() const override
  {
    return name_;
  }
  const char *description() const override
  {
    return desc_;
  }
  uv::MethodTraits traits() const override
  {
    return {uv::ChartMode::Seams, true};
  }
  void run(const uv::MethodInput &, uv::MethodOutput &out) const override
  {
    out.status = uv::MethodStatus::Refused;
    out.reason = "a pipeline method runs through uvlab's run_pipeline";
  }
  uv::ChartingMode mode() const
  {
    return mode_;
  }
  uint16_t family() const
  {
    return family_;
  }

private:
  const char *name_;
  const char *desc_;
  uv::ChartingMode mode_;
  uint16_t family_;
};

std::span<const PipelineMethod *const> pipeline_methods();
const PipelineMethod *find_pipeline_method(std::string_view name);
const PipelineMethod *as_pipeline_method(const uv::Method *m);

/** Runs @p m's pipeline on @p k and writes the run into @p res (run_one). */
template <geom::CoordType C>
void run_pipeline(const Lab &lab, const CaseInfo &info, const Row &row, const topo::Complex<C> &k,
                  const topo::TessCache<C> &tc, const PipelineMethod &m, const uvcases::CaseOut *gen,
                  std::span<const uint32_t> face_of, RunResult &res);
extern template void run_pipeline<double>(const Lab &, const CaseInfo &, const Row &, const topo::Complex<double> &,
                                          const topo::TessCache<double> &, const PipelineMethod &,
                                          const uvcases::CaseOut *, std::span<const uint32_t>, RunResult &);
extern template void run_pipeline<float>(const Lab &, const CaseInfo &, const Row &, const topo::Complex<float> &,
                                         const topo::TessCache<float> &, const PipelineMethod &,
                                         const uvcases::CaseOut *, std::span<const uint32_t>, RunResult &);
extern template void run_pipeline<geom::Lattice>(const Lab &, const CaseInfo &, const Row &,
                                                 const topo::Complex<geom::Lattice> &,
                                                 const topo::TessCache<geom::Lattice> &, const PipelineMethod &,
                                                 const uvcases::CaseOut *, std::span<const uint32_t>, RunResult &);

/* ---- HTML and JSON (html.cc) ---- */

struct RunData {
  const RunInput *in = nullptr;
  const uv::MethodOutput *mo = nullptr;
  const uv::MetricsReport *rep = nullptr;
  std::span<const uv::RefCompare> ref;
  const RunResult *res = nullptr;
};

/** metrics.json of one run, into @p out. */
void write_metrics_json(const RunData &d, util::Vector<char> &out);
/** report.html of one run, into @p out. */
void write_report_html(const RunData &d, util::Vector<char> &out);
/** index.html, into @p out. */
void write_index_html(const Lab &lab, util::Vector<char> &out);
/** summary.json, into @p out. */
void write_summary_json(const Lab &lab, util::Vector<char> &out);
/** timing.json, into @p out. */
void write_timing_json(const Lab &lab, util::Vector<char> &out);

} // namespace ubertopo::test::uvlab
