/* The graph data/proc/curved_parts.*: parts that follow a twisted tower, a bent terrace and a bent garden wall.
 * test_proc_kept_texts runs its kept copy, and this test looks at what it shows.
 *
 *   test_proc_curved_parts               all tests
 *   test_proc_curved_parts --write DIR   writes the texts of the graph and its hashes to DIR */

#include "support/proc_curved_parts.h"
#include "support/proc_tables_text.h"

#include <cmath>
#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

constexpr double kDegree = 3.14159265358979323846 / 180;

bool near(double a, double b, double most = 1e-9)
{
  return std::fabs(a - b) <= most;
}

void test_graph()
{
  using namespace curved_parts;
  MastLineBench b(curved_parts_defs());
  check_graph_files(b, "curved_parts");
  UT_CHECK(is_text(tables_text(b.r), "[tower 1(1) balconies 10(1) lamps 12(1)] "
                                     "[terrace 1(1) lamps 6(1) downpipes 7(1) bollards 35(1)] "
                                     "[wall 1(1) posts 60(1) lamp 1(1)]"));

  /* Balconies: turned by the angle of their floor and then leaning with it. The second side is mirrored. */
  const Placements balconies = placements_of(b.tables(kTower).items(1));
  for (int row = 0; row < balconies.size(); row++) {
    const int floor = row % (kLevels - 1) + 1;
    const double lean = kLean * kDegree * floor / kLevels, turn = kTwist * kDegree * floor / kLevels;
    const FrameMatrix m = matrix_of(balconies.frame(row));
    UT_CHECK(balconies.is_mirrored(row) == (row >= kLevels - 1));
    UT_CHECK(near(m.m[0][2], std::sin(lean)) && near(m.m[1][2], 0) && near(m.m[2][2], std::cos(lean)));
    UT_CHECK(near(m.m[1][0], (row < kLevels - 1 ? 1 : -1) * std::sin(turn)));
  }

  /* The lamps of the terrace are in the middle of the chords, and the downpipes on the arc. */
  const Placements lamps = placements_of(b.tables(kTerrace).items(1)), pipes = placements_of(b.tables(kTerrace).items(2));
  const double radius = kHouse * kHouses / (kTerraceAngle * kDegree), house = kTerraceAngle * kDegree / kHouses;
  for (int row = 0; row < pipes.size(); row++) {
    const Frame pipe = pipes.frame(row);
    UT_CHECK(near(pipe.at[0], radius * std::sin(row * house)) && near(pipe.at[1], radius * (1 - std::cos(row * house))));
    if (row == kHouses) {
      break;
    }
    const Frame lamp = lamps.frame(row), next = pipes.frame(row + 1);
    const FrameMatrix m = matrix_of(lamp);
    UT_CHECK(near(lamp.at[0], (pipe.at[0] + next.at[0]) / 2) && near(lamp.at[1], (pipe.at[1] + next.at[1]) / 2));
    UT_CHECK(near(lamp.at[2], 2.4));
    UT_CHECK(near(m.m[0][0], std::sin((row + 0.5) * house)) && near(m.m[1][0], -std::cos((row + 0.5) * house)));
  }
  /* the bollards before the terrace stay */
  const Placements bollards = placements_of(b.tables(kTerrace).items(3));
  for (int row = 0; row < 5; row++) {
    const Frame f = bollards.frame(row);
    UT_CHECK(f.at[0] == -7.5 + 1.5 * row && f.at[1] == -2 && f.at[2] == 0);
  }

  /* the last posts of the garden stand in a straight line that goes through the lamp */
  const Placements posts = placements_of(b.tables(kGarden).items(1));
  const Frame end = placements_of(b.tables(kGarden).items(2)).frame(0);
  const double c = std::cos(kGardenAngle * kDegree), s = std::sin(kGardenAngle * kDegree);
  for (int row = 54; row < 60; row++) {
    const Frame f = posts.frame(row);
    const double beyond = 0.25 + 0.5 * row - kGardenStart - kGardenExtent;
    UT_CHECK(near(f.at[0], end.at[0] + beyond * c) && near(f.at[1], end.at[1] + beyond * s) && near(f.at[2], 1.8));
  }
}

} // namespace

int main(int argc, char **argv)
{
  if (argc == 3 && !strcmp(argv[1], "--write")) {
    write_mast_line_files(argv[2], "curved_parts", curved_parts_defs());
    return ut_test_end();
  }
  test_graph();
  return ut_test_end();
}
