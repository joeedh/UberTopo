/* corridor.place with random roads, the experiments P5 and P4 of docs/plans/2026-12-25-terrain-and-road/proof.md.
 * Every road that corridor.fit accepts has to be placed, each body passes check_placed(), and some of them pass the
 * full check too.
 *
 *   test_road_place_random                      the first road of each group that can be fitted
 *   test_road_place_random --part I N           every N-th road of all groups from the I-th on, with the full checks
 *   test_road_place_random --part I N --quick   the same without full checks
 *   test_road_place_random --ids COUNT [EVERY]  which faces keep their ids: COUNT roads of each group (or of every
 *                                               EVERY-th) get each change
 *   test_road_place_random --show GROUP ROAD    one road, with the full check */

#include "support/placed_ids.h"
#include "support/road_groups.h"

#include <chrono>
#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

double ms_since(std::chrono::steady_clock::time_point start)
{
  return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
}

struct Counts {
  int tried = 0, fitted = 0, placed = 0, checked = 0, faulty = 0;
  double place = 0, check = 0;
};

void run_road(const RoadGroup &group, int number, bool full, bool show, Counts &counts)
{
  PlaceCase c;
  c.road = random_road(group.roads, number);
  c.block = 10;
  counts.tried++;
  CorridorBench fit(c.road);
  if (!fit.attempt()) {
    if (show) {
      printf("%s, road %d: %s\n", group.name, number, fit.r.error.describe().c_str());
    }
    return;
  }
  counts.fitted++;
  PlacedBench b(c);
  auto start = std::chrono::steady_clock::now();
  const bool ok = b.attempt();
  counts.place += ms_since(start);
  UT_CHECK(ok);
  if (!ok) {
    fprintf(stderr, "%s, road %d isn't placed: %s\n", group.name, number, b.r.error.describe().c_str());
    return;
  }
  counts.placed++;
  PlacedFacts facts;
  const std::string wrong = check_placed(b.body(2), b.corridor(), b.body(), facts);
  start = std::chrono::steady_clock::now();
  const bool good = !full || passes_body_check(b.body());
  counts.checked += full;
  counts.check += ms_since(start);
  if (show || !wrong.empty() || !good) {
    fprintf(stderr, "%s, road %d: %d pieces, %d blocks, %d removed. %s%s\n", group.name, number, facts.pieces,
            facts.blocks, facts.removed, wrong.c_str(), good ? "" : " The full check fails");
  }
  counts.faulty += !wrong.empty() || !good;
  UT_CHECK(wrong.empty() && good);
}

/* The first and the last section can change by a station if the slopes get another width at the edge of the tile. */
constexpr int kEndStations = 2;

/* The first @p count roads of @p group that are fitted and have two bends get each change of placed_changes(). */
void run_ids(const RoadGroup &group, int count)
{
  int roads = 0, tried = 0, made = 0;
  for (int number = 0; number < group.count && roads < count; number++) {
    PlaceCase c;
    c.road = random_road(group.roads, number);
    c.block = 10;
    if (c.road.points.size() < 4) {
      continue;
    }
    PlacedBench b(c);
    if (!b.attempt()) {
      continue;
    }
    roads++;
    const PlacedNames before(b);
    for (const PlacedChange &change : placed_changes(c)) {
      bool placed = false;
      const std::string wrong = check_change(c, before, change, kEndStations, placed);
      tried++;
      made += placed;
      if (!wrong.empty()) {
        fprintf(stderr, "%s, road %d, %s: %s\n", group.name, number, change.name, wrong.c_str());
      }
      UT_CHECK(wrong.empty());
    }
  }
  printf("%-22s %2d roads, %3d of %3d changed roads are placed\n", group.name, roads, made, tried);
  fflush(stdout);
}

} // namespace

int main(int argc, char **argv)
{
  if (argc == 4 && !strcmp(argv[1], "--show")) {
    Counts counts;
    run_road(kRoadGroups[atoi(argv[2])], atoi(argv[3]), true, true, counts);
    return ut_test_end();
  }
  if (argc >= 3 && !strcmp(argv[1], "--ids")) {
    const int every = argc == 4 ? atoi(argv[3]) : 1;
    int at = 0;
    for (const RoadGroup &group : kRoadGroups) {
      if (at++ % every == 0) {
        run_ids(group, atoi(argv[2]));
      }
    }
    return ut_test_end();
  }
  const bool part = argc >= 4 && !strcmp(argv[1], "--part"), quick = argc == 5 && !strcmp(argv[4], "--quick");
  const int first = part ? atoi(argv[2]) : 0, step = part ? atoi(argv[3]) : 1;
  int number = 0;
  for (const RoadGroup &group : kRoadGroups) {
    Counts counts;
    const int checks = group.checks;
    for (int i = 0; i < group.count && (part || counts.fitted == 0); i++, number++) {
      if (number % step == first) {
        run_road(group, i, part && !quick && i % checks == 0, false, counts);
      }
    }
    printf("%-22s %3d of %3d fitted, %3d placed in %.0f ms, %2d checked in %.0f ms, %d faults\n", group.name,
           counts.fitted, counts.tried, counts.placed, counts.place / std::max(counts.fitted, 1), counts.checked,
           counts.check / std::max(counts.checked, 1), counts.faulty);
    fflush(stdout);
  }
  return ut_test_end();
}
