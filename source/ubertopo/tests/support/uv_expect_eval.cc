/* The expectation evaluator (uv_expect_eval.h). */

#include "uv_expect_eval.h"

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <type_traits>

#include "ubertopo/topo/tess_cache.h"
#include "ubertopo/uv/layout.h"
#include "ubertopo/uv/param/classes.h"
#include "uv_mesh.h"

namespace ubertopo::test::uvexpect {

using litestl::math::float2;
using uv::ChartSet;
using uv::TriClass;
using Code = expect::Code;
using Kind = expect::Kind;
using Quantity = expect::Quantity;

const char *verdict_name(Verdict v)
{
  switch (v) {
    case Verdict::Pass: return "pass";
    case Verdict::Fail: return "FAIL";
    case Verdict::NotMeasured: return "not measured";
  }
  return "?";
}

namespace {

void appendf(util::string &s, const char *fmt, ...)
{
  char buf[512];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(buf, sizeof(buf), fmt, ap);
  va_end(ap);
  s += buf;
}

/* 2^-21: a float2 rounds a corner by up to 2^-24 U; the floor allows 8 times
 * that over the altitude (expect.h) */
constexpr double kFloatFloor = 0x1p-21;

double stat_value(const uv::MetricStats &s, expect::Stat st)
{
  switch (st) {
    case expect::Stat::Max: return s.max;
    case expect::Stat::P99: return s.p99;
    case expect::Stat::P95: return s.p95;
    case expect::Stat::P50: return s.p50;
    case expect::Stat::Mean: return s.mean;
  }
  return 0.0;
}

/* everything evaluate() measures once and the claims share */
struct Ctx {
  const EvalInput &in;
  util::Vector<TriClass> cls;      /* judge set */
  uv::MetricsReport def;           /* default normalization */
  uv::MetricsReport norm;          /* Normalized, if an Exact entry needs it */
  bool have_norm = false;

  explicit Ctx(const EvalInput &i) : in(i) {}

