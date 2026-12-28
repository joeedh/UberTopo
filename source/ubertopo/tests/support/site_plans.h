#pragma once

/* The sites that the tests of small_site look at: other seeds, numbers of buildings, hills, and places of the road. */

#include "site_bench.h"

namespace ubertopo::test {

struct NamedPlan {
  std::string name;
  SitePlan plan;
};

/** A longer compound with twelve buildings, no two of one size, and twelve lamps. */
inline SitePlan twelve_buildings()
{
  SitePlan p;
  p.places.clear();
  p.lamps.clear();
  for (int row = 0; row < 3; row++) {
    for (int column = 0; column < 4; column++) {
      const std::string number = std::to_string(4 * row + column + 1);
      const double x = -13 + 18.0 * column, y = 15 + 18.0 * row;
      p.places.push_back({"b" + number, x, y, column == 3 ? 90.0 : 0.0, 8 + 0.4 * column + 0.3 * row, 6 + 0.25 * (4 * row + column),
                          1.0 + (row + column) % 3, 2 + 0.25 * column});
      p.lamps.push_back({"l" + number, x - 8, y - 9, 90});
    }
  }
  p.places.push_back({"guard", 19, -3, 0, 4, 4, 1, 2, false});
  p.places.push_back({"entrance", 12, -6, 0, 22, 14, 0, 0});
  p.fence = {{"gate_right", 16.16, -10, 0}, {"se", 55, -10, 0},  {"ne", 55, 64, 0},
             {"nw", -25, 64, 0},            {"sw", -25, -10, 0}, {"gate_left", 7.84, -10, 0}};
  p.masts = {{"south_west", -22, -7, 35, 20}, {"south_east", 52, -7, 145, 15},
             {"north_east", 52, 61, -140, 25}, {"north_west", -22, 61, -30, 10}};
  p.clearing = {{-31, -16}, {61, -16}, {61, 70}, {-31, 70}};
  p.shrubs = {{-22, -7}, {52, -7}, {52, 61}, {-22, 61}};
  return p;
}
/** The compound turned to the left around its gate. The drive gets a bend, and meets the road at a right angle. */
inline SitePlan turned_site(double degrees)
{
  SitePlan p;
  p.drive = {{"gate", 12, -6, 0}, {"bend", 12, -22, 0}, {"road", 0, 0, 0}};
  p.turn_compound(degrees, 12, -10);
  p.drive.back().x = p.drive[1].x;
  p.drive.back().y = -41.4;
  return p;
}

inline std::vector<NamedPlan> all_plans()
{
  std::vector<NamedPlan> out = {{"as in the file", SitePlan()}};
  const auto add = [&](const char *name, const SitePlan &p) { out.push_back({name, p}); };
  SitePlan p;
  for (const int64_t seed : {1, 2, 3}) {
    p.seed = seed;
    out.push_back({"seed " + std::to_string(seed), p});
  }
  p = SitePlan();
  p.places = {p.places.back()};
  add("no buildings", p);
  p = SitePlan();
  p.places.erase(p.places.begin() + 1, p.places.begin() + 3);
  add("one building", p);
  p = SitePlan();
  p.places[1] = {"annex", 30, 26, 0, 16, 10, 2, 2.5};
  add("two buildings of one size", p);
  add("twelve buildings", twelve_buildings());
  p = SitePlan();
  p.hills = 2;
  add("hills twice as high", p);
  add("turned by 30 degrees", turned_site(30));
  add("turned by -30 degrees", turned_site(-30));
  p = SitePlan();
  p.move_road(10);
  add("the road 10 m nearer", p);
  p = SitePlan();
  p.move_road(-36);
  add("the road 36 m further", p);
  for (const double degrees : {4.0, 7.0}) {
    p = SitePlan();
    p.turn_road(degrees, 12, -45);
    out.push_back({"the road turned by " + std::to_string(int(degrees)) + " degrees", p});
  }
  p = SitePlan();
  p.gate_angle = 0;
  add("the gate closed", p);
  p.gate_angle = 100;
  add("the gate wide open", p);
  p.gate_angle = -100;
  add("the gate open to the outside", p);
  return out;
}

} // namespace ubertopo::test
