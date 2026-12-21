/* Packing (pack.h). */

#include "ubertopo/uv/pack/pack.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>

#include "ubertopo/uv/layout.h"
#include "ubertopo/uv/pack/place.h"
#include "ubertopo/uv/pack/raster.h"

namespace ubertopo::uv {

namespace util = litestl::util;
using litestl::math::double2;
using litestl::math::float2;
using packing::Mask;
using packing::PageBits;
using packing::Pos;
using packing::Skyline;

namespace {

constexpr uint32_t NONE = topo::NONE;

struct Prep {
  PackStatus status = PackStatus::Placed;
  bool pinned = false, keep = false, mar_turn = false;
  uint32_t group = 0; /* index into Ctx::groups */
  ident::PersistentId id;
  double area3d = 0.0;
  double area_norm = 0.0; /* UV area after the rescale: A_3d (unpinned) or the input's (pinned) */
  double perim = 0.0;     /* boundary length after the rescale */
  double2 umin;           /* the input UVs' box minimum */
  double2 mar = double2(1.0, 0.0);
  uint32_t pt_begin = 0, pt_end = 0, tri_begin = 0, tri_end = 0;
};

struct Place {
  PackStatus status = PackStatus::Overflow;
  uint8_t orient = 0;
  uint32_t page = NONE; /* the group's page index */
  int32_t X = 0, Y = 0;
  double f = 0.0;       /* texels per rescaled UV unit */
  double2 shift;        /* subtracted after orienting and scaling */
};

struct Trial {
  util::Vector<Place> place;
  util::Vector<uint32_t> pages; /* per group: pages opened */
  bool ok = true;
};

struct Ctx {
  const ChartSet &cs;
  const PackOptions &opt;
  int32_t R = 0, pad = 0, border = 0;
  double e_place = 0.0;
  uint32_t cap_total = 0; /* pages over all groups */
  util::Vector<uint32_t> groups; /* distinct group ids, ascending */
  util::Vector<Prep> prep;
  util::Vector<double2> pts; /* rescaled, relative to the box minimum */
  util::Vector<std::array<uint32_t, 3>> tris;
  util::Vector<uint32_t> order;
  /* scratch, reused across trials */
  util::Vector<PageBits> bits;
  util::Vector<Skyline> sky;
  util::Vector<double2> tmp;

