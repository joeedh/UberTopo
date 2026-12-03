/* ChartSet (plan 2026-12-02-uv-generation §4.4a, W3a). The scope, the chart
 * edges, the charts and the corner numbering are found on the calling
 * thread; orientation, UV vertices, triangles, geometry, boundary and pins
 * run in parallel over fixed chunks of charts, each chart writing only its
 * own ranges. Boundary loops, whose sizes aren't known in advance, are staged
 * per chunk and placed in chart order at the end. */

#include "ubertopo/uv/chart/chart_set.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <type_traits>

#include "litestl/util/task.h"

namespace ubertopo::uv {

namespace util = litestl::util;
namespace task = litestl::task;
using litestl::math::double2;
using topo::CoedgeRef;
using topo::EdgeRef;
using topo::FaceRef;
using topo::NONE;
using topo::TessFaceStatus;
using topo::VertRef;

const char *exclude_code_name(ExcludeCode c)
{
  switch (c) {
    case ExcludeCode::NotLive: return "NotLive";
    case ExcludeCode::Virtual: return "Virtual";
    case ExcludeCode::Aperture: return "Aperture";
    case ExcludeCode::Unbuilt: return "Unbuilt";
    case ExcludeCode::NoTess: return "NoTess";
    case ExcludeCode::CurvedEdge: return "CurvedEdge";
    case ExcludeCode::Surfaced: return "Surfaced";
    case ExcludeCode::BadTess: return "BadTess";
  }
  return "?";
}

const char *chart_class_name(ChartClass c)
{
  switch (c) {
    case ChartClass::Disk: return "Disk";
    case ChartClass::DiskWithHoles: return "DiskWithHoles";
    case ChartClass::Closed: return "Closed";
    case ChartClass::Handles: return "Handles";
    case ChartClass::NonOrientable: return "NonOrientable";
  }
  return "?";
}

ChartView ChartSet::chart(uint32_t c) const
{
  const int i = int(c);
  ChartView v;
  v.id = c;
  v.face_begin = face_off[i];
  v.face_end = face_off[i + 1];
  v.corner_begin = face_corner_off[int(v.face_begin)];
  v.corner_end = face_corner_off[int(v.face_end)];
  v.uv_begin = uv_off[i];
  v.uv_end = uv_off[i + 1];
  v.judge_begin = judge.chart_off[i];
  v.judge_end = judge.chart_off[i + 1];
  v.op_begin = op.chart_off[i];
  v.op_end = op.chart_off[i + 1];
  v.loop_begin = loop_range_off[i];
  v.loop_end = loop_range_off[i + 1];
  return v;
}

namespace {

template <typename V> bool same_vec(const V &a, const V &b)
{
  return a.size() == b.size() && (a.size() == 0 || memcmp(a.data(), b.data(), a.size() * sizeof(*a.data())) == 0);
}

bool same_tris(const ChartTris &a, const ChartTris &b)
{
  return same_vec(a.verts, b.verts) && same_vec(a.face, b.face) && same_vec(a.frame, b.frame) &&
         same_vec(a.chart_off, b.chart_off);
}

} // namespace

bool ChartSet::same_as(const ChartSet &o) const
{
  return mode == o.mode && same_vec(info, o.info) && same_vec(face_off, o.face_off) && same_vec(uv_off, o.uv_off) &&
         same_vec(loop_range_off, o.loop_range_off) && same_vec(faces, o.faces) && same_vec(face_sign, o.face_sign) &&
         same_vec(face_corner_off, o.face_corner_off) && same_vec(face_tri_off, o.face_tri_off) &&
         same_vec(chart_of_face, o.chart_of_face) && same_vec(slot_of_face, o.slot_of_face) &&
         same_vec(corner_coedge, o.corner_coedge) && same_vec(corner_uv, o.corner_uv) &&
         same_vec(uv_pos, o.uv_pos) && same_vec(uv_vert, o.uv_vert) && same_vec(uv_pin, o.uv_pin) &&
         same_vec(uv_pin_target, o.uv_pin_target) && same_vec(uv_coedge_off, o.uv_coedge_off) &&
         same_vec(uv_coedges, o.uv_coedges) && same_tris(judge, o.judge) && same_tris(op, o.op) &&
         same_vec(loop_off, o.loop_off) && same_vec(loop_uv, o.loop_uv) && same_vec(excluded, o.excluded) &&
         same_vec(forced_seams, o.forced_seams) && same_vec(uv_issues, o.uv_issues);
}

namespace {

/* charts per chunk of the parallel passes: fixed, so the staging doesn't
 * depend on the number of threads */
constexpr int kChartChunk = 16;

/* union-find keeping the smallest index as the representative */
uint32_t uf_find(util::Vector<uint32_t> &parent, uint32_t x)
{
  while (parent[int(x)] != x) {
    parent[int(x)] = parent[int(parent[int(x)])];
    x = parent[int(x)];
  }
  return x;
}
void uf_unite(util::Vector<uint32_t> &parent, uint32_t a, uint32_t b)
{
  a = uf_find(parent, a);
  b = uf_find(parent, b);
  if (a < b) {
    parent[int(b)] = a;
  }
  else if (b < a) {
    parent[int(a)] = b;
  }
}
void uf_init(util::Vector<uint32_t> &parent, uint32_t n)
{
  parent.resize(n);
  for (uint32_t i = 0; i < n; i++) {
    parent[int(i)] = i;
  }
}

/* Islands: bitwise equal, except that -0 equals +0; unset and faults agree
 * with nothing (a set UV is finite, so float == is that test) */
bool uv_agree(const float2 &a, const float2 &b)
{
  return finite_uv(a) && finite_uv(b) && a[0] == b[0] && a[1] == b[1];
}

template <geom::CoordType C> double3 local_pos(const topo::Complex<C> &k, VertRef v)
{
  if constexpr (std::is_same_v<C, geom::Lattice>) {
    return k.frame.to_local(k.pos(v));
  }
  else {
    return geom::to_double3<C>(k.pos(v));
  }
}

double dist(const double3 &a, const double3 &b)
{
  const double x = a[0] - b[0], y = a[1] - b[1], z = a[2] - b[2];
  return std::sqrt(x * x + y * y + z * z);
}

TriFrame tri_frame(const double3 &p0, const double3 &p1, const double3 &p2)
{
  const double ax = p1[0] - p0[0], ay = p1[1] - p0[1], az = p1[2] - p0[2];
  const double bx = p2[0] - p0[0], by = p2[1] - p0[1], bz = p2[2] - p0[2];
  const double l = std::sqrt(ax * ax + ay * ay + az * az);
  if (!(l > 0.0)) {
    return TriFrame();
  }
  const double cx = ay * bz - az * by, cy = az * bx - ax * bz, cz = ax * by - ay * bx;
  TriFrame t;
  t.x1 = l;
  t.x2 = (ax * bx + ay * by + az * bz) / l;
  t.y2 = std::sqrt(cx * cx + cy * cy + cz * cz) / l;
  return t;
}

/* the power of two that brings a mean edge length @p mean into [0.75, 1.5);
 * 0 for a zero or non-finite mean. frexp is exact. */
int32_t scale_log2_for(double mean)
{
  if (!(mean > 0.0) || !std::isfinite(mean)) {
    return 0;
  }
  int e = 0;
  const double m = std::frexp(mean, &e); /* mean = m * 2^e, m in [0.5, 1) */
  return m >= 0.75 ? -e : 1 - e;
}

/* a triangle edge in a chart: (lo << 32 | hi) of chart-local UV vertices,
 * and whether the triangle runs it hi -> lo */
struct EdgeRec {
  uint64_t key;
  uint32_t rev;
  bool operator<(const EdgeRec &o) const
  {
    return key != o.key ? key < o.key : rev < o.rev;
  }
};

/* per-chunk scratch, reused chart after chart */
struct Scratch {
  util::Vector<uint32_t> queue, count, cursor, deg, inc_off, inc;
  util::Vector<EdgeRec> edges;
  util::Vector<std::array<uint32_t, 2>> bnd;
  util::Vector<uint8_t> used;
};

/* boundary loops of a chunk's charts, in chart order */
struct StagedLoops {
  util::Vector<uint32_t> per_chart; /* loops per chart */
  util::Vector<uint32_t> sizes;     /* vertices per loop */
  util::Vector<uint32_t> verts;
};

template <geom::CoordType C> class Builder {
public:
  Builder(const topo::Complex<C> &k, const LayoutView &view, const topo::TessCache<C> &tc, const ChartOptions &opt,
          ChartSet &out)
      : k_(k), view_(view), tc_(tc), opt_(opt), out_(out)
  {
  }

  void run(std::span<const uint32_t> faces)
  {
    scope(faces);
    classify_edges();
    find_charts();
    number_corners();
    const uint32_t nch = out_.chart_count();
    uv_count_.resize(nch);
    task::parallel_for_chunks(util::IndexRange(0, int(nch)), kChartChunk, [&](int, util::IndexRange r) {
      util::Vector<uint32_t> queue;
      for (const int ch : r) {
        orient(uint32_t(ch), queue);
        join_corners(uint32_t(ch));
      }
    });
    allocate();
    const int nchunks = (int(nch) + kChartChunk - 1) / kChartChunk;
    util::Vector<StagedLoops> staged;
    staged.resize(size_t(nchunks));
    task::parallel_for_chunks(util::IndexRange(0, int(nch)), kChartChunk, [&](int ci, util::IndexRange r) {
      Scratch sc;
      for (const int ch : r) {
        build_chart(uint32_t(ch), sc, staged[ci]);
      }
    });
    place_loops(staged);
  }

private:
  CoedgeRef corner_at(CoedgeRef c, VertRef v) const
  {
    return k_.start_vert(c) == v ? c : k_.next(c);
  }
  uint32_t face_of(uint32_t c) const
  {
    return k_.face_of(CoedgeRef(c)).i;
  }

  /* an Ok entry's loop corners are exactly the face's coedges, one each */
  bool entry_ok(uint32_t f)
  {
    const topo::TessFace<C> e = tc_.face(f);
    const uint32_t n = e.loop_end();
    if (n != e.pts.size() || n != e.coedges.size() || e.tris.empty()) {
      return false;
    }
    for (const geom::Triangle &t : e.tris) {
      if (t[0] >= n || t[1] >= n || t[2] >= n) {
        return false;
      }
    }
    uint32_t face_coedges = 0;
    k_.for_each_loop(FaceRef(f), [&](topo::LoopRef l) { face_coedges += k_.loop_size(l); });
    if (face_coedges != n) {
      return false;
    }
    for (const uint32_t c : e.coedges) {
      if (c == NONE || c >= k_.coedges.capacity() || face_of(c) != f || coedge_face_[int(c)] == f) {
        return false;
      }
      coedge_face_[int(c)] = f;
    }
    return true;
  }

  void scope(std::span<const uint32_t> given)
  {
    const uint32_t F = k_.faces.capacity();
    in_scope_.resize(F);
    coedge_face_.resize(k_.coedges.capacity());
    for (int i = 0; i < coedge_face_.size(); i++) {
      coedge_face_[i] = NONE;
    }
    util::Vector<uint32_t> cand;
    if (given.empty()) {
      k_.faces.for_each_live([&](uint32_t f) { cand.append(f); });
    }
    else {
      for (const uint32_t f : given) {
        cand.append(f);
      }
      cand.sort();
    }
    auto exclude = [&](uint32_t f, ExcludeCode code, topo::TessStatus reason = topo::TessStatus::Ok) {
      ExcludedFace x;
      x.face = f;
      x.code = code;
      x.reason = reason;
      out_.excluded.append(x);
    };
    for (int i = 0; i < cand.size(); i++) {
      const uint32_t f = cand[i];
      if (i > 0 && cand[i - 1] == f) {
        continue;
      }
      if (f >= F || !k_.faces.live(f)) {
        exclude(f, ExcludeCode::NotLive);
        continue;
      }
      const uint8_t flags = k_.face_flags(FaceRef(f));
      if (flags & topo::face_flags::Virtual) {
        exclude(f, ExcludeCode::Virtual);
        continue;
      }
      if ((flags & topo::face_flags::Aperture) && !opt_.include_apertures) {
        exclude(f, ExcludeCode::Aperture);
        continue;
      }
      switch (tc_.status(f)) {
        case TessFaceStatus::Unbuilt:
          exclude(f, ExcludeCode::Unbuilt);
          continue;
        case TessFaceStatus::NoTess:
          exclude(f, ExcludeCode::NoTess, tc_.reason(f));
          continue;
        case TessFaceStatus::Curved:
          exclude(f, ExcludeCode::CurvedEdge);
          continue;
        case TessFaceStatus::Surfaced:
          exclude(f, ExcludeCode::Surfaced);
          continue;
        case TessFaceStatus::Ok:
          break;
      }
      if (!entry_ok(f)) {
        exclude(f, ExcludeCode::BadTess);
        continue;
      }
      in_scope_[int(f)] = 1;
      if (opt_.mode == ChartMode::Islands) {
        for (const uint32_t c : tc_.coedges(f)) {
          const UvState s = view_.uv_state(c);
          if (s != UvState::Set) {
            UvIssue u;
            u.coedge = c;
            u.state = s;
            out_.uv_issues.append(u);
          }
        }
      }
    }
  }

  void classify_edges()
  {
    joins_.resize(k_.edges.capacity());
    k_.edges.for_each_live([&](uint32_t e) {
      util::Vector<uint32_t, 8> rad;
      k_.for_each_radial(EdgeRef(e), [&](CoedgeRef c) { rad.append(c.i); });
      uint32_t n_in = 0;
      for (const uint32_t c : rad) {
        n_in += in_scope_[int(face_of(c))];
      }
      if (rad.size() > 2) {
        if (n_in >= 2) {
          out_.forced_seams.append(e);
        }
        return;
      }
      if (rad.size() != 2 || n_in != 2 || face_of(rad[0]) == face_of(rad[1])) {
        return;
      }
      if (opt_.mode == ChartMode::Seams) {
        if (view_.is_seam(e)) {
          return;
        }
      }
      else {
        const CoedgeRef a(rad[0]), b(rad[1]);
        for (const VertRef v : {k_.start_vert(a), k_.end_vert(a)}) {
          if (!uv_agree(view_.uv(corner_at(a, v).i), view_.uv(corner_at(b, v).i))) {
            return;
          }
        }
      }
      joins_[int(e)] = 1;
    });
  }

  void find_charts()
  {
    const uint32_t F = k_.faces.capacity();
    util::Vector<uint32_t> parent;
    uf_init(parent, F);
    for (uint32_t e = 0; e < uint32_t(joins_.size()); e++) {
      if (joins_[int(e)]) {
        const CoedgeRef a = k_.edge_coedge(EdgeRef(e));
        uf_unite(parent, face_of(a.i), face_of(k_.radial_next(a).i));
      }
    }
    out_.chart_of_face.resize(F);
    out_.slot_of_face.resize(F);
    uint32_t nch = 0, nslots = 0;
    for (uint32_t f = 0; f < F; f++) {
      out_.chart_of_face[int(f)] = NONE;
      out_.slot_of_face[int(f)] = NONE;
      if (!in_scope_[int(f)]) {
        continue;
      }
      const uint32_t r = uf_find(parent, f); /* r <= f, so r's chart is known */
      out_.chart_of_face[int(f)] = r == f ? nch++ : out_.chart_of_face[int(r)];
      nslots++;
    }
    out_.info.resize(nch);
    out_.face_off.resize(nch + 1);
    for (uint32_t f = 0; f < F; f++) {
      if (in_scope_[int(f)]) {
        out_.face_off[int(out_.chart_of_face[int(f)]) + 1]++;
      }
    }
    for (uint32_t c = 0; c < nch; c++) {
      out_.face_off[int(c) + 1] += out_.face_off[int(c)];
    }
    util::Vector<uint32_t> cursor;
    cursor.resize(nch);
    for (uint32_t c = 0; c < nch; c++) {
      cursor[int(c)] = out_.face_off[int(c)];
    }
    out_.faces.resize(nslots);
    out_.face_sign.resize(nslots);
    for (uint32_t f = 0; f < F; f++) {
      if (in_scope_[int(f)]) {
        const uint32_t s = cursor[int(out_.chart_of_face[int(f)])]++;
        out_.faces[int(s)] = f;
        out_.slot_of_face[int(f)] = s;
      }
    }
  }

  void number_corners()
  {
    const uint32_t ns = uint32_t(out_.faces.size());
    out_.face_corner_off.resize(ns + 1);
    out_.face_tri_off.resize(ns + 1);
    for (uint32_t s = 0; s < ns; s++) {
      const uint32_t f = out_.faces[int(s)];
      out_.face_corner_off[int(s) + 1] = out_.face_corner_off[int(s)] + tc_.loop_end(f);
      out_.face_tri_off[int(s) + 1] = out_.face_tri_off[int(s)] + uint32_t(tc_.triangles(f).size());
    }
    const uint32_t nc = out_.face_corner_off[int(ns)];
    out_.corner_coedge.resize(nc);
    out_.corner_uv.resize(nc);
    coedge_corner_.resize(k_.coedges.capacity());
    for (int i = 0; i < coedge_corner_.size(); i++) {
      coedge_corner_[i] = NONE;
    }
    for (uint32_t s = 0; s < ns; s++) {
      const std::span<const uint32_t> cs = tc_.coedges(out_.faces[int(s)]);
      const uint32_t base = out_.face_corner_off[int(s)];
      for (uint32_t i = 0; i < uint32_t(cs.size()); i++) {
        out_.corner_coedge[int(base + i)] = cs[i];
        coedge_corner_[int(cs[i])] = base + i;
      }
    }
    uf_init(cparent_, nc);
  }

  /* step 2: signs by breadth-first search, then the conflicts */
  void orient(uint32_t ch, util::Vector<uint32_t> &queue)
  {
    const uint32_t s0 = out_.face_off[int(ch)], s1 = out_.face_off[int(ch) + 1];
    util::Vector<int8_t> &sign = out_.face_sign;
    queue.clear();
    sign[int(s0)] = 1;
    queue.append(s0);
    for (int qi = 0; qi < queue.size(); qi++) {
      const uint32_t s = queue[qi];
      for (uint32_t i = out_.face_corner_off[int(s)]; i < out_.face_corner_off[int(s) + 1]; i++) {
        const CoedgeRef c(out_.corner_coedge[int(i)]);
        if (!joins_[int(k_.edge_of(c).i)]) {
          continue;
        }
        const CoedgeRef p = k_.radial_next(c);
        const uint32_t g = out_.slot_of_face[int(face_of(p.i))];
        if (sign[int(g)] == 0) {
          sign[int(g)] = int8_t(k_.sense(c) != k_.sense(p) ? sign[int(s)] : -sign[int(s)]);
          queue.append(g);
        }
      }
    }
    uint32_t conflicts = 0;
    for (uint32_t s = s0; s < s1; s++) {
      for (uint32_t i = out_.face_corner_off[int(s)]; i < out_.face_corner_off[int(s) + 1]; i++) {
        const CoedgeRef c(out_.corner_coedge[int(i)]);
        if (!joins_[int(k_.edge_of(c).i)]) {
          continue;
        }
        const CoedgeRef p = k_.radial_next(c);
        if (p.i < c.i) {
          continue;
        }
        const uint32_t g = out_.slot_of_face[int(face_of(p.i))];
        const int8_t want = int8_t(k_.sense(c) != k_.sense(p) ? sign[int(s)] : -sign[int(s)]);
        conflicts += sign[int(g)] != want;
      }
    }
    ChartInfo &info = out_.info[int(ch)];
    info.conflicts = conflicts;
    info.orientable = conflicts == 0;
    if (conflicts == 0) {
      /* the face with the smallest persistent ID keeps its front */
      uint32_t anchor = s0;
      for (uint32_t s = s0 + 1; s < s1; s++) {
        if (k_.face_id(FaceRef(out_.faces[int(s)])) < k_.face_id(FaceRef(out_.faces[int(anchor)]))) {
          anchor = s;
        }
      }
      if (sign[int(anchor)] < 0) {
        for (uint32_t s = s0; s < s1; s++) {
          sign[int(s)] = int8_t(-sign[int(s)]);
        }
      }
    }
  }

  /* step 3: join the two faces' corners at both ends of each chart edge,
   * then count the classes */
  void join_corners(uint32_t ch)
  {
    const uint32_t s0 = out_.face_off[int(ch)], s1 = out_.face_off[int(ch) + 1];
    const uint32_t c0 = out_.face_corner_off[int(s0)], c1 = out_.face_corner_off[int(s1)];
    for (uint32_t i = c0; i < c1; i++) {
      const CoedgeRef c(out_.corner_coedge[int(i)]);
      if (!joins_[int(k_.edge_of(c).i)]) {
        continue;
      }
      const CoedgeRef p = k_.radial_next(c);
      if (p.i < c.i) {
        continue;
      }
      const VertRef v0 = k_.start_vert(c), v1 = k_.end_vert(c);
      uf_unite(cparent_, i, coedge_corner_[int(corner_at(p, v0).i)]);
      uf_unite(cparent_, coedge_corner_[int(k_.next(c).i)], coedge_corner_[int(corner_at(p, v1).i)]);
    }
    uint32_t n = 0;
    for (uint32_t i = c0; i < c1; i++) {
      n += uf_find(cparent_, i) == i;
    }
    uv_count_[int(ch)] = n;
  }

  void allocate()
  {
    const uint32_t nch = out_.chart_count();
    out_.uv_off.resize(nch + 1);
    for (uint32_t c = 0; c < nch; c++) {
      out_.uv_off[int(c) + 1] = out_.uv_off[int(c)] + uv_count_[int(c)];
    }
    const uint32_t nuv = out_.uv_off[int(nch)];
    out_.uv_pos.resize(nuv);
    out_.uv_vert.resize(nuv);
    out_.uv_pin.resize(nuv);
    out_.uv_pin_target.resize(nuv);
    out_.uv_coedge_off.resize(nuv + 1);
    out_.uv_coedge_off[int(nuv)] = out_.corner_count();
    out_.uv_coedges.resize(out_.corner_count());
    const uint32_t nt = out_.face_tri_off[int(out_.faces.size())];
    for (ChartTris *t : {&out_.judge, &out_.op}) {
      t->verts.resize(nt);
      t->face.resize(nt);
      t->frame.resize(nt);
      t->chart_off.resize(nch + 1);
      for (uint32_t c = 0; c <= nch; c++) {
        t->chart_off[int(c)] = out_.face_tri_off[int(out_.face_off[int(c)])];
      }
    }
  }

  /* steps 3 to 7 for one chart */
  void build_chart(uint32_t ch, Scratch &sc, StagedLoops &staged)
  {
    ChartInfo &info = out_.info[int(ch)];
    const uint32_t s0 = out_.face_off[int(ch)], s1 = out_.face_off[int(ch) + 1];
    const uint32_t c0 = out_.face_corner_off[int(s0)], c1 = out_.face_corner_off[int(s1)];
    const uint32_t u0 = out_.uv_off[int(ch)], nuv = out_.uv_off[int(ch) + 1] - u0;

    /* UV vertices, in order of first appearance: a class's representative
     * is its first corner */
    uint32_t next = u0;
    for (uint32_t i = c0; i < c1; i++) {
      const uint32_t r = uf_find(cparent_, i);
      if (r == i) {
        out_.corner_uv[int(i)] = next;
        out_.uv_vert[int(next)] = k_.start_vert(CoedgeRef(out_.corner_coedge[int(i)])).i;
        next++;
      }
      else {
        out_.corner_uv[int(i)] = out_.corner_uv[int(r)];
      }
    }

    /* each UV vertex's coedges, in corner order */
    sc.count.clear();
    sc.count.resize(nuv);
    for (uint32_t i = c0; i < c1; i++) {
      sc.count[int(out_.corner_uv[int(i)] - u0)]++;
    }
    sc.cursor.resize(nuv);
    uint32_t acc = c0;
    for (uint32_t j = 0; j < nuv; j++) {
      out_.uv_coedge_off[int(u0 + j)] = acc;
      sc.cursor[int(j)] = acc;
      acc += sc.count[int(j)];
    }
    for (uint32_t i = c0; i < c1; i++) {
      out_.uv_coedges[int(sc.cursor[int(out_.corner_uv[int(i)] - u0)]++)] = out_.corner_coedge[int(i)];
    }

    /* step 7: pins */
    for (uint32_t j = 0; j < nuv; j++) {
      const uint32_t b = out_.uv_coedge_off[int(u0 + j)];
      const PinTarget t =
          resolve_pin(view_, std::span<const uint32_t>(out_.uv_coedges.data() + b, sc.cursor[int(j)] - b));
      out_.uv_pin[int(u0 + j)] = t.kind;
      out_.uv_pin_target[int(u0 + j)] = t.target;
      info.pins_hard += t.kind == PinTarget::Kind::Hard;
      info.pins_soft += t.kind == PinTarget::Kind::Soft;
      info.pins_ignored += t.ignored;
    }

    /* step 5: positions, centred on the UV vertices' mean */
    double3 sum(0.0, 0.0, 0.0);
    for (uint32_t u = u0; u < u0 + nuv; u++) {
      const double3 p = local_pos(k_, VertRef(out_.uv_vert[int(u)]));
      out_.uv_pos[int(u)] = p;
      sum[0] += p[0];
      sum[1] += p[1];
      sum[2] += p[2];
    }
    const double3 centre(sum[0] / double(nuv), sum[1] / double(nuv), sum[2] / double(nuv));
    for (uint32_t u = u0; u < u0 + nuv; u++) {
      double3 &p = out_.uv_pos[int(u)];
      p = double3(p[0] - centre[0], p[1] - centre[1], p[2] - centre[2]);
    }

    /* step 4: triangles; T(f) winds with the face's front */
    const uint32_t t0 = out_.judge.chart_off[int(ch)], t1 = out_.judge.chart_off[int(ch) + 1];
    uint32_t t = t0;
    for (uint32_t s = s0; s < s1; s++) {
      const uint32_t f = out_.faces[int(s)], base = out_.face_corner_off[int(s)];
      const bool rev = out_.face_sign[int(s)] < 0;
      for (const geom::Triangle &tri : tc_.triangles(f)) {
        const uint32_t a = out_.corner_uv[int(base + tri[0])], b = out_.corner_uv[int(base + tri[1])],
                       c = out_.corner_uv[int(base + tri[2])];
        out_.judge.verts[int(t)] = rev ? std::array<uint32_t, 3>{a, c, b} : std::array<uint32_t, 3>{a, b, c};
        out_.judge.face[int(t)] = f;
        t++;
      }
    }
    for (uint32_t i = t0; i < t1; i++) {
      out_.op.verts[int(i)] = out_.judge.verts[int(i)];
      out_.op.face[int(i)] = out_.judge.face[int(i)];
    }

    /* step 6: unique edges, by sorting the triangles' edges */
    sc.edges.clear();
    for (uint32_t i = t0; i < t1; i++) {
      const std::array<uint32_t, 3> &v = out_.judge.verts[int(i)];
      for (int j = 0; j < 3; j++) {
        const uint32_t x = v[j] - u0, y = v[(j + 1) % 3] - u0;
        const uint32_t lo = std::min(x, y), hi = std::max(x, y);
        sc.edges.append(EdgeRec{(uint64_t(lo) << 32) | hi, uint32_t(x > y)});
      }
    }
    std::sort(sc.edges.data(), sc.edges.data() + sc.edges.size());
    uint32_t E = 0, irregular = 0;
    double len = 0.0;
    sc.bnd.clear();
    for (int i = 0; i < sc.edges.size();) {
      int j = i + 1;
      while (j < sc.edges.size() && sc.edges[j].key == sc.edges[i].key) {
        j++;
      }
      const uint32_t lo = uint32_t(sc.edges[i].key >> 32), hi = uint32_t(sc.edges[i].key);
      E++;
      len += dist(out_.uv_pos[int(u0 + lo)], out_.uv_pos[int(u0 + hi)]);
      if (j - i == 1) {
        sc.bnd.append(sc.edges[i].rev ? std::array<uint32_t, 2>{hi, lo} : std::array<uint32_t, 2>{lo, hi});
      }
      else if (j - i > 2) {
        irregular++;
      }
      i = j;
    }

    /* step 5, continued: scale to a mean edge length near 1, exactly */
    const int32_t sl = scale_log2_for(E ? len / double(E) : 0.0);
    for (uint32_t u = u0; u < u0 + nuv; u++) {
      double3 &p = out_.uv_pos[int(u)];
      p = double3(std::ldexp(p[0], sl), std::ldexp(p[1], sl), std::ldexp(p[2], sl));
    }
    for (ChartTris *set : {&out_.judge, &out_.op}) {
      for (uint32_t i = t0; i < t1; i++) {
        const std::array<uint32_t, 3> &v = set->verts[int(i)];
        set->frame[int(i)] = tri_frame(out_.uv_pos[int(v[0])], out_.uv_pos[int(v[1])], out_.uv_pos[int(v[2])]);
      }
    }

    /* step 6, continued: chain the boundary edges into loops */
    const uint32_t nb = uint32_t(sc.bnd.size());
    sc.deg.clear();
    sc.deg.resize(nuv);
    for (const std::array<uint32_t, 2> &e : sc.bnd) {
      sc.deg[int(e[0])]++;
      sc.deg[int(e[1])]++;
    }
    sc.inc_off.resize(nuv + 1);
    sc.inc_off[0] = 0;
    for (uint32_t u = 0; u < nuv; u++) {
      sc.inc_off[int(u) + 1] = sc.inc_off[int(u)] + sc.deg[int(u)];
      irregular += sc.deg[int(u)] != 0 && sc.deg[int(u)] != 2;
    }
    sc.inc.resize(2 * nb);
    sc.cursor.resize(nuv);
    for (uint32_t u = 0; u < nuv; u++) {
      sc.cursor[int(u)] = sc.inc_off[int(u)];
    }
    for (uint32_t e = 0; e < nb; e++) {
      sc.inc[int(sc.cursor[int(sc.bnd[int(e)][0])]++)] = e;
      sc.inc[int(sc.cursor[int(sc.bnd[int(e)][1])]++)] = e;
    }
    sc.used.clear();
    sc.used.resize(nb);
    uint32_t loops = 0;
    for (uint32_t e0 = 0; e0 < nb; e0++) {
      if (sc.used[int(e0)]) {
        continue;
      }
      sc.used[int(e0)] = 1;
      const uint32_t start = sc.bnd[int(e0)][0];
      uint32_t cur = sc.bnd[int(e0)][1], size = 1;
      staged.verts.append(u0 + start);
      while (cur != start) {
        staged.verts.append(u0 + cur);
        size++;
        uint32_t found = NONE;
        for (uint32_t x = sc.inc_off[int(cur)]; x < sc.inc_off[int(cur) + 1]; x++) {
          if (!sc.used[int(sc.inc[int(x)])]) {
            found = sc.inc[int(x)];
            break;
          }
        }
        if (found == NONE) {
          irregular++; /* an open chain */
          break;
        }
        sc.used[int(found)] = 1;
        cur = sc.bnd[int(found)][0] == cur ? sc.bnd[int(found)][1] : sc.bnd[int(found)][0];
      }
      staged.sizes.append(size);
      loops++;
    }
    staged.per_chart.append(loops);

    /* the topology check */
    info.centre = double3(k_.frame.origin[0] + centre[0], k_.frame.origin[1] + centre[1],
                          k_.frame.origin[2] + centre[2]);
    info.scale_log2 = sl;
    info.chi = int32_t(nuv) - int32_t(E) + int32_t(t1 - t0);
    info.b = loops;
    info.irregular = irregular;
    const int32_t twice = 2 - info.chi - int32_t(loops);
    if (!info.orientable) {
      info.g = twice;
      info.cls = ChartClass::NonOrientable;
    }
    else {
      info.g = twice / 2;
      info.cls = info.g > 0 ? ChartClass::Handles :
                 loops == 0 ? ChartClass::Closed :
                 loops == 1 ? ChartClass::Disk :
                              ChartClass::DiskWithHoles;
    }
  }

  void place_loops(const util::Vector<StagedLoops> &staged)
  {
    const uint32_t nch = out_.chart_count();
    out_.loop_range_off.resize(nch + 1);
    out_.loop_off.append(0);
    uint32_t ch = 0;
    for (const StagedLoops &st : staged) {
      for (const uint32_t n : st.per_chart) {
        out_.loop_range_off[int(ch) + 1] = out_.loop_range_off[int(ch)] + n;
        ch++;
      }
      for (const uint32_t n : st.sizes) {
        out_.loop_off.append(out_.loop_off.last() + n);
      }
      for (const uint32_t u : st.verts) {
        out_.loop_uv.append(u);
      }
    }
  }

  const topo::Complex<C> &k_;
  const LayoutView &view_;
  const topo::TessCache<C> &tc_;
  const ChartOptions &opt_;
  ChartSet &out_;
  util::Vector<uint8_t> in_scope_;      /* per face row */
  util::Vector<uint32_t> coedge_face_;  /* per coedge row: the face whose entry named it (entry_ok) */
  util::Vector<uint8_t> joins_;         /* per edge row: a chart edge */
  util::Vector<uint32_t> coedge_corner_; /* per coedge row: its corner, NONE outside the scope */
  util::Vector<uint32_t> cparent_;      /* union-find over the corners */
  util::Vector<uint32_t> uv_count_;     /* per chart */
};

} // namespace

template <geom::CoordType C>
ChartBuildCode build_chart_set(const topo::Complex<C> &k, std::string_view layout, const ChartOptions &opt,
                               ChartSet &out, std::span<const uint32_t> faces, const topo::TessCache<C> *cache)
{
  out = ChartSet();
  out.mode = opt.mode;
  const LayoutView view = LayoutView::of(k, layout);
  if (!view) {
    return ChartBuildCode::NoLayout;
  }
  topo::TessCache<C> own;
  if (!cache || !cache->current(k)) {
    own.build(k);
    cache = &own;
  }
  Builder<C>(k, view, *cache, opt, out).run(faces);
  return ChartBuildCode::Ok;
}

template ChartBuildCode build_chart_set<double>(const topo::Complex<double> &, std::string_view,
                                                const ChartOptions &, ChartSet &, std::span<const uint32_t>,
                                                const topo::TessCache<double> *);
template ChartBuildCode build_chart_set<float>(const topo::Complex<float> &, std::string_view, const ChartOptions &,
                                               ChartSet &, std::span<const uint32_t>,
                                               const topo::TessCache<float> *);
template ChartBuildCode build_chart_set<geom::Lattice>(const topo::Complex<geom::Lattice> &, std::string_view,
                                                       const ChartOptions &, ChartSet &, std::span<const uint32_t>,
                                                       const topo::TessCache<geom::Lattice> *);

} // namespace ubertopo::uv
