/* The seam pipeline (seam_pipeline.h). */

#include "ubertopo/uv/seam_pipeline.h"

#include <bit>
#include <cstdio>
#include <cstring>

#include "ubertopo/topo/tess_overlay.h"
#include "ubertopo/uv/chart/auto.h"
#include "ubertopo/uv/chart/feedback.h"
#include "ubertopo/uv/chart/merge.h"
#include "ubertopo/uv/layout.h"
#include "ubertopo/uv/metrics/metrics.h"
#include "ubertopo/uv/param/classes.h"

namespace ubertopo::uv {

namespace util = litestl::util;
using litestl::math::float2;

namespace {

void append_unique(util::Vector<uint32_t> &v)
{
  v.sort();
  int n = 0;
  for (int i = 0; i < v.size(); i++) {
    if (i == 0 || v[i] != v[n - 1]) {
      v[n++] = v[i];
    }
  }
  v.resize(n);
}

uint8_t round_limit(uint32_t faces, int max_rounds)
{
  if (faces <= 1) {
    return 0;
  }
  const int lg = 32 - std::countl_zero(faces - 1); /* ceil(log2 faces) */
  return uint8_t(std::max(0, std::min(lg, max_rounds)));
}

bool same_bits(const float2 &a, const float2 &b)
{
  return memcmp(&a, &b, sizeof(float2)) == 0;
}

} // namespace

util::Vector<uint32_t> SeamResult::added_seams() const
{
  util::Vector<uint32_t> all;
  for (const uint32_t e : auto_edges) {
    all.append(e);
  }
  for (const uint32_t e : cut_edges) {
    all.append(e);
  }
  for (const uint32_t e : split_edges) {
    all.append(e);
  }
  for (const uint32_t e : face_edges) {
    all.append(e);
  }
  append_unique(all);
  return all;
}

template <geom::CoordType C>
ChartBuildCode unwrap_seams(const topo::Complex<C> &k, std::string_view layout, const topo::TessCache<C> &cache,
                            const SeamOptions &opt, SeamResult &out, std::span<const uint32_t> faces)
{
  out = SeamResult();
  SeamReport &rep = out.report;
  ChartOptions co;
  co.mode = ChartMode::Seams;
  co.exclude_near_degenerate = true;
  co.ignore_layout_seams = opt.ignore_layout_seams;
  co.include_apertures = opt.include_apertures;
  util::Vector<uint8_t> added;
  added.resize(int(k.edges.capacity()));
  const std::span<const uint8_t> added_span(added.data(), added.size());
  for (uint32_t e = 0; e < uint32_t(opt.initial_seams.size()) && e < uint32_t(added.size()); e++) {
    if (opt.initial_seams[e]) {
      added[int(e)] = 1;
      out.auto_edges.append(e);
    }
  }
  co.added_seams = added_span;
  ChartSet s0;
  const ChartBuildCode code = build_chart_set(k, layout, co, s0, faces, &cache);
  if (code != ChartBuildCode::Ok) {
    out.auto_edges.clear();
    return code;
  }
  LayoutView view = LayoutView::of(k, layout);
  if (opt.ignore_layout_seams) {
    view.seam = nullptr;
  }
  const uint32_t F = k.faces.capacity();
  out.piece_of_face.resize(int(F));
  for (int i = 0; i < out.piece_of_face.size(); i++) {
    out.piece_of_face[i] = topo::NONE;
  }

  /* the roots */
  util::Vector<uint32_t> root_of_face;
  root_of_face.resize(int(F));
  for (int i = 0; i < root_of_face.size(); i++) {
    root_of_face[i] = topo::NONE;
  }
  rep.root.resize(s0.chart_count());
  util::Vector<uint32_t> pending;
  for (uint32_t c = 0; c < s0.chart_count(); c++) {
    SeamRoot &r = rep.root[int(c)];
    r.cls = s0.info[int(c)].cls;
    r.faces = uint32_t(s0.chart_faces(c).size());
    r.limit = opt.feedback ? round_limit(r.faces, opt.max_rounds) : 0;
    for (const uint32_t f : s0.chart_faces(c)) {
      root_of_face[int(f)] = c;
      pending.append(f);
    }
  }
  pending.sort();

  util::Vector<float2> coedge_uv;
  coedge_uv.resize(int(k.coedges.capacity()));
  for (int i = 0; i < coedge_uv.size(); i++) {
    coedge_uv[i] = unset_uv();
  }
  util::Vector<uint8_t> no_feedback;
  no_feedback.resize(int(F));
  const AcceptOptions bound; /* the real stages' bound (defaults.h) */

  for (uint32_t round = 0; pending.size(); round++) {
    rep.rounds = round + 1;
    const std::span<const uint32_t> scope(pending.data(), pending.size());

    /* 1. cut passes */
    ChartSet cs;
    for (int pass = 0;; pass++) {
      co.added_seams = added_span;
      cs = ChartSet();
      build_chart_set(k, layout, co, cs, scope, &cache);
      if (!opt.cuts || pass >= opt.max_cut_passes) {
        break;
      }
      bool progress = false;
      for (uint32_t c = 0; c < cs.chart_count(); c++) {
        util::Vector<uint32_t> edges;
        const CutKind kind = plan_cut(k, view, added_span, cs, c, edges);
        bool any = false;
        for (const uint32_t e : edges) {
          if (!added[int(e)]) {
            added[int(e)] = 1;
            out.cut_edges.append(e);
            any = true;
          }
        }
        if (any) {
          SeamRoot &r = rep.root[int(root_of_face[int(cs.chart_faces(c)[0])])];
          if (r.cut == CutKind::None) {
            r.cut = kind;
          }
          r.cuts++;
          rep.cuts++;
          progress = true;
        }
      }
      if (!progress) {
        break;
      }
    }

    if (round == 0) {
      rep.charted = cs.chart_count();
    }

    /* 2. the flip pass, as parameterize() runs it */
    topo::TessOverlay<C> ov(cache);
    const std::span<const uint32_t> sf(cs.faces.data(), cs.faces.size());
    const topo::FlipReport fr = ov.flip(k, sf, default_flip_options());
    if (fr.code == topo::FlipCode::Ok) {
      apply_overlay(ov, cs);
    }
    if (round == 0) {
      out.flips.ran = fr.code == topo::FlipCode::Ok;
      out.flips.nondelaunay = fr.nondelaunay;
      out.flips.cloned = ov.cloned_count();
      out.flips.flips = fr.flips;
    }

    /* 3. the chain */
    const uint32_t nch = cs.chart_count();
    util::Vector<uint8_t> fbm;
    fbm.resize(int(nch));
    for (uint32_t c = 0; c < nch; c++) {
      const uint32_t f0 = cs.chart_faces(c)[0];
      const SeamRoot &r = rep.root[int(root_of_face[int(f0)])];
      fbm[int(c)] = uint8_t(round < r.limit && cs.chart_faces(c).size() > 1 && !no_feedback[int(f0)]);
    }
    ChainOptions chain = opt.chain;
    chain.feedback = opt.feedback ? std::span<const uint8_t>(fbm.data(), fbm.size()) : std::span<const uint8_t>();
    util::Vector<uint8_t> planar;
    if (opt.planar_fast_path) {
      planar.resize(int(nch));
      for (uint32_t c = 0; c < nch; c++) {
        bool pinned = false;
        for (uint32_t u = cs.uv_off[int(c)]; u < cs.uv_off[int(c) + 1] && !pinned; u++) {
          pinned = cs.uv_pin[int(u)] != PinTarget::Kind::None;
        }
        planar[int(c)] = uint8_t(!pinned && chart_is_coplanar(k, cs, c));
        rep.planar += planar[int(c)];
      }
      chain.planar = std::span<const uint8_t>(planar.data(), planar.size());
    }
    ChainDebug dbg;
    chain.debug = &dbg;
    ParamResult pr;
    run_chain(k, layout, cache, std::move(cs), chain, pr);
    const ChartSet &rc = pr.charts;
    rep.zeroed += pr.report.zeroed;

    /* 4. finished charts */
    util::Vector<uint32_t> next;
    bool any_bound = false;
    for (uint32_t c = 0; c < nch; c++) {
      const ChainChartReport &cr = pr.report.chart[int(c)];
      const uint32_t ri = root_of_face[int(rc.chart_faces(c)[0])];
      SeamRoot &r = rep.root[int(ri)];
      if (cr.to_feedback) {
        any_bound |= cr.last()->accept == AcceptCode::OverBound;
        continue;
      }
      const ChartView v = rc.chart(c);
      for (uint32_t i = v.corner_begin; i < v.corner_end; i++) {
        coedge_uv[int(rc.corner_coedge[int(i)])] = pr.corner_uv[int(i)];
      }
      for (const uint32_t f : rc.chart_faces(c)) {
        out.piece_of_face[int(f)] = uint32_t(rep.piece.size());
      }
      SeamPiece p;
      p.root = ri;
      p.faces = v.face_count();
      p.round = uint8_t(round);
      p.exhausted = uint8_t(opt.feedback && cr.wants_feedback && cr.step >= ChainStep::Faces);
      p.chain = cr;
      rep.piece.append(p);
      rep.ended_at[size_t(cr.step)]++;
      rep.exhausted += p.exhausted;
      rep.failed += cr.status != MethodStatus::Ok;
      if (int(cr.step) > int(r.step)) {
        r.step = cr.step;
      }
      if (cr.status != MethodStatus::Ok) {
        r.status = cr.status;
      }
      if (cr.step >= ChainStep::Faces) {
        for (uint32_t i = v.corner_begin; i < v.corner_end; i++) {
          const uint32_t co_i = rc.corner_coedge[int(i)];
          if (is_chart_edge(k, view, added_span, rc, co_i)) {
            out.face_edges.append(k.edge_of(topo::CoedgeRef(co_i)).i);
          }
        }
      }
    }

    /* 5. feedback */
    if (pr.report.to_feedback) {
      util::Vector<float2> fuv;
      fuv.resize(int(rc.uv_count()));
      for (uint32_t u = 0; u < rc.uv_count(); u++) {
        fuv[int(u)] = unset_uv();
      }
      for (uint32_t c = 0; c < nch; c++) {
        const ChainChartReport &cr = pr.report.chart[int(c)];
        const MethodOutput &m1 = dbg.step[cr.feedback_step ? cr.feedback_step - 1 : 0];
        if (cr.to_feedback && uint32_t(m1.uv.size()) == rc.uv_count()) {
          for (uint32_t u = rc.uv_off[int(c)]; u < rc.uv_off[int(c) + 1]; u++) {
            fuv[int(u)] = m1.uv[int(u)];
          }
        }
      }
      const std::span<const float2> fs(fuv.data(), fuv.size());
      MetricsReport mr;
      if (any_bound) {
        MetricOptions mo;
        mo.norm = Normalization::Normalized;
        mo.overlaps = false;
        measure(k, rc, fs, mo, mr);
      }
      /* the split edges are added after every chart is planned, so each plan
       * reads the chart set as it was built */
      util::Vector<uint32_t> split;
      for (uint32_t c = 0; c < nch; c++) {
        const ChainChartReport &cr = pr.report.chart[int(c)];
        if (!cr.to_feedback) {
          continue;
        }
        const uint32_t ri = root_of_face[int(rc.chart_faces(c)[0])];
        SeamRoot &r = rep.root[int(ri)];
        r.rounds = uint8_t(round + 1);
        rep.feedback_late += cr.feedback_step >= 2;
        util::Vector<uint32_t> edges;
        SplitReport sr;
        if (plan_split(k, view, added_span, rc, c, fs, any_bound ? &mr : nullptr, bound, cr.last()->accept, edges,
                       sr)) {
          for (const uint32_t e : edges) {
            split.append(e);
          }
          r.splits++;
          rep.splits++;
        }
        else {
          rep.split_failed++;
          for (const uint32_t f : rc.chart_faces(c)) {
            no_feedback[int(f)] = 1;
          }
        }
        for (const uint32_t f : rc.chart_faces(c)) {
          next.append(f);
        }
      }
      for (const uint32_t e : split) {
        if (!added[int(e)]) {
          added[int(e)] = 1;
          out.split_edges.append(e);
        }
      }
    }
    next.sort();
    pending = std::move(next);
  }

  /* the final set */
  append_unique(out.auto_edges);
  append_unique(out.cut_edges);
  append_unique(out.split_edges);
  append_unique(out.face_edges);
  for (const uint32_t e : out.face_edges) {
    added[int(e)] = 1;
  }
  co.added_seams = added_span;
  build_chart_set(k, layout, co, out.charts, faces, &cache);
  const ChartSet &fc = out.charts;
  out.uv.resize(int(fc.uv_count()));
  util::Vector<uint8_t> set;
  set.resize(int(fc.uv_count()));
  for (uint32_t i = 0; i < fc.corner_count(); i++) {
    const uint32_t u = fc.corner_uv[int(i)];
    const float2 p = coedge_uv[int(fc.corner_coedge[int(i)])];
    if (!finite_uv(p)) {
      rep.uncovered++;
      continue;
    }
    if (!set[int(u)]) {
      out.uv[int(u)] = p;
      set[int(u)] = 1;
    }
    else if (!same_bits(out.uv[int(u)], p)) {
      rep.inconsistent++;
    }
  }
  for (uint32_t u = 0; u < fc.uv_count(); u++) {
    if (!set[int(u)]) {
      out.uv[int(u)] = float2(0.0f, 0.0f);
      rep.zeroed++;
    }
  }
  for (uint32_t c = 0; c < fc.chart_count(); c++) {
    const uint32_t ri = root_of_face[int(fc.chart_faces(c)[0])];
    if (ri != topo::NONE) {
      rep.root[int(ri)].pieces++;
    }
  }
  return code;
}

const char *charting_mode_name(ChartingMode m)
{
  switch (m) {
    case ChartingMode::Seams: return "seams";
    case ChartingMode::Auto: return "auto";
    case ChartingMode::SeamsThenAuto: return "seams-then-auto";
  }
  return "?";
}

template <geom::CoordType C>
ChartBuildCode unwrap_auto(const topo::Complex<C> &k, std::string_view layout, const topo::TessCache<C> &cache,
                           const AutoOptions &opt, SeamResult &out, AutoChartReport *charting,
                           std::span<const uint32_t> faces)
{
  if (charting) {
    *charting = AutoChartReport();
  }
  if (opt.mode == ChartingMode::Seams) {
    return unwrap_seams(k, layout, cache, opt.seam, out, faces);
  }
  const bool ignore = opt.mode == ChartingMode::Auto;
  ChartOptions co;
  co.mode = ChartMode::Seams;
  co.exclude_near_degenerate = true;
  co.ignore_layout_seams = ignore;
  co.include_apertures = opt.seam.include_apertures;
  ChartSet base;
  const ChartBuildCode code = build_chart_set(k, layout, co, base, faces, &cache);
  if (code != ChartBuildCode::Ok) {
    out = SeamResult();
    return code;
  }
  LayoutView view = LayoutView::of(k, layout);
  if (ignore) {
    view.seam = nullptr;
  }
  util::Vector<uint8_t> seams;
  AutoChartReport local;
  AutoChartReport &rep = charting ? *charting : local;
  auto_chart(k, view, base, opt.charting, seams, rep);
  merge_charts(k, layout, cache, view, co, base, faces, opt.seam.chain, opt.merge, seams, rep);
  SeamOptions so = opt.seam;
  so.initial_seams = std::span<const uint8_t>(seams.data(), seams.size());
  so.ignore_layout_seams = ignore;
  so.planar_fast_path = true;
  return unwrap_seams(k, layout, cache, so, out, faces);
}

bool write_added_seams(topo::ComplexBase &k, std::string_view layout, std::span<const uint32_t> edges)
{
  if (!has_layout(k, layout) || !create_layout(k, layout)) {
    return false;
  }
  auto *seam = find<"seam">(k, layout);
  if (!seam) {
    return false;
  }
  for (const uint32_t e : edges) {
    attr::set_bool(*seam, e, true);
  }
  return true;
}

void format_seam_report(const SeamReport &r, util::string &out)
{
  char buf[512];
  for (int i = 0; i < r.root.size(); i++) {
    const SeamRoot &x = r.root[i];
    snprintf(buf, sizeof(buf), "root %d [%s, %u faces]: %s at step %d; cuts %u (%s), splits %u, rounds %u/%u, %u pieces\n",
             i, chart_class_name(x.cls), x.faces, method_status_name(x.status), int(x.step), x.cuts,
             cut_kind_name(x.cut), x.splits, unsigned(x.rounds), unsigned(x.limit), x.pieces);
    out += buf;
  }
  for (int i = 0; i < r.piece.size(); i++) {
    const SeamPiece &p = r.piece[i];
    const ChainAttempt *last = p.chain.last();
    snprintf(buf, sizeof(buf), "  piece %d (root %u, round %u, %u faces): %s at step %d%s%s%s\n", i, p.root,
             unsigned(p.round), p.faces, method_status_name(p.chain.status), int(p.chain.step),
             p.exhausted ? ", exhausted" : "", last && last->reason ? ": " : "",
             last && last->reason ? last->reason : "");
    out += buf;
    for (int j = 0; j + 1 < p.chain.attempts; j++) {
      const ChainAttempt &x = p.chain.attempt[size_t(j)];
      snprintf(buf, sizeof(buf), "    %d %s: %s%s%s\n", int(x.step), x.method ? x.method : "?",
               method_status_name(x.status), x.reason ? ": " : "", x.reason ? x.reason : "");
      out += buf;
    }
  }
  snprintf(buf, sizeof(buf),
           "pieces ended at: 1:%u 2:%u 3:%u 4:%u 5:%u; rounds %u, cuts %u, splits %u (failed %u), exhausted %u, "
           "failed %u, zeroed %u, inconsistent %u, uncovered %u; "
           "charted %u, planar %u, feedback from steps 2-3 %u\n",
           r.ended_at[1], r.ended_at[2], r.ended_at[3], r.ended_at[4], r.ended_at[5], r.rounds, r.cuts, r.splits,
           r.split_failed, r.exhausted, r.failed, r.zeroed, r.inconsistent, r.uncovered, r.charted, r.planar,
           r.feedback_late);
  out += buf;
}

#define UT_SEAM_INST(C)                                                                                            \
  template ChartBuildCode unwrap_seams<C>(const topo::Complex<C> &, std::string_view, const topo::TessCache<C> &,  \
                                          const SeamOptions &, SeamResult &, std::span<const uint32_t>);         \
  template ChartBuildCode unwrap_auto<C>(const topo::Complex<C> &, std::string_view, const topo::TessCache<C> &,   \
                                         const AutoOptions &, SeamResult &, AutoChartReport *,                     \
                                         std::span<const uint32_t>);
UT_SEAM_INST(double)
UT_SEAM_INST(float)
UT_SEAM_INST(geom::Lattice)
#undef UT_SEAM_INST

} // namespace ubertopo::uv
