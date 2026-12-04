/* Quality metrics of a UV layout (plan 2026-12-02-uv-generation §5, W3).
 * See metrics.h. The passes:
 *  1. per triangle (parallel, fixed chunks): measure_triangle, raw;
 *  2. per chart (parallel, fixed chunks of charts): the area sums, whether
 *     the chart is mirrored, the normalization scale and the near-zero
 *     threshold;
 *  3. per triangle: the flags that need the chart (Flipped against the
 *     chart's orientation, NearZeroUv, NoNorm), and the metric values;
 *  4. per chart: the aggregates, counts and pins;
 *  5. the boundary tests (overlap.h), the seams, and the layout's
 *     aggregates. */

#include "ubertopo/uv/metrics/metrics.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "litestl/util/sort.h"
#include "litestl/util/task.h"

namespace ubertopo::uv {

namespace util = litestl::util;
namespace task = litestl::task;
using litestl::math::float2;
using topo::CoedgeRef;
using topo::EdgeRef;
using topo::NONE;

Thresholds default_thresholds()
{
  Thresholds t{};
  auto set = [&](Metric m, double a, double b, double c) { t[size_t(m)] = {a, b, c}; };
  set(Metric::Angle, 0.1, 0.5, 1.0);
  set(Metric::Mips, 2.01, 2.5, 4.0);
  set(Metric::AngleError, 0.05, 0.2, 0.5);
  set(Metric::Area, 0.1, 0.5, 1.0);
  set(Metric::LogSigma, 0.01, 0.1, 0.5);
  set(Metric::StretchL2, 1.01, 1.1, 1.5);
  set(Metric::StretchLinf, 1.1, 1.5, 2.0);
  set(Metric::Arap, 0.01, 0.1, 1.0);
  set(Metric::SymDirichlet, 4.04, 4.4, 6.0);
  return t;
}

namespace {

/* items per chunk of every per-triangle pass and every sum: fixed, so sums
 * don't depend on the thread count */
constexpr int kTriChunk = 4096;
/* charts per chunk of the per-chart passes */
constexpr int kChartChunk = 16;

constexpr uint16_t kNoValues = tri_flag::Unset | tri_flag::Fault | tri_flag::Degenerate3d | tri_flag::NonFinite;

template <typename V> bool same_vec(const V &a, const V &b)
{
  return a.size() == b.size() && (a.size() == 0 || memcmp(a.data(), b.data(), a.size() * sizeof(*a.data())) == 0);
}

template <typename T> bool same_pod(const T &a, const T &b)
{
  return memcmp(&a, &b, sizeof(T)) == 0;
}

/* sum of f(i) over [b, e): fixed chunks of kTriChunk from b, each summed in
 * order, folded in chunk order */
template <typename F> double chunk_sum(uint32_t b, uint32_t e, F &&f)
{
  if (e <= b) {
    return 0.0;
  }
  if (e - b <= 8 * kTriChunk) {
    /* the same chunks and fold as parallel_reduce, on this thread: small
     * sums, and the per-chart passes, don't spawn nested work */
    double acc = 0.0;
    for (uint32_t c = b; c < e; c += kTriChunk) {
      const uint32_t ce = (std::min)(e, c + kTriChunk);
      double s = 0.0;
      for (uint32_t i = c; i < ce; i++) {
        s += f(i);
      }
      acc = acc + s;
    }
    return acc;
  }
  return task::parallel_reduce(
      util::IndexRange(int(b), int(e - b)), kTriChunk, 0.0,
      [&](util::IndexRange r) {
        double s = 0.0;
        for (const int i : r) {
          s += f(uint32_t(i));
        }
        return s;
      },
      [](double acc, double x) { return acc + x; });
}

struct Item {
  double v = 0.0, w = 0.0;
  uint32_t t = 0, pad = 0;
};

bool item_less(const Item &a, const Item &b)
{
  return a.v != b.v ? a.v < b.v : a.t < b.t;
}

/* the value a metric is aggregated as */
double agg_value(Metric m, double v)
{
  return m == Metric::Area ? std::fabs(v) : v;
}

/* fills @p items with metric @p m's values of triangles [b, e) and sorts them
 * by (value, triangle): a unique key, so every sort gives this order */
void collect(const TriMetrics &T, Metric m, uint32_t b, uint32_t e, util::Vector<Item> &items)
{
  items.clear();
  for (uint32_t t = b; t < e; t++) {
    if (T.has(m, t)) {
      Item it;
      it.v = agg_value(m, T.get(m, t));
      it.w = T.area3d[int(t)];
      it.t = t;
      items.append(it);
    }
  }
  util::sort_unique_keys(util::span<Item>(items.data(), size_t(items.size())), item_less);
}

MetricStats stats_of(const util::Vector<Item> &items, const std::array<double, kThresholds> &thr)
{
  MetricStats st;
  const uint32_t n = uint32_t(items.size());
  st.count = n;
  if (n == 0) {
    return st;
  }
  const double W = chunk_sum(0, n, [&](uint32_t i) { return items[int(i)].w; });
  st.weight = W;
  st.max = items[int(n - 1)].v;
  if (!(W > 0.0)) {
    return st;
  }
  st.mean = chunk_sum(0, n, [&](uint32_t i) { return items[int(i)].w * items[int(i)].v; }) / W;
  const double frac[3] = {0.5, 0.95, 0.99};
  double *const pct[3] = {&st.p50, &st.p95, &st.p99};
  int k = 0;
  double cum = 0.0;
  for (uint32_t i = 0; i < n && k < 3; i++) {
    cum += items[int(i)].w;
    while (k < 3 && cum >= frac[k] * W) {
      *pct[k++] = items[int(i)].v;
    }
  }
  for (; k < 3; k++) {
    *pct[k] = st.max; /* the cumulative sum rounded below the target */
  }
  for (int j = 0; j < kThresholds; j++) {
    const Item key{thr[size_t(j)], 0.0, 0xFFFFFFFFu, 0};
    const Item *first = std::upper_bound(items.data(), items.data() + n, key, [](const Item &a, const Item &b) {
      return a.v < b.v;
    });
    const uint32_t from = uint32_t(first - items.data());
    st.above[j] = chunk_sum(from, n, [&](uint32_t i) { return items[int(i)].w; }) / W;
  }
  return st;
}

/* Sander's global L2: sqrt(sum w L2^2 / sum w) over sorted items */
double global_l2(const util::Vector<Item> &items)
{
  const uint32_t n = uint32_t(items.size());
  const double W = chunk_sum(0, n, [&](uint32_t i) { return items[int(i)].w; });
  if (!(W > 0.0)) {
    return 0.0;
  }
  const double s = chunk_sum(0, n, [&](uint32_t i) { return items[int(i)].w * items[int(i)].v * items[int(i)].v; });
  const double r = std::sqrt(s / W);
  return std::isfinite(r) ? r : 0.0;
}

void add_counts(TriCounts &a, const TriCounts &b)
{
  a.area3d += b.area3d;
  a.area_uv += b.area_uv;
  a.flipped_area3d += b.flipped_area3d;
  a.tris += b.tris;
  a.flipped += b.flipped;
  a.zero_uv += b.zero_uv;
  a.near_zero_uv += b.near_zero_uv;
  a.unset += b.unset;
  a.fault += b.fault;
  a.degenerate3d += b.degenerate3d;
  a.nonfinite += b.nonfinite;
  a.bad_corner += b.bad_corner;
  a.no_norm += b.no_norm;
}

bool uv_agree(const float2 &a, const float2 &b)
{
  if (uv_state(a) == UvState::Set && uv_state(b) == UvState::Set) {
    return a[0] == b[0] && a[1] == b[1];
  }
  return memcmp(&a, &b, sizeof(float2)) == 0;
}

double uv_dist(const float2 &a, const float2 &b)
{
  return norm2(double(a[0]) - double(b[0]), double(a[1]) - double(b[1]));
}

/* the signed and absolute sums of a chart's A_uv, @p area(t) over its judge
 * triangles [b, e), as the mirrored rule reads them */
template <typename F> bool chart_mirrored(uint32_t b, uint32_t e, F &&area, double *signed_out = nullptr)
{
  const double s = chunk_sum(b, e, area);
  const double a = chunk_sum(b, e, [&](uint32_t t) { return std::fabs(area(t)); });
  if (signed_out) {
    *signed_out = s;
  }
  return mirrored_rule(s, a);
}

void measure_seams(const topo::ComplexBase &k, const ChartSet &cs, std::span<const float2> uv,
                   util::Vector<SeamEdge> &out)
{
  util::Vector<uint32_t> corner_of;
  const uint32_t nco = k.coedges.capacity();
  corner_of.resize(int(nco));
  for (uint32_t c = 0; c < nco; c++) {
    corner_of[int(c)] = NONE;
  }
  for (uint32_t i = 0; i < cs.corner_count(); i++) {
    corner_of[int(cs.corner_coedge[int(i)])] = i;
  }
  auto uv_of = [&](uint32_t coedge) { return cs.corner_uv[int(corner_of[int(coedge)])]; };
  k.edges.for_each_live([&](uint32_t e) {
    util::Vector<uint32_t, 4> rad;
    k.for_each_radial(EdgeRef(e), [&](CoedgeRef c) { rad.append(c.i); });
    if (rad.size() != 2) {
      return;
    }
    const CoedgeRef ca(rad[0]), cb(rad[1]);
    if (corner_of[int(ca.i)] == NONE || corner_of[int(cb.i)] == NONE || k.face_of(ca) == k.face_of(cb)) {
      return;
    }
    const uint32_t a_s = uv_of(ca.i), a_t = uv_of(k.next(ca).i);
    const bool same_dir = k.start_vert(cb) == k.start_vert(ca);
    const uint32_t b_s = same_dir ? uv_of(cb.i) : uv_of(k.next(cb).i);
    const uint32_t b_t = same_dir ? uv_of(k.next(cb).i) : uv_of(cb.i);
    if (a_s == b_s && a_t == b_t) {
      return; /* inside a chart */
    }
    SeamEdge se;
    se.edge = e;
    se.coedge[0] = ca.i;
    se.coedge[1] = cb.i;
    se.chart[0] = cs.chart_of_face[int(k.face_of(ca).i)];
    se.chart[1] = cs.chart_of_face[int(k.face_of(cb).i)];
    const uint32_t ends[2][2] = {{a_s, a_t}, {b_s, b_t}};
    for (int s = 0; s < 2; s++) {
      const float2 &p = uv[ends[s][0]], &q = uv[ends[s][1]];
      if (uv_state(p) != UvState::Set || uv_state(q) != UvState::Set) {
        se.flags |= seam_flag::NotSet;
        continue;
      }
      se.len[s] = uv_dist(p, q);
      if (!(se.len[s] > 0.0)) {
        se.flags |= seam_flag::ZeroLength;
      }
    }
    if (se.flags == 0) {
      const double r = std::fabs(log2_ratio(se.len[0], se.len[1]));
      se.log2_ratio = std::isfinite(r) ? r : 0.0;
    }
    out.append(se);
  });
}

} // namespace

bool MetricsReport::same_as(const MetricsReport &o) const
{
  bool v = same_vec(tri.area3d, o.tri.area3d) && same_vec(tri.area_uv, o.tri.area_uv) &&
           same_vec(tri.sigma1, o.tri.sigma1) && same_vec(tri.sigma2, o.tri.sigma2) &&
           same_vec(tri.corner_err, o.tri.corner_err) && same_vec(tri.flags, o.tri.flags) &&
           same_vec(tri.valid, o.tri.valid);
  for (int m = 0; m < kMetricCount; m++) {
    v = v && same_vec(tri.value[size_t(m)], o.tri.value[size_t(m)]);
  }
  return v && same_vec(chart, o.chart) && same_pod(layout, o.layout) && same_vec(seams, o.seams) &&
         overlap.same_as(o.overlap);
}

MeasureCode measure(const topo::ComplexBase &k, const ChartSet &cs, std::span<const float2> uv,
                    const MetricOptions &opt, MetricsReport &out)
{
  out = MetricsReport();
  if (uv.size() != cs.uv_count()) {
    return MeasureCode::BadUvCount;
  }
  const uint32_t nt = cs.judge.size(), nch = cs.chart_count();
  TriMetrics &T = out.tri;
  T.area3d.resize(int(nt));
  T.area_uv.resize(int(nt));
  T.sigma1.resize(int(nt));
  T.sigma2.resize(int(nt));
  T.corner_err.resize(int(nt));
  T.flags.resize(int(nt));
  T.valid.resize(int(nt));
  for (auto &col : T.value) {
    col.resize(int(nt));
  }
  auto chart_of_tri = [&](uint32_t t) { return cs.chart_of_face[int(cs.judge.face[int(t)])]; };

  /* 1. per triangle, raw */
  task::parallel_for_chunks(util::IndexRange(0, int(nt)), kTriChunk, [&](int, util::IndexRange r) {
    for (const int i : r) {
      const std::array<uint32_t, 3> &v = cs.judge.verts[i];
      const int32_t sl = cs.info[int(chart_of_tri(uint32_t(i)))].scale_log2;
      const TriMeasure m = measure_triangle(cs.judge.frame[i], sl, {uv[v[0]], uv[v[1]], uv[v[2]]});
      T.area3d[i] = m.area3d;
      T.area_uv[i] = m.area_uv;
      T.sigma1[i] = m.sigma1;
      T.sigma2[i] = m.sigma2;
      T.corner_err[i] = m.corner_err;
      T.flags[i] = m.flags;
      T.valid[i] = 0;
      for (auto &col : T.value) {
        col[i] = 0.0;
      }
    }
  });

  /* 2. per chart: sums, the orientation, the normalization and the near-zero threshold */
  out.chart.resize(int(nch));
  util::Vector<double> lambda, near_thr;
  util::Vector<uint8_t> no_norm, mirrored;
  lambda.resize(int(nch));
  near_thr.resize(int(nch));
  no_norm.resize(int(nch));
  mirrored.resize(int(nch));
  task::parallel_for_chunks(util::IndexRange(0, int(nch)), kChartChunk, [&](int, util::IndexRange r) {
    for (const int c : r) {
      const ChartView ch = cs.chart(uint32_t(c));
      const uint32_t b = ch.judge_begin, e = ch.judge_end;
      auto is_set = [&](uint32_t t) { return !(T.flags[int(t)] & (tri_flag::Unset | tri_flag::Fault)); };
      const double a3 = chunk_sum(b, e, [&](uint32_t t) { return T.area3d[int(t)]; });
      const double a3_set = chunk_sum(b, e, [&](uint32_t t) { return is_set(t) ? T.area3d[int(t)] : 0.0; });
      const double auv = chunk_sum(b, e, [&](uint32_t t) { return std::fabs(T.area_uv[int(t)]); });
      uint32_t nset = 0;
      for (uint32_t t = b; t < e; t++) {
        nset += is_set(t);
      }
      ChartMetrics &cm = out.chart[c];
      cm.counts.area3d = a3;
      cm.counts.area_uv = auv;
      cm.mirrored = chart_mirrored(b, e, [&](uint32_t t) { return T.area_uv[int(t)]; }, &cm.area_uv_signed);
      mirrored[c] = cm.mirrored;
      const ChartInfo &info = cs.info[c];
      const bool normalized = opt.norm == Normalization::Normalized ||
                              (opt.norm == Normalization::Default && info.pins_hard + info.pins_soft < 2);
      const double ratio = a3_set > 0.0 && auv > 0.0 ? std::sqrt(a3_set / auv) : 0.0;
      const bool defined = ratio > 0.0 && std::isfinite(ratio);
      cm.normalized = normalized;
      cm.norm_scale = !normalized ? 1.0 : (defined ? ratio : 0.0);
      cm.texel_density = defined ? 1.0 / ratio : 0.0;
      if (!std::isfinite(cm.texel_density)) {
        cm.texel_density = 0.0;
      }
      lambda[c] = cm.norm_scale;
      no_norm[c] = normalized && !defined;
      near_thr[c] = nset ? opt.near_zero_rel * (auv / double(nset)) : 0.0;
    }
  });

  /* 3. per triangle: chart-relative flags and the values */
  task::parallel_for_chunks(util::IndexRange(0, int(nt)), kTriChunk, [&](int, util::IndexRange r) {
    std::array<double, kMetricCount> v{};
    for (const int i : r) {
      const uint32_t c = chart_of_tri(uint32_t(i));
      uint16_t f = T.flags[i];
      const bool rev = mirrored[int(c)] != 0;
      if (rev) {
        /* flipped means against the chart: here A_uv > 0 */
        f = uint16_t((f & ~tri_flag::Flipped) | (T.area_uv[i] > 0.0 ? tri_flag::Flipped : 0));
      }
      const double a = std::fabs(T.area_uv[i]);
      if (!(f & (tri_flag::Unset | tri_flag::Fault)) && a != 0.0 && a <= near_thr[int(c)]) {
        f |= tri_flag::NearZeroUv;
      }
      uint16_t valid = 0;
      if (!(f & kNoValues)) {
        if (no_norm[int(c)]) {
          f |= tri_flag::NoNorm;
        }
        else {
          const double lam = lambda[int(c)];
          /* sigma2's sign relative to the chart's orientation */
          const double s1 = T.sigma1[i] * lam, s2 = (rev ? -T.sigma2[i] : T.sigma2[i]) * lam;
          const std::array<double, 3> &ce = T.corner_err[i];
          const bool angle_ok = !(f & tri_flag::BadCorner);
          const double angle_err = (std::max)((std::max)(ce[0], ce[1]), ce[2]);
          valid = metric_values(s1, s2, angle_err, angle_ok, v);
          uint16_t want = kAllMetrics;
          if (!angle_ok) {
            want &= uint16_t(~(1u << int(Metric::AngleError)));
          }
          if (f & tri_flag::ZeroUv) {
            want &= uint16_t(~kMetricsNeedSigma2);
          }
          if (valid != want) {
            f |= tri_flag::NonFinite;
          }
          for (int m = 0; m < kMetricCount; m++) {
            if ((valid >> m) & 1u) {
              T.value[size_t(m)][i] = v[size_t(m)];
            }
          }
        }
      }
      T.flags[i] = f;
      T.valid[i] = valid;
    }
  });

  /* 4. per chart: counts, aggregates and pins */
  task::parallel_for_chunks(util::IndexRange(0, int(nch)), kChartChunk, [&](int, util::IndexRange r) {
    util::Vector<Item> items;
    for (const int c : r) {
      const ChartView ch = cs.chart(uint32_t(c));
      ChartMetrics &cm = out.chart[c];
      TriCounts &n = cm.counts;
      for (uint32_t t = ch.judge_begin; t < ch.judge_end; t++) {
        const uint16_t f = T.flags[int(t)];
        n.tris++;
        n.flipped += (f & tri_flag::Flipped) != 0;
        n.zero_uv += (f & tri_flag::ZeroUv) != 0;
        n.near_zero_uv += (f & tri_flag::NearZeroUv) != 0;
        n.unset += (f & tri_flag::Unset) != 0;
        n.fault += (f & tri_flag::Fault) != 0;
        n.degenerate3d += (f & tri_flag::Degenerate3d) != 0;
        n.nonfinite += (f & tri_flag::NonFinite) != 0;
        n.bad_corner += (f & tri_flag::BadCorner) != 0;
        n.no_norm += (f & tri_flag::NoNorm) != 0;
      }
      n.flipped_area3d = chunk_sum(ch.judge_begin, ch.judge_end, [&](uint32_t t) {
        return (T.flags[int(t)] & tri_flag::Flipped) ? T.area3d[int(t)] : 0.0;
      });
      for (int m = 0; m < kMetricCount; m++) {
        collect(T, Metric(m), ch.judge_begin, ch.judge_end, items);
        cm.stat[m] = stats_of(items, opt.thresholds[size_t(m)]);
        cm.stat[m].missing = n.tris - cm.stat[m].count;
        if (Metric(m) == Metric::StretchL2) {
          cm.stretch_l2 = global_l2(items);
        }
      }
      for (uint32_t u = ch.uv_begin; u < ch.uv_end; u++) {
        if (cs.uv_pin[int(u)] == PinTarget::Kind::None) {
          continue;
        }
        cm.pins++;
        const float2 &p = uv[u];
        if (uv_state(p) != UvState::Set) {
          cm.pins_unset++;
          continue;
        }
        const litestl::math::double2 &tg = cs.uv_pin_target[int(u)];
        const double d = norm2(double(p[0]) - tg[0], double(p[1]) - tg[1]);
        cm.pin_residual = (std::max)(cm.pin_residual, std::isfinite(d) ? d : 0.0);
      }
    }
  });

  /* 5. boundaries, seams and the layout */
  if (opt.overlaps) {
    find_overlaps(cs, uv, opt.overlap, out.overlap);
  }
  measure_seams(k, cs, uv, out.seams);

  LayoutMetrics &L = out.layout;
  L.charts = nch;
  double dens_w = 0.0, dens_sum = 0.0;
  for (uint32_t c = 0; c < nch; c++) {
    ChartMetrics &cm = out.chart[int(c)];
    if (opt.overlaps) {
      cm.self_cross = out.overlap.self_cross[int(c)];
      cm.self_touch = out.overlap.self_touch[int(c)];
      const TriCounts &n = cm.counts;
      cm.injective = n.flipped == 0 && n.zero_uv == 0 && n.unset == 0 && n.fault == 0 && n.nonfinite == 0 &&
                     cm.self_cross == 0 && cm.self_touch == 0;
    }
    add_counts(L.counts, cm.counts);
    L.charts_injective += cm.injective;
    L.charts_mirrored += cm.mirrored;
    L.pins += cm.pins;
    L.pins_unset += cm.pins_unset;
    L.pin_residual = (std::max)(L.pin_residual, cm.pin_residual);
    L.self_cross += cm.self_cross;
    L.self_touch += cm.self_touch;
    if (cm.texel_density > 0.0) {
      dens_w += cm.counts.area3d;
      dens_sum += cm.counts.area3d * cm.texel_density;
    }
  }
  if (dens_w > 0.0) {
    L.texel_density_mean = dens_sum / dens_w;
    double var = 0.0;
    for (uint32_t c = 0; c < nch; c++) {
      const ChartMetrics &cm = out.chart[int(c)];
      if (cm.texel_density > 0.0) {
        const double d = cm.texel_density - L.texel_density_mean;
        var += cm.counts.area3d * d * d;
      }
    }
    const double cv = std::sqrt(var / dens_w) / L.texel_density_mean;
    L.texel_density_cv = std::isfinite(cv) ? cv : 0.0;
  }
  {
    util::Vector<Item> items;
    for (int m = 0; m < kMetricCount; m++) {
      collect(T, Metric(m), 0, nt, items);
      L.stat[m] = stats_of(items, opt.thresholds[size_t(m)]);
      L.stat[m].missing = nt - L.stat[m].count;
      if (Metric(m) == Metric::StretchL2) {
        L.stretch_l2 = global_l2(items);
      }
    }
  }
  L.seams = uint32_t(out.seams.size());
  double seam_sum = 0.0;
  uint32_t seam_n = 0;
  for (const SeamEdge &s : out.seams) {
    if (s.flags) {
      L.seams_flagged++;
      continue;
    }
    seam_sum += s.log2_ratio;
    seam_n++;
    L.seam_max = (std::max)(L.seam_max, s.log2_ratio);
  }
  L.seam_mean = seam_n ? seam_sum / double(seam_n) : 0.0;
  for (const ChartOverlap &p : out.overlap.chart_pairs) {
    L.pairs_cross += (p.kind & overlap_kind::Cross) != 0;
    L.pairs_touch += (p.kind & overlap_kind::Touch) != 0;
    L.pairs_contain += (p.kind & overlap_kind::Contain) != 0;
  }
  L.skipped_segments = out.overlap.skipped_segments;
  L.segment_hits = uint32_t(out.overlap.hits.size());
  L.overlap_truncated = out.overlap.truncated_chunks;
  return MeasureCode::Ok;
}

void mirrored_charts(const ChartSet &cs, std::span<const float2> uv, util::Vector<uint8_t> &out)
{
  out.clear();
  if (uv.size() != cs.uv_count()) {
    return;
  }
  const uint32_t nch = cs.chart_count();
  out.resize(int(nch));
  task::parallel_for_chunks(util::IndexRange(0, int(nch)), kChartChunk, [&](int, util::IndexRange r) {
    for (const int c : r) {
      const ChartView ch = cs.chart(uint32_t(c));
      /* A_uv as measure_triangle computes it: 0 unless every corner is set */
      out[c] = chart_mirrored(ch.judge_begin, ch.judge_end, [&](uint32_t t) {
        const std::array<uint32_t, 3> &v = cs.judge.verts[int(t)];
        for (const uint32_t u : v) {
          if (uv_state(uv[u]) != UvState::Set) {
            return 0.0;
          }
        }
        return 0.5 * uv_area2(uv[v[0]], uv[v[1]], uv[v[2]]);
      });
    }
  });
}

bool gather_uvs(const topo::ComplexBase &k, std::string_view layout, const ChartSet &cs,
                util::Vector<float2> &out, UvGather *report)
{
  out.clear();
  const LayoutView view = LayoutView::of(k, layout);
  if (!view) {
    if (report) {
      *report = UvGather();
    }
    return false;
  }
  UvGather g;
  const uint32_t nuv = cs.uv_count();
  out.resize(int(nuv));
  for (uint32_t u = 0; u < nuv; u++) {
    const std::span<const uint32_t> co = cs.coedges_of_uv(u);
    if (co.empty()) {
      out[int(u)] = unset_uv();
      g.unset++;
      continue;
    }
    const float2 v = view.uv(co[0]);
    out[int(u)] = v;
    switch (uv_state(v)) {
      case UvState::Set: break;
      case UvState::Unset: g.unset++; break;
      case UvState::Fault: g.fault++; break;
    }
    for (size_t j = 1; j < co.size(); j++) {
      if (!uv_agree(v, view.uv(co[j]))) {
        g.mismatch++;
        break;
      }
    }
  }
  if (report) {
    *report = g;
  }
  return true;
}

void compare_to_reference(const ChartSet &cs, std::span<const float2> uv, std::span<const float2> ref,
                          util::Vector<RefCompare> &out)
{
  out.clear();
  const uint32_t nch = cs.chart_count();
  out.resize(int(nch));
  if (uv.size() != cs.uv_count() || ref.size() != cs.uv_count()) {
    return;
  }
  task::parallel_for_chunks(util::IndexRange(0, int(nch)), kChartChunk, [&](int, util::IndexRange r) {
    for (const int c : r) {
      const ChartView ch = cs.chart(uint32_t(c));
      const uint32_t b = ch.uv_begin, e = ch.uv_end, n = e - b;
      RefCompare rc;
      rc.verts = n;
      bool set = n > 0;
      for (uint32_t u = b; u < e && set; u++) {
        set = uv_state(uv[u]) == UvState::Set && uv_state(ref[u]) == UvState::Set;
      }
      if (!set) {
        out[c] = rc;
        continue;
      }
      auto x = [&](uint32_t u) { return double(uv[u][0]); };
      auto y = [&](uint32_t u) { return double(uv[u][1]); };
      auto rx = [&](uint32_t u) { return double(ref[u][0]); };
      auto ry = [&](uint32_t u) { return double(ref[u][1]); };
      const double dn = double(n);
      const double cx = chunk_sum(b, e, x) / dn, cy = chunk_sum(b, e, y) / dn;
      const double crx = chunk_sum(b, e, rx) / dn, cry = chunk_sum(b, e, ry) / dn;
      /* z = u - centroid, w = ref - centroid, as complex numbers; the best
       * similarity is s = sum conj(z) w / sum |z|^2 */
      const double szz = chunk_sum(b, e, [&](uint32_t u) {
        const double zx = x(u) - cx, zy = y(u) - cy;
        return zx * zx + zy * zy;
      });
      const double sre = chunk_sum(b, e, [&](uint32_t u) {
        return (x(u) - cx) * (rx(u) - crx) + (y(u) - cy) * (ry(u) - cry);
      });
      const double sim = chunk_sum(b, e, [&](uint32_t u) {
        return (x(u) - cx) * (ry(u) - cry) - (y(u) - cy) * (rx(u) - crx);
      });
      double x0 = rx(b), x1 = x0, y0 = ry(b), y1 = y0;
      for (uint32_t u = b; u < e; u++) {
        x0 = (std::min)(x0, rx(u));
        x1 = (std::max)(x1, rx(u));
        y0 = (std::min)(y0, ry(u));
        y1 = (std::max)(y1, ry(u));
      }
      const double diam = norm2(x1 - x0, y1 - y0);
      if (!(szz > 0.0) || !(diam > 0.0)) {
        out[c] = rc;
        continue;
      }
      const double sa = sre / szz, sb = sim / szz;
      const double res = chunk_sum(b, e, [&](uint32_t u) {
        const double zx = x(u) - cx, zy = y(u) - cy;
        const double ex = sa * zx - sb * zy - (rx(u) - crx), ey = sa * zy + sb * zx - (ry(u) - cry);
        return ex * ex + ey * ey;
      });
      rc.rms_rel = std::sqrt(res / dn) / diam;
      rc.scale = norm2(sa, sb);
      rc.ok = std::isfinite(rc.rms_rel) && std::isfinite(rc.scale);
      if (!rc.ok) {
        rc.rms_rel = 0.0;
        rc.scale = 0.0;
      }
      out[c] = rc;
    }
  });
}

} // namespace ubertopo::uv
