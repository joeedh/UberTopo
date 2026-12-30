/* The graph data/proc/road_barrier.*: a road on uneven ground, with a crash barrier that follows it through a bend.
 * test_proc_kept_texts runs its kept copy, and this test looks at what it shows. test_shape_chords.cc has the op
 * curve.chords by itself.
 *
 *   test_proc_road_barrier               all tests
 *   test_proc_road_barrier --write DIR   writes the texts of the graph and its hashes to DIR */

#include "support/placed_mesh_check.h"
#include "support/proc_road_barrier.h"
#include "support/proc_tables_text.h"
#include "support/tile_bench.h"

#include <algorithm>
#include <cmath>
#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

const Prototype &prototype_in(const Collection &items)
{
  return static_cast<const Prototype &>(*items.find(kPrototypeColumn)->prototypes()[0]);
}

/** The heights at which an upright line through (@p x, @p y) meets the triangles of a mesh. */
std::vector<double> heights_at(const shape::PlacedMesh &m, double x, double y)
{
  std::vector<double> out;
  for (size_t i = 0; i < size_t(m.indices.size()); i += 3) {
    double v[3][3], area = 0, part[3];
    for (int c = 0; c < 3; c++) {
      for (int axis = 0; axis < 3; axis++) {
        v[c][axis] = double(m.positions[3 * size_t(m.indices[i + size_t(c)]) + size_t(axis)]);
      }
    }
    for (int c = 0; c < 3; c++) {
      const double *a = v[(c + 1) % 3], *b = v[(c + 2) % 3];
      part[c] = (a[0] - x) * (b[1] - y) - (b[0] - x) * (a[1] - y);
      area += part[c];
    }
    if (std::fabs(area) > 1e-9 && part[0] / area >= 0 && part[1] / area >= 0 && part[2] / area >= 0) {
      out.push_back((part[0] * v[0][2] + part[1] * v[1][2] + part[2] * v[2][2]) / area);
    }
  }
  return out;
}

void test_graph()
{
  using namespace road_barrier;
  MastLineBench b(road_barrier_defs());
  check_graph_files(b, "road_barrier");
  UT_CHECK(is_text(tables_text(b.r), "1(1) 1(1) 81(1) 81"));
  UT_CHECK(read_file("road_barrier.graph.txt").find("\nop curve.chords 1\n") != std::string::npos);

  const Body &rail = static_cast<const Body &>(*prototype_in(b.coll(kRail)).content().object());
  UT_CHECK(rail.k.regions.live_count() == 2);
  const shape::PlacedMesh tile = mesh_of(prototype_in(b.coll(kTile)).content().shared_object());
  const shape::PlacedMesh beam = mesh_of(prototype_in(b.coll(kRail)).content().shared_object());
  const Placements posts = placements_of(b.coll(kPosts)), places = placements_of(b.coll(kPlaces));
  double lowest = 1e9, highest = -1e9;
  for (int row = 0; row < posts.size(); row++) {
    /* on the shoulder, whose height below the line follows from the crossfalls, to 2 cm */
    const FrameMatrix post = posts.matrix(row);
    double foot[3], behind[3];
    const double middle[3] = {0, 0, 0}, in_beam[3] = {0, 0.03, 0};
    post.point(middle, foot);
    post.point(in_beam, behind);
    const std::vector<double> ground = heights_at(tile, foot[0], foot[1]);
    if (ground.size() != 2) { /* its top and its bottom */
      UT_CHECK(false);
      continue;
    }
    const double top = std::max(ground[0], ground[1]), line = places.frame(row).at[2];
    const double shoulder = line - 0.02 * kLane - 0.04 * (-kBack - kLane);
    UT_CHECK(std::fabs(top - shoulder) < 0.021 && foot[2] < top - 0.3);
    /* The beam is in front of each post. Its top is 5 cm above the post's, to the 6 mm that a bend on a slope takes. */
    const std::vector<double> steel = heights_at(beam, behind[0], behind[1]);
    UT_CHECK(steel.size() >= 2);
    if (!steel.empty()) {
      const double beam_top = *std::max_element(steel.begin(), steel.end());
      UT_CHECK(std::fabs(beam_top - (foot[2] + kBeamTop - kPostFoot)) < 0.006);
    }
    /* the front of the post is at the back of the beam, to the 5 mm of a corner of 5 degrees */
    double front[3], back[3];
    const double before[3] = {0, 0.006, 0}, after[3] = {0, -0.006, 0};
    post.point(before, front);
    post.point(after, back);
    UT_CHECK(!heights_at(beam, front[0], front[1]).empty() && heights_at(beam, back[0], back[1]).empty());
    lowest = std::min(lowest, line);
    highest = std::max(highest, line);
  }
  UT_CHECK(highest - lowest > 2); /* the road goes up and down */
}

} // namespace

int main(int argc, char **argv)
{
  if (argc == 3 && !strcmp(argv[1], "--write")) {
    write_mast_line_files(argv[2], "road_barrier", road_barrier_defs());
    return ut_test_end();
  }
  test_graph();
  return ut_test_end();
}
