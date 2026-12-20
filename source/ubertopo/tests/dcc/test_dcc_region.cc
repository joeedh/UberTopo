/* Box select in complexes (plan 2026-12-03-complex-region, stage SP3):
 * elementsInRegion gives the rows of a domain whose shown geometry touches a
 * convex region. Checked against an oracle that shares no code with
 * region_clip.h, through coredcc's pickRegion, and with the culls off. */

#include "pick_fixtures.h"

#include "ubertopo/dcc/complex_object.h"
#include "ubertopo/dcc/region_clip.h"

#include "coredcc/scene/commands.h"

#include <algorithm>

namespace {

namespace rg = dcc::region;
using Rows = std::vector<int32_t>;

Rows rows_of(const litestl::util::Vector<int32_t> &v)
{
  return Rows(v.begin(), v.end());
}

/* ---- the oracle: feasibility of linear constraints, by corners ---- */

/** A u + B v + K >= 0. */
struct Lin {
  double A, B, K;
};

/** Whether some (u, v) meets every constraint. The set must be bounded (the
 * caller includes a triangle's three), so a non-empty one has a corner where
 * two boundary lines cross. Constraints with no (u, v) part are constants. */
bool feasible_2d(const std::vector<Lin> &cs)
{
  auto meets = [&](double u, double v) {
    for (const Lin &c : cs) {
      const double scale = std::abs(c.A * u) + std::abs(c.B * v) + std::abs(c.K);
      if (c.A * u + c.B * v + c.K < -1e-12 * scale) {
        return false;
      }
    }
    return true;
  };
  std::vector<const Lin *> lines;
  for (const Lin &c : cs) {
    const double scale = std::abs(c.A) + std::abs(c.B) + std::abs(c.K);
    if (std::abs(c.A) + std::abs(c.B) <= 1e-14 * scale) {
      if (c.K < 0) {
        return false;
      }
      continue;
    }
    lines.push_back(&c);
  }
  for (size_t i = 0; i < lines.size(); i++) {
    for (size_t j = i + 1; j < lines.size(); j++) {
      const Lin &p = *lines[i], &q = *lines[j];
      const double det = p.A * q.B - q.A * p.B;
      if (!(std::abs(det) > 1e-12 * (std::abs(p.A * q.B) + std::abs(q.A * p.B)))) {
        continue; /* parallel, or nearly: a feasible polygon has other corners */
      }
      const double u = (-p.K * q.B + q.K * p.B) / det, v = (-p.A * q.K + q.A * p.K) / det;
      if (meets(u, v)) {
        return true;
      }
    }
  }
  return false;
}

/** The oracle's band at a plane for these corners (plan §3). */
double band(const cd::BvhPlane &pl, const d3 *p, int n)
{
  double s = std::abs(pl.w);
  for (int a = 0; a < 3; a++) {
    double m = 0;
    for (int i = 0; i < n; i++) {
      m = std::max(m, std::abs(pl.n[a] * p[i][a]));
    }
    s += m;
  }
  return 1e-9 * s;
}

double dotn(const cd::BvhPlane &pl, const d3 &d)
{
  return pl.n[0] * d[0] + pl.n[1] * d[1] + pl.n[2] * d[2];
}

enum class Truth { Out, In, Boundary };

/** A shape of 1 to 3 corners, as the convex hull of them, by barycentrics:
 * p = a + u (b - a) + v (c - a). Run with every plane loosened by its band,
 * then tightened; where the runs differ the shape is on a boundary. */
Truth oracle(std::span<const cd::BvhPlane> planes, const d3 *p, int n)
{
  for (int i = 0; i < n; i++) {
    if (!rg::finite(p[i])) {
      return Truth::Out;
    }
  }
  bool res[2];
  for (int run = 0; run < 2; run++) {
    const double sgn = run == 0 ? 1.0 : -1.0;
    std::vector<Lin> cs;
    cs.push_back({1, 0, 0});
    cs.push_back({0, 1, 0});
    cs.push_back({-1, -1, 1});
    if (n < 3) {
      cs.push_back({0, -1, 0}); /* v = 0 */
    }
    if (n < 2) {
      cs.push_back({-1, 0, 0}); /* u = 0 */
    }
    for (const cd::BvhPlane &pl : planes) {
      const d3 ab = n > 1 ? sd::sub(p[1], p[0]) : d3(0, 0, 0);
      const d3 ac = n > 2 ? sd::sub(p[2], p[0]) : d3(0, 0, 0);
      cs.push_back({dotn(pl, ab), dotn(pl, ac), dotn(pl, p[0]) + pl.w + sgn * band(pl, p, n)});
    }
    res[run] = feasible_2d(cs);
  }
  return res[0] != res[1] ? Truth::Boundary : res[0] ? Truth::In : Truth::Out;
}

bool clip_says(std::span<const cd::BvhPlane> planes, const d3 *p, int n)
{
  return n == 1 ? rg::point_in(planes, p[0]) : n == 2 ? rg::segment_in(planes, p[0], p[1])
                                                    : rg::triangle_in(planes, p[0], p[1], p[2]);
}

/* ---- R1: the shape tests against the oracle ---- */

void test_shapes()
{
  std::mt19937_64 rng(11);
  auto uni = [&](double lo, double hi) { return std::uniform_real_distribution<double>(lo, hi)(rng); };
  int counts[3][3] = {}; /* [corners - 1][Truth] */
  int wrong = 0;
  for (int round = 0; round < 30000; round++) {
    const int n = 1 + int(rng() % 3);
    const double size = std::pow(10.0, uni(-3, 3));
    const d3 off(uni(-1e3, 1e3), uni(-1e3, 1e3), uni(-1e2, 1e2));
    d3 p[3];
    for (int i = 0; i < n; i++) {
      p[i] = d3(off[0] + uni(-1, 1) * size, off[1] + uni(-1, 1) * size, off[2] + uni(-1, 1) * size);
    }
    if (n == 3 && rng() % 10 == 0) {
      p[2] = sd::axpy(p[0], uni(-1, 2), sd::sub(p[1], p[0])); /* degenerate: on a line */
    }
    cd::BvhPlane planes[6];
    if (rng() % 2 == 0) {
      /* a view's region over a point of the shape */
      Cam c;
      c.ortho = rng() % 3 == 0;
      c.target = p[rng() % n];
      const double dist = size * uni(1, 20);
      d3 dir(uni(-1, 1), uni(-1, 1), uni(-1, 1));
      const double len = std::sqrt(sd::dot(dir, dir));
      if (!(len > 1e-3)) {
        continue;
      }
      c.eye = sd::axpy(c.target, dist / len, dir);
      c.up = std::abs(dir[2] / len) > 0.9 ? d3(0, 1, 0) : d3(0, 0, 1);
      c.half = size * uni(0.5, 3);
      c.z_near = c.ortho ? -dist : dist * 1e-3;
      c.z_far = rng() % 2 ? dist * 100 : dist + size * uni(-1, 1);
      if (!(c.z_far > c.z_near)) {
        continue;
      }
      const cd::ViewMath view = view_of(c);
      /* a rectangle near the projection of a corner */
      const cd::ViewPoint vp = view.project(p[rng() % n]);
      const double hw = std::pow(10.0, uni(0, 2.5)), hh = std::pow(10.0, uni(0, 2.5));
      const double x = vp.x + uni(-1.5, 1.5) * hw, y = vp.y + uni(-1.5, 1.5) * hh;
      const cd::RegionQuery q(view.regionFromRect(x - hw, y - hh, x + hw, y + hh), identity());
      for (int i = 0; i < 6; i++) {
        planes[i] = q.planes()[i];
      }
    }
    else {
      /* planes near a point of the shape, most with it inside, at any scale */
      const double u = uni(0, 1), v = uni(0, 1 - u);
      d3 at = p[0];
      if (n > 1) {
        at = sd::axpy(at, u, sd::sub(p[1], p[0]));
      }
      if (n > 2) {
        at = sd::axpy(at, v, sd::sub(p[2], p[0]));
      }
      for (cd::BvhPlane &pl : planes) {
        const int kind = int(rng() % 20);
        if (kind == 0) {
          pl.n = d3(0, 0, 0);
          pl.w = 1; /* excludes nothing */
          continue;
        }
        d3 dir(uni(-1, 1), uni(-1, 1), uni(-1, 1));
        const double len = std::sqrt(sd::dot(dir, dir));
        if (!(len > 1e-3)) {
          dir = d3(1, 0, 0);
        }
        /* through at - dir * size * s: `at` is inside when s > 0 */
        const d3 on = sd::axpy(at, -size * uni(-0.3, 1.0) / std::max(len, 1e-3), dir);
        const double scale = std::pow(10.0, uni(-6, 6));
        pl.n = d3(dir[0] * scale, dir[1] * scale, dir[2] * scale);
        pl.w = -sd::dot(pl.n, on);
      }
    }
    const Truth t = oracle(planes, p, n);
    counts[n - 1][int(t)]++;
    if (t == Truth::Boundary) {
      continue;
    }
    if (clip_says(planes, p, n) != (t == Truth::In)) {
      if (wrong++ < 5) {
        fprintf(stderr, "  round %d, %d corners: clip says %d, oracle %d\n", round, n, int(!(t == Truth::In)),
                int(t == Truth::In));
      }
    }
  }
  UT_CHECK(wrong == 0);
  for (int n = 0; n < 3; n++) {
    const int out = counts[n][0], in = counts[n][1], edge = counts[n][2], all = out + in + edge;
    printf("  %d corners: %d in, %d out, %d on a boundary\n", n + 1, in, out, edge);
    UT_CHECK(in * 5 >= all && in * 5 <= all * 4); /* the comparison isn't trivially "out" or "in" */
    UT_CHECK(edge * 100 <= all);
  }
}

/** The fixed cases: an invalid view's plane, a plane that excludes nothing,
 * a non-finite corner, and inside_all. */
void test_shape_cases()
{
  const d3 a(0, 0, 0), b(1, 0, 0), c(0, 1, 0);
  cd::BvhPlane none[6]; /* zero normals, w = 0: nothing excluded */
  UT_CHECK(rg::point_in(none, a) && rg::segment_in(none, a, b) && rg::triangle_in(none, a, b, c));
  cd::BvhPlane invalid[6];
  invalid[0].w = -1;
  UT_CHECK(!rg::point_in(invalid, a) && !rg::segment_in(invalid, a, b) && !rg::triangle_in(invalid, a, b, c));
  const d3 nan(NAN, 0, 0);
  UT_CHECK(!rg::point_in(none, nan) && !rg::segment_in(none, a, nan) && !rg::triangle_in(none, a, b, nan));
  /* x >= 0.5 cuts the triangle: in; x >= 1.5 misses it */
  cd::BvhPlane cut[1];
  cut[0].n = d3(1, 0, 0);
  cut[0].w = -0.5;
  UT_CHECK(rg::triangle_in(cut, a, b, c) && rg::segment_in(cut, a, b) && !rg::point_in(cut, a));
  cut[0].w = -1.5;
  UT_CHECK(!rg::triangle_in(cut, a, b, c) && !rg::segment_in(cut, a, b));
  /* a region crossing the triangle's middle with no corner inside: the box
   * 0.2 <= x, y <= 0.3 */
  cd::BvhPlane box[4];
  box[0].n = d3(1, 0, 0), box[0].w = -0.2;
  box[1].n = d3(-1, 0, 0), box[1].w = 0.3;
  box[2].n = d3(0, 1, 0), box[2].w = -0.2;
  box[3].n = d3(0, -1, 0), box[3].w = 0.3;
  UT_CHECK(rg::triangle_in(box, a, b, c) && !rg::segment_in(box, a, b) && !rg::point_in(box, a));
  /* a point on a plane by construction, whose rounded side comes out below 0,
   * is in (coredcc's slack), as are a segment and a triangle that touch the
   * plane only there */
  {
    std::mt19937_64 rng(5);
    auto uni = [&](double lo, double hi) { return std::uniform_real_distribution<double>(lo, hi)(rng); };
    int found = 0;
    for (int i = 0; i < 10000 && found < 20; i++) {
      const d3 q(uni(-1e3, 1e3), uni(-1e3, 1e3), uni(-1e3, 1e3));
      cd::BvhPlane on[1];
      on[0].n = d3(uni(-1, 1), uni(-1, 1), uni(-1, 1));
      on[0].w = -(on[0].n[2] * q[2] + on[0].n[1] * q[1] + on[0].n[0] * q[0]); /* another order */
      if (!(rg::side(on[0], q) < 0)) {
        continue;
      }
      found++;
      const d3 away = sd::axpy(q, -1, on[0].n); /* outside */
      const d3 along(q[0] + on[0].n[1], q[1] - on[0].n[0], q[2]);
      UT_CHECK(rg::point_in(on, q));
      UT_CHECK(rg::segment_in(on, away, q) && rg::segment_in(on, q, away));
      UT_CHECK(rg::triangle_in(on, away, q, sd::axpy(away, 1, sd::sub(along, q))));
    }
    UT_CHECK(found == 20);
  }
  cd::Box3d inner, outer, empty;
  inner.include(0.21, 0.21, 0);
  inner.include(0.29, 0.29, 0);
  outer.include(0.1, 0.1, 0);
  outer.include(0.29, 0.29, 0);
  UT_CHECK(rg::inside_all(box, inner) && !rg::inside_all(box, outer) && !rg::inside_all(box, empty));
}

/* ---- region queries over a fixture ---- */

/** The region of the image over the world box [lo, hi] (z ignored) seen by
 * @p view, as a RegionQuery in object space (identity). */
cd::ViewRegion region_over(const cd::ViewMath &view, const d3 &lo, const d3 &hi)
{
  double x0 = INFINITY, y0 = INFINITY, x1 = -INFINITY, y1 = -INFINITY;
  for (int i = 0; i < 4; i++) {
    const d3 p(i & 1 ? hi[0] : lo[0], i & 2 ? hi[1] : lo[1], lo[2]);
    const cd::ViewPoint vp = view.project(p);
    x0 = std::min(x0, vp.x), x1 = std::max(x1, vp.x);
    y0 = std::min(y0, vp.y), y1 = std::max(y1, vp.y);
  }
  return view.regionFromRect(x0, y0, x1, y1);
}

Rows region(PickScene &s, const cd::ViewRegion &r, cd::ElementDomain d, bool cull = true)
{
  return rows_of(sd::elements_in_region(s.block(), cd::RegionQuery(r, identity()), d, cull));
}

Cam above_two()
{
  Cam c;
  c.eye = d3(1, 1, 4);
  c.target = d3(1, 1, 0);
  return c;
}

/* ---- R2: each domain ---- */

void test_each_domain()
{
  PickScene s(two_triangles());
  const Complex<C> &k = s.k();
  const cd::ViewMath view = view_of(above_two());
  const uint32_t v1 = vertex_at(k, d3(2, 0, 0));
  const uint32_t fa = face_with(k, d3(2, 0, 0), d3(0, 2, 0));
  UT_CHECK(v1 != UINT32_MAX && fa != UINT32_MAX);
  /* around the vertex (2, 0): it, the two edges at it, and face A */
  {
    const cd::ViewRegion r = region_over(view, d3(1.9, -0.1, 0), d3(2.1, 0.1, 0));
    UT_CHECK(region(s, r, cd::ElementDomain::Point) == Rows{int32_t(v1)});
    const Rows es = region(s, r, cd::ElementDomain::Edge);
    UT_CHECK(es.size() == 2);
    for (int32_t e : es) {
      const auto vs = k.edge_verts(EdgeRef(uint32_t(e)));
      UT_CHECK(vs[0].i == v1 || vs[1].i == v1);
    }
    UT_CHECK(region(s, r, cd::ElementDomain::Face) == Rows{int32_t(fa)});
  }
  /* inside face A, away from its edges: only it */
  {
    const cd::ViewRegion r = region_over(view, d3(1.4, 0.4, 0), d3(1.6, 0.6, 0));
    UT_CHECK(region(s, r, cd::ElementDomain::Point).empty());
    UT_CHECK(region(s, r, cd::ElementDomain::Edge).empty());
    UT_CHECK(region(s, r, cd::ElementDomain::Face) == Rows{int32_t(fa)});
  }
  /* in empty space, and in no domain */
  {
    const cd::ViewRegion r = region_over(view, d3(2.5, 2.5, 0), d3(2.7, 2.7, 0));
    for (cd::ElementDomain d : {cd::ElementDomain::Point, cd::ElementDomain::Edge, cd::ElementDomain::Face}) {
      UT_CHECK(region(s, r, d).empty());
    }
    const cd::ViewRegion all = region_over(view, d3(-1, -1, 0), d3(3, 3, 0));
    UT_CHECK(region(s, all, cd::ElementDomain::None).empty());
    UT_CHECK(region(s, all, cd::ElementDomain(7)).empty());
    /* everything, ascending */
    const Rows es = region(s, all, cd::ElementDomain::Edge);
    UT_CHECK(es.size() == 5 && std::is_sorted(es.begin(), es.end()));
    UT_CHECK(region(s, all, cd::ElementDomain::Point).size() == 4);
    UT_CHECK(region(s, all, cd::ElementDomain::Face).size() == 2);
  }
}

/* ---- R3: the slot against the oracle, and with the culls off ---- */

/** The oracle's answer per element of @p d: In, Out, or Boundary when any
 * shape that might decide it is on one. */
std::vector<std::pair<int32_t, Truth>> oracle_rows(PickScene &s, std::span<const cd::BvhPlane> planes,
                                                    cd::ElementDomain d)
{
  std::vector<std::pair<int32_t, Truth>> out;
  /* any shape In: In; else any Boundary: Boundary; else Out */
  auto element = [&](int32_t row, auto &&shapes) {
    Truth t = Truth::Out;
    shapes([&](const d3 *p, int n) {
      const Truth u = oracle(planes, p, n);
      if (u == Truth::In || (u == Truth::Boundary && t == Truth::Out)) {
        t = u;
      }
    });
    out.emplace_back(row, t);
  };
  if (d == cd::ElementDomain::Point) {
    const auto &sc = sd::current(s.block());
    for (uint32_t v : sc.verts) {
      element(int32_t(v), [&](auto &&f) { f(&sc.pts[v], 1); });
    }
  }
  else if (d == cd::ElementDomain::Edge) {
    const auto &sc = sd::current(s.block());
    for (const auto &r : sc.edges) {
      element(int32_t(r.row), [&](auto &&f) {
        for (uint32_t i = r.first; i + 1 < r.first + r.count; i++) {
          f(&sc.chain[i], 2);
        }
      });
    }
  }
  else {
    const auto &sc = sd::current_faces(s.block());
    for (uint32_t fr = 0; fr < sc.tess.rows(); fr++) {
      const sd::FaceShapes<C> r(sc, fr);
      if (r.box.empty()) {
        continue;
      }
      const int step = r.step();
      element(int32_t(fr), [&](auto &&f) {
        r.each([&](const d3 *p) {
          f(p, step);
          return true;
        });
      });
    }
  }
  return out;
}

void against_oracle(const char *name, Complex<C> &&k, int rounds, uint64_t seed)
{
  PickScene s(std::move(k));
  const coredcc::Box3d box = sd::current(s.block()).box;
  d3 mid, ext;
  for (int a = 0; a < 3; a++) {
    mid[a] = (box.min[a] + box.max[a]) / 2;
    ext[a] = box.max[a] - box.min[a];
  }
  const double size = std::max({ext[0], ext[1], ext[2], 1e-3});
  std::mt19937_64 rng(seed);
  auto uni = [&](double lo, double hi) { return std::uniform_real_distribution<double>(lo, hi)(rng); };
  int compared = 0, skipped = 0, in = 0, bad = 0, disagree = 0;
  for (int round = 0; round < rounds; round++) {
    Cam c;
    c.ortho = rng() % 3 == 0;
    const double dist = size * uni(0.5, 3.0);
    d3 dir(uni(-1, 1), uni(-1, 1), uni(0.2, 1));
    const double len = std::sqrt(sd::dot(dir, dir));
    c.target = d3(mid[0] + uni(-0.3, 0.3) * ext[0], mid[1] + uni(-0.3, 0.3) * ext[1], mid[2]);
    c.eye = sd::axpy(c.target, dist / len, dir);
    c.up = std::abs(dir[2] / len) > 0.9 ? d3(0, 1, 0) : d3(0, 0, 1);
    c.half = size * uni(0.3, 1.0);
    c.z_near = c.ortho ? -size * 2 : size * 1e-3;
    c.z_far = rng() % 2 ? dist + size * uni(-0.5, 0.5) : size * 100;
    const cd::ViewMath view = view_of(c);
    const auto &pts = sd::current(s.block());
    const cd::ViewPoint vp = view.project(pts.pts[pts.verts[rng() % pts.verts.size()]]);
    const double hw = std::pow(10.0, uni(0, 2.5)), hh = std::pow(10.0, uni(0, 2.5));
    const double x = vp.x + uni(-1, 1) * hw, y = vp.y + uni(-1, 1) * hh;
    const cd::ViewRegion r = view.regionFromRect(x - hw, y - hh, x + hw, y + hh);
    const cd::RegionQuery q(r, identity());
    for (cd::ElementDomain d : {cd::ElementDomain::Point, cd::ElementDomain::Edge, cd::ElementDomain::Face}) {
      /* culled by scanning every face and through the face BVH, in turn */
      s.block().spatial_cache().face_search = round % 2 ? dcc::FaceSearch::Tree : dcc::FaceSearch::Scan;
      const Rows culled = region(s, r, d, true), all = region(s, r, d, false);
      if (culled != all) {
        if (disagree++ < 3) {
          fprintf(stderr, "  %s, round %d, domain %d: %zu culled, %zu unculled\n", name, round, int(d),
                  culled.size(), all.size());
        }
      }
      for (const auto &[row, t] : oracle_rows(s, q.planes(), d)) {
        if (t == Truth::Boundary) {
          skipped++;
          continue;
        }
        compared++;
        in += t == Truth::In;
        const bool got = std::binary_search(culled.begin(), culled.end(), row);
        if (got != (t == Truth::In) && bad++ < 3) {
          fprintf(stderr, "  %s, round %d, domain %d, row %d: slot %d, oracle %d\n", name, round, int(d), row,
                  int(got), int(t == Truth::In));
        }
      }
    }
  }
  printf("  %s: %d compared (%d in), %d on a boundary\n", name, compared, in, skipped);
  UT_CHECK(bad == 0 && disagree == 0);
  UT_CHECK(in * 20 >= compared && in * 20 <= compared * 19); /* both answers come up */
  UT_CHECK(skipped * 100 <= compared + skipped);
}

void test_against_oracle()
{
  against_oracle("two triangles", two_triangles(), 200, 21);
  against_oracle("sheet over vertex", sheet_over_vertex(), 200, 22);
  against_oracle("bowtie", bowtie(), 200, 23);
  against_oracle("terrain", terrain(), 40, 24);
}

/* ---- R4: a face without T(f), and one with no shown geometry ---- */

void test_failed_tess()
{
  PickScene s(bowtie());
  const cd::ViewMath view = view_of(above_two());
  uint32_t face = UINT32_MAX;
  s.k().faces.for_each_live([&](uint32_t f) { face = f; });
  UT_CHECK(face != UINT32_MAX);
  UT_CHECK(!sd::FaceShapes<C>(sd::current_faces(s.block()), face).tris);
  /* inside its loop ((0, 0) (1, 2.5) (2, 2) (0, 2)), away from the loop: missed */
  UT_CHECK(region(s, region_over(view, d3(0.2, 1.4, 0), d3(0.35, 1.6, 0)), cd::ElementDomain::Face).empty());
  /* over its side (0, 2) -> (0, 0): found */
  UT_CHECK(region(s, region_over(view, d3(-0.1, 0.9, 0), d3(0.1, 1.1, 0)), cd::ElementDomain::Face) ==
           Rows{int32_t(face)});

  /* two triangles, one face's shown geometry dropped from the cache: never
   * returned, even under a box over everything. The Spatial's copy is
   * swapped for a cache of the complex without that face (its rows stay) */
  PickScene t(two_triangles());
  const uint32_t fa = face_with(t.k(), d3(2, 0, 0), d3(0, 2, 0));
  {
    Complex<C> without = t.k();
    Editor<C> ed(without);
    ed.options().validate = ValidateMode::None;
    UT_CHECK(ed.kill_face(FaceRef(fa)) == EditCode::Ok);
    TessCache<C> tc;
    tc.build(without);
    sd::current_faces(t.block()).tess = tc;
    UT_CHECK(sd::FaceShapes<C>(sd::current_faces(t.block()), fa).box.empty());
  }
  const cd::ViewRegion all = region_over(view, d3(-1, -1, 0), d3(3, 3, 0));
  for (bool cull : {true, false}) {
    const Rows fs = region(t, all, cd::ElementDomain::Face, cull);
    UT_CHECK(fs.size() == 1 && fs[0] != int32_t(fa));
  }
}

/* ---- R5: an invalid view ---- */

void test_invalid_view()
{
  PickScene s(two_triangles());
  cd::ViewMath unset; /* never set: not valid */
  const cd::ViewRegion r = unset.regionFromRect(0, 0, 800, 600);
  for (cd::ElementDomain d : {cd::ElementDomain::Point, cd::ElementDomain::Edge, cd::ElementDomain::Face}) {
    for (bool cull : {true, false}) {
      UT_CHECK(region(s, r, d, cull).empty());
    }
  }
}

/* ---- R6: through pickRegion, on an object at a translated origin ---- */

void test_pick_region()
{
  Rig rig;
  UT_CHECK(cd::registerSceneCommands(rig.rt).ok());
  cd::Result<cd::BlockHandle> scene = cd::newScene(rig.lib, "Scene");
  UT_CHECK(scene.ok());
  rig.ctx.setScene(*scene);
  const d3 origin(1000, -2000, 30);
  /* two triangles, and the bowtie beside them at x + 4 */
  Complex<C> k = build([](Editor<C> &ed) {
    VertRef v[4];
    const double xy[4][2] = {{0, 0}, {2, 0}, {2, 2}, {0, 2}};
    for (int i = 0; i < 4; i++) {
      EXPECT_EDIT(ed, ed.make_vertex(test::fpt<C>(xy[i][0], xy[i][1], 0), test::pid(100 + uint64_t(i)), &v[i]),
                  EditCode::Ok);
    }
    for (int i = 0; i < 4; i++) {
      EXPECT_EDIT(ed, ed.make_edge(v[i], v[(i + 1) % 4]), EditCode::Ok);
    }
    EXPECT_EDIT(ed, ed.make_edge(v[0], v[2]), EditCode::Ok);
    const uint32_t sizes[1] = {3};
    const VertRef a[3] = {v[0], v[1], v[2]}, b[3] = {v[0], v[2], v[3]};
    EXPECT_EDIT(ed, ed.make_face(a, sizes, test::pid(110)), EditCode::Ok);
    EXPECT_EDIT(ed, ed.make_face(b, sizes, test::pid(111)), EditCode::Ok);
    VertRef w[4];
    square(ed, 4, 0, 0, 2, 300, true, w);
    EXPECT_EDIT(ed, ed.set_position(w[1], test::fpt<C>(5, 2.5, 0)), EditCode::Ok);
  });
  k.frame.origin = origin;
  cd::Result<cd::BlockHandle> h = dcc::create_complex_block<C>(rig.lib, "Tile", std::move(k));
  UT_CHECK(h.ok());
  const cd::CommandDef *def = rig.rt.ext<cd::CommandRegistry>().find(dcc::kComplexNewObjectCommand);
  UT_CHECK(def != nullptr);
  if (!h.ok() || !def) {
    return;
  }
  cd::PropertyBag in = def->newInputs();
  UT_CHECK(in.set("data", cd::detail::pointerTo(rig.lib, *h)).ok());
  cd::Result<cd::PropertyBag> out = rig.ex.run(rig.ctx, *def, std::move(in));
  UT_CHECK(out.ok());
  if (!out.ok()) {
    fprintf(stderr, "  %s\n", out.status().message());
    return;
  }
  UT_CHECK(cd::evaluateScene(rig.ctx).ok());
  ComplexBlock<C> &blk = *dcc::complex_block<C>(rig.lib, *h);
  const Complex<C> &kk = blk.complex();

  /* the camera above, in world space: local + origin */
  Cam c;
  c.eye = sd::axpy(origin, 1, d3(3, 1, 8));
  c.target = sd::axpy(origin, 1, d3(3, 1, 0));
  const cd::ViewMath view = view_of(c);
  auto world = [&](double x, double y) { return d3(origin[0] + x, origin[1] + y, origin[2]); };
  auto run = [&](const d3 &lo, const d3 &hi, cd::ElementDomain d) {
    litestl::util::Vector<cd::RegionHit> hits;
    UT_CHECK(cd::pickRegion(rig.ctx, *scene, region_over(view, lo, hi), d, {}, hits).ok());
    return hits;
  };

  /* each domain, around the local vertex (2, 0) */
  const uint32_t v1 = vertex_at(kk, d3(2, 0, 0));
  UT_CHECK(v1 != UINT32_MAX);
  {
    const auto hits = run(world(1.9, -0.1), world(2.1, 0.1), cd::ElementDomain::Point);
    UT_CHECK(hits.size() == 1 && rows_of(hits[0].elements) == Rows{int32_t(v1)});
    UT_CHECK(run(world(1.9, -0.1), world(2.1, 0.1), cd::ElementDomain::Edge).size() == 1);
    const auto fh = run(world(1.9, -0.1), world(2.1, 0.1), cd::ElementDomain::Face);
    UT_CHECK(fh.size() == 1 && fh[0].elements.size() == 1);
  }
  /* object mode: a box over only a face's interior takes the object */
  {
    const auto hits = run(world(1.4, 0.4), world(1.6, 0.6), cd::ElementDomain::None);
    UT_CHECK(hits.size() == 1 && hits[0].elements.size() == 0);
  }
  /* object mode: a box in the bounds that touches nothing (right of the
   * bowtie's side (4, 0) -> (5, 2.5)) doesn't */
  {
    const auto hits = run(world(5.5, 0.7), world(5.7, 0.9), cd::ElementDomain::None);
    UT_CHECK(hits.size() == 0);
  }
}

/* ---- R7: answers follow edits ---- */

void test_freshness()
{
  PickScene s(two_triangles());
  const Complex<C> &k = s.k();
  const cd::ViewMath view = view_of(above_two());
  const uint32_t v1 = vertex_at(k, d3(2, 0, 0));
  const cd::ViewRegion r = region_over(view, d3(1.9, -0.1, 0), d3(2.1, 0.1, 0));
  UT_CHECK(region(s, r, cd::ElementDomain::Point) == Rows{int32_t(v1)});
  edit(s.block(), [&](Editor<C> &ed) { return ed.set_position(VertRef(v1), test::fpt<C>(1.5, 0.25, 0)); });
  UT_CHECK(region(s, r, cd::ElementDomain::Point).empty());
  UT_CHECK(region(s, r, cd::ElementDomain::Face).empty()); /* face A moved off the box too */
  edit(s.block(), [&](Editor<C> &ed) { return ed.set_position(VertRef(v1), test::fpt<C>(2, 0, 0)); });
  UT_CHECK(region(s, r, cd::ElementDomain::Point) == Rows{int32_t(v1)});
  UT_CHECK(region(s, r, cd::ElementDomain::Face).size() == 1);
}

} // namespace

int main()
{
  test_each_domain();
  test_shape_cases();
  test_shapes();
  test_against_oracle();
  test_failed_tess();
  test_invalid_view();
  test_pick_region();
  test_freshness();
  return ut_test_end();
}
