#pragma once

/* Helpers shared by the UV layout tests (test_uv_layout.cc,
 * test_uv_layout_edit.cc): bit-exact UV comparison, the two linear layouts
 * of the editing tests and the two-quad mesh they run on. */

#include <bit>
#include <cmath>
#include <cstring>
#include <limits>
#include <string_view>
#include <type_traits>

#include "litestl/math/vector.h"
#include "ubertopo/topo/validate.h"
#include "ubertopo/uv/layout.h"
#include "uv_mesh.h"
#include "../ut_test.h"

namespace ubertopo::test::uvt {

using litestl::math::double3;
using litestl::math::float2;
using namespace ubertopo::topo;

inline constexpr float kNaN = std::numeric_limits<float>::quiet_NaN();
inline constexpr float kInf = std::numeric_limits<float>::infinity();

inline bool same_bits(const float2 &a, const float2 &b)
{
  return std::memcmp(&a, &b, sizeof(float2)) == 0;
}

inline float bits_float(uint32_t b)
{
  return std::bit_cast<float>(b);
}

/* a pair of NaNs with non-canonical payloads (one negative): a fault */
inline float2 payload_nan()
{
  return float2(bits_float(0xFFC00001u), bits_float(0x7FC12345u));
}

template <geom::CoordType C> geom::Point<C> point(double x, double y, double z)
{
  geom::Point<C> p;
  const bool ok = uv_mesh_detail::to_point<C>(double3(x, y, z), geom::TileFrame{}, p);
  UT_CHECK(ok);
  return p;
}

template <geom::CoordType C> double3 world(const Complex<C> &k, VertRef v)
{
  if constexpr (std::is_same_v<C, geom::Lattice>) {
    return k.frame.to_local(k.pos(v));
  }
  else {
    return geom::to_double3<C>(k.pos(v));
  }
}

template <geom::CoordType C> bool valid_global(const Complex<C> &k)
{
  const ValidationReport r = validate(k, ValidateLevel::Global);
  if (!r.ok()) {
    r.print(stderr);
  }
  return r.ok();
}

template <geom::CoordType C> EdgeRef edge_between(const Complex<C> &k, VertRef a, VertRef b)
{
  EdgeRef out;
  k.for_each_edge_at(a, [&](EdgeRef e) {
    const auto vs = k.edge_verts(e);
    if ((vs[0] == a && vs[1] == b) || (vs[0] == b && vs[1] == a)) {
      out = e;
    }
  });
  return out;
}

/* the two layouts of the editing tests: linear maps of the position */
inline float2 uv_main(const double3 &p)
{
  return float2(float(p[0] * 0.5), float(p[1]));
}
inline float2 uv_alt(const double3 &p)
{
  return float2(float(p[1]), float(p[0]));
}

/* two unit quads side by side in z = 0; position (x, y) has index 3y + x */
inline UvTestMesh two_quads()
{
  UvTestMesh m;
  for (int y = 0; y < 2; y++) {
    for (int x = 0; x < 3; x++) {
      m.vertex(x, y, 0);
    }
  }
  m.polygon({{0, 1, 4, 3}});
  m.polygon({{1, 2, 5, 4}});
  return m;
}

template <typename F> UvTestLayout &linear_layout(UvTestMesh &m, std::string_view name, F &&f)
{
  UvTestLayout &l = m.layout(name);
  for (uint32_t c = 0; c < m.corner_count(); c++) {
    l.uv[int(c)] = f(m.positions[int(m.corner_vert[int(c)])]);
  }
  return l;
}

} // namespace ubertopo::test::uvt
