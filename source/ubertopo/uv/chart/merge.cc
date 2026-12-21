/* Chart merging (merge.h). */

#include "ubertopo/uv/chart/merge.h"

#include <algorithm>
#include <array>
#include <cmath>

#include "ubertopo/topo/tess_overlay.h"
#include "ubertopo/uv/chart/cut.h"
#include "ubertopo/uv/metrics/metrics.h"
#include "ubertopo/uv/param/classes.h"
#include "ubertopo/uv/param/methods.h"

namespace ubertopo::uv {

namespace util = litestl::util;
using topo::CoedgeRef;

namespace {

constexpr uint32_t kNone = 0xFFFFFFFFu;

struct Pair {
  uint32_t a = kNone, b = kNone; /* chart ids, a < b */
  double len = 0.0;
  util::Vector<uint32_t> edges; /* shared edge rows */
  uint32_t fail_va = kNone, fail_vb = kNone; /* the charts' versions when it was rejected */
  bool dead = false;

  uint32_t other(uint32_t c) const
  {
    return c == a ? b : a;
  }
};

struct Chart {
  util::Vector<uint32_t> faces; /* face rows, ascending */
  uint32_t version = 0;
  bool alive = true;
  bool excluded = false;
  bool coplanar = false;
  bool flat = false;            /* lies flat without stretch; for a starting chart, once start_flat has run */
  util::Vector<uint32_t> pairs; /* indices into the pair list; may hold stale ones */
};

struct HeapItem {
  uint32_t faces, id, version;
};
/* smallest face count first, then the lower id */
bool heap_after(const HeapItem &x, const HeapItem &y)
{
  if (x.faces != y.faces) {
    return x.faces > y.faces;
  }
  return x.id > y.id;
}

bool reads_seams(const Method &m)
{
  const MethodTraits t = m.traits();
  return t.charts == ChartMode::Seams && t.param;
}

double dist3(const double3 &p, const double3 &q)
{
  const double x = p[0] - q[0], y = p[1] - q[1], z = p[2] - q[2];
  return std::sqrt(x * x + y * y + z * z);
}

enum class Verdict : uint8_t { Merged, Build, Class, Fold, Status, Accept, NoWork };

/* whether chart c of cs lies flat without stretch: @p q measures it,
 * normalized, and @p cls classes its judge triangles */
bool lies_flat(const ChartSet &cs, uint32_t c, const MetricsReport &q, const util::Vector<TriClass> &cls)
{
  constexpr int kAngle = int(Metric::Angle), kArea = int(Metric::Area);
  constexpr uint16_t kBoth = uint16_t(1u << kAngle | 1u << kArea);
  const ChartView v = cs.chart(c);
  bool any = false;
  for (uint32_t t = v.judge_begin; t < v.judge_end; t++) {
    if (cls[int(t)] == TriClass::NearDegenerate) {
      continue;
    }
    if ((q.tri.valid[int(t)] & kBoth) != kBoth ||
        !(std::fabs(q.tri.value[size_t(kAngle)][int(t)]) <= defaults::kChartFlat) ||
        !(std::fabs(q.tri.value[size_t(kArea)][int(t)]) <= defaults::kChartFlat))
    {
      return false;
    }
    any = true;
  }
  return any;
}

} // namespace

template <geom::CoordType C>
void merge_charts(const topo::Complex<C> &k, std::string_view layout, const topo::TessCache<C> &cache,
                  const LayoutView &view, const ChartOptions &co_in, const ChartSet &base,
                  std::span<const uint32_t> faces, const ChainOptions &chain, const MergeOptions &opt,
                  util::Vector<uint8_t> &seams, AutoChartReport &rep)
{
  MergeReport &mr = rep.merge;
  mr = MergeReport();
  const uint32_t n = rep.charts;
  mr.before = mr.after = n;
  const Method *m = chain.requested ? chain.requested : find_method("abf");
  if (!opt.enabled || n < 2 || !m || !reads_seams(*m)) {
    return;
  }
  mr.ran = 1;
  const uint64_t R = uint64_t(k.faces.capacity()) + k.edges.capacity() + k.coedges.capacity();
  mr.budget = uint64_t(std::max(opt.work_per_row * double(R), opt.min_work));
  const uint64_t max_attempts = uint64_t(std::max(0, opt.attempts_per_chart)) * n;
  ChartOptions co = co_in;
  const std::span<const uint8_t> seam_span(seams.data(), seams.size());

  /* the charts, from one build over the scope with the auto seams */
  util::Vector<Chart> ch;
  ch.resize(int(n));
  ChartSet full;
  util::Vector<uint32_t> full_id; /* chart of full -> chart id */
  {
    co.added_seams = seam_span;
    if (build_chart_set(k, layout, co, full, faces, &cache) != ChartBuildCode::Ok) {
      mr.ran = 0;
      return;
    }
    util::Vector<uint8_t> seen;
    seen.resize(int(n));
    for (uint32_t c = 0; c < full.chart_count(); c++) {
      const std::span<const uint32_t> cf = full.chart_faces(c);
      const uint32_t id = rep.chart_of_face[int(cf[0])];
      bool same = id < n && !seen[int(id)];
      for (const uint32_t f : cf) {
        same = same && rep.chart_of_face[int(f)] == id;
      }
      if (!same) {
        /* the automatic charts aren't the chart set's: leave them alone */
        mr.ran = 0;
        return;
      }
      seen[int(id)] = 1;
      full_id.append(id);
      Chart &x = ch[int(id)];
      for (const uint32_t f : cf) {
        x.faces.append(f);
      }
      std::sort(x.faces.data(), x.faces.data() + x.faces.size());
      bool pinned = false;
      for (uint32_t u = full.uv_off[int(c)]; u < full.uv_off[int(c) + 1] && !pinned; u++) {
        pinned = full.uv_pin[int(u)] != PinTarget::Kind::None;
      }
      const ChartClass cls = full.info[int(c)].cls;
      x.excluded = pinned || !(cls == ChartClass::Disk || cls == ChartClass::DiskWithHoles);
      x.coplanar = x.flat = chart_is_coplanar(k, full, c);
      mr.excluded += x.excluded;
    }
    for (uint32_t id = 0; id < n; id++) {
      if (!seen[int(id)]) {
        mr.ran = 0;
        return;
      }
    }
  }

  /* shared edges, from the base set's chart edges, each counted once */
  struct Shared {
    uint32_t a, b, edge;
    double len;
  };
  util::Vector<Shared> shared;
  {
    util::Vector<std::array<uint32_t, 2>> corner_of; /* (coedge, corner) */
    for (uint32_t i = 0; i < base.corner_count(); i++) {
      corner_of.append({base.corner_coedge[int(i)], i});
    }
    std::sort(corner_of.data(), corner_of.data() + corner_of.size());
    auto corner = [&](uint32_t co_i) -> uint32_t {
      const std::array<uint32_t, 2> key = {co_i, 0u};
      const std::array<uint32_t, 2> *begin = corner_of.data();
      const std::array<uint32_t, 2> *end = begin + corner_of.size();
      const std::array<uint32_t, 2> *it = std::lower_bound(begin, end, key);
      return it != end && (*it)[0] == co_i ? (*it)[1] : kNone;
    };
    for (uint32_t i = 0; i < base.corner_count(); i++) {
      const uint32_t c0 = base.corner_coedge[int(i)];
      if (!is_chart_edge(k, view, {}, base, c0)) {
        continue;
      }
      const uint32_t c1 = k.radial_next(CoedgeRef(c0)).i;
      if (c1 < c0) {
        continue;
      }
      const uint32_t a = rep.chart_of_face[int(k.face_of(CoedgeRef(c0)).i)];
      const uint32_t b = rep.chart_of_face[int(k.face_of(CoedgeRef(c1)).i)];
      if (a == b || a >= n || b >= n) {
        continue;
      }
      const uint32_t ni = corner(k.next(CoedgeRef(c0)).i);
      const double len = ni == kNone ? 0.0
                                     : dist3(base.uv_pos[int(base.corner_uv[int(i)])],
                                             base.uv_pos[int(base.corner_uv[int(ni)])]);
      shared.append({std::min(a, b), std::max(a, b), k.edge_of(CoedgeRef(c0)).i, len});
    }
  }
  std::sort(shared.data(), shared.data() + shared.size(), [](const Shared &x, const Shared &y) {
    if (x.a != y.a) {
      return x.a < y.a;
    }
    if (x.b != y.b) {
      return x.b < y.b;
    }
    return x.edge < y.edge;
  });
  util::Vector<Pair> pairs;
  for (int i = 0; i < shared.size(); i++) {
    const Shared &s = shared[i];
    if (pairs.size() == 0 || pairs[pairs.size() - 1].a != s.a || pairs[pairs.size() - 1].b != s.b) {
      Pair p;
      p.a = s.a;
      p.b = s.b;
      pairs.append(std::move(p));
      ch[int(s.a)].pairs.append(uint32_t(pairs.size() - 1));
      ch[int(s.b)].pairs.append(uint32_t(pairs.size() - 1));
    }
    Pair &p = pairs[pairs.size() - 1];
    p.len += s.len;
    p.edges.append(s.edge);
  }

  util::Vector<uint32_t> parent;
  parent.resize(int(n));
  for (uint32_t i = 0; i < n; i++) {
    parent[int(i)] = i;
  }
  util::Vector<HeapItem> heap;
  auto push = [&](uint32_t id) {
    heap.append({uint32_t(ch[int(id)].faces.size()), id, ch[int(id)].version});
    std::push_heap(heap.data(), heap.data() + heap.size(), heap_after);
  };
  for (uint32_t id = 0; id < n; id++) {
    if (!ch[int(id)].excluded) {
      push(id);
    }
  }

  const PlaneMethod plane;
  util::Vector<uint32_t> uni;
  util::Vector<TriClass> judge_cls;

  /* Sets `flat` of the starting charts that may still ask for it, in one
   * solve; false if the budget can't pay. A merged chart has its answer
   * already (version > 0). */
  bool start_solved = false;
  auto start_flat = [&]() -> bool {
    if (start_solved) {
      return true;
    }
    util::Vector<uint8_t> mask;
    mask.resize(int(n));
    util::Vector<uint32_t> fs;
    uint32_t count = 0;
    for (uint32_t c = 0; c < n; c++) {
      const Chart &x = ch[int(full_id[int(c)])];
      mask[int(c)] = x.alive && x.version == 0 && !x.coplanar && !x.excluded;
      if (mask[int(c)]) {
        count++;
        for (const uint32_t f : full.chart_faces(c)) {
          fs.append(f);
        }
      }
    }
    if (count) {
      if (mr.work + R + uint64_t(fs.size()) > mr.budget) {
        return false;
      }
      mr.work += R + uint64_t(fs.size());
      mr.faces_solved += uint64_t(fs.size());
      mr.flat_solved = count;
      topo::TessOverlay<C> ov(cache);
      if (ov.flip(k, std::span<const uint32_t>(fs.data(), fs.size()), default_flip_options()).code ==
          topo::FlipCode::Ok)
      {
        apply_overlay(ov, full);
      }
      util::Vector<TriClass> cls;
      classify_tris(full, full.judge, cls);
      MethodOutput mo;
      uint32_t reruns = 0;
      run_chain_step(*m, k, layout, full, std::span<const TriClass>(cls.data(), cls.size()),
                     std::span<const uint8_t>(mask.data(), mask.size()), chain.stub_accept, mo, reruns);
      MetricOptions mopt;
      mopt.norm = Normalization::Normalized;
      mopt.overlaps = false; /* acceptance has tested them */
      MetricsReport q;
      measure(k, full, std::span<const litestl::math::float2>(mo.uv.data(), mo.uv.size()), mopt, q);
      for (uint32_t c = 0; c < n; c++) {
        if (mask[int(c)]) {
          ch[int(full_id[int(c)])].flat = mo.chart[int(c)].status == MethodStatus::Ok && mo.report.size() &&
                                          mo.report[int(c)].accept == AcceptCode::Ok && lies_flat(full, c, q, cls);
        }
      }
    }
    start_solved = true;
    return true;
  };
  /* one candidate: a and b merged along pair p */
  auto attempt = [&](const Pair &p, bool &coplanar, bool &flat) -> Verdict {
    const Chart &A = ch[int(p.a)], &B = ch[int(p.b)];
    uni.clear();
    {
      int i = 0, j = 0;
      while (i < A.faces.size() || j < B.faces.size()) {
        if (j >= B.faces.size() || (i < A.faces.size() && A.faces[i] < B.faces[j])) {
          uni.append(A.faces[i++]);
        }
        else {
          uni.append(B.faces[j++]);
        }
      }
    }
    for (const uint32_t e : p.edges) {
      seams[int(e)] = 0;
    }
    co.added_seams = seam_span;
    ChartSet cs;
    const ChartBuildCode code =
        build_chart_set(k, layout, co, cs, std::span<const uint32_t>(uni.data(), uni.size()), &cache);
    for (const uint32_t e : p.edges) {
      seams[int(e)] = 1;
    }
    if (code != ChartBuildCode::Ok || cs.chart_count() != 1) {
      return Verdict::Build;
    }
    const ChartClass cls = cs.info[0].cls;
    if (!(cls == ChartClass::Disk || cls == ChartClass::DiskWithHoles)) {
      return Verdict::Class;
    }
    coplanar = chart_is_coplanar(k, cs, 0);
    if (A.coplanar && B.coplanar && !coplanar) {
      return Verdict::Fold;
    }
    /* the pipeline's flip pass, then step 1 */
    topo::TessOverlay<C> ov(cache);
    const topo::FlipReport fr =
        ov.flip(k, std::span<const uint32_t>(cs.faces.data(), cs.faces.size()), default_flip_options());
    if (fr.code == topo::FlipCode::Ok) {
      apply_overlay(ov, cs);
    }
    judge_cls.clear();
    classify_tris(cs, cs.judge, judge_cls);
    const uint8_t one[1] = {1};
    MethodOutput mo;
    uint32_t reruns = 0;
    run_chain_step(coplanar ? static_cast<const Method &>(plane) : *m, k, layout, cs,
                   std::span<const TriClass>(judge_cls.data(), judge_cls.size()), one, chain.stub_accept, mo, reruns);
    mr.faces_solved += uni.size();
    mr.work += uni.size();
    const AcceptCode ac = mo.report.size() ? mo.report[0].accept : AcceptCode::NotSolved;
    if (mo.chart[0].status == MethodStatus::Ok && ac == AcceptCode::Ok) {
      /* the merge pass's own, stricter bound (MergeOptions::angle_p95, area_p95) */
      MetricOptions mopt;
      mopt.norm = Normalization::Normalized;
      mopt.overlap.between_charts = false;
      MetricsReport mrep;
      measure(k, cs, std::span<const litestl::math::float2>(mo.uv.data(), mo.uv.size()), mopt, mrep);
      const ChartMetrics &cm = mrep.chart[0];
      if (cm.stat[int(Metric::Angle)].p95 > opt.angle_p95 || cm.stat[int(Metric::Area)].p95 > opt.area_p95) {
        mr.rejected_merge_bound++;
        return Verdict::Accept;
      }
      flat = coplanar || lies_flat(cs, 0, mrep, judge_cls);
      if (opt.keep_flat && !flat) {
        if (!start_flat()) {
          return Verdict::NoWork;
        }
        if (A.flat && B.flat) {
          mr.rejected_stretch++;
          return Verdict::Accept;
        }
      }
      return Verdict::Merged;
    }
    if (ac == AcceptCode::NotSolved || ac == AcceptCode::Ok) {
      return Verdict::Status;
    }
    mr.rejected_accept[size_t(ac)]++;
    return Verdict::Accept;
  };

  bool stop = false;
  util::Vector<uint32_t> cand;
  while (heap.size() && !stop) {
    std::pop_heap(heap.data(), heap.data() + heap.size(), heap_after);
    const HeapItem it = heap[heap.size() - 1];
    heap.resize(heap.size() - 1);
    const uint32_t id = it.id;
    if (!ch[int(id)].alive || ch[int(id)].version != it.version) {
      continue;
    }
    /* its live neighbours, by shared length descending, then id */
    cand.clear();
    for (const uint32_t pi : ch[int(id)].pairs) {
      const Pair &p = pairs[int(pi)];
      if (p.dead || (p.a != id && p.b != id)) {
        continue;
      }
      const uint32_t o = p.other(id);
      if (!ch[int(o)].alive || ch[int(o)].excluded) {
        continue;
      }
      if (p.fail_va == ch[int(p.a)].version && p.fail_vb == ch[int(p.b)].version) {
        continue;
      }
      bool dup = false;
      for (const uint32_t q : cand) {
        dup = dup || q == pi;
      }
      if (!dup) {
        cand.append(pi);
      }
    }
    std::sort(cand.data(), cand.data() + cand.size(), [&](uint32_t x, uint32_t y) {
      const Pair &px = pairs[int(x)], &py = pairs[int(y)];
      if (px.len != py.len) {
        return px.len > py.len;
      }
      return px.other(id) < py.other(id);
    });
    for (const uint32_t pi : cand) {
      const Pair &p0 = pairs[int(pi)];
      const uint64_t nu = uint64_t(ch[int(p0.a)].faces.size() + ch[int(p0.b)].faces.size());
      if (uint64_t(mr.attempts) + 1 > max_attempts) {
        mr.out_of_attempts = 1;
        stop = true;
        break;
      }
      if (mr.work + R + nu > mr.budget) {
        mr.out_of_work = 1;
        stop = true;
        break;
      }
      mr.attempts++;
      mr.work += R;
      bool coplanar = false, flat = false;
      const Verdict v = attempt(p0, coplanar, flat);
      if (v == Verdict::NoWork) {
        mr.out_of_work = 1;
        stop = true;
        break;
      }
      Pair &p = pairs[int(pi)];
      if (v != Verdict::Merged) {
        mr.rejected_build += v == Verdict::Build;
        mr.rejected_class += v == Verdict::Class;
        mr.rejected_fold += v == Verdict::Fold;
        mr.rejected_status += v == Verdict::Status;
        p.fail_va = ch[int(p.a)].version;
        p.fail_vb = ch[int(p.b)].version;
        continue;
      }
      /* merge hi into lo */
      const uint32_t lo = p.a, hi = p.b;
      mr.merges++;
      p.dead = true;
      for (const uint32_t e : p.edges) {
        seams[int(e)] = 0;
      }
      Chart &L = ch[int(lo)], &H = ch[int(hi)];
      {
        util::Vector<uint32_t> fs;
        int i = 0, j = 0;
        while (i < L.faces.size() || j < H.faces.size()) {
          if (j >= H.faces.size() || (i < L.faces.size() && L.faces[i] < H.faces[j])) {
            fs.append(L.faces[i++]);
          }
          else {
            fs.append(H.faces[j++]);
          }
        }
        L.faces = std::move(fs);
      }
      H.faces.clear();
      H.alive = false;
      parent[int(hi)] = lo;
      L.coplanar = coplanar;
      L.flat = flat;
      L.version++;
      /* lo's live pairs get their failure stamps reset (lo changed) */
      for (const uint32_t qi : L.pairs) {
        Pair &q = pairs[int(qi)];
        if (!q.dead && (q.a == lo || q.b == lo)) {
          q.fail_va = q.fail_vb = kNone;
        }
      }
      for (const uint32_t qi : H.pairs) {
        Pair &q = pairs[int(qi)];
        if (q.dead || (q.a != hi && q.b != hi)) {
          continue;
        }
        const uint32_t o = q.other(hi);
        /* lo's existing pair with o, if any */
        uint32_t into = kNone;
        for (const uint32_t ri : L.pairs) {
          const Pair &r = pairs[int(ri)];
          if (!r.dead && ri != qi && ((r.a == lo && r.b == o) || (r.a == o && r.b == lo))) {
            into = ri;
            break;
          }
        }
        if (into != kNone) {
          Pair &r = pairs[int(into)];
          for (const uint32_t e : q.edges) {
            r.edges.append(e);
          }
          std::sort(r.edges.data(), r.edges.data() + r.edges.size());
          r.len += q.len;
          r.fail_va = r.fail_vb = kNone;
          q.dead = true;
        }
        else {
          q.a = std::min(lo, o);
          q.b = std::max(lo, o);
          q.fail_va = q.fail_vb = kNone;
          L.pairs.append(qi);
        }
      }
      H.pairs.clear();
      push(lo);
      break;
    }
  }

  /* renumber the survivors in order of id */
  util::Vector<uint32_t> new_id;
  new_id.resize(int(n));
  uint32_t next = 0;
  for (uint32_t id = 0; id < n; id++) {
    new_id[int(id)] = ch[int(id)].alive ? next++ : kNone;
    if (ch[int(id)].alive && ch[int(id)].faces.size() <= 2) {
      mr.left_small++;
    }
  }
  auto find = [&](uint32_t x) {
    while (parent[int(x)] != x) {
      x = parent[int(x)];
    }
    return x;
  };
  for (int f = 0; f < rep.chart_of_face.size(); f++) {
    const uint32_t id = rep.chart_of_face[f];
    if (id < n) {
      rep.chart_of_face[f] = new_id[int(find(id))];
    }
  }
  rep.charts = next;
  mr.after = next;
  uint32_t edges = 0;
  for (const uint8_t s : seams) {
    edges += s != 0;
  }
  rep.edges = edges;
}

#define UT_MERGE_INST(C)                                                                                           \
  template void merge_charts<C>(const topo::Complex<C> &, std::string_view, const topo::TessCache<C> &,            \
                                const LayoutView &, const ChartOptions &, const ChartSet &,                       \
                                std::span<const uint32_t>, const ChainOptions &, const MergeOptions &,            \
                                util::Vector<uint8_t> &, AutoChartReport &);
UT_MERGE_INST(double)
UT_MERGE_INST(float)
UT_MERGE_INST(geom::Lattice)
#undef UT_MERGE_INST

} // namespace ubertopo::uv
