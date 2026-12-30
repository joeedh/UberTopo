/* The graph data/proc/curved_street.*: a road with a curved terrace, a twisted tower that leans, and lamps with bent
 * arms. test_proc_kept_texts runs its kept copy, and this test looks at what it shows.
 *
 *   test_proc_curved_street               all tests
 *   test_proc_curved_street --write DIR   writes the texts of the graph and its hashes to DIR */

#include "support/proc_curved_street.h"
#include "support/proc_tables_text.h"

#include <cmath>
#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

bool near(double a, double b, double most)
{
  return std::fabs(a - b) <= most;
}

/** The faces of the body that the first row of @p items places. */
BodyFaces faces_in(const Collection &items)
{
  const Prototype &p = static_cast<const Prototype &>(*items.find(kPrototypeColumn)->prototypes()[0]);
  const Body &body = static_cast<const Body &>(*p.content().object());
  return faces_of(body.k, body);
}

void test_graph()
{
  using namespace curved_street;
  MastLineBench b(curved_street_defs());
  check_graph_files(b, "curved_street");
  UT_CHECK(is_text(tables_text(b.r), "1(1) [tower 1(1) mast 1(1)] 1(1) [poles 25(1) heads 25(1)] 157(1) 0"));

  /* the older ops for which this text was made */
  const std::string graph = read_file("curved_street.graph.txt");
  for (const char *op :
       {"series.each", "vec.make2", "vec.split3", "frame.split", "column.split_frame", "switch.proto", "place.move",
        "shape.empty", "switch.body", "bend_point.add", "lane_width.add", "shape.twist", "shape.bend"}) {
    UT_CHECK(graph.find("\nop " + std::string(op) + " 1\n") != std::string::npos);
  }

  /* the terrace is bent and keeps its windows */
  UT_CHECK(is_text(classes_text(faces_in(b.coll(kTerrace))), "18 floor 96 pane 348 reveal 6 roof 42 wall"));
  UT_CHECK(is_text(classes_text(faces_in(b.tables(kTower).items(0))),
                   "6 floor 168 pane 504 reveal 1 roof 552 wall"));

  /* the mast stands upright where the leaning roof is: 18 m along an arc of 9 degrees, to the left */
  const double angle = 9 * 3.14159265358979323846 / 180, radius = 18 / angle;
  const Value &place = b.r.outputs[kMastPlace].value();
  UT_CHECK(near(place.f[0], -radius * (1 - std::cos(angle)), 1e-9) && place.f[1] == 0);
  const Frame mast = placements_of(b.tables(kTower).items(1)).frame(0);
  const Frame tower = placements_of(b.tables(kTower).items(0)).frame(0);
  UT_CHECK(near(mast.at[2] - tower.at[2], radius * std::sin(angle), 1e-9));
  UT_CHECK(mast.turn[1] == 0 && mast.turn[2] == 0);

  /* each head hangs at the end of its bent arm, 100 degrees from upright */
  const Placements poles = placements_of(b.tables(kLamps).items(0)), heads = placements_of(b.tables(kLamps).items(1));
  UT_CHECK(poles.size() == heads.size());
  for (int row = 0; row < poles.size(); row++) {
    const FrameMatrix p = poles.matrix(row), h = heads.matrix(row);
    double z = 0;
    for (int c = 0; c < 3; c++) {
      z += p.m[c][2] * h.m[c][2];
    }
    UT_CHECK(near(z, std::cos(100 * 3.14159265358979323846 / 180), 1e-9));
  }
  UT_CHECK(b.coll(kGarden).size() == 0 && b.coll(kGarden).find("band"));
}

} // namespace

int main(int argc, char **argv)
{
  if (argc == 3 && !strcmp(argv[1], "--write")) {
    write_mast_line_files(argv[2], "curved_street", curved_street_defs());
    return ut_test_end();
  }
  test_graph();
  return ut_test_end();
}
