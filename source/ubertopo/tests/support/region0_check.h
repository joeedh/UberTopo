#pragma once

/* Region 0 through a grid against region 0 about all its sides. */

#include "splitmix64.h"
#include "topo_fixtures.h"
#include "ubertopo/topo/face_grid.h"
#include "ubertopo/topo/side_winding.h"
#include "ubertopo/topo/validate_detail.h"

namespace ubertopo::test {

/** Compares them at @p n points given by next(), with grids of the cells
 * @p cells (0: build()'s own). Returns the number of differences; *inside
 * counts the points that aren't in region 0, *large the faces entered by
 * triangles. */
template <geom::CoordType C, typename Next>
int check_region0(const topo::Complex<C> &k, int n, std::initializer_list<double> cells, Next &&next, int *inside, int *large)
{
  using namespace topo;
  Skeleton<C> sk(k);
  FaceTess<C> tess;
  SideWinding<C> all;
  vdetail::add_region_sides<C>(k, RegionRef(0), sk, tess, all);
  all.finish();
  std::vector<FaceGrid> grids;
  for (const double c : cells) {
    grids.emplace_back();
    if (c > 0) {
      grids.back().build_with_cell(k, c);
    }
    else {
      grids.back().build(k);
    }
    k.faces.for_each_live([&](uint32_t f) { *large += grids.back().face_rec(f)->tri_boxes.size() > 0; });
  }
  TessCache<C> tc;
  tc.build(k);
  std::vector<vdetail::Region0Winding<C>> about;
  for (const FaceGrid &g : grids) {
    about.emplace_back(k, g, &tc);
  }
  int bad = 0;
  for (int t = 0; t < n; t++) {
    const geom::Point<C> p = next();
    const WindingResult want = all.winding(p);
    *inside += want.status == WindingStatus::Ok && want.winding != 0;
    for (auto &a : about) {
      const WindingResult got = a.winding(p);
      bad += got.status != want.status || got.winding != want.winding;
    }
  }
  return bad;
}

} // namespace ubertopo::test
