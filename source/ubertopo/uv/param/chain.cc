/* The fallback chain and parameterize() (chain.h). */

#include "ubertopo/uv/param/chain.h"

#include <cmath>

#include "ubertopo/topo/face_skeleton.h"
#include "ubertopo/topo/face_tess.h"
#include "ubertopo/topo/tess_overlay.h"
#include "ubertopo/uv/layout.h"
#include "ubertopo/uv/metrics/overlap.h"
#include "ubertopo/uv/param/classes.h"
#include "ubertopo/uv/param/lscm.h"
#include "ubertopo/uv/param/methods.h"

namespace ubertopo::uv {

namespace util = litestl::util;
using litestl::math::double2;
using litestl::math::float2;

namespace {

/* The layout in the scaled frame @p local, wound positively (v negated if
 * the judge triangles' signed area is negative), placed and scaled back to
 * world UV units into @p uv. */
void finish_layout(const ChartSet &cs, uint32_t c, util::Vector<double2> &local, util::Vector<double2> &uv)
{
  const ChartView v = cs.chart(c);
  double signed2 = 0.0;
  for (uint32_t t = v.judge_begin; t < v.judge_end; t++) {
    const auto &tv = cs.judge.verts[int(t)];
    const double2 &a = local[int(tv[0] - v.uv_begin)], &b = local[int(tv[1] - v.uv_begin)],
                  &d = local[int(tv[2] - v.uv_begin)];
    signed2 += (b[0] - a[0]) * (d[1] - a[1]) - (b[1] - a[1]) * (d[0] - a[0]);
  }
  if (signed2 < 0.0) {
    for (double2 &p : local) {
      p = double2(p[0], -p[1]);
    }
  }
  place_unpinned(cs, c, std::span<double2>(local.data(), size_t(local.size())), false);
  const double down = std::ldexp(1.0, -cs.info[int(c)].scale_log2);
  uv.resize(local.size());
  for (int i = 0; i < local.size(); i++) {
    uv[i] = double2(local[i][0] * down, local[i][1] * down);
  }
}

bool is_pinned_chart(const ChartSet &cs, uint32_t c)
{
  for (uint32_t u = cs.uv_off[int(c)]; u < cs.uv_off[int(c) + 1]; u++) {
    if (cs.uv_pin[int(u)] != PinTarget::Kind::None) {
      return true;
    }
  }
  return false;
}

/* Runs @p m on the charts of @p mask once, and judges a method without a
 * ChartReport by stub acceptance. */
void run_once(const Method &m, const topo::ComplexBase &k, std::string_view layout, const ChartSet &cs,
              std::span<const TriClass> judge_cls, std::span<const uint8_t> mask, const AcceptOptions &stub_accept,
              MethodOutput &out)
{
  MethodInput mi;
  mi.k = &k;
  mi.layout = layout;
  mi.cs = &cs;
  mi.solve = mask;
  run_method(m, mi, out);
  if (uint32_t(out.report.size()) == cs.chart_count()) {
    return;
  }
  out.report.clear();
  out.report.resize(cs.chart_count());
  for (uint32_t c = 0; c < cs.chart_count(); c++) {
    if (mask[c] && out.chart[int(c)].status == MethodStatus::Ok) {
      out.report[int(c)].solved = 1;
      out.report[int(c)].converged = 1;
    }
  }
  accept_charts(k, cs, judge_cls, stub_accept, out);
}

/* run_once, then the per-chart overlap re-check of chain.h's header. */
void run_step(const Method &m, const topo::ComplexBase &k, std::string_view layout, const ChartSet &cs,
              std::span<const TriClass> judge_cls, std::span<const uint8_t> mask, const AcceptOptions &stub_accept,
              MethodOutput &out, uint32_t &leak_reruns)
{
  run_once(m, k, layout, cs, judge_cls, mask, stub_accept, out);
  util::Vector<uint8_t> one;
  for (uint32_t c = 0; c < cs.chart_count(); c++) {
    if (!mask[c] || out.report[int(c)].accept != AcceptCode::Overlaps) {
      continue;
    }
    const uint32_t u0 = cs.uv_off[int(c)], n = cs.uv_off[int(c) + 1] - u0;
    OverlapOptions oo;
    oo.between_charts = false;
    ChartSelfOverlap so;
    find_chart_overlaps(cs, c, std::span<const float2>(out.uv.data() + u0, n), oo, so);
    if (so.overlaps()) {
      continue;
    }
    one.clear();
    one.resize(cs.chart_count());
    for (int i = 0; i < one.size(); i++) {
      one[i] = uint8_t(uint32_t(i) == c);
    }
    MethodOutput alone;
    run_once(m, k, layout, cs, judge_cls, std::span<const uint8_t>(one.data(), one.size()), stub_accept, alone);
    for (uint32_t u = u0; u < u0 + n; u++) {
      out.uv[int(u)] = alone.uv[int(u)];
    }
    out.chart[int(c)] = alone.chart[int(c)];
    out.report[int(c)] = alone.report[int(c)];
    leak_reruns++;
  }
}

bool reads(const Method &m, ChartMode mode)
{
  const MethodTraits t = m.traits();
  return t.charts == mode && t.param;
}

ChainAttempt attempt_of(ChainStep step, const Method &m, const MethodOutput &out, uint32_t c)
{
  ChainAttempt a;
  a.step = step;
  a.method = m.name();
  a.status = out.chart[int(c)].status;
  a.accept = out.report[int(c)].accept;
  a.codes = out.report[int(c)].codes;
  a.reason = a.status == MethodStatus::Ok ? nullptr : out.chart[int(c)].reason;
  a.within_budget = uint8_t(out.report[int(c)].within_budget());
  return a;
}

void push(ChainChartReport &r, const ChainAttempt &a)
{
  if (r.attempts < kMaxAttempts) {
    r.attempt[r.attempts++] = a;
  }
}

/* The axis T(f) of face @p f was triangulated along (face_tess.h). */
template <geom::CoordType C> int tess_axis(const topo::Complex<C> &k, uint32_t f, topo::Skeleton<C> &sk)
{
  const topo::FaceRef fr(f);
  const int pa = k.face_proj_axis(fr);
  if (pa >= 0) {
    return pa;
  }
  topo::FaceTess<C> ft;
  if (!ft.gather(k, fr, sk)) {
    return -1;
  }
  return topo::planar_tess_axis<C>(ft.points().view());
}

const PlaneMethod kPlaneMethod;

} // namespace

void run_chain_step(const Method &m, const topo::ComplexBase &k, std::string_view layout, const ChartSet &cs,
                    std::span<const TriClass> judge_cls, std::span<const uint8_t> mask,
                    const AcceptOptions &stub_accept, MethodOutput &out, uint32_t &leak_reruns)
{
  run_step(m, k, layout, cs, judge_cls, mask, stub_accept, out, leak_reruns);
}

bool layout_plane(const ChartSet &cs, uint32_t c, util::Vector<double2> &uv)
{
  const ChartView v = cs.chart(c);
  double3 n(0.0, 0.0, 0.0);
  for (uint32_t t = v.judge_begin; t < v.judge_end; t++) {
    const auto &tv = cs.judge.verts[int(t)];
    const double3 &a = cs.uv_pos[int(tv[0])], &b = cs.uv_pos[int(tv[1])], &d = cs.uv_pos[int(tv[2])];
    const double3 e1(b[0] - a[0], b[1] - a[1], b[2] - a[2]), e2(d[0] - a[0], d[1] - a[1], d[2] - a[2]);
    n = double3(n[0] + e1[1] * e2[2] - e1[2] * e2[1], n[1] + e1[2] * e2[0] - e1[0] * e2[2],
                n[2] + e1[0] * e2[1] - e1[1] * e2[0]);
  }
  const double len = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
  if (!(len > 0.0) || !std::isfinite(len)) {
    return false;
  }
  const double3 nn(n[0] / len, n[1] / len, n[2] / len);
  /* e1: perpendicular to nn, from the axis least aligned with it; e2 = nn x e1 */
  int ax = 0;
  for (int i = 1; i < 3; i++) {
    if (std::fabs(nn[i]) < std::fabs(nn[ax])) {
      ax = i;
    }
  }
  double3 x(0.0, 0.0, 0.0);
  x[ax] = 1.0;
  double3 e1(x[1] * nn[2] - x[2] * nn[1], x[2] * nn[0] - x[0] * nn[2], x[0] * nn[1] - x[1] * nn[0]);
  const double l1 = std::sqrt(e1[0] * e1[0] + e1[1] * e1[1] + e1[2] * e1[2]);
  e1 = double3(e1[0] / l1, e1[1] / l1, e1[2] / l1);
  const double3 e2(nn[1] * e1[2] - nn[2] * e1[1], nn[2] * e1[0] - nn[0] * e1[2], nn[0] * e1[1] - nn[1] * e1[0]);
  util::Vector<double2> local;
  local.resize(int(v.uv_count()));
  for (uint32_t u = v.uv_begin; u < v.uv_end; u++) {
    const double3 &p = cs.uv_pos[int(u)];
    local[int(u - v.uv_begin)] = double2(p[0] * e1[0] + p[1] * e1[1] + p[2] * e1[2],
                                         p[0] * e2[0] + p[1] * e2[1] + p[2] * e2[2]);
  }
  finish_layout(cs, c, local, uv);
  return true;
}

bool layout_axis(const ChartSet &cs, uint32_t c, int axis, util::Vector<double2> &uv)
{
  if (axis < 0 || axis > 2) {
    return false;
  }
  const ChartView v = cs.chart(c);
  const int i0 = (axis + 1) % 3, i1 = (axis + 2) % 3;
  util::Vector<double2> local;
  local.resize(int(v.uv_count()));
  for (uint32_t u = v.uv_begin; u < v.uv_end; u++) {
    const double3 &p = cs.uv_pos[int(u)];
    local[int(u - v.uv_begin)] = double2(p[i0], p[i1]);
  }
  finish_layout(cs, c, local, uv);
  return true;
}

bool zero_if_not_finite(std::span<float2> uv)
{
  bool bad = false;
  for (const float2 &p : uv) {
    bad |= !finite_uv(p);
  }
  if (bad) {
    for (float2 &p : uv) {
      p = float2(0.0f, 0.0f);
    }
  }
  return bad;
}

void FaceMethod::run(const MethodInput &in, MethodOutput &out) const
{
  const ChartSet &cs = *in.cs;
  util::Vector<TriClass> op_cls, judge_cls;
  classify_tris(cs, cs.op, op_cls);
  classify_tris(cs, cs.judge, judge_cls);
  const std::span<const TriClass> ops(op_cls.data(), op_cls.size());
  const std::span<const TriClass> js(judge_cls.data(), judge_cls.size());
  AcceptOptions aopt;
  aopt.bound = false;
  run_single_stage(in, out, js, aopt, [&](uint32_t c, util::Vector<double2> &uv, ChartReport &rep, const char *&reason) {
    const uint32_t f = cs.faces[int(cs.face_off[int(c)])];
    if (in.k->face_proj_axis(topo::FaceRef(f)) >= 0 && !(c < flat.size() && flat[c])) {
      return tutte_sd_chart(cs, c, ops, js, sd, uv, rep, reason);
    }
    if (!layout_plane(cs, c, uv)) {
      reason = "the face's area vector is zero";
      return false;
    }
    rep.solved = 1;
    rep.converged = 1;
    return true;
  });
}

void PlaneMethod::run(const MethodInput &in, MethodOutput &out) const
{
  const ChartSet &cs = *in.cs;
  util::Vector<TriClass> judge_cls;
  classify_tris(cs, cs.judge, judge_cls);
  run_single_stage(in, out, std::span<const TriClass>(judge_cls.data(), judge_cls.size()), AcceptOptions(),
                   [&](uint32_t c, util::Vector<double2> &uv, ChartReport &rep, const char *&reason) {
                     if (!layout_plane(cs, c, uv)) {
                       reason = "the chart's area vector is zero";
                       return false;
                     }
                     rep.solved = 1;
                     rep.converged = 1;
                     return true;
                   });
}

void ProjectionMethod::run(const MethodInput &in, MethodOutput &out) const
{
  const ChartSet &cs = *in.cs;
  util::Vector<TriClass> judge_cls;
  classify_tris(cs, cs.judge, judge_cls);
  AcceptOptions aopt;
  aopt.bound = false;
  run_single_stage(in, out, std::span<const TriClass>(judge_cls.data(), judge_cls.size()), aopt,
                   [&](uint32_t c, util::Vector<double2> &uv, ChartReport &rep, const char *&reason) {
                     if (c >= axis.size() || !layout_axis(cs, c, axis[c], uv)) {
                       reason = "no projection axis";
                       return false;
                     }
                     rep.solved = 1;
                     rep.converged = 1;
                     return true;
                   });
}

template <geom::CoordType C>
void run_chain(const topo::Complex<C> &k, std::string_view layout, const topo::TessCache<C> &cache, ChartSet &&csin,
               const ChainOptions &opt, ParamResult &out)
{
  out.charts = std::move(csin);
  const ChartSet &cs = out.charts;
  const uint32_t nch = cs.chart_count();
  ParamReport &rep = out.report;
  rep = ParamReport();
  rep.chart.resize(nch);
  out.uv.resize(cs.uv_count());
  for (int i = 0; i < out.uv.size(); i++) {
    out.uv[i] = unset_uv();
  }
  util::Vector<TriClass> judge_cls;
  classify_tris(cs, cs.judge, judge_cls);
  const std::span<const TriClass> js(judge_cls.data(), judge_cls.size());

  util::Vector<uint8_t> pending, mask, pmask, skip23;
  pending.resize(nch);
  mask.resize(nch);
  pmask.resize(nch);
  skip23.resize(nch);
  const bool fb = !opt.feedback.empty();
  for (uint32_t c = 0; c < nch; c++) {
    pending[int(c)] = 1;
    rep.chart[int(c)].cls = cs.info[int(c)].cls;
  }

  /* ---- steps 1-3, on the seam charts ---- */
  const Method *steps[3] = {opt.requested ? opt.requested : find_method("abf"),
                            opt.lscm ? opt.lscm : find_method("lscm"),
                            opt.tutte_sd ? opt.tutte_sd : find_method("tutte-sd")};
  for (int s = 0; s < 3; s++) {
    const Method *m = steps[s];
    const ChainStep step = ChainStep(s + 1);
    bool dup = !m;
    for (int e = 0; e < s && !dup; e++) {
      dup = steps[e] == m;
    }
    if (dup) {
      continue;
    }
    uint32_t any = 0, any_plane = 0;
    for (uint32_t c = 0; c < nch; c++) {
      const ChartClass cls = cs.info[int(c)].cls;
      mask[int(c)] = uint8_t(pending[int(c)] && !skip23[int(c)] &&
                             (cls == ChartClass::Disk || cls == ChartClass::DiskWithHoles));
      /* the planar fast path (W15): step 1 only, on its own charts */
      pmask[int(c)] = uint8_t(s == 0 && mask[int(c)] && c < opt.planar.size() && opt.planar[c]);
      if (pmask[int(c)]) {
        mask[int(c)] = 0;
      }
      any += mask[int(c)];
      any_plane += pmask[int(c)];
    }
    if (!any && !any_plane) {
      break;
    }
    if (any && !reads(*m, ChartMode::Seams)) {
      for (uint32_t c = 0; c < nch; c++) {
        if (mask[int(c)]) {
          ChainAttempt a;
          a.step = step;
          a.method = m->name();
          a.status = MethodStatus::Refused;
          a.reason = "the method doesn't read the seam chart set";
          push(rep.chart[int(c)], a);
          mask[int(c)] = 0;
        }
      }
      any = 0;
      if (!any_plane) {
        continue;
      }
    }
    /* one step output over every chart: the requested method's, with the
     * plane method's charts merged in */
    MethodOutput mo;
    if (any) {
      run_step(*m, k, layout, cs, js, std::span<const uint8_t>(mask.data(), mask.size()), opt.stub_accept, mo,
               rep.leak_reruns);
    }
    if (any_plane) {
      MethodOutput mp;
      run_step(kPlaneMethod, k, layout, cs, js, std::span<const uint8_t>(pmask.data(), pmask.size()),
               opt.stub_accept, mp, rep.leak_reruns);
      if (!any) {
        mo = std::move(mp);
      }
      else {
        for (uint32_t c = 0; c < nch; c++) {
          if (!pmask[int(c)]) {
            continue;
          }
          for (uint32_t u = cs.uv_off[int(c)]; u < cs.uv_off[int(c) + 1]; u++) {
            mo.uv[int(u)] = mp.uv[int(u)];
          }
          mo.chart[int(c)] = mp.chart[int(c)];
          mo.report[int(c)] = mp.report[int(c)];
        }
      }
    }
    for (uint32_t c = 0; c < nch; c++) {
      if (!mask[int(c)] && !pmask[int(c)]) {
        continue;
      }
      ChainChartReport &cr = rep.chart[int(c)];
      const ChainAttempt a = attempt_of(step, pmask[int(c)] ? static_cast<const Method &>(kPlaneMethod) : *m, mo, c);
      push(cr, a);
      if (s == 0 && (a.accept == AcceptCode::OverBound || a.accept == AcceptCode::Overlaps)) {
        cr.wants_feedback = 1;
        if (fb && a.status != MethodStatus::Ok) {
          if (c < opt.feedback.size() && opt.feedback[c]) {
            cr.to_feedback = 1;
            cr.feedback_step = 1;
            pending[int(c)] = 0;
          }
          else {
            skip23[int(c)] = 1;
          }
        }
      }
      if (a.status == MethodStatus::Ok) {
        pending[int(c)] = 0;
        cr.status = MethodStatus::Ok;
        cr.step = step;
        for (uint32_t u = cs.uv_off[int(c)]; u < cs.uv_off[int(c) + 1]; u++) {
          out.uv[int(u)] = mo.uv[int(u)];
        }
      }
    }
    if (opt.debug) {
      opt.debug->step[s] = std::move(mo);
    }
  }

  /* ---- feedback before step 4 (W14): a chart steps 2-3 rejected only for
   * the bound or a self-overlap, after step 1 rejected it for another reason ---- */
  if (fb) {
    for (uint32_t c = 0; c < nch; c++) {
      ChainChartReport &cr = rep.chart[int(c)];
      const ChainAttempt *last = cr.last();
      if (!pending[int(c)] || skip23[int(c)] || !last || last->step == ChainStep::Requested ||
          last->status == MethodStatus::Ok ||
          (last->accept != AcceptCode::OverBound && last->accept != AcceptCode::Overlaps) ||
          !(c < opt.feedback.size() && opt.feedback[c])) {
        continue;
      }
      cr.to_feedback = 1;
      cr.feedback_step = uint8_t(last->step);
      pending[int(c)] = 0;
    }
  }

  /* ---- steps 4 and 5, one face per chart ---- */
  util::Vector<uint32_t> scope;
  for (uint32_t c = 0; c < nch; c++) {
    if (pending[int(c)]) {
      for (const uint32_t f : cs.chart_faces(c)) {
        scope.append(f);
      }
    }
  }
  ChartSet &fcs = out.faces;
  fcs = ChartSet();
  out.face_uv.clear();
  if (scope.size()) {
    ChartOptions fo;
    fo.mode = ChartMode::Faces;
    fo.include_apertures = true; /* the scope holds only faces already in a seam chart */
    fo.exclude_near_degenerate = cs.exclude_near_degenerate;
    if (build_chart_set(k, layout, fo, fcs, std::span<const uint32_t>(scope.data(), scope.size()), &cache) !=
        ChartBuildCode::Ok) {
      fcs = ChartSet();
    }
  }
  const uint32_t nf = fcs.chart_count();
  out.face_uv.resize(fcs.uv_count());
  util::Vector<uint8_t> ok4, fmask, flat;
  ok4.resize(nf);
  fmask.resize(nf);
  flat.resize(nf);
  FaceMethod own_faces;
  MethodOutput m4, m5;
  util::Vector<TriClass> fjudge_cls;
  if (nf) {
    classify_tris(fcs, fcs.judge, fjudge_cls);
    const std::span<const TriClass> fjs(fjudge_cls.data(), fjudge_cls.size());
    const Method &face_m = opt.faces ? *opt.faces : own_faces;
    topo::Skeleton<C> sk(k);
    for (uint32_t c = 0; c < nf; c++) {
      fmask[int(c)] = 1;
      flat[int(c)] = !topo::face_is_bent<C>(k, topo::FaceRef(fcs.faces[int(fcs.face_off[int(c)])]), sk);
    }
    own_faces.flat = std::span<const uint8_t>(flat.data(), flat.size());
    const bool run4 = reads(face_m, ChartMode::Faces);
    if (run4) {
      run_step(face_m, k, layout, fcs, fjs, std::span<const uint8_t>(fmask.data(), fmask.size()), opt.stub_accept, m4,
               rep.leak_reruns);
    }
    uint32_t to5 = 0;
    for (uint32_t c = 0; c < nf; c++) {
      ok4[int(c)] = uint8_t(run4 && m4.chart[int(c)].status == MethodStatus::Ok);
      fmask[int(c)] = uint8_t(!ok4[int(c)]);
      to5 += fmask[int(c)];
      if (ok4[int(c)]) {
        for (uint32_t u = fcs.uv_off[int(c)]; u < fcs.uv_off[int(c) + 1]; u++) {
          out.face_uv[int(u)] = m4.uv[int(u)];
        }
      }
    }
    util::Vector<int8_t> axes;
    if (to5) {
      axes.resize(nf);
      for (uint32_t c = 0; c < nf; c++) {
        axes[int(c)] = int8_t(fmask[int(c)] ? tess_axis(k, fcs.faces[int(fcs.face_off[int(c)])], sk) : -1);
      }
      ProjectionMethod pm;
      pm.axis = std::span<const int8_t>(axes.data(), axes.size());
      run_step(pm, k, layout, fcs, fjs, std::span<const uint8_t>(fmask.data(), fmask.size()), opt.stub_accept, m5,
               rep.leak_reruns);
      for (uint32_t c = 0; c < nf; c++) {
        if (!fmask[int(c)]) {
          continue;
        }
        const uint32_t u0 = fcs.uv_off[int(c)], u1 = fcs.uv_off[int(c) + 1];
        if (!m5.report[int(c)].solved) {
          /* refused (not a disk) or failed: lay it out anyway, so it is finite */
          util::Vector<double2> uv;
          if (layout_axis(fcs, c, axes[int(c)], uv) || layout_plane(fcs, c, uv)) {
            for (uint32_t u = u0; u < u1; u++) {
              m5.uv[int(u)] = float2(float(uv[int(u - u0)][0]), float(uv[int(u - u0)][1]));
            }
          }
        }
        for (uint32_t u = u0; u < u1; u++) {
          out.face_uv[int(u)] = m5.uv[int(u)];
        }
        rep.zeroed += zero_if_not_finite(std::span<float2>(out.face_uv.data() + u0, u1 - u0));
      }
    }
    if (!run4) {
      /* the step-4 method was refused: record it on m4 so the attempts below read it */
      m4.chart.resize(nf);
      m4.report.resize(nf);
      for (uint32_t c = 0; c < nf; c++) {
        m4.chart[int(c)] = {MethodStatus::Refused, "the method doesn't read the Faces chart set"};
      }
    }
  }

  /* ---- each pending seam chart's step-4 and step-5 attempts ---- */
  const Method &face_m = opt.faces ? *opt.faces : own_faces;
  for (uint32_t c = 0; c < nch; c++) {
    if (!pending[int(c)]) {
      continue;
    }
    ChainChartReport &cr = rep.chart[int(c)];
    ChainAttempt a4, a5;
    a4.step = ChainStep::Faces;
    a4.method = face_m.name();
    a5.step = ChainStep::Projection;
    a5.method = "projection";
    bool all_ok = true;
    for (const uint32_t f : cs.chart_faces(c)) {
      const uint32_t fc = f < uint32_t(fcs.chart_of_face.size()) ? fcs.chart_of_face[int(f)] : topo::NONE;
      a4.pieces++;
      if (fc == topo::NONE) {
        /* the Faces set lost the face (an internal error): its corners get (0, 0) below */
        all_ok = false;
        if (!a4.reason) {
          a4.reason = "the face isn't in the Faces chart set";
        }
        continue;
      }
      const bool planar = flat[int(fc)];
      const bool pinned = is_pinned_chart(fcs, fc);
      if (ok4[int(fc)]) {
        a4.pieces_ok++;
        a4.codes |= m4.report[int(fc)].codes;
        cr.pinned_faces_projected += uint32_t(pinned && planar && !opt.faces);
        continue;
      }
      if (!a4.reason) {
        a4.reason = m4.chart[int(fc)].reason;
        a4.accept = m4.report[int(fc)].accept;
      }
      a5.pieces++;
      cr.pinned_faces_projected += uint32_t(pinned);
      if (m5.chart[int(fc)].status == MethodStatus::Ok) {
        a5.pieces_ok++;
      }
      else {
        all_ok = false;
        if (!a5.reason) {
          a5.reason = m5.chart[int(fc)].reason;
          a5.accept = m5.report[int(fc)].accept;
        }
      }
    }
    a4.status = a4.pieces_ok == a4.pieces ? MethodStatus::Ok : MethodStatus::Failed;
    if (a4.status == MethodStatus::Ok) {
      a4.accept = AcceptCode::Ok;
    }
    push(cr, a4);
    cr.step = ChainStep::Faces;
    if (a5.pieces) {
      a5.status = a5.pieces_ok == a5.pieces ? MethodStatus::Ok : MethodStatus::Failed;
      if (a5.status == MethodStatus::Ok) {
        a5.accept = AcceptCode::Ok;
      }
      push(cr, a5);
      cr.step = ChainStep::Projection;
    }
    cr.status = all_ok ? MethodStatus::Ok : MethodStatus::Failed;
  }
  if (opt.debug) {
    opt.debug->step[3] = std::move(m4);
    opt.debug->step[4] = std::move(m5);
  }

  /* ---- the final layout, per corner ---- */
  out.corner_uv.resize(cs.corner_count());
  for (uint32_t c = 0; c < nch; c++) {
    for (uint32_t s = cs.face_off[int(c)]; s < cs.face_off[int(c) + 1]; s++) {
      const uint32_t i0 = cs.face_corner_off[int(s)], i1 = cs.face_corner_off[int(s) + 1];
      if (rep.chart[int(c)].to_feedback) {
        for (uint32_t i = i0; i < i1; i++) {
          out.corner_uv[int(i)] = float2(0.0f, 0.0f);
        }
        continue;
      }
      if (!pending[int(c)]) {
        for (uint32_t i = i0; i < i1; i++) {
          out.corner_uv[int(i)] = out.uv[int(cs.corner_uv[int(i)])];
        }
        continue;
      }
      const uint32_t f = cs.faces[int(s)];
      const uint32_t fs = f < uint32_t(fcs.slot_of_face.size()) ? fcs.slot_of_face[int(f)] : topo::NONE;
      const bool mapped = fs != topo::NONE &&
                          fcs.face_corner_off[int(fs) + 1] - fcs.face_corner_off[int(fs)] == i1 - i0;
      for (uint32_t i = i0; i < i1; i++) {
        out.corner_uv[int(i)] = mapped ? out.face_uv[int(fcs.corner_uv[int(fcs.face_corner_off[int(fs)] + (i - i0))])]
                                       : float2(0.0f, 0.0f);
      }
    }
  }
  /* the guarantee: nothing written here is non-finite */
  for (float2 &p : out.corner_uv) {
    if (!finite_uv(p)) {
      p = float2(0.0f, 0.0f);
      rep.zeroed++;
    }
  }
  for (uint32_t c = 0; c < nch; c++) {
    const ChainChartReport &cr = rep.chart[int(c)];
    rep.ended_at[size_t(cr.step)]++;
    rep.failed += cr.status != MethodStatus::Ok && !cr.to_feedback;
    rep.to_feedback += cr.to_feedback;
  }
}

template <geom::CoordType C>
ChartBuildCode parameterize(const topo::Complex<C> &k, std::string_view layout, const topo::TessCache<C> &cache,
                            const ChainOptions &opt, ParamResult &out, std::span<const uint32_t> faces)
{
  out = ParamResult();
  ChartOptions co;
  co.mode = ChartMode::Seams;
  co.exclude_near_degenerate = true;
  ChartSet cs;
  const ChartBuildCode code = build_chart_set(k, layout, co, cs, faces, &cache);
  if (code != ChartBuildCode::Ok) {
    return code;
  }
  /* the operator's flip pass, as build_method_chart_set runs it */
  topo::TessOverlay<C> ov(cache);
  const std::span<const uint32_t> sf(cs.faces.data(), cs.faces.size());
  const topo::FlipReport fr = ov.flip(k, sf, default_flip_options());
  if (fr.code == topo::FlipCode::Ok) {
    apply_overlay(ov, cs);
  }
  out.flips.ran = fr.code == topo::FlipCode::Ok;
  out.flips.nondelaunay = fr.nondelaunay;
  out.flips.cloned = ov.cloned_count();
  out.flips.flips = fr.flips;
  run_chain(k, layout, cache, std::move(cs), opt, out);
  return code;
}

#define UT_CHAIN_INST(C)                                                                                           \
  template void run_chain<C>(const topo::Complex<C> &, std::string_view, const topo::TessCache<C> &, ChartSet &&,  \
                             const ChainOptions &, ParamResult &);                                                 \
  template ChartBuildCode parameterize<C>(const topo::Complex<C> &, std::string_view, const topo::TessCache<C> &,  \
                                          const ChainOptions &, ParamResult &, std::span<const uint32_t>);
UT_CHAIN_INST(double)
UT_CHAIN_INST(float)
UT_CHAIN_INST(geom::Lattice)
#undef UT_CHAIN_INST

} // namespace ubertopo::uv
