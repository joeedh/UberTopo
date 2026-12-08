/* uvlab's JSON: metrics.json per run, summary.json and timing.json. */

#include "lab.h"

#include <cmath>

#include "text.h"
#include "ubertopo/uv/param/baseline.h"

namespace ubertopo::test::uvlab {

using json::Writer;
using uv::Metric;

namespace {

/* at most this many charts are listed per run */
constexpr uint32_t kMaxChartsListed = 1000;
constexpr uint32_t kMaxExcludedListed = 200;

const char *coord_name_lower(uvcases::Coord c)
{
  return c == uvcases::Coord::Double ? "double" : c == uvcases::Coord::Float ? "float" : "lattice";
}

void write_stats(Writer &w, const uv::MetricStats &s)
{
  w.begin_object();
  w.field("mean", s.mean);
  w.field("p50", s.p50);
  w.field("p95", s.p95);
  w.field("p99", s.p99);
  w.field("max", s.max);
  w.field("weight", s.weight);
  w.key("above");
  w.begin_array(true);
  for (const double a : s.above) {
    w.number(a);
  }
  w.end_array();
  w.field_int("count", s.count);
  w.field_int("missing", s.missing);
  w.end_object();
}

void write_counts(Writer &w, const uv::TriCounts &c)
{
  w.begin_object();
  w.field("area3d", c.area3d);
  w.field("area_uv", c.area_uv);
  w.field("flipped_area3d", c.flipped_area3d);
  w.field_int("tris", c.tris);
  w.field_int("flipped", c.flipped);
  w.field_int("zero_uv", c.zero_uv);
  w.field_int("near_zero_uv", c.near_zero_uv);
  w.field_int("unset", c.unset);
  w.field_int("fault", c.fault);
  w.field_int("degenerate3d", c.degenerate3d);
  w.field_int("nonfinite", c.nonfinite);
  w.field_int("bad_corner", c.bad_corner);
  w.field_int("no_norm", c.no_norm);
  w.end_object();
}

void write_run_identity(Writer &w, const Lab &lab, const Row &row)
{
  const CaseInfo &c = lab.cases[int(row.case_index)];
  w.field_str("case", std::string_view(c.id));
  w.field_str("group", std::string_view(c.group));
  w.field_str("label", std::string_view(c.label));
  w.field_str("title", std::string_view(c.title));
  w.field_str("source", c.source == Source::Blend ? "blend" : "generated");
  if (c.source == Source::Generated) {
    w.field_int("point", c.run.point);
    w.field_int("seed", int64_t(c.run.seed));
  }
  w.field_str("coord", coord_name_lower(row.coord));
  w.field_int("layout_index", row.layout);
  w.field_str("layout", std::string_view(row.layout_name));
}

void write_run_summary(Writer &w, const RunResult &r)
{
  w.begin_object();
  w.field_str("method", std::string_view(r.method));
  w.field_str("dir", std::string_view(r.dir));
  if (r.error.size()) {
    w.field_str("error", std::string_view(r.error));
  }
  w.field_str("status", uv::method_status_name(r.status));
  w.field_cstr("reason", r.reason);
  w.field_bool("no_input", r.no_input);
  w.field_bool("flagged", r.flagged());
  w.field_int("charts", r.charts);
  w.field_int("charts_ok", r.charts_ok);
  w.field_int("charts_refused", r.charts_refused);
  w.field_int("charts_failed", r.charts_failed);
  w.field_int("charts_injective", r.charts_injective);
  w.field_int("charts_mirrored", r.charts_mirrored);
  w.field_int("excluded", r.excluded);
  w.field_int("tris", r.counts.tris);
  w.field_int("flipped", r.counts.flipped);
  w.field_int("zero_uv", r.counts.zero_uv);
  w.field_int("unset", r.counts.unset);
  w.field_int("fault", r.counts.fault);
  w.key("overlaps");
  w.begin_object();
  w.field_int("self_cross", r.self_cross);
  w.field_int("self_touch", r.self_touch);
  w.field_int("pairs_cross", r.pairs_cross);
  w.field_int("pairs_touch", r.pairs_touch);
  w.field_int("pairs_contain", r.pairs_contain);
  w.field_bool("truncated", r.overlap_truncated != 0);
  w.end_object();
  w.field("angle_p95", r.angle_p95);
  w.field("area_p95", r.area_p95);
  w.field("log_sigma_max", r.logsigma_max);
  w.field("stretch_l2", r.stretch_l2);
  w.field("seam_max", r.seam_max);
  if (r.ref_rms >= 0.0) {
    w.field("reference_rms_rel", r.ref_rms);
    w.field_int("reference_charts", r.ref_charts);
  }
  if (r.graded) {
    w.key("table");
    w.begin_object();
    w.field_int("pass", r.grade.pass);
    w.field_int("fail", r.grade.fail);
    w.field_int("not_measured", r.grade.not_measured);
    w.field_bool("floor", r.grade.survive);
    w.end_object();
  }
  w.end_object();
}

void write_options(Writer &w, const Options &o)
{
  w.key("options");
  w.begin_object();
  w.key("cases");
  w.begin_array(true);
  for (const util::string &s : o.select) {
    w.string(std::string_view(s));
  }
  w.end_array();
  w.key("methods");
  w.begin_array(true);
  for (const uv::Method *m : o.methods) {
    w.string(m->name());
  }
  w.end_array();
  w.key("coords");
  w.begin_array(true);
  for (int c = 0; c < 3; c++) {
    if (o.coords & (1u << c)) {
      w.string(coord_name_lower(uvcases::Coord(c)));
    }
  }
  w.end_array();
  w.field_str("sweep", o.sweep == uvcases::Sweep::Default ? "default" : o.sweep == uvcases::Sweep::Heavy ? "heavy" : "all");
  w.key("views");
  w.begin_array(true);
  for (const ViewSpec *v : o.views) {
    w.string(v->name);
  }
  w.end_array();
  w.field_int("size", o.size);
  w.end_object();
}

} // namespace

void write_metrics_json(const RunData &d, util::Vector<char> &out)
{
  const RunInput &in = *d.in;
  const uv::ChartSet &cs = *in.cs;
  const uv::MetricsReport &rep = *d.rep;
  const uv::MethodOutput &mo = *d.mo;
  const Row &row = *in.row;
  Writer w(out);
  w.begin_object();
  w.field_str("format", "uvlab-run-1");
  w.key("run");
  w.begin_object();
  write_run_identity(w, *in.lab, row);
  w.field_str("method", in.method->name());
  w.end_object();

  w.key("mesh");
  w.begin_object();
  w.field_int("positions", row.positions);
  w.field_int("polygons", row.polygons);
  w.field_int("corners", row.corners);
  w.field_int("faces", row.faces);
  w.field_int("tris", row.tris);
  w.field_int("notess", row.notess);
  w.field_int("dropped", row.dropped);
  if (row.mesh_note.size()) {
    w.field_str("note", std::string_view(row.mesh_note));
  }
  w.end_object();

  w.key("method");
  w.begin_object();
  w.field_str("name", in.method->name());
  w.field_str("description", in.method->description());
  w.field_str("charting", in.method->traits().charts == uv::ChartMode::Islands ? "islands" : "seams");
  w.field_bool("packed", in.method->traits().packed);
  w.end_object();

  w.key("status");
  w.begin_object();
  w.field_str("status", uv::method_status_name(mo.status));
  w.field_cstr("reason", mo.reason);
  w.field_bool("no_input", mo.no_input);
  w.field_int("charts_ok", mo.charts_ok);
  w.field_int("charts_refused", mo.charts_refused);
  w.field_int("charts_failed", mo.charts_failed);
  uint32_t starts[3] = {0, 0, 0};
  for (const uv::ChartReport &cr : mo.report) {
    starts[int(cr.start)]++;
  }
  if (starts[int(uv::StartKind::Lscm)] || starts[int(uv::StartKind::Tutte)]) {
    w.field_int("starts_lscm", starts[int(uv::StartKind::Lscm)]);
    w.field_int("starts_tutte", starts[int(uv::StartKind::Tutte)]);
  }
  w.end_object();

  w.key("chart_set");
  w.begin_object();
  w.field_int("charts", cs.chart_count());
  w.field_int("uv_vertices", cs.uv_count());
  w.field_int("triangles", cs.judge.size());
  w.field_int("excluded", cs.excluded.size());
  w.field_int("forced_seams", cs.forced_seams.size());
  w.field_int("uv_issues", cs.uv_issues.size());
  uint32_t cls[5] = {0, 0, 0, 0, 0};
  for (const uv::ChartInfo &ci : cs.info) {
    cls[int(ci.cls)]++;
  }
  w.key("classes");
  w.begin_object();
  for (int c = 0; c < 5; c++) {
    w.field_int(uv::chart_class_name(uv::ChartClass(c)), cls[c]);
  }
  w.end_object();
  w.key("excluded_faces");
  w.begin_array();
  for (uint32_t i = 0; i < uint32_t(cs.excluded.size()) && i < kMaxExcludedListed; i++) {
    const uv::ExcludedFace &x = cs.excluded[int(i)];
    w.begin_object(true);
    w.field_int("face", x.face);
    w.field_str("code", uv::exclude_code_name(x.code));
    if (x.code == uv::ExcludeCode::NoTess) {
      w.field_str("reason", topo::tess_status_name(x.reason));
    }
    w.end_object();
  }
  w.end_array();
  w.end_object();

  const uv::LayoutMetrics &lm = rep.layout;
  w.key("layout");
  w.begin_object();
  w.key("counts");
  write_counts(w, lm.counts);
  w.key("metrics");
  w.begin_object();
  for (int m = 0; m < uv::kMetricCount; m++) {
    w.key(uv::metric_name(Metric(m)));
    write_stats(w, lm.stat[m]);
  }
  w.end_object();
  w.field("stretch_l2", lm.stretch_l2);
  w.field("texel_density_mean", lm.texel_density_mean);
  w.field("texel_density_cv", lm.texel_density_cv);
  w.field("pin_residual", lm.pin_residual);
  w.field("seam_mean", lm.seam_mean);
  w.field("seam_max", lm.seam_max);
  w.field_int("charts", lm.charts);
  w.field_int("charts_injective", lm.charts_injective);
  w.field_int("charts_mirrored", lm.charts_mirrored);
  w.field_int("pins", lm.pins);
  w.field_int("pins_unset", lm.pins_unset);
  w.field_int("seams", lm.seams);
  w.field_int("seams_flagged", lm.seams_flagged);
  w.field_int("self_cross", lm.self_cross);
  w.field_int("self_touch", lm.self_touch);
  w.field_int("pairs_cross", lm.pairs_cross);
  w.field_int("pairs_touch", lm.pairs_touch);
  w.field_int("pairs_contain", lm.pairs_contain);
  w.field_int("skipped_segments", lm.skipped_segments);
  w.field_int("segment_hits", lm.segment_hits);
  w.field_int("overlap_truncated_chunks", lm.overlap_truncated);
  w.end_object();

  w.key("reference_compare");
  if (d.ref.size()) {
    w.begin_object();
    w.field_int("charts", d.res->ref_charts);
    w.field("mean_rms_rel", d.res->ref_rms);
    w.end_object();
  }
  else {
    w.null();
  }

  const uint32_t listed = cs.chart_count() < kMaxChartsListed ? cs.chart_count() : kMaxChartsListed;
  w.field_int("charts_listed", listed);
  w.key("charts");
  w.begin_array();
  for (uint32_t c = 0; c < listed; c++) {
    const uv::ChartInfo &ci = cs.info[int(c)];
    const uv::ChartMetrics &cm = rep.chart[int(c)];
    const uv::ChartView v = cs.chart(c);
    w.begin_object(true);
    w.field_int("id", c);
    w.field_str("class", uv::chart_class_name(ci.cls));
    w.field_int("chi", ci.chi);
    w.field_int("b", ci.b);
    w.field_int("g", ci.g);
    w.field_int("faces", v.face_count());
    w.field_int("uvs", v.uv_count());
    w.field_int("tris", v.judge_end - v.judge_begin);
    w.field_str("status", uv::method_status_name(mo.chart[int(c)].status));
    w.field_cstr("reason", mo.chart[int(c)].reason);
    w.field_bool("injective", cm.injective != 0);
    w.field_bool("mirrored", cm.mirrored != 0);
    w.field("area_uv_signed", cm.area_uv_signed);
    w.field_int("flipped", cm.counts.flipped);
    w.field_int("zero_uv", cm.counts.zero_uv);
    w.field_int("unset", cm.counts.unset + cm.counts.fault);
    w.field_int("self_cross", cm.self_cross);
    w.field_int("self_touch", cm.self_touch);
    w.field("angle_p95", cm.stat[int(Metric::Angle)].p95);
    w.field("area_p95", cm.stat[int(Metric::Area)].p95);
    w.field("stretch_l2", cm.stretch_l2);
    w.field("texel_density", cm.texel_density);
    w.field("pin_residual", cm.pin_residual);
    if (c < uint32_t(mo.report.size()) && mo.report[int(c)].start != uv::StartKind::None) {
      w.field_str("start", uv::start_kind_name(mo.report[int(c)].start)); /* ARAP, Tutte+SD */
    }
    if (c < d.ref.size() && d.ref[c].ok) {
      w.field("reference_rms_rel", d.ref[c].rms_rel);
    }
    w.end_object();
  }
  w.end_array();
  /* W10b: a phase-3 stage's grade against its family's entries */
  if (d.res->graded) {
    const uvexpect::EvalResult &g = d.res->grade;
    w.key("graded");
    w.begin_object();
    w.field_bool("floor", g.survive);
    w.field_str("floor_message", std::string_view(g.survive_msg));
    w.key("entries");
    w.begin_array();
    for (const uvexpect::EntryResult &er : g.entries) {
      w.begin_object();
      w.field_str("claim", std::string_view(uvcases::expect::claim_text(er.e->claim)));
      w.field_cstr("verdict", uvexpect::verdict_name(er.verdict));
      if (er.verdict != uvexpect::Verdict::NotMeasured && std::isfinite(er.measured) && std::isfinite(er.bound)) {
        w.field("measured", er.measured);
        w.field("bound", er.bound);
      }
      w.field_str("message", std::string_view(er.msg));
      w.end_object();
    }
    w.end_array();
    w.end_object();
  }
  /* W8: the case point's phase-3 targets. A baseline's or Blender's run is
   * evidence for them, not graded against them; a phase-3 stage's grade is
   * "graded" above. */
  w.key("expected");
  {
    namespace ue = uvcases::expect;
    util::Vector<const ue::Expect *> ex;
    case_expects(*d.in->info, ex);
    w.begin_array();
    for (const ue::Expect *e : ex) {
      w.begin_object();
      w.field_str("families", std::string_view(ue::family_names(e->families)));
      w.field_str("claim", std::string_view(ue::claim_text(e->claim)));
      w.field_cstr("evidence", ue::evidence_name(e->ev));
      w.field_cstr("why", e->why);
      w.end_object();
    }
    w.end_array();
  }
  w.key("images");
  w.begin_array(true);
  for (const util::string &s : d.res->images) {
    w.string(std::string_view(s));
  }
  w.end_array();
  w.end_object();
  w.finish();
}

void write_summary_json(const Lab &lab, util::Vector<char> &out)
{
  Writer w(out);
  w.begin_object();
  w.field_str("format", "uvlab-summary-1");
  write_options(w, lab.opt);
  if (lab.blend_message.size()) {
    w.field_str("blend", std::string_view(lab.blend_message));
  }
  w.key("rows");
  w.begin_array();
  for (const Row &row : lab.rows) {
    w.begin_object();
    w.field_str("slug", std::string_view(row.slug));
    write_run_identity(w, lab, row);
    w.field_int("faces", row.faces);
    w.field_int("tris", row.tris);
    w.field_int("notess", row.notess);
    w.field_int("dropped", row.dropped);
    if (row.error.size()) {
      w.field_str("error", std::string_view(row.error));
    }
    w.key("runs");
    w.begin_array();
    for (const RunResult &r : row.runs) {
      write_run_summary(w, r);
    }
    w.end_array();
    w.end_object();
  }
  w.end_array();
  w.end_object();
  w.finish();
}

void write_timing_json(const Lab &lab, util::Vector<char> &out)
{
  Writer w(out);
  w.begin_object();
  w.field_str("format", "uvlab-timing-1");
  w.field_str("note", "wall times in nanoseconds: ns is Method::run, the others the run's later phases; phases are "
                      "the whole lab's; informational, they vary from run to run");
  w.key("runs");
  w.begin_array();
  for (const Row &row : lab.rows) {
    for (const RunResult &r : row.runs) {
      w.begin_object(true);
      w.field_str("dir", std::string_view(r.dir));
      w.field_int("ns", int64_t(r.ns));
      w.field_int("measure_ns", int64_t(r.measure_ns));
      w.field_int("grade_ns", int64_t(r.grade_ns));
      w.field_int("render_ns", int64_t(r.render_ns));
      w.field_int("write_ns", int64_t(r.write_ns));
      w.end_object();
    }
  }
  w.end_array();
  w.key("phases");
  w.begin_object();
  w.field_int("total_ns", int64_t(lab.total_ns));
  w.field_int("load_ns", int64_t(lab.load_ns));
  w.field_int("build_ns", int64_t(lab.build_ns));
  w.field_int("chartset_ns", int64_t(lab.chartset_ns));
  w.field_int("index_ns", int64_t(lab.index_ns));
  w.end_object();
  w.end_object();
  w.finish();
}

} // namespace ubertopo::test::uvlab
