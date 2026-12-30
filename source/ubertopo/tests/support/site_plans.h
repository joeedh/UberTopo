#pragma once

/* The sites that the tests of small_site look at: other seeds, numbers of buildings, hills, and places of the road. */

#include "site_bench.h"

#include <algorithm>
#include <functional>

namespace ubertopo::test {

struct NamedPlan {
  std::string name;
  SitePlan plan;
};
using Names = std::vector<const char *>;
/** Those of the plans that have these names, in the order of the names. */
inline std::vector<NamedPlan> plans_named(const std::vector<NamedPlan> &all, const Names &names)
{
  std::vector<NamedPlan> out;
  for (const char *name : names) {
    const auto found = std::find_if(all.begin(), all.end(), [&](const NamedPlan &n) { return n.name == name; });
    if (found == all.end()) {
      fprintf(stderr, "no plan has the name \"%s\"\n", name);
      UT_CHECK(false);
      continue;
    }
    out.push_back(*found);
  }
  return out;
}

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
/** The sites that every run of the tests makes: the most parts, the steepest ground, another direction, and the longest
 * way to the road. */
inline Names site_sample()
{
  return {"as in the file", "twelve buildings", "hills twice as high", "turned by -30 degrees",
          "the road 36 m further"};
}

/** The road moves without the drive, or the drive's end without the road. */
inline std::vector<NamedPlan> join_plans()
{
  std::vector<NamedPlan> plans;
  const auto add = [&](const std::string &name, const std::function<void(SitePlan &)> &change) {
    SitePlan p;
    change(p);
    plans.push_back({name, p});
  };
  for (const int by : {-36, -20, -10, 5, 10, 15, 20}) {
    add("only the road, by " + std::to_string(by) + " m", [=](SitePlan &p) {
      for (Turn &t : p.road) {
        t.y += by;
      }
    });
  }
  for (const int degrees : {-12, 12}) {
    add("only the road, by " + std::to_string(degrees) + " degrees",
        [=](SitePlan &p) { p.turn_road(degrees, 12, -45); });
  }
  add("a road with a tighter bend", [](SitePlan &p) { p.road[1].y += 10; });
  for (const int x : {6, 20}) {
    add("the drive to x " + std::to_string(x), [=](SitePlan &p) { p.drive.back().x = x; });
  }
  add("the drive's line ends early", [](SitePlan &p) { p.drive.back().y = -20; });
  add("the drive's line ends behind the road", [](SitePlan &p) { p.drive.back().y = -60; });
  add("the drive with a bend", [](SitePlan &p) {
    p.drive = {{"gate", 12, -6, 0}, {"bend", 12, -30, 0}, {"road", 14, -41, 0}};
  });
  return plans;
}
inline Names join_sample()
{
  return {"only the road, by 5 m", "the drive with a bend"};
}

/** The road across the site: moved, turned and bent. @p fold times as many as usual. */
inline std::vector<NamedPlan> crossing_roads(int fold)
{
  std::vector<NamedPlan> out;
  char name[120];
  const auto add = [&](const SitePlan &p) { out.push_back({name, p}); };
  for (int i = 0; i <= 18 * fold; i++) {
    const double by = 14 + 6.5 * i / fold;
    SitePlan p;
    p.move_road(by);
    snprintf(name, sizeof(name), "moved by %g m", by);
    add(p);
  }
  /* the drive's end stays */
  for (int i = 0; i <= 16 * fold; i++) {
    const double by = 14 + 0.5 * i / fold;
    SitePlan p;
    for (Turn &t : p.road) {
      t.y += by;
    }
    snprintf(name, sizeof(name), "moved alone by %g m", by);
    add(p);
  }
  /* through the entrance, and turned around a point in it */
  for (int i = 1; i < 10 * fold; i++) {
    const double degrees = -90 + 18.0 * i / fold;
    SitePlan p;
    p.move_road(42);
    p.turn_road(degrees, 12, -2);
    snprintf(name, sizeof(name), "turned by %g degrees", degrees);
    add(p);
  }
  /* a tighter bend, with the compound inside of it or outside */
  for (int i = 0; i < 8 * fold; i++) {
    const double y = -70 + 20.0 * i / fold;
    SitePlan p;
    p.road = {{"a", -200, 40 - y, 0, 0}, {"b", -4, y, 80, 30}, {"c", 200, 60 - y, 0, 0}};
    snprintf(name, sizeof(name), "bent, with its corner at y %g m", y);
    add(p);
  }
  return out;
}
/** With the drive's mouth, and with a drive that ends before the road. Each has roads that corridor.keep_clear only
 * just lets pass, and roads that it only just refuses, at the entrance and at the store. */
inline Names road_sample(bool with_mouth)
{
  if (with_mouth) {
    return {"moved by 53 m",      "moved by 59.5 m",      "moved by 92 m",
            "moved by 118 m",     "moved alone by 14 m",  "moved alone by 21 m",
            "moved alone by 21.5 m",
            "bent, with its corner at y -70 m",
            "bent, with its corner at y -50 m"};
  }
  return {"moved by 27 m",       "moved by 53 m",         "moved by 79 m",
          "moved by 92 m",       "moved alone by 22 m",   "turned by -72 degrees",
          "turned by 54 degrees",
          "bent, with its corner at y -10 m",
          "bent, with its corner at y 70 m"};
}

} // namespace ubertopo::test
