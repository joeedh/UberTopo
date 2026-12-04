/* The views of the UV debug renders. See views.h. */

#include "ubertopo/uv/debug/views.h"

#include <cmath>
#include <cstring>

#include "litestl/util/task.h"
#include "ubertopo/uv/debug/colormap.h"

namespace ubertopo::uv::debug {

namespace util = litestl::util;
namespace task = litestl::task;
using litestl::math::double3;
using litestl::math::float2;
using topo::CoedgeRef;
using topo::EdgeRef;

const char *view_kind_name(ViewKind v)
{
  switch (v) {
    case ViewKind::Metric:
      return "metric";
    case ViewKind::Charts:
      return "charts";
    case ViewKind::Flags:
      return "flags";
    case ViewKind::Overlap:
      return "overlap";
    case ViewKind::Checker:
      return "checker";
  }
  return "?";
}

const char *render_code_name(RenderCode c)
{
  switch (c) {
    case RenderCode::Ok:
      return "Ok";
    case RenderCode::NoChartSet:
      return "NoChartSet";
    case RenderCode::BadUvCount:
      return "BadUvCount";
    case RenderCode::NoMetrics:
      return "NoMetrics";
    case RenderCode::BadSize:
      return "BadSize";
    case RenderCode::BadRect:
      return "BadRect";
  }
  return "?";
}

namespace {

inline bool is_set(const float2 &p)
{
  return uv_state(p) == UvState::Set;
}

/* rows of output pixels per chunk of the parallel shading pass */
constexpr int kShadeRows = 16;

Rgba flag_colour(uint16_t f)
{
  if (f & tri_flag::Flipped) {
    return colour::kFlipped;
  }
  if (f & (tri_flag::ZeroUv | tri_flag::NearZeroUv)) {
    return colour::kZeroUv;
  }
  if (f & tri_flag::Degenerate3d) {
    return colour::kDegenerate3d;
  }
  if (f & tri_flag::NonFinite) {
    return colour::kNonFinite;
  }
  if (f & tri_flag::NoNorm) {
    return colour::kNoNorm;
  }
  if (f & tri_flag::BadCorner) {
    return colour::kBadCorner;
  }
  return colour::kValid;
}

/* clamp before converting a floor to int64: only the parity is used */
inline int64_t cell_of(double x)
{
  const double q = std::floor(x);
  if (!(q >= -0x1p60)) {
    return 0;
  }
  return q > 0x1p60 ? int64_t(1) << 60 : int64_t(q);
}

struct Checker {
  double cell = 1.0; /* world units */
  util::Vector<std::array<double3, 3>> world;
  util::Vector<Rgba> dark;
};

void setup_checker(const ChartSet &cs, std::span<const float2> uv, const MetricsReport *mr, const UvRect &rect,
                   double cells, Checker &ck)
{
  const ChartTris &J = cs.judge;
  ck.world.resize(int(J.size()));
  ck.dark.resize(int(J.size()));
  /* flipped against the chart's orientation: the metrics' flag, or the same
   * rule without them */
  util::Vector<uint8_t> mirrored;
  if (!mr) {
    mirrored_charts(cs, uv, mirrored);
  }
  double a_uv = 0.0, a_3d = 0.0;
  for (uint32_t c = 0; c < cs.chart_count(); c++) {
    const ChartInfo &ci = cs.info[int(c)];
    const Rgba dark = shade(chart_colour(c), 150);
    for (uint32_t t = J.chart_off[int(c)]; t < J.chart_off[int(c) + 1]; t++) {
      const auto &v = J.verts[int(t)];
      std::array<double3, 3> w;
      for (int k = 0; k < 3; k++) {
        const double3 &p = cs.uv_pos[int(v[size_t(k)])];
        for (int d = 0; d < 3; d++) {
          w[size_t(k)][d] = ci.centre[d] + std::ldexp(p[d], -ci.scale_log2);
        }
      }
      ck.world[int(t)] = w;
      const float2 &p0 = uv[v[0]], &p1 = uv[v[1]], &p2 = uv[v[2]];
      bool drawn = is_set(p0) && is_set(p1) && is_set(p2);
      const double a2 = drawn ? uv_area2(p0, p1, p2) : 0.0;
      const bool flipped = mr ? (mr->tri.flags[int(t)] & tri_flag::Flipped) != 0
                              : (mirrored.size() && mirrored[int(c)] ? a2 > 0.0 : a2 < 0.0);
      ck.dark[int(t)] = flipped ? colour::kFlipped : dark;
      if (drawn) {
        const TriFrame &f = J.frame[int(t)];
        a_uv += std::fabs(a2) * 0.5;
        a_3d += std::ldexp(f.x1 * f.y2 * 0.5, -2 * ci.scale_log2);
      }
    }
  }
  const double extent = (std::max)(rect.u1 - rect.u0, rect.v1 - rect.v0);
  const double cell_uv = extent / (cells > 0.0 && std::isfinite(cells) ? cells : 16.0);
  const double density = a_3d > 0.0 ? std::sqrt(a_uv / a_3d) : 0.0;
  ck.cell = density > 0.0 && std::isfinite(density) ? cell_uv / density : cell_uv;
  if (!(ck.cell > 0.0) || !std::isfinite(ck.cell)) {
    ck.cell = 1.0;
  }
}

Rgba checker_sample(const Checker &ck, const FixedTri &ft, uint32_t t, int sx, int sy)
{
  double w[3];
  if (!barycentric(ft, sx, sy, w)) {
    return colour::kCheckLight;
  }
  const auto &P = ck.world[int(t)];
  int64_t parity = 0;
  for (int d = 0; d < 3; d++) {
    const double x = w[0] * P[0][d] + w[1] * P[1][d] + w[2] * P[2][d];
    parity += cell_of(x / ck.cell);
  }
  return (parity & 1) ? ck.dark[int(t)] : colour::kCheckLight;
}

/* the legend strip: [low marker] [colour bar] [high marker] */
void draw_legend(Image &img, int y0, int rows, const MetricRange &r, bool low, bool high)
{
  const int W = img.width, pad = 2;
  const int side = rows - 2 * pad;
  if (side < 2 || W < 4 * side) {
    return;
  }
  auto entry = [&](int i) { return r.diverging ? coolwarm(i) : viridis(i); };
  auto marker = [&](int x0, bool on, Rgba c) {
    for (int y = 0; y < side; y++) {
      for (int x = 0; x < side; x++) {
        const bool border = x == 0 || y == 0 || x == side - 1 || y == side - 1;
        img.set(x0 + x, y0 + pad + y, border ? colour::kBoundary : (on ? c : colour::kBackground));
      }
    }
  };
  marker(pad, low, entry(0));
  marker(W - pad - side, high, entry(255));
  const int bx0 = 2 * pad + side, bx1 = W - 2 * pad - side; /* [bx0, bx1) */
  const int bw = bx1 - bx0;
  if (bw < 2) {
    return;
  }
  for (int x = bx0; x < bx1; x++) {
    const int i = ((x - bx0) * 255 + (bw - 1) / 2) / (bw - 1);
    for (int y = 0; y < side; y++) {
      img.set(x, y0 + pad + y, entry(i));
    }
  }
}

} // namespace

void seam_corner_map(const topo::ComplexBase &k, const ChartSet &cs, util::Vector<uint32_t> &out)
{
  const uint32_t nco = k.coedges.capacity();
  out.resize(int(nco));
  for (uint32_t c = 0; c < nco; c++) {
    out[int(c)] = kNoTri;
  }
  for (uint32_t i = 0; i < cs.corner_count(); i++) {
    const uint32_t co = cs.corner_coedge[int(i)];
    if (co < nco) {
      out[int(co)] = i;
    }
  }
}

std::array<uint32_t, 4> seam_ends(const topo::ComplexBase &k, const ChartSet &cs, std::span<const uint32_t> corner_of,
                                  const SeamEdge &s)
{
  auto uv_of = [&](CoedgeRef c) {
    const uint32_t corner = c.i < corner_of.size() ? corner_of[c.i] : kNoTri;
    return corner == kNoTri ? kNoTri : cs.corner_uv[int(corner)];
  };
  const CoedgeRef ca(s.coedge[0]), cb(s.coedge[1]);
  const bool same_dir = k.start_vert(cb) == k.start_vert(ca);
  return {uv_of(ca), uv_of(k.next(ca)), same_dir ? uv_of(cb) : uv_of(k.next(cb)),
          same_dir ? uv_of(k.next(cb)) : uv_of(cb)};
}

UvRect fit_rect(const ChartSet &cs, std::span<const float2> uv, int width, int height, double margin)
{
  double lo[2] = {0, 0}, hi[2] = {0, 0};
  bool any = false;
  for (uint32_t t = 0; t < cs.judge.size(); t++) {
    for (const uint32_t v : cs.judge.verts[int(t)]) {
      if (v >= uv.size() || !is_set(uv[v])) {
        continue;
      }
      for (int d = 0; d < 2; d++) {
        const double x = double(uv[v][d]);
        lo[d] = any ? (std::min)(lo[d], x) : x;
        hi[d] = any ? (std::max)(hi[d], x) : x;
      }
      any = true;
    }
  }
  if (!any) {
    return UvRect{};
  }
  double ext = (std::max)(hi[0] - lo[0], hi[1] - lo[1]);
  if (!(ext > 0.0)) {
    ext = 1.0;
  }
  const double m = (margin > 0.0 && std::isfinite(margin) ? margin : 0.0) * ext;
  double w = hi[0] - lo[0] + 2.0 * m, h = hi[1] - lo[1] + 2.0 * m;
  const double cu = 0.5 * (lo[0] + hi[0]), cv = 0.5 * (lo[1] + hi[1]);
  /* grow the shorter side to the image's aspect */
  const double aspect = double(width > 0 ? width : 1) / double(height > 0 ? height : 1);
  if (w < h * aspect) {
    w = h * aspect;
  }
  else {
    h = w / aspect;
  }
  if (!(w > 0.0)) {
    w = 1.0;
  }
  if (!(h > 0.0)) {
    h = 1.0;
  }
  return UvRect{cu - 0.5 * w, cv - 0.5 * h, cu + 0.5 * w, cv + 0.5 * h};
}

UvRect udim_rect(uint32_t first, uint32_t last)
{
  auto tile = [](uint32_t t, int &u, int &v) {
    if (t < 1001) {
      t = 1001;
    }
    u = int((t - 1001) % 10);
    v = int((t - 1001) / 10);
  };
  int u0, v0, u1, v1;
  tile(first, u0, v0);
  tile(last, u1, v1);
  return UvRect{double((std::min)(u0, u1)), double((std::min)(v0, v1)), double((std::max)(u0, u1) + 1),
                double((std::max)(v0, v1) + 1)};
}

RenderCode render(const RenderInput &in, const ViewOptions &opt, Image &out)
{
  out.reset(0, 0, colour::kBackground);
  if (!in.cs) {
    return RenderCode::NoChartSet;
  }
  const ChartSet &cs = *in.cs;
  const ChartTris &J = cs.judge;
  if (in.uv.size() != cs.uv_count()) {
    return RenderCode::BadUvCount;
  }
  const int W = opt.width, H = opt.height, s = opt.supersample;
  if (W < 1 || H < 1 || W > 4096 || H > 4096 || !(s == 1 || s == 2 || s == 4)) {
    return RenderCode::BadSize;
  }
  const MetricsReport *mr = in.metrics && in.metrics->tri.size() == J.size() ? in.metrics : nullptr;
  if ((opt.kind == ViewKind::Metric || opt.kind == ViewKind::Flags) && !mr) {
    return RenderCode::NoMetrics;
  }
  const UvRect rect = opt.fit ? fit_rect(cs, in.uv, W, H, opt.margin) : opt.rect;
  if (!rect.valid()) {
    return RenderCode::BadRect;
  }

  /* ---- fill ---- */
  const Viewport vs(rect, W * s, H * s);
  util::Vector<FixedTri> ft;
  ft.resize(int(J.size()));
  for (uint32_t t = 0; t < J.size(); t++) {
    const auto &v = J.verts[int(t)];
    FixedTri f;
    for (int k = 0; k < 3; k++) {
      const float2 &p = in.uv[v[size_t(k)]];
      if (!is_set(p)) {
        f.skip = 1;
        continue;
      }
      f.p[size_t(k)] = vs.to_fixed(double(p[0]), double(p[1]));
    }
    ft[int(t)] = f;
  }
  /* draw order: in the Metric and Flags views, triangles flipped or zero in
   * UV go last, so what lies over them doesn't hide them */
  util::Vector<uint32_t> order;
  util::Vector<FixedTri> drawn;
  const bool problems_last = opt.kind == ViewKind::Metric || opt.kind == ViewKind::Flags;
  constexpr uint16_t kProblem = tri_flag::Flipped | tri_flag::ZeroUv | tri_flag::NearZeroUv;
  for (int pass = 0; pass < (problems_last ? 2 : 1); pass++) {
    for (uint32_t t = 0; t < J.size(); t++) {
      if (!problems_last || ((mr->tri.flags[int(t)] & kProblem) != 0) == (pass == 1)) {
        order.append(t);
        drawn.append(ft[int(t)]);
      }
    }
  }
  Coverage cov;
  rasterize(std::span<const FixedTri>(drawn.data(), size_t(drawn.size())), W * s, H * s, cov);

  /* ---- per-triangle colours ---- */
  util::Vector<Rgba> tri_colour;
  util::Vector<uint8_t> hatch;
  tri_colour.resize(int(J.size()));
  hatch.resize(int(J.size()));
  bool low = false, high = false;
  const MetricRange range = opt.custom_range ? opt.range : metric_range(opt.metric);
  for (uint32_t c = 0; c < cs.chart_count(); c++) {
    for (uint32_t t = J.chart_off[int(c)]; t < J.chart_off[int(c) + 1]; t++) {
      Rgba col = colour::kBackground;
      uint8_t h = 0;
      switch (opt.kind) {
        case ViewKind::Charts:
          col = chart_colour(c);
          break;
        case ViewKind::Flags:
          col = flag_colour(mr->tri.flags[int(t)]);
          break;
        case ViewKind::Metric: {
          const uint16_t f = mr->tri.flags[int(t)];
          if (f & tri_flag::Flipped) {
            col = colour::kFlipped;
          }
          else if (f & (tri_flag::ZeroUv | tri_flag::NearZeroUv)) {
            col = colour::kZeroUv;
          }
          else if (!mr->tri.has(opt.metric, t)) {
            h = 1;
          }
          else {
            int cl = 0;
            col = map_colour(range, mr->tri.get(opt.metric, t), &cl);
            if (!ft[int(t)].skip) {
              low = low || cl < 0;
              high = high || cl > 0;
            }
          }
          break;
        }
        case ViewKind::Overlap:
        case ViewKind::Checker:
          break;
      }
      tri_colour[int(t)] = col;
      hatch[int(t)] = h;
    }
  }
  Checker ck;
  if (opt.kind == ViewKind::Checker) {
    setup_checker(cs, in.uv, mr, rect, opt.checker_cells, ck);
  }

  /* ---- shade and resolve ---- */
  auto sample = [&](int sx, int sy) -> Rgba {
    const uint32_t d = cov.at(sx, sy);
    if (d == kNoTri) {
      return colour::kBackground;
    }
    const uint32_t t = order[int(d)];
    switch (opt.kind) {
      case ViewKind::Overlap: {
        const uint8_t n = cov.count_at(sx, sy);
        return n >= 3 ? colour::kCover3 : (n == 2 ? colour::kCover2 : colour::kCover1);
      }
      case ViewKind::Checker:
        return checker_sample(ck, ft[int(t)], t, sx, sy);
      case ViewKind::Metric:
        if (hatch[int(t)]) {
          return (((sx / s) + (sy / s)) >> 2) & 1 ? colour::kMissingDark : colour::kMissingLight;
        }
        return tri_colour[int(t)];
      default:
        return tri_colour[int(t)];
    }
  };
  out.reset(W, H, colour::kBackground);
  const uint32_t n = uint32_t(s * s);
  task::parallel_for_chunks(util::IndexRange(0, H), kShadeRows, [&](int, util::IndexRange rows) {
    for (const int y : rows) {
      for (int x = 0; x < W; x++) {
        uint32_t sum[3] = {0, 0, 0};
        for (int j = 0; j < s; j++) {
          for (int i = 0; i < s; i++) {
            const Rgba c = sample(x * s + i, y * s + j);
            sum[0] += c.r;
            sum[1] += c.g;
            sum[2] += c.b;
          }
        }
        out.set(x, y,
                Rgba{uint8_t((sum[0] + n / 2) / n), uint8_t((sum[1] + n / 2) / n), uint8_t((sum[2] + n / 2) / n),
                     255});
      }
    }
  });

  /* ---- overlays ---- */
  const Viewport vp(rect, W, H);
  const Overlays &ov = opt.overlays;
  auto at = [&](uint32_t v) { return vp.to_fixed(double(in.uv[v][0]), double(in.uv[v][1])); };
  auto seg = [&](uint32_t a, uint32_t b, const LineStyle &st) {
    if (a < in.uv.size() && b < in.uv.size() && is_set(in.uv[a]) && is_set(in.uv[b])) {
      draw_line(out, at(a), at(b), st);
    }
  };
  if (ov.tiles) {
    const double c0 = std::ceil(rect.u0), c1 = std::floor(rect.u1);
    const double r0 = std::ceil(rect.v0), r1 = std::floor(rect.v1);
    const LineStyle st{colour::kTile};
    /* at most one line per pixel, and only where integers are exact steps */
    constexpr double kBig = 0x1p40;
    if (c1 - c0 < double(W) && std::fabs(c0) < kBig && std::fabs(c1) < kBig) {
      for (int64_t i = 0; double(i) <= c1 - c0; i++) {
        const double u = c0 + double(i);
        draw_line(out, vp.to_fixed(u, rect.v0), vp.to_fixed(u, rect.v1), st);
      }
    }
    if (r1 - r0 < double(H) && std::fabs(r0) < kBig && std::fabs(r1) < kBig) {
      for (int64_t i = 0; double(i) <= r1 - r0; i++) {
        const double v = r0 + double(i);
        draw_line(out, vp.to_fixed(rect.u0, v), vp.to_fixed(rect.u1, v), st);
      }
    }
  }
  auto draw_loop = [&](uint32_t l, const LineStyle &st) {
    const std::span<const uint32_t> lp = cs.loop(l);
    for (size_t i = 0; i < lp.size(); i++) {
      seg(lp[i], lp[(i + 1) % lp.size()], st);
    }
  };
  if (ov.boundaries) {
    for (uint32_t l = 0; l < cs.loop_count(); l++) {
      draw_loop(l, LineStyle{colour::kBoundary});
    }
  }
  if (ov.mirrored && (opt.kind == ViewKind::Charts || (opt.kind == ViewKind::Flags && mr))) {
    util::Vector<uint8_t> own;
    if (!mr) {
      mirrored_charts(cs, in.uv, own);
    }
    for (uint32_t c = 0; c < cs.chart_count(); c++) {
      const bool m = mr ? mr->chart.size() == cs.chart_count() && mr->chart[int(c)].mirrored
                        : own.size() == cs.chart_count() && own[int(c)];
      if (!m) {
        continue;
      }
      for (uint32_t l = cs.loop_range_off[int(c)]; l < cs.loop_range_off[int(c) + 1]; l++) {
        draw_loop(l, LineStyle{colour::kMirrored, 255, colour::kMirroredDash});
      }
    }
  }
  if (ov.seams && mr && in.complex) {
    util::Vector<uint32_t> corner_of;
    seam_corner_map(*in.complex, cs, corner_of);
    const std::span<const uint32_t> co(corner_of.data(), size_t(corner_of.size()));
    for (const SeamEdge &se : mr->seams) {
      const std::array<uint32_t, 4> e = seam_ends(*in.complex, cs, co, se);
      const LineStyle st{se.flags ? colour::kSeamFlagged : seam_colour(se.log2_ratio)};
      seg(e[0], e[1], st);
      seg(e[2], e[3], st);
    }
  }
  if (ov.cuts) {
    for (const CutSegment &c : in.cuts) {
      seg(c.a, c.b, LineStyle{colour::kCut, 255, 3});
    }
  }
  if (ov.degenerate && mr && (opt.kind == ViewKind::Metric || opt.kind == ViewKind::Flags)) {
    for (uint32_t t = 0; t < J.size(); t++) {
      if (ft[int(t)].skip || !(mr->tri.flags[int(t)] & (tri_flag::ZeroUv | tri_flag::NearZeroUv))) {
        continue;
      }
      const auto &v = J.verts[int(t)];
      for (int k = 0; k < 3; k++) {
        seg(v[size_t(k)], v[size_t((k + 1) % 3)], LineStyle{colour::kZeroUv});
      }
    }
  }
  if (ov.overlaps && mr) {
    const OverlapReport &o = mr->overlap;
    const LineStyle st{colour::kOverlap};
    if (o.seg_flags.size() == cs.loop_uv.size()) {
      for (uint32_t l = 0; l < cs.loop_count(); l++) {
        const uint32_t b = cs.loop_off[int(l)], e = cs.loop_off[int(l) + 1];
        for (uint32_t i = b; i < e; i++) {
          if (o.seg_flags[int(i)]) {
            seg(cs.loop_uv[int(i)], cs.loop_uv[int(i + 1 < e ? i + 1 : b)], st);
          }
        }
      }
    }
    for (const ChartOverlap &p : o.chart_pairs) {
      if (!(p.kind & overlap_kind::Contain)) {
        continue;
      }
      for (const uint32_t c : {p.a, p.b}) {
        if (c < cs.chart_count()) {
          for (uint32_t l = cs.loop_range_off[int(c)]; l < cs.loop_range_off[int(c) + 1]; l++) {
            draw_loop(l, st);
          }
        }
      }
    }
  }
  if (ov.pins) {
    for (uint32_t u = 0; u < cs.uv_count(); u++) {
      const PinTarget::Kind k = cs.uv_pin[int(u)];
      if (k == PinTarget::Kind::None || !is_set(in.uv[u])) {
        continue;
      }
      draw_square(out, at(u), 2, k == PinTarget::Kind::Hard ? colour::kPinHard : colour::kPinSoft,
                  colour::kPinBorder);
    }
  }

  /* ---- legend ---- */
  if (opt.kind == ViewKind::Metric && opt.legend_height > 0) {
    Image full;
    full.reset(W, H + opt.legend_height, colour::kBackground);
    memcpy(full.px.data(), out.px.data(), size_t(out.px.size()));
    draw_legend(full, H, opt.legend_height, range, low, high);
    out = std::move(full);
  }
  return RenderCode::Ok;
}

} // namespace ubertopo::uv::debug
