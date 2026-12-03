/* Shape builders shared by the case generators (shapes.h). */

#include "shapes.h"

#include "litestl/math/detmath.h"
#include "litestl/util/set.h"

namespace ubertopo::test::uvcases {

namespace detmath = litestl::math::detmath;

void turn(int64_t num, int64_t den, double &s, double &c)
{
  /* reduce to [0, den) and take the exact quarter turns apart */
  int64_t n = num % den;
  if (n < 0) {
    n += den;
  }
  if (4 * n == 0) {
    s = 0.0;
    c = 1.0;
    return;
  }
  if (4 * n == den) {
    s = 1.0;
    c = 0.0;
    return;
  }
  if (2 * n == den) {
    s = 0.0;
    c = -1.0;
    return;
  }
  if (4 * n == 3 * den) {
    s = -1.0;
    c = 0.0;
    return;
  }
  constexpr double kTwoPi = 6.283185307179586476925286766559;
  detmath::sincos(kTwoPi * double(n) / double(den), &s, &c);
}

GridIdx flat_grid(UvTestMesh &m, uint32_t nx, uint32_t ny, double x0, double y0, double step, Tri tri)
{
  return grid(
      m, nx, ny, [&](uint32_t x, uint32_t y) { return double3(x0 + step * x, y0 + step * y, 0.0); }, tri);
}

uint32_t Pts::operator()(double x, double y, double z)
{
  for (uint32_t i = first; i < uint32_t(m.positions.size()); i++) {
    const double3 &p = m.positions[int(i)];
    if (p[0] == x && p[1] == y && p[2] == z) {
      return i;
    }
  }
  return m.vertex(x, y, z);
}

/* ---- revolution ---- */

RevIdx revolve(UvTestMesh &m, std::span<const double2> profile, uint32_t nu)
{
  RevIdx r;
  r.nu = nu;
  util::Vector<double, 64> sn, cs;
  for (uint32_t i = 0; i < nu; i++) {
    double s, c;
    turn(i, nu, s, c);
    sn.append(s);
    cs.append(c);
  }
  for (const double2 &p : profile) {
    r.ring.append(uint32_t(m.positions.size()));
    if (p[0] == 0.0) {
      r.pole.append(1);
      m.vertex(0.0, 0.0, p[1]);
      continue;
    }
    r.pole.append(0);
    for (uint32_t i = 0; i < nu; i++) {
      m.vertex(p[0] * cs[int(i)], p[0] * sn[int(i)], p[1]);
    }
  }
  for (uint32_t j = 0; j + 1 < r.rings(); j++) {
    r.band_poly.append(uint32_t(m.polygons.size()));
    for (uint32_t i = 0; i < nu; i++) {
      const uint32_t a = r.v(j, i), b = r.v(j, i + 1), c = r.v(j + 1, i + 1), d = r.v(j + 1, i);
      if (r.pole[int(j)]) {
        m.polygon({{a, c, d}});
      }
      else if (r.pole[int(j + 1)]) {
        m.polygon({{a, b, c}});
      }
      else {
        m.polygon({{a, b, c, d}});
      }
    }
  }
  return r;
}

void meridian_seam(const RevIdx &r, UvTestLayout &l, uint32_t j0, uint32_t j1)
{
  for (uint32_t j = j0; j < j1; j++) {
    l.seams.append({r.v(j, 0), r.v(j + 1, 0)});
  }
}

void sphere_profile(uint32_t nv, double radius, util::Vector<double2> &out)
{
  out.clear();
  /* polar angle pi (j / nv) from the south pole: (sin, -cos) is a half turn
   * of 2 nv steps */
  for (uint32_t j = 0; j <= nv; j++) {
    double s, c;
    turn(j, 2 * nv, s, c);
    out.append(double2(j == 0 || j == nv ? 0.0 : radius * s, -radius * c));
  }
}

/* ---- torus ---- */

TorusIdx torus(UvTestMesh &m, double R, double r, uint32_t nu, uint32_t nv)
{
  return torus(m, R, r, nu, nv, [](uint32_t, uint32_t) { return false; });
}

void torus_meridian_seam(const TorusIdx &t, UvTestLayout &l, uint32_t i)
{
  for (uint32_t j = 0; j < t.nv; j++) {
    l.seams.append({t.v(i, j), t.v(i, j + 1)});
  }
}

void torus_longitude_seam(const TorusIdx &t, UvTestLayout &l, uint32_t j)
{
  for (uint32_t i = 0; i < t.nu; i++) {
    l.seams.append({t.v(i, j), t.v(i + 1, j)});
  }
}

/* ---- voxels ---- */

namespace {

uint64_t pack3(int64_t x, int64_t y, int64_t z)
{
  constexpr int64_t kOff = int64_t(1) << 20;
  return (uint64_t(x + kOff) << 42) | (uint64_t(y + kOff) << 21) | uint64_t(z + kOff);
}

uint64_t edge_key(uint32_t a, uint32_t b)
{
  return a < b ? (uint64_t(a) << 32) | b : (uint64_t(b) << 32) | a;
}

} // namespace

uint32_t voxels(UvTestMesh &m, std::span<const std::array<int32_t, 3>> cells, double scale,
                util::Vector<uint8_t> *dir_out)
{
  util::Set<uint64_t> filled;
  for (const auto &c : cells) {
    filled.add(pack3(c[0], c[1], c[2]));
  }
  util::Map<uint64_t, uint32_t> corner;
  auto vert = [&](int64_t x, int64_t y, int64_t z) {
    const uint64_t key = pack3(x, y, z);
    if (const uint32_t *v = corner.lookup_ptr(key)) {
      return *v;
    }
    const uint32_t v = m.vertex(scale * double(x), scale * double(y), scale * double(z));
    corner.add(key, v);
    return v;
  };
  /* per direction: the neighbour offset, the face's corner offset and its
   * two edge axes, with a x b pointing outward */
  struct Dir {
    int n[3], o[3], a[3], b[3];
  };
  static const Dir dirs[6] = {
      {{1, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}},   /* +x */
      {{-1, 0, 0}, {0, 0, 0}, {0, 0, 1}, {0, 1, 0}},  /* -x */
      {{0, 1, 0}, {0, 1, 0}, {0, 0, 1}, {1, 0, 0}},   /* +y */
      {{0, -1, 0}, {0, 0, 0}, {1, 0, 0}, {0, 0, 1}},  /* -y */
      {{0, 0, 1}, {0, 0, 1}, {1, 0, 0}, {0, 1, 0}},   /* +z */
      {{0, 0, -1}, {0, 0, 0}, {0, 1, 0}, {1, 0, 0}},  /* -z */
  };
  const uint32_t first = uint32_t(m.polygons.size());
  for (const auto &c : cells) {
    for (uint8_t d = 0; d < 6; d++) {
      const Dir &D = dirs[d];
      if (filled.contains(pack3(c[0] + D.n[0], c[1] + D.n[1], c[2] + D.n[2]))) {
        continue;
      }
      const int64_t x = c[0] + D.o[0], y = c[1] + D.o[1], z = c[2] + D.o[2];
      const uint32_t q0 = vert(x, y, z);
      const uint32_t q1 = vert(x + D.a[0], y + D.a[1], z + D.a[2]);
      const uint32_t q2 = vert(x + D.a[0] + D.b[0], y + D.a[1] + D.b[1], z + D.a[2] + D.b[2]);
      const uint32_t q3 = vert(x + D.b[0], y + D.b[1], z + D.b[2]);
      m.polygon({{q0, q1, q2, q3}});
      if (dir_out) {
        dir_out->append(d);
      }
    }
  }
  return first;
}

uint32_t massing(UvTestMesh &m, util::Vector<uint8_t> *dir_out)
{
  util::Vector<std::array<int32_t, 3>, 16> cells;
  for (int32_t y = 0; y < 3; y++) {
    for (int32_t x = 0; x < 4; x++) {
      cells.append({x, y, 0});
    }
  }
  cells.append({1, 1, 1});
  cells.append({1, 1, 2});
  return voxels(m, std::span<const std::array<int32_t, 3>>(cells.data(), cells.size()), 3.0, dir_out);
}

/* ---- seams ---- */

namespace {

template <typename F> void for_each_loop_edge(const UvTestMesh &m, F &&f)
{
  for (uint32_t p = 0; p < uint32_t(m.polygons.size()); p++) {
    const UvTestPolygon &poly = m.polygons[int(p)];
    for (uint32_t l = poly.first_loop; l < poly.first_loop + poly.loop_count; l++) {
      const uint32_t b = m.loop_start[int(l)], e = m.loop_start[int(l + 1)];
      for (uint32_t c = b; c < e; c++) {
        f(p, m.corner_vert[int(c)], m.corner_vert[int(c + 1 < e ? c + 1 : b)]);
      }
    }
  }
}

} // namespace

void all_seams(const UvTestMesh &m, UvTestLayout &l)
{
  util::Set<uint64_t> seen;
  for_each_loop_edge(m, [&](uint32_t, uint32_t a, uint32_t b) {
    if (seen.add(edge_key(a, b))) {
      l.seams.append({a, b});
    }
  });
}

void seams_between(const UvTestMesh &m, UvTestLayout &l, std::span<const uint32_t> label)
{
  struct Use {
    uint32_t first_poly, count;
    uint32_t a, b;
  };
  util::Map<uint64_t, uint32_t> at; /* edge -> index into uses */
  util::Vector<Use> uses;
  util::Vector<uint32_t> second;
  for_each_loop_edge(m, [&](uint32_t p, uint32_t a, uint32_t b) {
    const uint64_t key = edge_key(a, b);
    if (const uint32_t *i = at.lookup_ptr(key)) {
      Use &u = uses[int(*i)];
      if (u.count == 1) {
        second[int(*i)] = p;
      }
      u.count++;
      return;
    }
    at.add(key, uint32_t(uses.size()));
    uses.append({p, 1, a, b});
    second.append(kNone);
  });
  for (int i = 0; i < uses.size(); i++) {
    const Use &u = uses[i];
    if (u.count == 2 && label[int(u.first_poly)] != label[int(second[i])]) {
      l.seams.append({u.a, u.b});
    }
  }
}

/* ---- UVs and pins ---- */

void corners_at(const UvTestMesh &m, uint32_t v, util::Vector<uint32_t, 8> &out)
{
  out.clear();
  for (uint32_t c = 0; c < m.corner_count(); c++) {
    if (m.corner_vert[int(c)] == v) {
      out.append(c);
    }
  }
}

void pin_vertex(UvTestMesh &m, uint32_t li, uint32_t v)
{
  UvTestLayout &l = m.layouts[int(li)];
  if (l.pin.size() != m.corner_count()) {
    l.pin.resize(int(m.corner_count()));
    for (int i = 0; i < l.pin.size(); i++) {
      l.pin[i] = 0;
    }
  }
  for (uint32_t c = 0; c < m.corner_count(); c++) {
    if (m.corner_vert[int(c)] == v) {
      l.pin[int(c)] = 1;
    }
  }
}

/* ---- polygons ---- */

void reverse_polygon(UvTestMesh &m, uint32_t p)
{
  const UvTestPolygon &poly = m.polygons[int(p)];
  for (uint32_t l = poly.first_loop; l < poly.first_loop + poly.loop_count; l++) {
    uint32_t b = m.loop_start[int(l)], e = m.loop_start[int(l + 1)] - 1;
    while (b < e) {
      const uint32_t t = m.corner_vert[int(b)];
      m.corner_vert[int(b)] = m.corner_vert[int(e)];
      m.corner_vert[int(e)] = t;
      b++;
      e--;
    }
  }
}

double3 centroid(const UvTestMesh &m, uint32_t p)
{
  const UvTestPolygon &poly = m.polygons[int(p)];
  const uint32_t b = m.loop_start[int(poly.first_loop)], e = m.loop_start[int(poly.first_loop + 1)];
  double3 s(0.0, 0.0, 0.0);
  for (uint32_t c = b; c < e; c++) {
    const double3 &q = m.positions[int(m.corner_vert[int(c)])];
    s = double3(s[0] + q[0], s[1] + q[1], s[2] + q[2]);
  }
  const double n = double(e - b);
  return double3(s[0] / n, s[1] / n, s[2] / n);
}

uint32_t find_position(const UvTestMesh &m, const double3 &p)
{
  for (uint32_t i = 0; i < uint32_t(m.positions.size()); i++) {
    const double3 &q = m.positions[int(i)];
    if (q[0] == p[0] && q[1] == p[1] && q[2] == p[2]) {
      return i;
    }
  }
  return kNone;
}

uint32_t polygon_at(const UvTestMesh &m, const double3 &c)
{
  for (uint32_t p = 0; p < uint32_t(m.polygons.size()); p++) {
    const double3 q = centroid(m, p);
    if (q[0] == c[0] && q[1] == c[1] && q[2] == c[2]) {
      return p;
    }
  }
  return kNone;
}

/* ---- expectations ---- */

ChartExpect &expect_charts(CaseOut &o, uint32_t li, int32_t charts, uv::ChartMode mode)
{
  ChartExpect e;
  e.layout = li;
  e.opt.mode = mode;
  e.charts = charts;
  o.charts.append(std::move(e));
  return o.charts[o.charts.size() - 1];
}

void expect_one_chart(CaseOut &o, const ChartTopo &t)
{
  ChartExpect &e = expect_charts(o, 0, 1);
  e.topo.append(t);
}

} // namespace ubertopo::test::uvcases
