/* Automatic charts of a mesh that was turned by its corners (topo/flat_enough.h; plan 2026-12-27-bent-faces, stage 1). The
 * faces are then flat only except for rounding, and the charts have to be the ones of the mesh before the turn: a box gets one
 * for each side, not one for each pair that a bent face could join. */

#include "support/turned.h"
#include "support/uv_mesh.h"
#include "ubertopo/uv/seam_pipeline.h"

#include <cstdio>
#include <string_view>

using namespace ubertopo;
using ops_test::Lists;
using ops_test::Turn;
using ops_test::V3;
using ops_test::between;

namespace {

struct Charts {
  uint32_t charts = 0, planar = 0, marked = 0;
};

Charts charts_of(const Lists &l)
{
  test::UvTestMesh m;
  for (const V3 &p : l.points) {
    m.vertex(p[0], p[1], p[2]);
  }
  for (const ops_test::Face &f : l.faces) {
    const uint32_t size = uint32_t(f.size());
    m.polygon({f.data(), f.size()}, {&size, 1});
  }
  m.layout("main");
  topo::Complex<double> k;
  test::UvBuildReport br;
  Charts out;
  UT_CHECK(test::build_complex(m, k, br));
  topo::TessCache<double> tc;
  tc.build(k);
  uv::AutoOptions o;
  o.mode = uv::ChartingMode::Auto;
  uv::SeamResult r;
  uv::AutoChartReport ar;
  UT_CHECK(uv::unwrap_auto(k, "main", tc, o, r, &ar) == uv::ChartBuildCode::Ok);
  UT_CHECK(r.report.inconsistent == 0 && r.report.uncovered == 0);
  out.charts = r.charts.chart_count();
  out.planar = r.report.planar;
  out.marked = ops_test::marked(k);
  return out;
}

/* @p corners in the plane z = 0, counterclockwise, made @p high */
Lists prism(const std::vector<std::array<double, 2>> &corners, double high)
{
  Lists l;
  ops_test::Face low, top;
  for (const auto &c : corners) {
    low.push_back(l.add({c[0], c[1], 0}));
    top.push_back(l.add({c[0], c[1], high}));
  }
  for (size_t i = 0; i < corners.size(); i++) {
    const size_t j = (i + 1) % corners.size();
    l.faces.push_back({low[i], low[j], top[j], top[i]});
  }
  l.faces.push_back(top);
  std::reverse(low.begin(), low.end());
  l.faces.push_back(low);
  return l;
}

void test_turned()
{
  std::vector<std::array<double, 2>> round;
  for (int i = 0; i < 24; i++) {
    const double a = 2 * 3.14159265358979323846 * i / 24;
    round.push_back({2 * std::cos(a), 2 * std::sin(a)});
  }
  struct Shape {
    const char *name;
    Lists mesh;
    uint32_t charts;
  };
  std::vector<Shape> shapes;
  shapes.push_back({"box", prism({{0, 0}, {4, 0}, {4, 3}, {0, 3}}, 2), 6});
  shapes.push_back({"U", prism({{0, 0}, {5, 0}, {5, 4}, {4, 4}, {4, 1}, {1, 1}, {1, 4}, {0, 4}}, 2), 10});
  shapes.push_back({"cylinder", prism(round, 3), 4});
  std::mt19937 rng(61);
  for (const Shape &s : shapes) {
    const Charts still = charts_of(s.mesh);
    uint32_t marked = 0;
    printf("  %s: %u charts, %u planar\n", s.name, still.charts, still.planar);
    UT_CHECK(still.charts == s.charts);
    for (int i = 0; i < 40; i++) {
      const Charts turned = charts_of(ops_test::random_turn(rng, i % 2 ? 1000 : 0)(s.mesh));
      UT_CHECK(turned.charts == still.charts && turned.planar == still.planar);
      marked += turned.marked;
    }
    UT_CHECK(marked > 40);
  }
}

/* a box whose corners are off by a little more than rounding */
void test_noise()
{
  std::mt19937 rng(62);
  for (int i = 0; i < 40; i++) {
    Lists l = prism({{0, 0}, {4, 0}, {4, 3}, {0, 3}}, 2);
    for (V3 &p : l.points) {
      for (double &x : p) {
        x += between(rng, -1e-12, 1e-12);
      }
    }
    const Charts c = charts_of(l);
    UT_CHECK(c.marked > 0 && c.charts == 6 && c.planar == 6);
  }
}

} // namespace

int main()
{
  test_turned();
  test_noise();
  return ut_test_end();
}
