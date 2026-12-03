#pragma once

/* Shape builders and helpers shared by the case generators (cases_*.cc).
 *
 * Every builder appends to a UvTestMesh and returns the indices it made, so
 * a case can name positions and polygons. Angles go through detmath
 * (turn()), so positions are the same bits on every platform (P1). Quads
 * whose corners aren't exactly coplanar become projected faces, which
 * build_complex allows; where a case needs planar quads it builds them so
 * (a translate of an edge, or a plane z = a x with dyadic values). */

#include <array>
#include <cstdint>
#include <span>

#include "../../support/splitmix64.h"
#include "litestl/util/map.h"
#include "litestl/util/vector.h"
#include "registry.h"

namespace ubertopo::test::uvcases {

namespace util = litestl::util;
using litestl::math::double2;
using litestl::math::double3;
using litestl::math::float2;
using litestl::test::SplitMix64;

inline constexpr uint32_t kNone = 0xffffffffu;

/** sin and cos of the angle 2 pi @p num / @p den, through detmath. Exact at
 * multiples of a quarter turn. */
void turn(int64_t num, int64_t den, double &s, double &c);

/* ---- grids ---- */

enum class Tri : uint8_t {
  Quads,  /* one quad per cell */
  Diag,   /* two triangles per cell, split from (i, j) to (i + 1, j + 1) */
  Alt,    /* split alternately, so diagonals meet in X patterns */
  Random, /* a random diagonal per cell (needs an rng) */
};

/** An (nx + 1) x (ny + 1) grid of positions and its cells. Position (x, y)
 * is base + y (nx + 1) + x; cell (i, j)'s polygons start at cell_poly[j nx + i]
 * (kNone if skipped), one per quad or two per split cell. */
struct GridIdx {
  uint32_t base = 0, nx = 0, ny = 0;
  util::Vector<uint32_t> cell_poly;
  uint32_t v(uint32_t x, uint32_t y) const
  {
    return base + y * (nx + 1) + x;
  }
  uint32_t cell(uint32_t i, uint32_t j) const
  {
    return cell_poly[int(j * nx + i)];
  }
};

/** A grid with positions pos(x, y) for x in [0, nx], y in [0, ny], each cell
 * wound counter-clockwise in (x, y), unless skip(i, j). */
template <typename Pos, typename Skip>
GridIdx grid(UvTestMesh &m, uint32_t nx, uint32_t ny, Pos &&pos, Tri tri, SplitMix64 *rng, Skip &&skip)
{
  GridIdx g;
  g.base = uint32_t(m.positions.size());
  g.nx = nx;
  g.ny = ny;
  for (uint32_t y = 0; y <= ny; y++) {
    for (uint32_t x = 0; x <= nx; x++) {
      m.vertex(pos(x, y));
    }
  }
  for (uint32_t j = 0; j < ny; j++) {
    for (uint32_t i = 0; i < nx; i++) {
      if (skip(i, j)) {
        g.cell_poly.append(kNone);
        continue;
      }
      const uint32_t a = g.v(i, j), b = g.v(i + 1, j), c = g.v(i + 1, j + 1), d = g.v(i, j + 1);
      bool main = true; /* split along a-c */
      switch (tri) {
        case Tri::Quads:
          g.cell_poly.append(m.polygon({{a, b, c, d}}));
          continue;
        case Tri::Diag:
          break;
        case Tri::Alt:
          main = ((i + j) & 1) == 0;
          break;
        case Tri::Random:
          main = rng->coin();
          break;
      }
      if (main) {
        g.cell_poly.append(m.polygon({{a, b, c}}));
        m.polygon({{a, c, d}});
      }
      else {
        g.cell_poly.append(m.polygon({{a, b, d}}));
        m.polygon({{b, c, d}});
      }
    }
  }
  return g;
}
template <typename Pos> GridIdx grid(UvTestMesh &m, uint32_t nx, uint32_t ny, Pos &&pos, Tri tri = Tri::Quads,
                                     SplitMix64 *rng = nullptr)
{
  return grid(m, nx, ny, pos, tri, rng, [](uint32_t, uint32_t) { return false; });
}
/** A flat grid in z = 0 with unit cells from (x0, y0). */
GridIdx flat_grid(UvTestMesh &m, uint32_t nx, uint32_t ny, double x0 = 0.0, double y0 = 0.0, double step = 1.0,
                  Tri tri = Tri::Quads);

/** Positions by value: asking for a point twice gives one position. A linear
 * search, for hand-built cases of a few hundred points. */
struct Pts {
  UvTestMesh &m;
  uint32_t first = 0;
  explicit Pts(UvTestMesh &mesh) : m(mesh), first(uint32_t(mesh.positions.size())) {}
  uint32_t operator()(double x, double y, double z = 0.0);
};

/* ---- surfaces of revolution ---- */

/** Rings of a surface of revolution about z, from a profile of (rho, z)
 * pairs, bottom to top. A profile point with rho exactly 0 is a pole: one
 * position, joined to its neighbour ring by a fan of triangles. Ring i's
 * points are at angle 2 pi i / nu. Faces wind with their normal pointing
 * away from the axis on a profile going up. */
struct RevIdx {
  uint32_t nu = 0;
  util::Vector<uint32_t> ring; /* first position of each ring, or the pole's */
  util::Vector<uint8_t> pole;
  util::Vector<uint32_t> band_poly; /* first polygon of each band (ring j to j + 1) */
  uint32_t v(uint32_t j, uint32_t i) const
  {
    return pole[int(j)] ? ring[int(j)] : ring[int(j)] + i % nu;
  }
  uint32_t rings() const
  {
    return uint32_t(ring.size());
  }
  /** The polygon of band j at segment i. */
  uint32_t poly(uint32_t j, uint32_t i) const
  {
    return band_poly[int(j)] + i % nu;
  }
};
RevIdx revolve(UvTestMesh &m, std::span<const double2> profile, uint32_t nu);
/** Seams along the meridian at angle 0, from ring j0 to ring j1. */
void meridian_seam(const RevIdx &r, UvTestLayout &l, uint32_t j0, uint32_t j1);
/** A unit-radius lat-long sphere profile with nv bands (poles at both ends),
 * scaled by @p radius. */
void sphere_profile(uint32_t nv, double radius, util::Vector<double2> &out);

/* ---- torus ---- */

/** A torus about z: nu segments around the axis, nv around the tube.
 * Position (i, j) is base + (j mod nv) nu + (i mod nu); quad (i, j) is
 * first_poly + j nu + i. */
struct TorusIdx {
  uint32_t base = 0, nu = 0, nv = 0, first_poly = 0;
  uint32_t v(uint32_t i, uint32_t j) const
  {
    return base + (j % nv) * nu + (i % nu);
  }
  uint32_t poly(uint32_t i, uint32_t j) const
  {
    return first_poly + (j % nv) * nu + (i % nu);
  }
};
/** @p skip(i, j) leaves quad (i, j) out; poly() then holds only for the
 * quads before the first one skipped. */
template <typename Skip> TorusIdx torus(UvTestMesh &m, double R, double r, uint32_t nu, uint32_t nv, Skip &&skip);
TorusIdx torus(UvTestMesh &m, double R, double r, uint32_t nu, uint32_t nv);
/** The loop around the tube at segment i (a meridian). */
void torus_meridian_seam(const TorusIdx &t, UvTestLayout &l, uint32_t i);
/** The loop around the axis at tube angle j (a longitude). */
void torus_longitude_seam(const TorusIdx &t, UvTestLayout &l, uint32_t j);

/* ---- voxel surfaces ---- */

/** The boundary of a set of unit cubes, scaled by @p scale: one quad per
 * cube face with no cube beyond it, wound outward, positions shared by
 * integer corner. Faces come in cell order, then +x, -x, +y, -y, +z, -z.
 * Returns the first polygon; @p dir_out (if given) gets each face's
 * direction (0..5 in that order). The cells must make a manifold surface
 * (no two cubes touching at an edge or corner only). */
uint32_t voxels(UvTestMesh &m, std::span<const std::array<int32_t, 3>> cells, double scale,
                util::Vector<uint8_t> *dir_out = nullptr);

/** A building massing model: a 4 x 3 block of 3 m cubes with a two-storey
 * tower on cell (1, 1). Closed, genus 0. Returns the first polygon;
 * @p dir_out as in voxels(). */
uint32_t massing(UvTestMesh &m, util::Vector<uint8_t> *dir_out = nullptr);

/* ---- seams ---- */

/** Marks every loop edge of every polygon as a seam, once. */
void all_seams(const UvTestMesh &m, UvTestLayout &l);
/** Marks each edge whose two polygons have different @p label (one per
 * polygon). Edges used once or more than twice are left alone. */
void seams_between(const UvTestMesh &m, UvTestLayout &l, std::span<const uint32_t> label);

/* ---- UVs and pins ---- */

/** Sets every corner's UV of layout @p li to uv(position). */
template <typename F> void set_uvs(UvTestMesh &m, uint32_t li, F &&uv)
{
  UvTestLayout &l = m.layouts[int(li)];
  l.uv.resize(int(m.corner_count()));
  for (uint32_t c = 0; c < m.corner_count(); c++) {
    l.uv[int(c)] = uv(m.positions[int(m.corner_vert[int(c)])]);
  }
}
/** Pins every corner of layout @p li at position @p v. */
void pin_vertex(UvTestMesh &m, uint32_t li, uint32_t v);
/** The corners at position @p v, in corner order. */
void corners_at(const UvTestMesh &m, uint32_t v, util::Vector<uint32_t, 8> &out);

/* ---- polygons ---- */

/** Reverses every loop of polygon @p p (its front flips). */
void reverse_polygon(UvTestMesh &m, uint32_t p);
/** The mean of polygon @p p's outer-loop positions. */
double3 centroid(const UvTestMesh &m, uint32_t p);
/** The first position equal to @p p, or kNone. */
uint32_t find_position(const UvTestMesh &m, const double3 &p);
/** The first polygon whose centroid is @p c (exactly), or kNone. */
uint32_t polygon_at(const UvTestMesh &m, const double3 &c);

/* ---- expectations ---- */

/** Adds a ChartExpect for layout @p li in @p mode. */
ChartExpect &expect_charts(CaseOut &o, uint32_t li, int32_t charts, uv::ChartMode mode = uv::ChartMode::Seams);
inline ChartTopo topo_of(uint32_t poly, uv::ChartClass cls, int32_t chi, uint32_t b, int32_t g)
{
  ChartTopo t;
  t.poly = poly;
  t.cls = cls;
  t.chi = chi;
  t.b = b;
  t.g = g;
  return t;
}
inline ChartTopo disk(uint32_t poly)
{
  return topo_of(poly, uv::ChartClass::Disk, 1, 1, 0);
}
inline ChartTopo closed(uint32_t poly)
{
  return topo_of(poly, uv::ChartClass::Closed, 2, 0, 0);
}
/** A disk with @p holes holes. */
inline ChartTopo holed(uint32_t poly, uint32_t holes)
{
  return topo_of(poly, uv::ChartClass::DiskWithHoles, 1 - int32_t(holes), 1 + holes, 0);
}
/** An orientable chart of genus @p g with @p b boundary loops. */
inline ChartTopo handles(uint32_t poly, int32_t g, uint32_t b)
{
  return topo_of(poly, uv::ChartClass::Handles, 2 - 2 * g - int32_t(b), b, g);
}
/** One chart of the whole mesh in layout 0, Seams mode, with topology @p t. */
void expect_one_chart(CaseOut &o, const ChartTopo &t);

/** Narrows the coordinate types to @p bits if @p cond. */
inline void only_if(CaseOut &o, bool cond, uint8_t bits)
{
  if (cond) {
    o.coords &= bits;
  }
}

/* ---- template definitions ---- */

template <typename Skip> TorusIdx torus(UvTestMesh &m, double R, double r, uint32_t nu, uint32_t nv, Skip &&skip)
{
  TorusIdx t;
  t.base = uint32_t(m.positions.size());
  t.nu = nu;
  t.nv = nv;
  for (uint32_t j = 0; j < nv; j++) {
    double sv, cv;
    turn(j, nv, sv, cv);
    for (uint32_t i = 0; i < nu; i++) {
      double su, cu;
      turn(i, nu, su, cu);
      m.vertex((R + r * cv) * cu, (R + r * cv) * su, r * sv);
    }
  }
  t.first_poly = uint32_t(m.polygons.size());
  for (uint32_t j = 0; j < nv; j++) {
    for (uint32_t i = 0; i < nu; i++) {
      if (!skip(i, j)) {
        m.polygon({{t.v(i, j), t.v(i + 1, j), t.v(i + 1, j + 1), t.v(i, j + 1)}});
      }
    }
  }
  return t;
}

} // namespace ubertopo::test::uvcases