  void measure(uv::Normalization n, uv::MetricsReport &rep) const
  {
    uv::MetricOptions opt;
    opt.norm = n;
    opt.overlap.between_charts = in.pack != nullptr; /* before packing, charts sit in their own frames */
    uv::measure(*in.k, *in.cs, in.uv, opt, rep);
  }
};

/* ---- the claims ---- */

void eval_exact(Ctx &cx, const expect::Claim &c, EntryResult &r)
{
  const ChartSet &cs = *cx.in.cs;
  if (!cx.have_norm) {
    cx.measure(uv::Normalization::Normalized, cx.norm);
    cx.have_norm = true;
  }
  r.verdict = Verdict::Pass;
  double worst = -1.0;
  uint32_t vacuous = 0;
  for (uint32_t ch = 0; ch < cs.chart_count(); ch++) {
    ExactChart e;
    exact_chart(cs, cx.in.uv, cx.norm, cx.cls, ch, c.v, e);
    vacuous += e.good == 0;
    const double over = e.good ? e.max_logsigma / e.bound : 0.0;
    if (!e.pass) {
      if (r.verdict == Verdict::Pass) {
        r.msg = "";
      }
      r.verdict = Verdict::Fail;
      appendf(r.msg, "chart %u: max log2 sigma %.4g over %u good triangles, bound %.4g (U %.4g, h %.4g)", ch,
              e.max_logsigma, e.good, e.bound, e.u_max, e.h_min);
      if (e.flipped) {
        appendf(r.msg, ", %u flipped triangles that aren't near-degenerate", e.flipped);
      }
      if (e.no_value) {
        appendf(r.msg, ", %u good triangles without a value", e.no_value);
      }
      r.msg += "; ";
    }
    if ((!e.pass && (r.measured == 0.0 || over > worst)) || (r.verdict == Verdict::Pass && over > worst)) {
      worst = over;
      r.measured = e.max_logsigma;
      r.bound = e.bound;
    }
  }
  if (r.verdict == Verdict::Pass && vacuous) {
    appendf(r.msg, "%u of %u charts have no good triangle (vacuous)", vacuous, cs.chart_count());
  }
}

/* whether chart set @p cs shows code @p c (else only a run's report can).
 * AllNearDegenerate only if the set was built to exclude such faces (a
 * phase-3 stage's, uv::build_method_chart_set). */
bool code_from_chart_set(Code c, const ChartSet &cs)
{
  switch (c) {
    case Code::NoTess:
    case Code::Virtual:
    case Code::Aperture:
    case Code::ForcedSeam:
    case Code::PinConflict:
    case Code::PinIgnored: return true;
    case Code::AllNearDegenerate: return cs.exclude_near_degenerate;
    default: return false;
  }
}

/* whether the run shows code @p c on face row @p face (NONE: anywhere) */
bool has_code(const Ctx &cx, Code c, uint32_t face)
{
  const ChartSet &cs = *cx.in.cs;
  auto excluded_as = [&](uv::ExcludeCode x) {
    for (const uv::ExcludedFace &e : cs.excluded) {
      if (e.code == x && (face == topo::NONE || e.face == face)) {
        return true;
      }
    }
    return false;
  };
  auto chart_has = [&](auto &&pred) {
    if (face != topo::NONE) {
      const uint32_t ch = face < cs.chart_of_face.size() ? cs.chart_of_face[int(face)] : topo::NONE;
      return ch != topo::NONE && pred(cs.info[int(ch)]);
    }
    for (const uv::ChartInfo &i : cs.info) {
      if (pred(i)) {
        return true;
      }
    }
    return false;
  };
  bool found = false;
  switch (c) {
    case Code::NoTess: found = excluded_as(uv::ExcludeCode::NoTess); break;
    case Code::Virtual: found = excluded_as(uv::ExcludeCode::Virtual); break;
    case Code::Aperture: found = excluded_as(uv::ExcludeCode::Aperture); break;
    case Code::AllNearDegenerate: found = excluded_as(uv::ExcludeCode::AllNearDegenerate); break;
    case Code::ForcedSeam: found = cs.forced_seams.size() != 0; break;
    case Code::PinConflict: found = chart_has([](const uv::ChartInfo &i) { return i.pins_soft != 0; }); break;
    case Code::PinIgnored: found = chart_has([](const uv::ChartInfo &i) { return i.pins_ignored != 0; }); break;
    default: break;
  }
  if (!found && cx.in.report) {
    for (const Refusal &r : cx.in.report->refusals) {
      if (r.code == c && (face == topo::NONE || r.face == face)) {
        return true;
      }
    }
  }
  return found;
}

void eval_refuse(const Ctx &cx, const expect::Claim &c, EntryResult &r)
{
  if (!code_from_chart_set(c.code, *cx.in.cs) && !cx.in.report) {
    r.verdict = Verdict::NotMeasured;
    r.msg = "the code comes from the run's report, and there is none";
    return;
  }
  util::Vector<uint32_t> faces;
  if (c.poly >= 0) {
    if (uint32_t(c.poly) >= cx.in.face_of.size()) {
      r.verdict = Verdict::NotMeasured;
      r.msg = "no polygon-to-face map";
      return;
    }
    faces.append(cx.in.face_of[size_t(c.poly)]);
  }
  else if (c.poly == expect::kCaseNamed) {
    const uvcases::CaseOut *o = cx.in.case_out;
    if (!o || cx.in.face_of.empty()) {
      r.verdict = Verdict::NotMeasured;
      r.msg = "the case's named faces need the generated case and its polygon-to-face map";
      return;
    }
    auto add = [&](uint32_t poly) {
      if (poly < cx.in.face_of.size()) {
        faces.append(cx.in.face_of[size_t(poly)]);
      }
    };
    if (c.code == Code::NoTess) {
      for (const uvcases::NoTessFace &n : o->notess) {
        add(n.poly);
      }
    }
    else {
      for (const uvcases::ChartExpect &ce : o->charts) {
        for (const uvcases::ExcludeExpect &x : ce.excluded) {
          if ((c.code == Code::Virtual && x.code == uv::ExcludeCode::Virtual) ||
              (c.code == Code::Aperture && x.code == uv::ExcludeCode::Aperture))
          {
            add(x.poly);
          }
        }
      }
    }
    std::sort(faces.data(), faces.data() + faces.size());
    faces.resize(int(std::unique(faces.data(), faces.data() + faces.size()) - faces.data()));
    if (faces.size() == 0) {
      r.verdict = Verdict::Fail;
      r.msg = "the case names no face with this code";
      return;
    }
  }
  if (faces.size() == 0) {
    const bool ok = has_code(cx, c.code, topo::NONE);
    r.verdict = ok ? Verdict::Pass : Verdict::Fail;
    r.measured = ok;
    if (!ok) {
      appendf(r.msg, "no %s anywhere", expect::code_name(c.code));
    }
    return;
  }
  uint32_t missing = 0;
  for (const uint32_t f : faces) {
    if (!has_code(cx, c.code, f)) {
      if (!missing) {
        appendf(r.msg, "no %s on face", expect::code_name(c.code));
      }
      appendf(r.msg, " %u", f);
      missing++;
    }
  }
  r.measured = double(faces.size() - missing);
  r.bound = double(faces.size());
  r.verdict = missing ? Verdict::Fail : Verdict::Pass;
}

void eval_bounded(Ctx &cx, const expect::Claim &c, EntryResult &r)
{
  const ChartSet &cs = *cx.in.cs;
  const uv::LayoutMetrics &lm = cx.def.layout;
  const RunReport *rep = cx.in.report;
  bool measured = true;
  double v = 0.0;
  switch (c.q) {
    case Quantity::Metric: {
      const uv::MetricStats &s = lm.stat[int(c.metric)];
      if (s.count == 0) {
        r.verdict = Verdict::Fail;
        r.msg = "no triangle has a value";
        return;
      }
      v = stat_value(s, c.stat);
      break;
    }
    case Quantity::StretchGlobal: v = lm.stretch_l2; break;
    case Quantity::Flipped: {
      uint32_t n = 0;
      for (uint32_t t = 0; t < cs.judge.size(); t++) {
        n += (cx.def.tri.flags[int(t)] & uv::tri_flag::Flipped) && cx.cls[int(t)] != TriClass::NearDegenerate;
      }
      v = n;
      break;
    }
    case Quantity::NotInjective:
      v = double(lm.charts - lm.charts_injective);
      if (cx.in.pack) {
        v += double(lm.pairs_cross + lm.pairs_touch + lm.pairs_contain);
      }
      break;
    case Quantity::SelfOverlaps: v = double(lm.self_cross + lm.self_touch); break;
    case Quantity::Mirrored: v = lm.charts_mirrored; break;
    case Quantity::Charts: v = rep && rep->charts >= 0 ? rep->charts : cs.chart_count(); break;
    case Quantity::TexelCv: v = lm.texel_density_cv; break;
    case Quantity::PinResidual: {
      double worst = 0.0;
      uint32_t at = topo::NONE;
      for (uint32_t u = 0; u < cs.uv_count(); u++) {
        if (cs.uv_pin[int(u)] != uv::PinTarget::Kind::Hard) {
          continue;
        }
        const float2 &p = cx.in.uv[u];
        const double dx = double(p[0]) - cs.uv_pin_target[int(u)][0], dy = double(p[1]) - cs.uv_pin_target[int(u)][1];
        double d = std::sqrt(dx * dx + dy * dy);
        if (!std::isfinite(d)) {
          d = HUGE_VAL;
        }
        if (d > worst || (at == topo::NONE && d == worst)) {
          worst = d;
          at = u;
        }
      }
      v = worst;
      if (at != topo::NONE && worst > c.v) {
        appendf(r.msg, "UV vertex %u is %.4g from its hard pin; ", at, worst);
      }
      break;
    }
    case Quantity::NonDelaunay:
      measured = rep && rep->nondelaunay >= 0;
      v = measured ? double(rep->nondelaunay) : 0.0;
      break;
    case Quantity::Cloned:
      measured = rep && rep->cloned >= 0;
      v = measured ? double(rep->cloned) : 0.0;
      break;
    case Quantity::Pages:
    case Quantity::PaddingViolations:
    case Quantity::MixedPages:
    case Quantity::PinnedRescaled:
    case Quantity::Waste:
    case Quantity::TexelQuant: {
      const PackMeasure *pm = cx.in.pack;
      v = !pm                                      ? -1.0 :
          c.q == Quantity::Pages                   ? pm->pages :
          c.q == Quantity::PaddingViolations       ? pm->padding_violations :
          c.q == Quantity::MixedPages              ? pm->mixed_pages :
          c.q == Quantity::PinnedRescaled          ? pm->pinned_rescaled :
          c.q == Quantity::Waste                   ? pm->waste :
                                                     pm->texel_quant;
      measured = v >= 0.0;
      break;
    }
    case Quantity::UntouchedChanged:
    case Quantity::RerunDiff: {
      const EditMeasure *em = cx.in.edit;
      const int64_t x = !em ? -1 : c.q == Quantity::UntouchedChanged ? em->untouched_changed : em->rerun_diff;
      measured = x >= 0;
      v = double(x);
      break;
    }
    case Quantity::ProbeDiff:
      v = cx.in.probe ? cx.in.probe->diff : -1.0;
      measured = v >= 0.0;
      break;
    default: measured = false; break;
  }
  if (!measured) {
    r.verdict = Verdict::NotMeasured;
    r.msg = c.q == Quantity::NonDelaunay || c.q == Quantity::Cloned ? "the run reported no flip pass" :
            c.q == Quantity::ProbeDiff                               ? "measured by test_uv_probes" :
            c.q >= Quantity::UntouchedChanged                        ? "the run had no edit procedure" :
            c.q >= Quantity::Pages                                   ? "the run wasn't packed" :
                                                                     "measured by a later work item";
    return;
  }
  r.measured = v;
  r.bound = c.v;
  r.verdict = v <= c.v ? Verdict::Pass : Verdict::Fail;
  if (r.verdict == Verdict::Fail) {
    appendf(r.msg, "%.6g > %.6g", v, c.v);
  }
}

void eval_survive(const EvalInput &in, EvalResult &out)
{
  const ChartSet &cs = *in.cs;
  out.survive = true;
  if (in.uv.size() != cs.uv_count()) {
    out.survive = false;
    appendf(out.survive_msg, "%zu UVs for %u UV vertices; ", in.uv.size(), cs.uv_count());
    return;
  }
  for (uint32_t ch = 0; ch < cs.chart_count(); ch++) {
    const bool chart_ok = !in.out || ch >= in.out->chart.size() || in.out->chart[int(ch)].status == uv::MethodStatus::Ok;
    if (!chart_ok) {
      if (!in.out->chart[int(ch)].reason) {
        out.survive = false;
        appendf(out.survive_msg, "chart %u is %s without a reason; ", ch,
                uv::method_status_name(in.out->chart[int(ch)].status));
      }
      continue;
    }
    uint32_t bad = 0;
    for (uint32_t u = cs.uv_off[int(ch)]; u < cs.uv_off[int(ch) + 1]; u++) {
      bad += !uv::finite_uv(in.uv[u]);
    }
    if (bad) {
      out.survive = false;
      appendf(out.survive_msg, "chart %u has %u UVs that aren't finite; ", ch, bad);
    }
  }
  if (in.report && !in.report->within_budget) {
    out.survive = false;
    out.survive_msg += "a stage went over its budget; ";
  }
}

} // namespace

void exact_chart(const ChartSet &cs, std::span<const float2> uv, const uv::MetricsReport &normalized,
                 const util::Vector<TriClass> &cls, uint32_t c, double tol, ExactChart &out)
{
  out = ExactChart();
  const uv::ChartView v = cs.chart(c);
  double u_raw = 0.0;
  for (uint32_t u = v.uv_begin; u < v.uv_end; u++) {
    if (uv::finite_uv(uv[u])) {
      u_raw = std::max(u_raw, std::max(std::fabs(double(uv[u][0])), std::fabs(double(uv[u][1]))));
    }
  }
  out.u_max = u_raw * normalized.chart[int(c)].norm_scale;
  const int32_t sl = cs.info[int(c)].scale_log2;
  const uv::TriMetrics &tm = normalized.tri;
  bool have_h = false;
  for (uint32_t t = v.judge_begin; t < v.judge_end; t++) {
    const TriClass k = cls[int(t)];
    if (k == TriClass::NearDegenerate) {
      out.near_degenerate++;
      continue;
    }
    out.flipped += (tm.flags[int(t)] & uv::tri_flag::Flipped) != 0;
    if (k != TriClass::Good) {
      out.thin++;
      continue;
    }
    out.good++;
    const auto &tv = cs.judge.verts[int(t)];
    const uv::TriShape s = uv::tri_shape(cs.uv_pos[int(tv[0])], cs.uv_pos[int(tv[1])], cs.uv_pos[int(tv[2])]);
    const double h = std::ldexp(s.twice_area / s.l1, -sl); /* world units */
    out.h_min = have_h ? std::min(out.h_min, h) : h;
    have_h = true;
    if (tm.has(uv::Metric::LogSigma, t)) {
      out.max_logsigma = std::max(out.max_logsigma, tm.get(uv::Metric::LogSigma, t));
    }
    else {
      out.no_value++;
    }
  }
  out.bound = tol;
  if (out.good && out.h_min > 0.0) {
    out.bound = std::max(tol, kFloatFloor * out.u_max / out.h_min);
  }
  out.pass = out.flipped == 0 && out.no_value == 0 && out.max_logsigma <= out.bound;
}

void evaluate(const EvalInput &in, std::span<const expect::Expect *const> entries, EvalResult &out)
{
  out = EvalResult();
  eval_survive(in, out);
  if (in.uv.size() != in.cs->uv_count()) {
    for (const expect::Expect *e : entries) {
      EntryResult r;
      r.e = e;
      r.verdict = Verdict::Fail;
      r.msg = "the result has the wrong number of UVs";
      out.entries.append(r);
      out.fail++;
    }
    return;
  }
  Ctx cx(in);
  uv::classify_tris(*in.cs, in.cs->judge, cx.cls);
  cx.measure(uv::Normalization::Default, cx.def);
  for (const expect::Expect *e : entries) {
    EntryResult r;
    r.e = e;
    const expect::Claim &c = e->claim;
    switch (c.kind) {
      case Kind::Exact: eval_exact(cx, c, r); break;
      case Kind::Bounded: eval_bounded(cx, c, r); break;
      case Kind::Refuse: eval_refuse(cx, c, r); break;
      case Kind::Cut:
        if (!in.report || in.report->pieces < 0 || in.report->cuts < 0) {
          r.verdict = Verdict::NotMeasured;
          r.msg = "the run reported no cuts";
        }
        else {
          r.measured = in.report->pieces;
          r.bound = c.v;
          r.verdict = in.report->pieces <= c.v && in.report->cuts >= 1 ? Verdict::Pass : Verdict::Fail;
          if (r.verdict == Verdict::Fail) {
            appendf(r.msg, "%d pieces after %d cuts or splits; at most %g, with at least one cut", in.report->pieces,
                    in.report->cuts, c.v);
          }
        }
        break;
      case Kind::Fallback:
        if (!in.report || in.report->fallback_step < 0) {
          r.verdict = Verdict::NotMeasured;
          r.msg = "the run reported no fallback step";
        }
        else {
          r.measured = in.report->fallback_step;
          r.bound = c.v;
          r.verdict = in.report->fallback_step <= c.v ? Verdict::Pass : Verdict::Fail;
          if (r.verdict == Verdict::Fail) {
            appendf(r.msg, "accepted at step %d, beyond %g", in.report->fallback_step, c.v);
          }
        }
        break;
      case Kind::Survive:
        r.verdict = out.survive ? Verdict::Pass : Verdict::Fail;
        r.msg = out.survive_msg;
        break;
      case Kind::Tbd:
        r.verdict = Verdict::NotMeasured;
        r.msg = "no claim yet (the owner decides)";
        break;
    }
    out.pass += r.verdict == Verdict::Pass;
    out.fail += r.verdict == Verdict::Fail;
    out.not_measured += r.verdict == Verdict::NotMeasured;
    out.entries.append(std::move(r));
  }
}

util::string EvalResult::failures() const
{
  util::string s;
  if (!survive) {
    s += "FAIL Survive (the floor): ";
    s += survive_msg;
    s += "\n";
  }
  for (const EntryResult &r : entries) {
    if (r.verdict == Verdict::Fail) {
      s += "FAIL ";
      s += expect::describe(*r.e);
      s += "\n     ";
      s += r.msg;
      s += "\n";
    }
  }
  return s;
}

util::string EvalResult::text() const
{
  util::string s;
  appendf(s, "%u pass, %u fail, %u not measured; floor %s\n", pass, fail, not_measured, survive ? "ok" : "FAIL");
  for (const EntryResult &r : entries) {
    appendf(s, "%-12s %s", verdict_name(r.verdict), expect::claim_text(r.e->claim).c_str());
    if (r.verdict != Verdict::NotMeasured) {
      appendf(s, " (measured %.4g, bound %.4g)", r.measured, r.bound);
    }
    if (r.msg.size()) {
      s += ": ";
      s += r.msg;
    }
    s += "\n";
  }
  return s;
}

void entries_for(const uvcases::CaseRun &run, uint16_t families, util::Vector<const expect::Expect *> &out,
                 uint8_t coords)
{
  util::Vector<const expect::Expect *> all;
  expect::find(run.def->id, run.point, all);
  out.clear();
  for (const expect::Expect *e : all) {
    if ((e->families & families) && (e->coords & coords)) {
      out.append(e);
    }
  }
}

namespace {

template <geom::CoordType C>
bool run_case_c(const uvcases::CaseRun &run, uvcases::Coord coord, const uv::Method &m, uint16_t family,
                EvalResult &out, const RunReport *report, CaseKeep *keep)
{
  uvcases::CaseOut o;
  if (!uvcases::generate(run, o) || !(o.coords & uvcases::coord_bit(coord))) {
    return false;
  }
  topo::Complex<C> k;
  UvBuildReport br;
  if (!build_complex(o.mesh, k, br, o.frame(coord))) {
    return false;
  }
  topo::TessCache<C> tc;
  tc.build(k);
  const std::string_view layout = o.mesh.layouts.size() ? std::string_view(o.mesh.layouts[0].name.c_str()) : "main";
  ChartSet cs;
  uv::MethodFlips flips;
  if (uv::build_method_chart_set(m, k, layout, tc, cs, &flips) != uv::ChartBuildCode::Ok) {
    return false;
  }
  uv::MethodInput mi;
  mi.k = &k;
  mi.layout = layout;
  mi.cs = &cs;
  uv::MethodOutput mo;
  uv::run_method(m, mi, mo);
  util::Vector<const expect::Expect *> entries;
  entries_for(run, family, entries, uvcases::coord_bit(coord));
  RunReport derived;
  if (!report && m.traits().param) {
    report_from_output(cs, mo, &flips, derived);
    report = &derived;
  }
  EvalInput in;
  in.k = &k;
  in.cs = &cs;
  in.uv = std::span<const float2>(mo.uv.data(), mo.uv.size());
  in.out = &mo;
  in.report = report;
  in.case_out = &o;
  in.face_of = std::span<const uint32_t>(br.face_of.data(), br.face_of.size());
  evaluate(in, std::span<const expect::Expect *const>(entries.data(), entries.size()), out);
  if (keep) {
    keep->mo = std::move(mo);
    keep->report = report ? *report : RunReport();
    keep->flips = flips;
    keep->charts = cs.chart_count();
    keep->cs = std::move(cs);
  }
  return true;
}

} // namespace

bool run_case(const uvcases::CaseRun &run, uvcases::Coord coord, const uv::Method &m, uint16_t family,
              EvalResult &out, const RunReport *report, CaseKeep *keep)
{
  out = EvalResult();
  switch (coord) {
    case uvcases::Coord::Double: return run_case_c<double>(run, coord, m, family, out, report, keep);
    case uvcases::Coord::Float: return run_case_c<float>(run, coord, m, family, out, report, keep);
    case uvcases::Coord::Lattice: return run_case_c<geom::Lattice>(run, coord, m, family, out, report, keep);
  }
  return false;
}

void report_from_output(const uv::ChartSet &cs, const uv::MethodOutput &mo, const uv::MethodFlips *flips,
                        RunReport &out)
{
  out = RunReport();
  out.charts = int32_t(cs.chart_count());
  if (flips && flips->ran) {
    out.nondelaunay = flips->nondelaunay;
    out.cloned = flips->cloned;
  }
  for (uint32_t c = 0; c < uint32_t(mo.report.size()); c++) {
    const uv::ChartReport &r = mo.report[int(c)];
    const struct {
      uv::ParamCode p;
      Code e;
    } map[] = {{uv::ParamCode::NotDisk, Code::NotDisk},
               {uv::ParamCode::PinsCoincide, Code::PinsCoincide},
               {uv::ParamCode::PinsUnmet, Code::PinsUnmet}};
    for (const auto &m : map) {
      if (r.codes & uv::param_code_bit(m.p)) {
        Refusal f;
        f.code = m.e;
        f.chart = c;
        out.refusals.append(f);
      }
    }
    out.within_budget = out.within_budget && r.within_budget();
  }
}

} // namespace ubertopo::test::uvexpect
