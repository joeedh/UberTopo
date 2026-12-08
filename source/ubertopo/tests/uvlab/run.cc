/* uvlab: one run (lab.h's steps 3 to 6). */

#include "lab.h"
#include "text.h"
#include "ubertopo/uv/debug/deflate.h"

namespace ubertopo::test::uvlab {

using uv::Metric;
using uv::debug::ViewKind;

void case_expects(const CaseInfo &c, util::Vector<const uvcases::expect::Expect *> &out)
{
  out.clear();
  if (c.source == Source::Generated && c.run.def) {
    uvcases::expect::find(c.run.def->id, c.run.point, out);
  }
}

uvcases::expect::Evidence method_evidence(const uv::Method &m)
{
  return std::string_view(m.name()).substr(0, 8) == "blender-" ? uvcases::expect::Evidence::Blender
                                                               : uvcases::expect::Evidence::Baseline;
}

uint16_t method_family(const uv::Method &m)
{
  const std::string_view n(m.name());
  if (n == "lscm") {
    return uvcases::expect::kLscm;
  }
  if (n == "tutte") {
    return uvcases::expect::kTutte;
  }
  if (n == "abf") {
    return uvcases::expect::kAbf;
  }
  if (n == "arap") {
    return uvcases::expect::kArap;
  }
  if (n == "tutte-sd") {
    return uvcases::expect::kTutteSd;
  }
  if (const PipelineMethod *pm = as_pipeline_method(&m)) {
    return pm->family();
  }
  return 0;
}

namespace {

/* The rendered views of a run. A run with no set UV draws nothing. */
void render_views(const RunInput &in, const uv::MethodOutput &mo, const uv::MetricsReport &rep, const util::string &dir,
                  RunResult &out)
{
  bool any = false;
  for (const auto &u : mo.uv) {
    any = any || uv::finite_uv(u);
  }
  if (!any) {
    return;
  }
  const bool packed = in.method->traits().packed;
  for (const ViewSpec *v : in.lab->opt.views) {
    uv::debug::ViewOptions vo;
    vo.kind = v->kind;
    vo.metric = v->metric;
    vo.width = vo.height = in.lab->opt.size;
    vo.supersample = 2;
    vo.overlays.tiles = packed && (v->kind == ViewKind::Charts || v->kind == ViewKind::Checker);
    vo.overlays.seams = v->kind == ViewKind::Charts;
    uv::debug::RenderInput ri;
    ri.cs = in.cs;
    ri.uv = in.display_uv.size() == mo.uv.size()
                ? in.display_uv
                : std::span<const litestl::math::float2>(mo.uv.data(), mo.uv.size());
    ri.metrics = &rep;
    ri.complex = in.k;
    uv::debug::Image img;
    if (uv::debug::render(ri, vo, img) != uv::debug::RenderCode::Ok) {
      continue;
    }
    util::string name = to_string(v->name);
    name += ".png";
    const util::string path = blend::join_path(std::string_view(dir), std::string_view(name));
    if (uv::debug::write_png_compressed(img, path.c_str())) {
      out.images.append(name);
    }
  }
}

} // namespace

void run_one(const RunInput &in, RunResult &out)
{
  const Options &opt = in.lab->opt;
  out.method = to_string(in.method->name());
  util::string slug = in.row->slug;
  slug += "-";
  slug += out.method;
  out.dir = "runs/";
  out.dir += slug;
  const util::string dir = blend::join_path(std::string_view(opt.out), std::string_view(out.dir));
  if (!make_dirs(std::string_view(dir))) {
    out.error = "can't create the run's directory";
    return;
  }

  uv::MethodInput mi;
  mi.k = in.k;
  mi.layout = in.layout.size() ? in.layout : std::string_view(in.row->layout_name);
  mi.cs = in.cs;
  uv::MethodOutput mo;
  if (in.precomputed) {
    mo = *in.precomputed;
  }
  else {
    uv::run_method(*in.method, mi, mo);
  }
  out.ran = true;
  out.status = mo.status;
  out.reason = mo.reason;
  out.no_input = mo.no_input;
  out.ns = mo.ns;
  out.charts = in.cs->chart_count();
  out.charts_ok = mo.charts_ok;
  out.charts_refused = mo.charts_refused;
  out.charts_failed = mo.charts_failed;
  out.excluded = uint32_t(in.cs->excluded.size());
  out.forced_seams = uint32_t(in.cs->forced_seams.size());
  out.uv_issues = uint32_t(in.cs->uv_issues.size());

  uint64_t t0 = now_ns();
  uv::MetricOptions mopt;
  mopt.overlap.between_charts = in.method->traits().packed;
  uv::MetricsReport rep;
  uv::measure(*in.k, *in.cs, std::span<const litestl::math::float2>(mo.uv.data(), mo.uv.size()), mopt, rep);
  const uv::LayoutMetrics &lm = rep.layout;
  out.counts = lm.counts;
  out.charts_injective = lm.charts_injective;
  out.charts_mirrored = lm.charts_mirrored;
  out.self_cross = lm.self_cross;
  out.self_touch = lm.self_touch;
  out.pairs_cross = lm.pairs_cross;
  out.pairs_touch = lm.pairs_touch;
  out.pairs_contain = lm.pairs_contain;
  out.overlap_truncated = lm.overlap_truncated;
  out.angle_p95 = lm.stat[int(Metric::Angle)].p95;
  out.angle_count = lm.stat[int(Metric::Angle)].count;
  out.area_p95 = lm.stat[int(Metric::Area)].p95;
  out.logsigma_max = lm.stat[int(Metric::LogSigma)].max;
  out.stretch_l2 = lm.stretch_l2;
  out.seams = lm.seams;
  out.seam_max = lm.seam_max;

  out.measure_ns = now_ns() - t0;
  t0 = now_ns();
  util::Vector<uv::RefCompare> cmp;
  if (in.ref.size() == mo.uv.size() && in.ref.size() != 0) {
    uv::compare_to_reference(*in.cs, std::span<const litestl::math::float2>(mo.uv.data(), mo.uv.size()), in.ref, cmp);
    double sum = 0.0;
    for (const uv::RefCompare &c : cmp) {
      if (c.ok) {
        sum += c.rms_rel;
        out.ref_charts++;
      }
    }
    out.ref_rms = out.ref_charts ? sum / double(out.ref_charts) : -1.0;
  }

  /* a phase-3 stage on a generated case: the table's entries for its
   * family, and the floor */
  const uint16_t family = method_family(*in.method);
  if (in.method->traits().param && family && in.gen && in.info->run.def) {
    util::Vector<const uvcases::expect::Expect *> mine;
    uvexpect::entries_for(in.info->run, family, mine, uvcases::coord_bit(in.row->coord));
    uvexpect::RunReport report;
    if (in.report) {
      report = *in.report;
    }
    else {
      uvexpect::report_from_output(*in.cs, mo, in.flips, report);
    }
    uvexpect::EvalInput ei;
    ei.k = in.k;
    ei.cs = in.cs;
    ei.uv = std::span<const litestl::math::float2>(mo.uv.data(), mo.uv.size());
    ei.out = &mo;
    ei.report = &report;
    ei.case_out = in.gen;
    ei.face_of = in.face_of;
    uvexpect::evaluate(ei, std::span<const uvcases::expect::Expect *const>(mine.data(), mine.size()), out.grade);
    out.graded = true;
  }

  out.grade_ns = now_ns() - t0;
  t0 = now_ns();
  render_views(in, mo, rep, dir, out);
  out.render_ns = now_ns() - t0;
  t0 = now_ns();

  RunData d;
  d.in = &in;
  d.mo = &mo;
  d.rep = &rep;
  d.ref = std::span<const uv::RefCompare>(cmp.data(), cmp.size());
  d.res = &out;
  util::Vector<char> text;
  write_metrics_json(d, text);
  const util::string mj = blend::join_path(std::string_view(dir), "metrics.json");
  if (!json::write_file(mj.c_str(), text.data(), text.size())) {
    out.error = "can't write metrics.json";
  }
  text.clear();
  write_report_html(d, text);
  const util::string rh = blend::join_path(std::string_view(dir), "report.html");
  if (!json::write_file(rh.c_str(), text.data(), text.size())) {
    out.error = "can't write report.html";
  }
  out.write_ns = now_ns() - t0;
}

} // namespace ubertopo::test::uvlab
