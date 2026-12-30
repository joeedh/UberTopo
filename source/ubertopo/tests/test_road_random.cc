/* gen/road: random roads over random hills, as many as in the experiment P5 of docs/plans/2026-12-25-terrain-and-road.
 * Each corridor that is made is compared with a plain search in the samples, and each other road has to be refused for
 * one of the reasons that ops.md lists.
 *
 *   test_road_random                   two roads of each group
 *   test_road_random --long            all of them, and the shares that have to be made
 *   test_road_random --show GROUP [N]  a line for each road of a group, or for one
 *   test_road_random --times           how long corridor.fit takes on a tile of 2 km */

#include "support/road_groups.h"

#include <chrono>
#include <cstdlib>
#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

/* The reasons of ops.md: what has to be in the message, and a short name. */
const char *const kReasons[][2] = {
    {"doesn't meet the ground within", "too far"},
    {"is beyond the samples of the terrain", "samples"},
    {"folds over itself", "fold"},
    {"never enters the tile", "outside"},
    {"more than twice", "crosses often"},
    {"at too flat an angle", "flat angle"},
    {"runs along the edge of the tile", "along the edge"},
    {"comes back to itself", "near itself"},
    {"can't be fitted to the ground", "no fit"},
    {"cut a corner off", "short"},
};

void run_group(const RoadGroup &group, int count, int only, bool show)
{
  int made = 0, corners = 0;
  std::map<std::string, int> refused;
  CorridorFacts all;
  double time = 0, longest = 0;
  for (int i = 0; i < count; i++) {
    if (only >= 0 && i != only) {
      continue;
    }
    const RoadCase road = random_road(group.roads, i);
    CorridorBench b(road);
    const auto start = std::chrono::steady_clock::now();
    const bool ok = b.attempt();
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    time += ms;
    longest = std::max(longest, ms);
    const std::string message = ok ? "" : b.r.error.describe().c_str();
    std::string wrong;
    if (ok) {
      made++;
      CorridorFacts facts;
      wrong = check_corridor(b.corridor(), road, 2.7, facts);
      all.off_ground = std::max(all.off_ground, facts.off_ground);
      all.too_close = std::max(all.too_close, facts.too_close);
      all.further = std::max(all.further, facts.further);
      corners += facts.corners > 0;
    }
    else {
      const char *reason = nullptr;
      for (const auto &[part, name] : kReasons) {
        reason = !reason && message.find(part) != std::string::npos ? name : reason;
      }
      refused[reason ? reason : "ANOTHER REASON"]++;
      wrong = !reason ? message : b.r.error.code != ErrorCode::OpFailed ? "another error" : "";
    }
    if (show || !wrong.empty()) {
      const char *what = ok ? "made. " : message.c_str();
      fprintf(stderr, "%s, road %d, %.0f ms: %s%s\n", group.name, i, ms, what, wrong.c_str());
    }
    UT_CHECK(wrong.empty());
  }
  std::string reasons;
  for (const auto &[reason, n] : refused) {
    reasons += (reasons.empty() ? "; refused: " : ", ") + std::to_string(n) + " " + reason;
  }
  printf("%-22s %3d of %3d%s; %d with a corner; ", group.name, made, count, reasons.c_str(), corners);
  printf("off the ground %.4f, too close %.3f, further %.1f m; ", all.off_ground, all.too_close, all.further);
  printf("%.0f ms, longest %.0f\n", time / count, longest);
  if (count == group.count) {
    UT_CHECK(made >= group.share * count);
  }
}

/* Smooth roads on a tile of 2 km. The goal of the plan is 0.8 s on average for corridor.fit. */
void show_times()
{
  RandomRoads roads;
  roads.tile = 2000;
  double sum = 0, longest = 0, metres = 0;
  constexpr int kCount = 20;
  int made = 0;
  for (int i = 0; i < kCount; i++) {
    CorridorBench b(random_road(roads, i));
    made += b.attempt();
    if (b.r.outputs.size() == 0) {
      printf("road %d: %s\n", i, b.r.error.describe().c_str());
      continue;
    }
    const Object &terrain = *b.r.outputs[3].object(), &path = *b.r.outputs[4].object();
    Corridor out;
    road::FitFault fault;
    const auto start = std::chrono::steady_clock::now();
    UT_CHECK(road::fit_corridor(static_cast<const Terrain &>(terrain), static_cast<const Path &>(path), b.lanes(), {},
                                out, fault));
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    const double length = (out.borders[out.middle].leave - out.borders[out.middle].enter) * kStepSize;
    printf("road %d: %.0f m, %.0f ms, %d stations\n", i, length, ms, int(out.stations.size()));
    sum += ms;
    metres += length;
    longest = std::max(longest, ms);
  }
  printf("%d roads, %.0f m and %.0f ms on average, longest %.0f ms\n", made, metres / made, sum / made, longest);
}

} // namespace

int main(int argc, char **argv)
{
  if (argc > 1 && !strcmp(argv[1], "--times")) {
    show_times();
    return ut_test_end();
  }
  if (argc > 2 && !strcmp(argv[1], "--show")) {
    const RoadGroup &group = kRoadGroups[atoi(argv[2])];
    run_group(group, group.count, argc > 3 ? atoi(argv[3]) : -1, true);
    return ut_test_end();
  }
  const bool all = argc > 1 && !strcmp(argv[1], "--long");
  const int count = argc == 3 && !strcmp(argv[1], "--each") ? atoi(argv[2]) : 2;
  for (const RoadGroup &group : kRoadGroups) {
    run_group(group, all ? group.count : count, -1, false);
  }
  return ut_test_end();
}