  Ctx(const ChartSet &c, const PackOptions &o) : cs(c), opt(o) {}
};

double2 orient_pt(const Prep &p, int o, const double2 &q)
{
  switch (o) {
    case 0: return q;
    case 1: return double2(-q[1], q[0]);
    case 2: return double2(-q[0], -q[1]);
    case 3: return double2(q[1], -q[0]);
    default: {
      const double c = p.mar[0], s = p.mar[1];
      double2 r(c * q[0] + s * q[1], -s * q[0] + c * q[1]);
      if (p.mar_turn) {
        r = double2(-r[1], r[0]);
      }
      if (o == 5) {
        r = double2(-r[1], r[0]);
      }
      return r;
    }
  }
}

/* chart @p c at orientation @p o and scale @p f, moved so its box minimum is
 * at (e, e), so its coverage starts at pixel 0 (plan: "bbox min at e"): its
 * coverage at @p e into @p m, the move (subtracted) into @p shift */
void chart_mask(Ctx &cx, uint32_t c, int o, double f, double e, Mask &m, double2 &shift)
{
  const Prep &p = cx.prep[int(c)];
  cx.tmp.clear();
  double mx = HUGE_VAL, my = HUGE_VAL;
  for (uint32_t i = p.pt_begin; i < p.pt_end; i++) {
    const double2 q = orient_pt(p, o, cx.pts[int(i)]);
    const double2 s(q[0] * f, q[1] * f);
    cx.tmp.append(s);
    mx = std::min(mx, s[0]);
    my = std::min(my, s[1]);
  }
  mx -= e;
  my -= e;
  for (double2 &s : cx.tmp) {
    s = double2(s[0] - mx, s[1] - my);
  }
  shift = double2(mx, my);
  packing::raster_tris(std::span<const double2>(cx.tmp.data(), cx.tmp.size()),
                    std::span<const std::array<uint32_t, 3>>(cx.tris.data() + p.tri_begin, p.tri_end - p.tri_begin),
                    e, m);
}

/* whether chart @p c's box at orientation @p o and scale @p f is larger than a
 * page: then no page takes it, since its coverage is at least as wide and high
 * as the box. Asked before rasterizing, whose cost grows with the scale */
bool over_page(const Ctx &cx, uint32_t c, int o, double f)
{
  const Prep &p = cx.prep[int(c)];
  double lx = HUGE_VAL, ly = HUGE_VAL, hx = -HUGE_VAL, hy = -HUGE_VAL;
  for (uint32_t i = p.pt_begin; i < p.pt_end; i++) {
    const double2 q = orient_pt(p, o, cx.pts[int(i)]);
    lx = std::min(lx, q[0]);
    ly = std::min(ly, q[1]);
    hx = std::max(hx, q[0]);
    hy = std::max(hy, q[1]);
  }
  const double side = double(cx.R - 2 * cx.border);
  return !((hx - lx) * f <= side && (hy - ly) * f <= side);
}

PageBits &group_page(Ctx &cx, util::Vector<util::Vector<uint32_t>> &gp, uint32_t g, uint32_t i)
{
  return cx.bits[int(gp[int(g)][int(i)])];
}

/* opens a page for group @p g: false at the cap */
bool open_page(Ctx &cx, Trial &t, util::Vector<util::Vector<uint32_t>> &gp, uint32_t g, uint32_t &used)
{
  if (used >= cx.cap_total) {
    return false;
  }
  if (cx.opt.placement == Placement::Skyline) {
    if (cx.sky.size() <= used) {
      cx.sky.resize(used + 1);
    }
    cx.sky[int(used)].reset(cx.border, cx.R - cx.border + cx.pad);
  }
  else {
    if (cx.bits.size() <= used) {
      cx.bits.resize(used + 1);
    }
    cx.bits[int(used)].reset(cx.R);
  }
  gp[int(g)].append(used);
  used++;
  t.pages[int(g)]++;
  return true;
}

struct Cand {
  bool found = false;
  uint32_t page = 0;
  int o = 0;
  Pos pos;
  int32_t bottom = 0;
};

/* the best position of chart @p c at scale @p f over group pages [from, to) */
void best_on_pages(Ctx &cx, util::Vector<util::Vector<uint32_t>> &gp, uint32_t c, double f, uint32_t from,
                   uint32_t to, util::Vector<Mask> &masks, util::Vector<int> &orients,
                   util::Vector<double2> &shifts, Cand &best)
{
  const Prep &p = cx.prep[int(c)];
  const uint32_t g = p.group;
  if (masks.size() == 0) {
    /* the orientations' masks, repeats dropped */
    int list[6];
    int n = 0;
    if (p.pinned) {
      list[n++] = 0;
    }
    else if (cx.opt.placement == Placement::Skyline) {
      list[n++] = 4;
      list[n++] = 5;
    }
    else {
      list[n++] = 4;
      for (int o = 0; o < 4; o++) {
        list[n++] = o;
      }
    }
    for (int i = 0; i < n; i++) {
      if (over_page(cx, c, list[i], f)) {
        continue;
      }
      Mask m;
      double2 sh;
      chart_mask(cx, c, list[i], f, cx.e_place, m, sh);
      bool dup = false;
      for (const Mask &q : masks) {
        dup = dup || q.same_as(m);
      }
      if (!dup && !m.empty()) {
        masks.append(std::move(m));
        orients.append(list[i]);
        shifts.append(sh);
      }
    }
  }
  for (uint32_t pg = from; pg < to && !best.found; pg++) {
    for (int i = 0; i < int(masks.size()); i++) {
      const Mask &m = masks[i];
      Pos pos;
      if (cx.opt.placement == Placement::Skyline) {
        const Skyline &s = cx.sky[int(gp[int(g)][int(pg)])];
        const int32_t w = m.xmax - m.xmin + cx.pad, h = m.h() + cx.pad;
        Pos at;
        if (!s.find(w, h, at)) {
          continue;
        }
        pos = {at.x - m.xmin, at.y - m.y0};
      }
      else {
        const int32_t limit = best.found && best.page == pg ? best.bottom : INT32_MAX / 2;
        if (!packing::find_first(group_page(cx, gp, g, pg), m, cx.border, limit, pos)) {
          continue;
        }
      }
      const int32_t bottom = pos.y + m.y0;
      const bool better = !best.found || bottom < best.bottom ||
                          (bottom == best.bottom && pos.x + m.xmin < best.pos.x + masks[best.o].xmin);
      if (better) {
        best.found = true;
        best.page = pg;
        best.o = i;
        best.pos = pos;
        best.bottom = bottom;
      }
    }
  }
}

void commit(Ctx &cx, util::Vector<util::Vector<uint32_t>> &gp, uint32_t g, const Cand &b, const Mask &m)
{
  if (cx.opt.placement == Placement::Skyline) {
    cx.sky[int(gp[int(g)][int(b.page)])].add({b.pos.x + m.xmin, b.pos.y + m.y0}, m.xmax - m.xmin + cx.pad,
                                             m.h() + cx.pad);
    return;
  }
  Mask d;
  packing::dilate(m, cx.pad, d);
  group_page(cx, gp, g, b.page).stamp(d, b.pos.x, b.pos.y);
}

/* one placement at density @p d. @p limit: pages per group (0: the cap).
 * @p abort: stop at the first chart that doesn't fit (Fit's trials); else
 * such a chart is Shrunk (if @p shrink) or Overflow and the rest go on. */
void run_trial(Ctx &cx, double d, uint32_t limit, bool abort, bool shrink, Trial &t)
{
  const uint32_t nc = cx.cs.chart_count();
  t.ok = true;
  t.place.clear();
  t.place.resize(nc);
  t.pages.clear();
  t.pages.resize(cx.groups.size());
  std::fill(t.pages.data(), t.pages.data() + t.pages.size(), 0u);
  util::Vector<util::Vector<uint32_t>> gp;
  gp.resize(cx.groups.size());
  uint32_t used = 0;
  const uint32_t lim = limit ? limit : cx.cap_total;
  for (const uint32_t c : cx.order) {
    const Prep &p = cx.prep[int(c)];
    Place &pl = t.place[int(c)];
    if (p.status == PackStatus::ZeroArea) {
      pl.status = PackStatus::ZeroArea;
      continue;
    }
    const uint32_t g = p.group;
    const double f = p.pinned ? double(cx.R) : d;
    if (p.keep) {
      /* in place: its tile is group 0's page (tile - first_page) */
      const double tu = std::floor(p.umin[0]), tv = std::floor(p.umin[1]);
      const double tile = cx.opt.udim() ? tu + 10.0 * tv - double(cx.opt.first_page) : 0.0;
      if (tile >= 0.0 && tile < double(lim) && (!cx.opt.udim() || (tu >= 0.0 && tu < 10.0))) {
        while (t.pages[int(g)] <= uint32_t(tile)) {
          if (!open_page(cx, t, gp, g, used)) {
            break;
          }
        }
        if (t.pages[int(g)] > uint32_t(tile)) {
          Mask m;
          double2 sh;
          chart_mask(cx, c, 0, f, cx.e_place, m, sh);
          /* the chart's own texel position on its page */
          const double ox = (p.umin[0] - (cx.opt.udim() ? tu : 0.0)) * f;
          const double oy = (p.umin[1] - (cx.opt.udim() ? tv : 0.0)) * f;
          Cand b;
          b.page = uint32_t(tile);
          b.pos = {int32_t(std::floor(ox - cx.e_place)), int32_t(std::floor(oy - cx.e_place))};
          /* integer part only; the fraction stays in the UVs, so stamp one texel wider */
          Mask grown;
          packing::dilate(m, 1, grown);
          commit(cx, gp, g, b, grown);
          pl.status = PackStatus::PinnedKept;
          pl.page = b.page;
          pl.f = f;
          continue;
        }
      }
    }
    util::Vector<Mask> masks;
    util::Vector<int> orients;
    util::Vector<double2> shifts;
    Cand b;
    best_on_pages(cx, gp, c, f, 0, t.pages[int(g)], masks, orients, shifts, b);
    while (!b.found && t.pages[int(g)] < lim) {
      if (!open_page(cx, t, gp, g, used)) {
        break;
      }
      best_on_pages(cx, gp, c, f, t.pages[int(g)] - 1, t.pages[int(g)], masks, orients, shifts, b);
      if (!b.found) {
        /* doesn't fit an empty page: close it again */
        gp[int(g)].pop_back();
        used--;
        t.pages[int(g)]--;
        break;
      }
    }
    if (b.found) {
      commit(cx, gp, g, b, masks[b.o]);
      pl.status = p.pinned ? PackStatus::PinnedPlaced : PackStatus::Placed;
      pl.orient = uint8_t(orients[b.o]);
      pl.page = b.page;
      pl.X = b.pos.x;
      pl.Y = b.pos.y;
      pl.f = f;
      pl.shift = shifts[b.o];
      continue;
    }
    if (abort) {
      t.ok = false;
      return;
    }
    /* too large for an empty page: alone on a new page, scaled down */
    if (shrink && !p.pinned && t.pages[int(g)] < lim && open_page(cx, t, gp, g, used)) {
      const uint32_t pg = t.pages[int(g)] - 1;
      double lo = f, hi = f;
      Cand fit;
      util::Vector<Mask> fm;
      util::Vector<int> fo;
      util::Vector<double2> fs;
      for (int i = 0; i < 40 && !fit.found; i++) {
        hi = lo;
        lo *= 0.5;
        fm.clear();
        fo.clear();
        fs.clear();
        best_on_pages(cx, gp, c, lo, pg, pg + 1, fm, fo, fs, fit);
      }
      if (fit.found) {
        Cand keep = fit;
        util::Vector<Mask> km = std::move(fm);
        util::Vector<int> ko = std::move(fo);
        util::Vector<double2> ks = std::move(fs);
        double flo = lo;
        for (int i = 0; i < kPackFitTrials; i++) {
          const double mid = std::sqrt(flo * hi);
          Cand tc;
          util::Vector<Mask> tm;
          util::Vector<int> to;
          util::Vector<double2> ts;
          best_on_pages(cx, gp, c, mid, pg, pg + 1, tm, to, ts, tc);
          if (tc.found) {
            flo = mid;
            keep = tc;
            km = std::move(tm);
            ko = std::move(to);
            ks = std::move(ts);
          }
          else {
            hi = mid;
          }
        }
        commit(cx, gp, g, keep, km[keep.o]);
        pl.status = PackStatus::Shrunk;
        pl.orient = uint8_t(ko[keep.o]);
        pl.page = keep.page;
        pl.X = keep.pos.x;
        pl.Y = keep.pos.y;
        pl.f = flo;
        pl.shift = ks[keep.o];
        continue;
      }
    }
    pl.status = PackStatus::Overflow;
    t.ok = false;
  }
}

void prepare(Ctx &cx, std::span<const float2> uv)
{
  const ChartSet &cs = cx.cs;
  const uint32_t nc = cs.chart_count();
  cx.prep.resize(nc);
  util::Vector<uint32_t> gid;
  gid.resize(nc);
  const uint32_t first_group = [&] {
    uint32_t m = UINT32_MAX;
    for (uint32_t c = 0; c < nc; c++) {
      const uint32_t f0 = cs.faces[int(cs.face_off[int(c)])];
      const uint32_t g = f0 < cx.opt.face_group.size() ? cx.opt.face_group[f0] : 0u;
      m = std::min(m, g);
    }
    return m;
  }();
  for (uint32_t c = 0; c < nc; c++) {
    Prep &p = cx.prep[int(c)];
    const ChartView v = cs.chart(c);
    const uint32_t f0 = cs.faces[int(v.face_begin)];
    gid[int(c)] = f0 < cx.opt.face_group.size() ? cx.opt.face_group[f0] : 0u;
    /* pins, id, box, finiteness */
    uint32_t pins = 0;
    bool finite = true;
    double2 lo(HUGE_VAL, HUGE_VAL), hi(-HUGE_VAL, -HUGE_VAL);
    p.id = cs.uv_id[int(v.uv_begin)];
    for (uint32_t u = v.uv_begin; u < v.uv_end; u++) {
      pins += cs.uv_pin[int(u)] != PinTarget::Kind::None;
      if (cs.uv_id[int(u)] < p.id) {
        p.id = cs.uv_id[int(u)];
      }
      const float2 &q = uv[u];
      if (!finite_uv(q)) {
        finite = false;
        continue;
      }
      lo = double2(std::min(lo[0], double(q[0])), std::min(lo[1], double(q[1])));
      hi = double2(std::max(hi[0], double(q[0])), std::max(hi[1], double(q[1])));
    }
    p.pinned = pins >= 2;
    p.umin = lo;
    /* areas */
    const double s3 = std::ldexp(1.0, -2 * cs.info[int(c)].scale_log2);
    double a3 = 0.0, auv = 0.0;
    for (uint32_t t = v.judge_begin; t < v.judge_end; t++) {
      const TriFrame &fr = cs.judge.frame[int(t)];
      a3 += 0.5 * std::fabs(fr.x1 * fr.y2) * s3;
      const auto &tv = cs.judge.verts[int(t)];
      if (finite) {
        const double2 a(uv[tv[0]][0], uv[tv[0]][1]), b(uv[tv[1]][0], uv[tv[1]][1]), e(uv[tv[2]][0], uv[tv[2]][1]);
        auv += 0.5 * std::fabs((b[0] - a[0]) * (e[1] - a[1]) - (b[1] - a[1]) * (e[0] - a[0]));
      }
    }
    p.area3d = a3;
    const double dx = hi[0] - lo[0], dy = hi[1] - lo[1];
    const double diag2 = dx * dx + dy * dy;
    if (!finite || !(a3 > 0.0) || !(diag2 > 0.0) || !(auv > 0x1p-40 * diag2) || !std::isfinite(a3)) {
      p.status = PackStatus::ZeroArea;
      continue;
    }
    const double k = p.pinned ? 1.0 : std::sqrt(a3 / auv);
    p.area_norm = p.pinned ? auv : auv * k * k;
    p.keep = p.pinned && cx.opt.keep_pinned_in_place;
    /* points and triangles */
    p.pt_begin = uint32_t(cx.pts.size());
    for (uint32_t u = v.uv_begin; u < v.uv_end; u++) {
      cx.pts.append(double2((double(uv[u][0]) - lo[0]) * k, (double(uv[u][1]) - lo[1]) * k));
    }
    p.pt_end = uint32_t(cx.pts.size());
    p.tri_begin = uint32_t(cx.tris.size());
    for (uint32_t t = v.judge_begin; t < v.judge_end; t++) {
      const auto &tv = cs.judge.verts[int(t)];
      cx.tris.append({tv[0] - v.uv_begin, tv[1] - v.uv_begin, tv[2] - v.uv_begin});
    }
    p.tri_end = uint32_t(cx.tris.size());
    for (uint32_t l = v.loop_begin; l < v.loop_end; l++) {
      const std::span<const uint32_t> lp = cs.loop(l);
      for (size_t i = 0; i < lp.size(); i++) {
        const double2 &a = cx.pts[int(p.pt_begin + lp[i] - v.uv_begin)];
        const double2 &b = cx.pts[int(p.pt_begin + lp[(i + 1) % lp.size()] - v.uv_begin)];
        p.perim += std::sqrt((b[0] - a[0]) * (b[0] - a[0]) + (b[1] - a[1]) * (b[1] - a[1]));
      }
    }
    /* the minimum-area rectangle, long side along u */
    p.mar = packing::min_area_rect_dir(std::span<const double2>(cx.pts.data() + p.pt_begin, p.pt_end - p.pt_begin));
    double ulo = HUGE_VAL, uhi = -HUGE_VAL, vlo = HUGE_VAL, vhi = -HUGE_VAL;
    for (uint32_t i = p.pt_begin; i < p.pt_end; i++) {
      const double2 r = orient_pt(p, 4, cx.pts[int(i)]);
      ulo = std::min(ulo, r[0]);
      uhi = std::max(uhi, r[0]);
      vlo = std::min(vlo, r[1]);
      vhi = std::max(vhi, r[1]);
    }
    p.mar_turn = vhi - vlo > uhi - ulo;
  }
  /* groups */
  for (uint32_t c = 0; c < nc; c++) {
    cx.groups.append(gid[int(c)]);
  }
  std::sort(cx.groups.data(), cx.groups.data() + cx.groups.size());
  cx.groups.resize(size_t(std::unique(cx.groups.data(), cx.groups.data() + cx.groups.size()) - cx.groups.data()));
  for (uint32_t c = 0; c < nc; c++) {
    Prep &p = cx.prep[int(c)];
    p.group = uint32_t(std::lower_bound(cx.groups.data(), cx.groups.data() + cx.groups.size(), gid[int(c)]) -
                       cx.groups.data());
    if (p.keep && gid[int(c)] != first_group) {
      p.keep = false; /* only the first group's pages start at first_page */
    }
  }
  /* order: pinned first (kept before translated), then texel area, boundary length, id */
  for (uint32_t c = 0; c < nc; c++) {
    cx.order.append(c);
  }
  const double R2 = double(cx.R) * double(cx.R);
  std::sort(cx.order.data(), cx.order.data() + cx.order.size(), [&](uint32_t a, uint32_t b) {
    const Prep &x = cx.prep[int(a)], &y = cx.prep[int(b)];
    const int rx = x.keep ? 0 : x.pinned ? 1 : 2, ry = y.keep ? 0 : y.pinned ? 1 : 2;
    if (rx != ry) {
      return rx < ry;
    }
    const double ax = x.pinned ? x.area_norm * R2 : x.area_norm, ay = y.pinned ? y.area_norm * R2 : y.area_norm;
    if (ax != ay) {
      return ax > ay;
    }
    if (x.perim != y.perim) {
      return x.perim > y.perim;
    }
    return x.id != y.id ? x.id < y.id : a < b;
  });
}

void finish(Ctx &cx, std::span<const float2> uv, const Trial &t, double d, PackResult &out)
{
  const ChartSet &cs = cx.cs;
  const uint32_t nc = cs.chart_count();
  PackReport &rep = out.report;
  out.uv.resize(uv.size());
  for (size_t i = 0; i < uv.size(); i++) {
    out.uv[int(i)] = uv[i];
  }
  /* page numbers: groups in ascending order, each its own run */
  util::Vector<uint32_t> base;
  base.resize(cx.groups.size());
  uint32_t total = 0;
  for (int g = 0; g < int(cx.groups.size()); g++) {
    base[g] = total;
    for (uint32_t i = 0; i < t.pages[g]; i++) {
      PackPage pg;
      pg.group = cx.groups[g];
      pg.number = cx.opt.first_page + total + i;
      pg.udim = 1001 + pg.number;
      pg.resolution = uint32_t(cx.R);
      rep.page.append(pg);
    }
    total += t.pages[g];
  }
  out.chart_page.resize(nc);
  rep.chart.resize(nc);
  const double R = double(cx.R), R2 = R * R;
  double dens_w = 0.0, dens_sum = 0.0;
  for (uint32_t c = 0; c < nc; c++) {
    const Prep &p = cx.prep[int(c)];
    const Place &pl = t.place[int(c)];
    PackChart &pc = rep.chart[int(c)];
    pc.status = pl.status;
    pc.orient = pl.orient;
    pc.pinned = p.pinned;
    pc.group = cx.groups.size() ? cx.groups[int(p.group)] : 0u;
    pc.area3d = p.area3d;
    out.chart_page[int(c)] = NONE;
    switch (pl.status) {
      case PackStatus::ZeroArea: rep.zero_area++; continue;
      case PackStatus::Overflow: rep.overflow++; continue;
      case PackStatus::Shrunk: rep.shrunk++; break;
      default: break;
    }
    rep.placed++;
    rep.pinned += p.pinned;
    const uint32_t page = base[int(p.group)] + pl.page;
    out.chart_page[int(c)] = page;
    pc.page = page;
    PackPage &pg = rep.page[int(page)];
    pg.charts++;
    const double texel_area = p.area_norm * pl.f * pl.f;
    pg.occupancy += texel_area / R2;
    pc.density = p.pinned ? std::sqrt(texel_area / p.area3d) : pl.f;
    if (!p.pinned) {
      dens_w += p.area3d;
      dens_sum += p.area3d * pc.density;
    }
    if (pl.status == PackStatus::PinnedKept) {
      continue; /* UVs as given */
    }
    const ChartView v = cs.chart(c);
    const uint32_t number = cx.opt.first_page + page;
    const double tu = cx.opt.udim() ? double(number % 10) : 0.0, tv = cx.opt.udim() ? double(number / 10) : 0.0;
    for (uint32_t u = v.uv_begin; u < v.uv_end; u++) {
      const double2 q = orient_pt(p, pl.orient, cx.pts[int(p.pt_begin + u - v.uv_begin)]);
      const double x = (q[0] * pl.f - pl.shift[0] + double(pl.X)) / R + tu;
      const double y = (q[1] * pl.f - pl.shift[1] + double(pl.Y)) / R + tv;
      const float2 w = float2(float(x), float(y));
      out.uv[int(u)] = w;
      rep.texel_quant = std::max(rep.texel_quant, std::max(std::fabs(double(w[0]) - x), std::fabs(double(w[1]) - y)) * R);
    }
  }
  double used = 0.0, area = 0.0;
  for (const PackPage &pg : rep.page) {
    used += 1.0;
    area += pg.occupancy;
  }
  rep.waste = used > 0.0 ? 1.0 - area / used : 0.0;
  rep.density = d;
  if (dens_w > 0.0) {
    rep.texel_mean = dens_sum / dens_w;
    double var = 0.0;
    for (uint32_t c = 0; c < nc; c++) {
      const PackChart &pc = rep.chart[int(c)];
      if (pack_placed(pc.status) && !pc.pinned) {
        const double e = pc.density - rep.texel_mean;
        var += pc.area3d * e * e;
      }
    }
    rep.texel_cv = std::sqrt(var / dens_w) / rep.texel_mean;
  }
}

} // namespace

const char *pack_status_name(PackStatus s)
{
  switch (s) {
    case PackStatus::Placed: return "Placed";
    case PackStatus::PinnedPlaced: return "PinnedPlaced";
    case PackStatus::PinnedKept: return "PinnedKept";
    case PackStatus::ZeroArea: return "ZeroArea";
    case PackStatus::Shrunk: return "Shrunk";
    case PackStatus::Overflow: return "Overflow";
  }
  return "?";
}

void pack(const ChartSet &cs, std::span<const float2> uv, const PackOptions &opt, PackResult &out)
{
  const auto t0 = std::chrono::steady_clock::now();
  out = PackResult();
  if (opt.mode == PackMode::None) {
    out.uv.resize(int(uv.size()));
    for (size_t i = 0; i < uv.size(); i++) {
      out.uv[int(i)] = uv[i];
    }
    out.chart_page.resize(int(cs.chart_count()));
    for (int i = 0; i < out.chart_page.size(); i++) {
      out.chart_page[i] = topo::NONE;
    }
    return;
  }
  Ctx cx(cs, opt);
  cx.R = int32_t(std::clamp<uint32_t>(opt.resolution, 1, kPackMaxResolution));
  const double padding = std::max(0.0, opt.padding_texels());
  cx.pad = int32_t(std::ceil(padding));
  cx.border = (cx.pad + 1) / 2;
  const PageKind kind = opt.mode == PackMode::Lightmap ? PageKind::Plain : opt.pages;
  cx.cap_total = kind == PageKind::Udim ? (opt.first_page < 999 ? 999 - opt.first_page : 0) : kPackMaxPages;
  if (opt.placement == Placement::Shape) {
    const uint64_t page_bytes = uint64_t((cx.R + 63) / 64) * 8 * uint64_t(cx.R);
    cx.cap_total = uint32_t(std::min<uint64_t>(cx.cap_total, std::max<uint64_t>(1, kPackMaxBitmapBytes / page_bytes)));
  }
  /* q: the largest float2 rounding of a written UV, in texels */
  const double U = kind == PageKind::Udim ? std::max(10.0, std::ceil(double(opt.first_page + cx.cap_total) / 10.0)) : 1.0;
  int ex = 0;
  std::frexp(U, &ex);
  const double q = 0.5 * std::ldexp(1.0, ex - 24) * double(cx.R);
  cx.e_place = opt.e_check() + 0x1p-6 + 2.0 * q;
  out.report.padding = padding;
  if (uv.size() != cs.uv_count()) {
    return;
  }
  prepare(cx, uv);

  Trial best, t;
  double d = 0.0;
  const bool fit = opt.density_mode == DensityMode::Fit;
  const uint32_t limit = fit ? std::max(1u, opt.max_pages) : opt.max_pages;
  bool need_search = fit;
  double d0 = 0.0;
  if (!fit) {
    d = opt.density > 0.0 && std::isfinite(opt.density) ? opt.density : 1.0;
    if (limit == 0) {
      run_trial(cx, d, 0, false, true, best);
      out.report.trials = 1;
    }
    else {
      run_trial(cx, d, limit, true, false, best);
      out.report.trials = 1;
      need_search = !best.ok;
      d0 = d;
    }
  }
  if (need_search) {
    if (d0 == 0.0) {
      /* the largest group's unpinned 3-D area */
      util::Vector<double> ga;
      ga.resize(cx.groups.size());
      std::fill(ga.data(), ga.data() + ga.size(), 0.0);
      for (const Prep &p : cx.prep) {
        if (p.status != PackStatus::ZeroArea && !p.pinned) {
          ga[int(p.group)] += p.area3d;
        }
      }
      double amax = 0.0;
      for (const double a : ga) {
        amax = std::max(amax, a);
      }
      const double side = double(cx.R - 2 * cx.border);
      d0 = amax > 0.0 ? std::sqrt(double(limit) * side * side / amax) : 1.0;
    }
    double hi = 0.0, lo = 0.0, dt = d0;
    bool have = false;
    for (int i = 0; i <= kPackFitHalvings; i++) {
      if (!(fit == false && i == 0)) {
        run_trial(cx, dt, limit, true, false, t);
        out.report.trials++;
        if (t.ok) {
          have = true;
          lo = dt;
          best = std::move(t);
          break;
        }
      }
      hi = dt;
      dt *= 0.5;
    }
    if (have && hi > 0.0) {
      for (int i = 0; i < kPackFitTrials; i++) {
        const double mid = std::sqrt(lo * hi);
        run_trial(cx, mid, limit, true, false, t);
        out.report.trials++;
        if (t.ok) {
          lo = mid;
          best = std::move(t);
        }
        else {
          hi = mid;
        }
      }
    }
    if (!have) {
      /* the smallest trial, the charts that don't fit Overflow */
      lo = hi;
      run_trial(cx, lo, limit, false, false, best);
      out.report.trials++;
    }
    d = lo;
  }
  finish(cx, uv, best, d, out);
  for (const Prep &p : cx.prep) {
    out.report.kept_demoted += p.pinned && opt.keep_pinned_in_place && !p.keep;
  }
  /* charts whose faces' groups disagree */
  if (opt.face_group.size()) {
    for (uint32_t c = 0; c < cs.chart_count(); c++) {
      const std::span<const uint32_t> fs = cs.chart_faces(c);
      bool mixed = false;
      for (const uint32_t f : fs) {
        const uint32_t g = f < opt.face_group.size() ? opt.face_group[f] : 0u;
        const uint32_t g0 = fs[0] < opt.face_group.size() ? opt.face_group[fs[0]] : 0u;
        mixed = mixed || g != g0;
      }
      out.report.mixed_group_charts += mixed;
    }
  }
  out.report.secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
}

} // namespace ubertopo::uv
