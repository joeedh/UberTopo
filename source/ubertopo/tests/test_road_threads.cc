/* gen/road: corridor.fit looks for the feet of the slopes on several threads. The corridor, and the fault that is
 * reported, have to be those of one thread (docs/plans/2026-12-27-vegetation-stand-outcome/stage-9b-updates.md). */

#include "support/road_groups.h"
#include "support/shape_saved.h"
#include "support/small_roads.h"

#include "ubertopo/topo/for_each_pulled.h"

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

/* What corridor.fit gets, without the op. The outputs: 0 the terrain, 1 the curve, 2 the lanes. */
struct Inputs : RoadBench {
  road::FitSettings settings;

  explicit Inputs(const RoadCase &c)
  {
    DefMaker d(*table, "d1");
    const RoadNodes road = add_road(d, c);
    d.out("terrain", road.terrain);
    d.out("curve", road.curve);
    d.out("lanes", road.lanes);
    use_defs(*this, {&d});
    run_ok();
    settings.cut = c.fit.cut;
    settings.fill = c.fit.fill;
    settings.verge = c.fit.verge;
    settings.limit = c.fit.limit;
    settings.step = c.fit.step;
  }
  /* The hash of the corridor, or the fault. */
  std::string fit() const
  {
    Corridor corridor;
    road::FitFault fault;
    if (!road::fit_corridor(static_cast<const Terrain &>(*r.outputs[0].object()),
                            static_cast<const Path &>(*r.outputs[1].object()),
                            static_cast<const Lanes &>(*r.outputs[2].object()), settings, corridor, fault))
    {
      return std::to_string(int(fault.about)) + ": " + fault.text.c_str();
    }
    return hash_text(SavedForm(road::kCorridorType, line_table()).hash(corridor));
  }
};

/* A road of each kind, also with a limit that is mostly too small for its slopes. */
std::vector<RoadCase> many_roads()
{
  std::vector<RoadCase> out = {curved(), through_corner(), straight(12), straight(40)};
  for (const RoadGroup &group : kRoadGroups) {
    for (const double limit : {40, 6}) {
      out.push_back(random_road(group.roads, 0));
      out.back().fit.limit = limit;
    }
  }
  return out;
}

void test_same()
{
  std::vector<std::unique_ptr<Inputs>> roads;
  for (const RoadCase &c : many_roads()) {
    roads.push_back(std::make_unique<Inputs>(c));
  }
  const int count = int(roads.size());
  std::vector<std::string> wanted(count), inside(count);
  int faults = 0;
  {
    const litestl::task::ScopedBandCount one(1);
    for (int i = 0; i < count; i++) {
      wanted[i] = roads[i]->fit();
      faults += wanted[i].find(' ') != std::string::npos;
    }
  }
  for (const int threads : {2, 12}) {
    const litestl::task::ScopedBandCount bands(threads);
    for (int i = 0; i < count; i++) {
      UT_CHECK(is_text(roads[i]->fit(), wanted[i].c_str()));
    }
  }
  /* all of them at once, so that the search runs inside another parallel loop */
  topo::for_each_pulled(count, [&](int i) { inside[i] = roads[i]->fit(); });
  for (int i = 0; i < count; i++) {
    UT_CHECK(is_text(inside[i], wanted[i].c_str()));
  }
  printf("  %d roads, %d with a fault\n", count, faults);
  UT_CHECK(faults >= 8 && count - faults >= 8);
}

/* A level road 2 m above level ground, with pits of 100 m beside it: on the left between the distances 100 and 120 m,
 * and on the right between 180 and 200 m. */
RoadCase between_pits(bool on_the_right)
{
  return straight(12, Heights(61, 61, [on_the_right](int row, int column) {
                    const double x = (column - 30) * 5, y = (row - 30) * 5;
                    const bool left = y > 24 && x > -50 && x < -30, right = y < 16 && x > 30 && x < 50;
                    return left || (right && on_the_right) ? -90.0 : 10.0;
                  }));
}

/* Each pit gives about 40 faults on its side. The first one on the right is reported, although those on the left are
 * nearer to the start of the road. Without a pit on the right it is the first one on the left. Both texts are from
 * before the feet were looked for on several threads. */
void test_first_fault()
{
  const Inputs both(between_pits(true)), left(between_pits(false));
  for (const int threads : {1, 2, 5, 12}) {
    const litestl::task::ScopedBandCount bands(threads);
    UT_CHECK(is_text(both.fit(), "0: the right slope doesn't meet the ground within 40 m at the distance 181.25 m; "
                                 "2.17 m of height are left there"));
    UT_CHECK(is_text(left.fit(), "0: the left slope doesn't meet the ground within 40 m at the distance 101.25 m; "
                                 "2.17 m of height are left there"));
  }
}

} // namespace

int main()
{
  test_same();
  test_first_fault();
  return ut_test_end();
}
