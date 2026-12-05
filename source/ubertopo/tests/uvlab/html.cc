/* uvlab's HTML: report.html per run and the index.html contact sheet. Both
 * are self-contained (inline CSS, no scripts) and link only relatively. */

#include "lab.h"
#include "text.h"

namespace ubertopo::test::uvlab {

using uv::Metric;

namespace {

const char *kCss =
    "body{font:13px/1.4 system-ui,sans-serif;margin:16px;color:#222}"
    "h1{font-size:20px}h2{font-size:16px;margin-top:28px}h3{font-size:14px}"
    "table{border-collapse:collapse;margin:6px 0}"
    "th,td{border:1px solid #ccc;padding:2px 5px;vertical-align:top;text-align:left}"
    "th{background:#f0f0f0}td.n{text-align:right;font-variant-numeric:tabular-nums}"
    ".bad{background:#fde2e2;color:#a00000}.bad::before{content:'\\25CF  ';color:#e00000}"
    ".muted{color:#888}.warn{background:#fff4d6;padding:6px;border:1px solid #e8c66a}"
    ".thumbs img{border:1px solid #bbb;margin:1px}.small{font-size:11px;color:#555}"
    ".grid{display:flex;flex-wrap:wrap;gap:10px}.grid figure{margin:0}"
    ".grid figcaption{font-size:11px;max-width:260px}"
    "td.case{min-width:200px}tr.err td{background:#f6f6f6}"
    "td.expected{min-width:280px;font-size:11px}.expect{margin:1px 0}";

const char *group_title(std::string_view g)
{
  if (g == "G") return "thin and nearly degenerate geometry";
  if (g == "N") return "numeric range";
  if (g == "T") return "topology and orientation";
  if (g == "F") return "faces and tessellation";
  if (g == "S") return "shapes that flatten without distortion";
  if (g == "D") return "shapes with unavoidable distortion";
  if (g == "P") return "pins and input UVs";
  if (g == "C") return "charting, seams and editing";
  if (g == "K") return "packing";
  if (g == "Z") return "size and speed";
  if (g == "blend") return "local .blend meshes (private models: don't publish)";
  return "";
}

const char *coord_lower(uvcases::Coord c)
{
  return c == uvcases::Coord::Double ? "double" : c == uvcases::Coord::Float ? "float" : "lattice";
}

void head(Text &t, std::string_view title)
{
  t << "<!DOCTYPE html>\n<html lang=\"en\"><head><meta charset=\"utf-8\"><title>";
  t.esc(title);
  t << "</title><style>" << kCss << "</style></head><body>\n";
}

void num(Text &t, double v)
{
  t.f("%.4g", v);
}

/* the status text of a run */
void status_text(Text &t, const RunResult &r)
{
  if (r.error.size()) {
    t << "error: ";
    t.esc(std::string_view(r.error));
    return;
  }
  if (r.no_input) {
    t << "no input";
    if (r.reason) {
      t << ": ";
      t.esc(r.reason);
    }
    return;
  }
  t << uv::method_status_name(r.status);
  if (r.status != uv::MethodStatus::Ok && r.reason) {
    t << ": ";
    t.esc(r.reason);
    t.f(" (%u of %u charts)", r.charts_refused + r.charts_failed, r.charts);
  }
  if (r.graded) {
    t.f("<br>table: %u pass, %u fail, %u not measured%s", r.grade.pass, r.grade.fail, r.grade.not_measured,
        r.grade.survive ? "" : "; the floor fails");
  }
}

void overlap_title(Text &t, const RunResult &r)
{
  t.f("self: %u crossing, %u touching; between charts: %u crossing, %u touching, %u containing", r.self_cross,
      r.self_touch, r.pairs_cross, r.pairs_touch, r.pairs_contain);
  if (r.overlap_truncated) {
    t << "; the test stopped early (too many hits), so these are lower bounds and containment wasn't tested";
  }
}

/* Expectations (W8), one per line: "families: claim [evidence]", the reason
 * as a tooltip (or below, with @p why). Entries resting on @p bold's kind of
 * evidence are bold. */
void expect_list(Text &t, std::span<const uvcases::expect::Expect *const> ex, const uvcases::expect::Evidence *bold,
                 bool why)
{
  namespace ue = uvcases::expect;
  for (const ue::Expect *e : ex) {
    const bool b = bold && e->ev == *bold;
    t << "<div class=\"expect\"" << (why ? "" : " title=\"");
    if (!why) {
      t.esc(e->why);
      t << "\"";
    }
    t << ">" << (b ? "<b>" : "");
    t.esc(std::string_view(ue::family_names(e->families)));
    t << ": ";
    t.esc(std::string_view(ue::claim_text(e->claim)));
    t << (b ? "</b>" : "") << " <span class=\"muted\">[" << ue::evidence_name(e->ev) << "]</span>";
    if (why) {
      t << " <span class=\"small\">";
      t.esc(e->why);
      t << "</span>";
    }
    t << "</div>";
  }
}

} // namespace

/* ---- report.html of one run ---- */

void write_report_html(const RunData &d, util::Vector<char> &out)
{
  Text t{out};
  const RunInput &in = *d.in;
  const Row &row = *in.row;
  const CaseInfo &c = *in.info;
  const RunResult &r = *d.res;
  const uv::ChartSet &cs = *in.cs;
  const uv::MetricsReport &rep = *d.rep;
  const uv::LayoutMetrics &lm = rep.layout;
  util::string title = c.label;
  title += " / ";
  title += in.method->name();
  head(t, std::string_view(title));
  t << "<p><a href=\"../../index.html#row-" << row.slug << "\">&larr; index</a> &middot; <a href=\"metrics.json\">metrics.json</a></p>\n";
  t << "<h1>";
  t.esc(std::string_view(c.label));
  t << " &mdash; " << in.method->name() << "</h1>\n<table>";
  t << "<tr><th>case</th><td>";
  t.esc(std::string_view(c.id));
  t << ": ";
  t.esc(std::string_view(c.title));
  t << " <span class=\"muted\">(" << c.status << ")</span>";
  if (c.note.size()) {
    t << "<br><span class=\"small\">";
    t.esc(std::string_view(c.note));
    t << "</span>";
  }
  t << "</td></tr>\n<tr><th>coordinates</th><td>" << coord_lower(row.coord) << "</td></tr>\n";
  t << "<tr><th>layout</th><td>";
  t.esc(std::string_view(row.layout_name));
  t << "</td></tr>\n<tr><th>mesh</th><td>";
  t.f("%u positions, %u polygons, %u corners; %u faces, %u triangles; %u without T(f)", row.positions,
      row.polygons, row.corners, row.faces, row.tris, row.notess);
  if (row.mesh_note.size()) {
    t << "<br><span class=\"small\">";
    t.esc(std::string_view(row.mesh_note));
    t << "</span>";
  }
  t << "</td></tr>\n<tr><th>method</th><td>" << in.method->name() << ": ";
  t.esc(in.method->description());
  t << (in.method->traits().charts == uv::ChartMode::Islands ? " (islands of the input UVs)" : " (seam charts)");
  t << (in.method->traits().packed ? "; packed: overlaps between charts count" : "; unpacked: every chart near the origin, overlaps between charts not counted");
  t << "</td></tr>\n<tr><th>status</th><td" << (r.flagged() ? " class=\"bad\"" : "") << ">";
  status_text(t, r);
  t.f("; %u charts: %u ok, %u refused, %u failed; %u injective; %u mirrored", r.charts, r.charts_ok,
      r.charts_refused, r.charts_failed, r.charts_injective, r.charts_mirrored);
  t << "</td></tr>\n<tr><th>expected</th><td>";
  if (r.graded) {
    namespace ue = uvcases::expect;
    t << "<span class=\"small\">Phase 3's targets for this case point and this method's family "
         "(<code>tests/gen/uv_cases/expect.h</code>), graded on this run "
         "(<code>tests/support/uv_expect_eval.h</code>).</span>";
    t << "<div class=\"expect" << (r.grade.survive ? "" : " bad") << "\">floor: "
      << (r.grade.survive ? "ok" : "fails: ");
    t.esc(std::string_view(r.grade.survive_msg));
    t << "</div>";
    for (const uvexpect::EntryResult &er : r.grade.entries) {
      const bool bad = er.verdict == uvexpect::Verdict::Fail;
      t << "<div class=\"expect" << (bad ? " bad" : "") << "\"><b>" << uvexpect::verdict_name(er.verdict)
        << "</b> ";
      t.esc(std::string_view(ue::claim_text(er.e->claim)));
      if (er.verdict != uvexpect::Verdict::NotMeasured) {
        t.f(" (measured %.4g, bound %.4g)", er.measured, er.bound);
      }
      if (er.msg.size()) {
        t << "<br><span class=\"small\">";
        t.esc(std::string_view(er.msg));
        t << "</span>";
      }
      t << "</div>";
    }
  }
  else {
    util::Vector<const uvcases::expect::Expect *> ex;
    case_expects(c, ex);
    const uvcases::expect::Evidence mine = method_evidence(*in.method);
    if (ex.size() == 0) {
      t << "<span class=\"muted\">no expectations (a .blend mesh)</span>";
    }
    else {
      t << "<span class=\"small\">Phase 3's targets for this case point (<code>tests/gen/uv_cases/expect.h</code>). "
           "This method isn't a phase-3 method, so nothing here is pass or fail for it; it is evidence. "
           "The entries in bold rest on its kind of evidence ("
        << uvcases::expect::evidence_name(mine) << ").</span>";
      expect_list(t, std::span<const uvcases::expect::Expect *const>(ex.data(), ex.size()), &mine, true);
    }
  }
  t << "</td></tr>\n</table>\n";

  /* images */
  if (r.images.size()) {
    t << "<h2>Views</h2>\n<div class=\"grid\">";
    for (const ViewSpec *v : in.lab->opt.views) {
      util::string f = to_string(v->name);
      f += ".png";
      bool have = false;
      for (const util::string &s : r.images) {
        have = have || std::string_view(s) == std::string_view(f);
      }
      if (!have) {
        continue;
      }
      t << "<figure><img src=\"" << f << "\" alt=\"" << v->name << "\"><figcaption>";
      t.esc(v->title);
      t << "</figcaption></figure>";
    }
    t << "</div>\n<p class=\"small\">Magenta: flipped (against the chart's orientation). Teal outline: "
         "a mirrored chart, reversed as a whole (not a flip). Black: zero or near zero in UV. Grey hatching: no "
         "value. "
         "Red outlines: boundary segments that cross or touch. Yellow squares: pins (orange: conflicting). "
         "Metric views use fixed ranges (uv/debug/colormap.h); a filled end marker on the legend strip means "
         "values were clamped at that end.</p>\n";
  }
  else {
    t << "<p class=\"muted\">No set UV: nothing to draw.</p>\n";
  }

  /* counts */
  const uv::TriCounts &k = lm.counts;
  t << "<h2>Triangles</h2>\n<table><tr><th>triangles</th><th>flipped</th><th>flipped area</th><th>zero UV</th>"
       "<th>near zero UV</th><th>unset</th><th>fault</th><th>degenerate 3-D</th><th>non-finite</th>"
       "<th>bad corner</th><th>no norm</th></tr>\n<tr>";
  t.f("<td class=\"n\">%u</td><td class=\"n%s\">%u</td>", k.tris, k.flipped ? " bad" : "", k.flipped);
  t << "<td class=\"n\">";
  num(t, k.area3d > 0.0 ? k.flipped_area3d / k.area3d : 0.0);
  t.f("</td><td class=\"n\">%u</td><td class=\"n\">%u</td><td class=\"n\">%u</td><td class=\"n\">%u</td>"
      "<td class=\"n\">%u</td><td class=\"n\">%u</td><td class=\"n\">%u</td><td class=\"n\">%u</td></tr></table>\n",
      k.zero_uv, k.near_zero_uv, k.unset, k.fault, k.degenerate3d, k.nonfinite, k.bad_corner, k.no_norm);

  /* metrics */
  t << "<h2>Metrics</h2>\n<p class=\"small\">Area-weighted over the triangles with a value, in each chart's "
       "normalization (§5.1); Area by magnitude. &ldquo;above&rdquo;: the area fraction above each of the "
       "metric's three provisional thresholds.</p>\n<table><tr><th>metric</th><th>mean</th><th>p50</th>"
       "<th>p95</th><th>p99</th><th>max</th><th>above</th><th>with value</th><th>without</th></tr>\n";
  for (int m = 0; m < uv::kMetricCount; m++) {
    const uv::MetricStats &s = lm.stat[m];
    t << "<tr><td>" << uv::metric_name(Metric(m)) << "</td>";
    for (const double v : {s.mean, s.p50, s.p95, s.p99, s.max}) {
      t << "<td class=\"n\">";
      num(t, v);
      t << "</td>";
    }
    t << "<td class=\"n\">";
    num(t, s.above[0]);
    t << " / ";
    num(t, s.above[1]);
    t << " / ";
    num(t, s.above[2]);
    t.f("</td><td class=\"n\">%u</td><td class=\"n\">%u</td></tr>\n", s.count, s.missing);
  }
  t << "</table>\n<table>";
  t << "<tr><th>global stretch L2</th><td class=\"n\">";
  num(t, lm.stretch_l2);
  t << "</td></tr><tr><th>texel density (mean, cv)</th><td class=\"n\">";
  num(t, lm.texel_density_mean);
  t << ", ";
  num(t, lm.texel_density_cv);
  t.f("</td></tr><tr><th>pins (unset)</th><td class=\"n\">%u (%u), residual ", lm.pins, lm.pins_unset);
  num(t, lm.pin_residual);
  t.f("</td></tr><tr><th>seams (flagged)</th><td class=\"n\">%u (%u), |log2 ratio| mean ", lm.seams,
      lm.seams_flagged);
  num(t, lm.seam_mean);
  t << ", max ";
  num(t, lm.seam_max);
  t << "</td></tr><tr><th>overlaps</th><td" << (r.overlaps() ? " class=\"bad\"" : "") << ">";
  overlap_title(t, r);
  t.f("; %u segments skipped (unset)</td></tr>", lm.skipped_segments);
  if (r.ref_rms >= 0.0) {
    t.f("<tr><th>against the input UVs</th><td>%u charts compared; mean RMS / diameter ", r.ref_charts);
    num(t, r.ref_rms);
    t << " (after the best similarity)</td></tr>";
  }
  t << "</table>\n";

  /* chart set */
  t.f("<h2>Charts</h2>\n<p>%u charts, %u UV vertices, %u triangles; %u faces excluded, %u forced seams, %u UV "
      "issues.</p>\n",
      cs.chart_count(), cs.uv_count(), cs.judge.size(), uint32_t(cs.excluded.size()),
      uint32_t(cs.forced_seams.size()), uint32_t(cs.uv_issues.size()));
  const uint32_t listed = cs.chart_count() < 200 ? cs.chart_count() : 200;
  if (listed < cs.chart_count()) {
    t.f("<p class=\"small\">The first %u charts; metrics.json lists up to 1000.</p>\n", listed);
  }
  t << "<table><tr><th>chart</th><th>class</th><th>&chi;, b, g</th><th>faces</th><th>tris</th><th>status</th>"
       "<th>injective</th><th>mirrored</th><th>flipped</th><th>self cross / touch</th><th>angle p95</th>"
       "<th>|area| p95</th>"
       "<th>stretch L2</th><th>density</th></tr>\n";
  for (uint32_t ch = 0; ch < listed; ch++) {
    const uv::ChartInfo &ci = cs.info[int(ch)];
    const uv::ChartMetrics &cm = rep.chart[int(ch)];
    const uv::ChartView v = cs.chart(ch);
    const uv::ChartOutcome &o = d.mo->chart[int(ch)];
    t.f("<tr><td class=\"n\">%u</td><td>%s</td><td class=\"n\">%d, %u, %d</td><td class=\"n\">%u</td>"
        "<td class=\"n\">%u</td>",
        ch, uv::chart_class_name(ci.cls), ci.chi, ci.b, ci.g, v.face_count(), v.judge_end - v.judge_begin);
    t << "<td" << (o.status != uv::MethodStatus::Ok ? " class=\"bad\"" : "") << ">"
      << uv::method_status_name(o.status);
    if (o.reason) {
      t << ": ";
      t.esc(o.reason);
    }
    t << "</td><td>" << (cm.injective ? "yes" : "no") << "</td><td>" << (cm.mirrored ? "yes" : "") << "</td>";
    t.f("<td class=\"n%s\">%u</td><td class=\"n%s\">%u / %u</td>", cm.counts.flipped ? " bad" : "",
        cm.counts.flipped, cm.self_cross + cm.self_touch ? " bad" : "", cm.self_cross, cm.self_touch);
    for (const double x : {cm.stat[int(Metric::Angle)].p95, cm.stat[int(Metric::Area)].p95, cm.stretch_l2,
                           cm.texel_density})
    {
      t << "<td class=\"n\">";
      num(t, x);
      t << "</td>";
    }
    t << "</tr>\n";
  }
  t << "</table>\n";
  if (cs.excluded.size()) {
    t << "<h3>Excluded faces</h3>\n<p class=\"small\">";
    for (int i = 0; i < cs.excluded.size() && i < 100; i++) {
      const uv::ExcludedFace &x = cs.excluded[i];
      t.f("%s%u: %s", i ? ", " : "", x.face, uv::exclude_code_name(x.code));
      if (x.code == uv::ExcludeCode::NoTess) {
        t << " (" << topo::tess_status_name(x.reason) << ")";
      }
    }
    t << (cs.excluded.size() > 100 ? ", ..." : "") << "</p>\n";
  }
  t << "</body></html>\n";
}

/* ---- index.html ---- */

namespace {

struct Tally {
  uint32_t runs = 0, ok = 0, refused = 0, no_input = 0, failed = 0, errors = 0, flips = 0, mirrored = 0,
           overlaps = 0, injective = 0;
};

void run_cells(Text &t, const RunResult &r)
{
  /* thumbnails: the checker and flags views if rendered, else the first two */
  t << "<td class=\"thumbs\">";
  int shown = 0;
  for (const char *want : {"checker.png", "flags.png"}) {
    for (const util::string &s : r.images) {
      if (std::string_view(s) == want && shown < 2) {
        t << "<a href=\"" << r.dir << "/report.html\"><img src=\"" << r.dir << "/" << s
          << "\" width=\"96\" height=\"96\" loading=\"lazy\" alt=\"" << s << "\"></a>";
        shown++;
      }
    }
  }
  for (int i = 0; i < r.images.size() && shown < 2; i++) {
    const std::string_view s(r.images[i]);
    if (s != "checker.png" && s != "flags.png") {
      t << "<a href=\"" << r.dir << "/report.html\"><img src=\"" << r.dir << "/" << r.images[i]
        << "\" width=\"96\" height=\"96\" loading=\"lazy\" alt=\"" << r.images[i] << "\"></a>";
      shown++;
    }
  }
  if (!shown) {
    t << "<a href=\"" << r.dir << "/report.html\" class=\"muted\">report</a>";
  }
  t << "</td>";
  const bool bad_status =
      r.error.size() || (r.status != uv::MethodStatus::Ok && !r.no_input) || (r.graded && !r.grade.ok());
  t << "<td class=\"" << (bad_status ? "bad" : r.no_input ? "muted" : "") << "\">";
  status_text(t, r);
  t << "</td>";
  if (!r.ran) {
    t << "<td colspan=\"6\"></td>";
    return;
  }
  t.f("<td class=\"n\">%u/%u</td>", r.charts_injective, r.charts);
  t.f("<td class=\"n%s\">%u", r.counts.flipped ? " bad" : "", r.counts.flipped);
  if (r.charts_mirrored) {
    t.f("<br><span class=\"small\">%u mirrored</span>", r.charts_mirrored);
  }
  t << "</td><td class=\"n" << (r.overlaps() ? " bad" : "") << "\" title=\"";
  overlap_title(t, r);
  t.f("\">%u%s</td>", r.overlaps(), r.overlap_truncated ? "+" : "");
  if (r.angle_count) {
    for (const double x : {r.angle_p95, r.area_p95, r.stretch_l2}) {
      t << "<td class=\"n\">";
      num(t, x);
      t << "</td>";
    }
  }
  else {
    t << "<td class=\"muted\">&ndash;</td><td class=\"muted\">&ndash;</td><td class=\"muted\">&ndash;</td>";
  }
}

} // namespace

void write_index_html(const Lab &lab, util::Vector<char> &out)
{
  Text t{out};
  const Options &o = lab.opt;
  const uint32_t nm = uint32_t(o.methods.size());
  head(t, "uvlab");
  t << "<h1>uvlab: UV methods over the pathological cases</h1>\n";
  t << "<p>Plan 2026-12-02-uv-generation, phase 1 (W6). Cases: ";
  for (int i = 0; i < o.select.size(); i++) {
    t << (i ? ", " : "");
    t.esc(std::string_view(o.select[i]));
  }
  t << ". Methods: ";
  for (uint32_t m = 0; m < nm; m++) {
    t << (m ? ", " : "") << "<b>" << o.methods[int(m)]->name() << "</b> (";
    t.esc(o.methods[int(m)]->description());
    t << ")";
  }
  t << ". Coordinates:";
  for (int c = 0; c < 3; c++) {
    if (o.coords & (1u << c)) {
      t << " " << coord_lower(uvcases::Coord(c));
    }
  }
  t << ". Sweep: " << (o.sweep == uvcases::Sweep::Default ? "default" : o.sweep == uvcases::Sweep::Heavy ? "heavy" : "all")
    << ".</p>\n";
  t << "<p class=\"small\">Rows are case, point, coordinate type and layout. Per method: thumbnails (click for "
       "the report), the status, injective charts / charts, flipped triangles (with the count of mirrored "
       "charts, which are reversed as a whole and not counted as flips), overlapping boundary pairs "
       "(hover for the kinds), and the area-weighted p95 of the angle distortion log2(s1/|s2|) and of "
       "|log2(s1 s2)|, and Sander's global L2 stretch. <span class=\"bad\">Red</span> marks a refusal, a "
       "failure, a flip or an overlap; &ldquo;no input&rdquo; (grey) means the layout has no UVs to measure. "
       "The planar baseline leaves every chart at the origin (no packing), so only overlaps within a chart "
       "count for it. The &ldquo;expected&rdquo; column lists phase 3's targets for the case point, from "
       "<code>tests/gen/uv_cases/expect.h</code> (W8): the families they apply to, the claim and its evidence "
       "(hover for the reason). The baselines and Blender are evidence for them, not graded; a phase-3 stage "
       "(lscm, tutte, abf, arap, tutte-sd) is graded on its family's entries, and its status cell counts what passes and fails "
       "(the run's page lists them). Every case point also owes Survive (finite output, within budget). "
       "<a href=\"summary.json\">summary.json</a> has every run.</p>\n";
  if (lab.blend_message.size()) {
    t << "<p class=\"warn\">";
    t.esc(std::string_view(lab.blend_message));
    t << "</p>\n";
  }

  /* groups, in order of appearance */
  util::Vector<util::string> groups;
  for (const Row &row : lab.rows) {
    const util::string &g = lab.cases[int(row.case_index)].group;
    bool seen = false;
    for (const util::string &x : groups) {
      seen = seen || std::string_view(x) == std::string_view(g);
    }
    if (!seen) {
      groups.append(g);
    }
  }

  /* the summary */
  t << "<h2>Summary</h2>\n<table><tr><th>group</th><th>method</th><th>runs</th><th>ok</th><th>refused</th>"
       "<th>no input</th><th>failed</th><th>errors</th><th>with flips</th><th>with mirrored charts</th>"
       "<th>with overlaps</th>"
       "<th>all charts injective</th></tr>\n";
  for (const util::string &g : groups) {
    for (uint32_t m = 0; m < nm; m++) {
      Tally s;
      for (const Row &row : lab.rows) {
        if (std::string_view(lab.cases[int(row.case_index)].group) != std::string_view(g) ||
            m >= uint32_t(row.runs.size()))
        {
          continue;
        }
        const RunResult &r = row.runs[int(m)];
        s.runs++;
        if (r.error.size()) {
          s.errors++;
          continue;
        }
        s.ok += r.status == uv::MethodStatus::Ok;
        s.no_input += r.no_input;
        s.refused += r.status == uv::MethodStatus::Refused && !r.no_input;
        s.failed += r.status == uv::MethodStatus::Failed;
        s.flips += r.counts.flipped != 0;
        s.mirrored += r.charts_mirrored != 0;
        s.overlaps += r.overlaps() != 0;
        s.injective += !r.no_input && r.charts && r.charts_injective == r.charts;
      }
      t << "<tr>";
      if (m == 0) {
        t.f("<td rowspan=\"%u\"><a href=\"#group-", nm);
        t << slug(std::string_view(g)) << "\">";
        t.esc(std::string_view(g));
        t << "</a></td>";
      }
      t << "<td>" << o.methods[int(m)]->name() << "</td>";
      t.f("<td class=\"n\">%u</td><td class=\"n\">%u</td><td class=\"n%s\">%u</td><td class=\"n\">%u</td>"
          "<td class=\"n%s\">%u</td><td class=\"n%s\">%u</td><td class=\"n%s\">%u</td><td class=\"n\">%u</td>"
          "<td class=\"n%s\">%u</td><td class=\"n\">%u</td></tr>\n",
          s.runs, s.ok, s.refused ? " bad" : "", s.refused, s.no_input, s.failed ? " bad" : "", s.failed,
          s.errors ? " bad" : "", s.errors, s.flips ? " bad" : "", s.flips, s.mirrored, s.overlaps ? " bad" : "",
          s.overlaps, s.injective);
    }
  }
  t << "</table>\n";

  /* a table per group */
  for (const util::string &g : groups) {
    t << "<h2 id=\"group-" << slug(std::string_view(g)) << "\">";
    t.esc(std::string_view(g));
    t << ": " << group_title(std::string_view(g)) << "</h2>\n";
    t << "<table><tr><th rowspan=\"2\">case</th>";
    for (uint32_t m = 0; m < nm; m++) {
      t << "<th colspan=\"8\">" << o.methods[int(m)]->name() << "</th>";
    }
    t << "<th rowspan=\"2\">expected</th></tr>\n<tr>";
    for (uint32_t m = 0; m < nm; m++) {
      t << "<th>views</th><th>status</th><th>inj/charts</th><th>flipped</th><th>overlaps</th>"
           "<th>angle p95</th><th>|area| p95</th><th>L2</th>";
    }
    t << "</tr>\n";
    for (const Row &row : lab.rows) {
      const CaseInfo &c = lab.cases[int(row.case_index)];
      if (std::string_view(c.group) != std::string_view(g)) {
        continue;
      }
      t << "<tr id=\"row-" << row.slug << "\"" << (row.error.size() ? " class=\"err\"" : "") << "><td class=\"case\"><b>";
      t.esc(std::string_view(c.label));
      t << "</b><br><span class=\"small\">";
      t.esc(std::string_view(c.title));
      t << "<br>" << coord_lower(row.coord) << ", layout ";
      t.esc(std::string_view(row.layout_name));
      t.f("<br>%u faces, %u triangles", row.faces, row.tris);
      if (row.notess) {
        t.f(", %u without T(f)", row.notess);
      }
      if (row.mesh_note.size()) {
        t << "<br>";
        t.esc(std::string_view(row.mesh_note));
      }
      t << "</span></td>";
      if (row.error.size()) {
        t.f("<td colspan=\"%u\" class=\"bad\">", nm * 8);
        t.esc(std::string_view(row.error));
        t << "</td>";
      }
      else {
        for (uint32_t m = 0; m < nm; m++) {
          if (m < uint32_t(row.runs.size())) {
            run_cells(t, row.runs[int(m)]);
          }
          else {
            t << "<td colspan=\"8\"></td>";
          }
        }
      }
      util::Vector<const uvcases::expect::Expect *> ex;
      case_expects(c, ex);
      if (ex.size() == 0) {
        t << "<td class=\"muted\">&ndash;</td></tr>\n";
      }
      else {
        t << "<td class=\"expected\">";
        expect_list(t, std::span<const uvcases::expect::Expect *const>(ex.data(), ex.size()), nullptr, false);
        t << "</td></tr>\n";
      }
    }
    t << "</table>\n";
  }
  t << "</body></html>\n";
}

} // namespace ubertopo::test::uvlab
