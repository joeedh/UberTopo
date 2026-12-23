/* ops/primitives: a box and prisms of 3, 1,000 and 10,000 sides as arrays,
 * built and valid (the big prism at the Combinatorial level), every face
 * exactly planar (forgedcc's script geometry plan, stage 6). No coredcc. */

#include "ubertopo/ops/primitives.h"

#include "support/ops_fixture.h"

#include <chrono>
#include <cmath>

using namespace ubertopo;
using ops_test::Made;

namespace {

bool all_planar(const topo::Complex<double> &k)
{
  bool ok = true;
  k.faces.for_each_live([&](uint32_t f) { ok = ok && k.face_proj_axis(topo::FaceRef(f)) < 0; });
  return ok;
}

void test_box()
{
  const ops::MeshArrays a = ops::box_arrays(2, 3, 5);
  UT_CHECK(a.vertex_count() == 8 && a.face_count() == 6);
  Made m(a, "box");
  UT_CHECK(m.ok && m.report.ok());
  topo::Editor<double> ed(m.k, &m.j);
  UT_CHECK(m.valid(ed) && all_planar(m.k));
  UT_CHECK(m.live(topo::Grp::Verts) == 8 && m.live(topo::Grp::Edges) == 12 && m.live(topo::Grp::Faces) == 6);
  /* from the origin to the size */
  double hi[3] = {0, 0, 0};
  m.k.verts.for_each_live([&](uint32_t v) {
    for (int i = 0; i < 3; i++) {
      hi[i] = std::max(hi[i], m.k.pos(topo::VertRef(v))[i]);
    }
  });
  UT_CHECK(hi[0] == 2 && hi[1] == 3 && hi[2] == 5);
  UT_CHECK(m.face_on(2, 5) && m.face_on(0, 0) && m.face_on(1, 3));
}

/* Global validation is quadratic in a face's corners (32 s for the 10,000-gon
 * caps here, 0.5 s for 1,000), so the big prism is checked combinatorially;
 * the Builder has checked its faces' planarity either way. */
void test_prism(int sides, topo::ValidateLevel level)
{
  const auto t0 = std::chrono::steady_clock::now();
  const ops::MeshArrays a = ops::prism_arrays(sides, 1.5, 2);
  UT_CHECK(a.vertex_count() == size_t(2 * sides) && a.face_count() == size_t(sides + 2));
  Made m(a, "prism");
  UT_CHECK(m.ok && m.report.ok());
  if (!m.ok) {
    return;
  }
  const topo::ValidationReport v = topo::validate(m.k, level);
  UT_CHECK(v.ok() && all_planar(m.k));
  UT_CHECK(m.live(topo::Grp::Edges) == uint32_t(3 * sides) && m.live(topo::Grp::Faces) == uint32_t(sides + 2));
  const topo::FaceRef top = m.face_on(2, 2), bottom = m.face_on(2, 0);
  UT_CHECK(top && bottom);
  /* corner 0 on the x axis, every corner on the circle */
  bool round = true;
  m.k.verts.for_each_live([&](uint32_t v) {
    const auto p = m.k.pos(topo::VertRef(v));
    round = round && std::fabs(std::hypot(p[0], p[1]) - 1.5) < 1e-12;
  });
  UT_CHECK(round);
  const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
  printf("  prism of %d sides: %.1f ms\n", sides, ms);
}

} // namespace

int main()
{
  test_box();
  test_prism(3, topo::ValidateLevel::Global);
  test_prism(1000, topo::ValidateLevel::Global);
  test_prism(10000, topo::ValidateLevel::Combinatorial);
  return ut_test_end();
}
