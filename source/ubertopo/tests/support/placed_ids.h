#pragma once

/* For the tests of corridor.place: which faces keep their ids when a road is changed, the experiment P4 of
 * docs/plans/2026-12-25-terrain-and-road/proof.md. */

#include "placed_road.h"

namespace ubertopo::test {

/** The id of each face by a name: `lane left at start 1`, `slope right at after b 0`, `ground left`. The walls at the
 * ends of a gap are numbered from the right to the left: `wall 2 right at gap river 0`. A face of the ground, whose id
 * terrain.body gave it, has the name `old` with its class and its box in x and y. */
struct PlacedNames {
  std::map<std::string, PersistentId> faces;
  std::set<std::string> stations;
  /** What the names begin with in the first and in the last section that the tile has: `start `, `after b ` or
   * `gap river `. */
  std::string first_section = "start ", last_section = "start ";

  explicit PlacedNames(const PlacedBench &b)
  {
    const Corridor &c = b.corridor();
    std::vector<std::string> begins = {"start 0"};
    for (const road::Station &station : c.stations) {
      begins.push_back(station_name(station));
    }
    stations.insert(begins.begin(), begins.end());
    if (begins.size() > 1) {
      first_section = section_of(begins[1]);
      last_section = section_of(begins.back());
    }
    const Collection &made = b.faces();
    const auto text = [&](const char *column, int row) { return std::string(made.find(column)->text(row)); };
    std::set<PersistentId> now;
    const BodyParts parts = parts_for(b.body()), was = parts_for(b.body(2));
    for (const BodyParts::Face &face : parts.faces) {
      now.insert(face.id);
    }
    int walls = 0;
    for (int row = 0; row < made.size(); row++) {
      const int64_t number = made.find("number")->whole(row);
      const std::string made_class = text("class", row);
      const std::string kind = number < 0                       ? "ground" :
                               made_class == road::kWallClass   ? "wall " + std::to_string(walls++ % c.strips()) :
                               made_class == road::kSlopeClass  ? "slope" :
                                                                  "lane";
      const std::string at = number < 0 ? "" : " at " + begins[size_t(number)];
      const PersistentId id = (*made.ids())[row];
      UT_CHECK(faces.emplace(kind + " " + text("key", row) + at, id).second && now.count(id));
    }
    int corner = 0;
    for (int f = 0; f < int(was.faces.size()); f++) {
      int64_t box[4] = {INT64_MAX, INT64_MAX, INT64_MIN, INT64_MIN};
      for (const int end = corner + int(was.loop_sizes[f]); corner < end; corner++) {
        const auto &at = was.vertices[int(was.corners[corner])].at;
        for (int c = 0; c < 2; c++) {
          box[c] = std::min(box[c], int64_t(at[c].raw));
          box[2 + c] = std::max(box[2 + c], int64_t(at[c].raw));
        }
      }
      if (now.count(was.faces[f].id)) {
        std::string name = "old " + std::string(view(was.classes[int(was.faces[f].name)]));
        for (const int64_t side : box) {
          name += " " + std::to_string(side / 8192);
        }
        UT_CHECK(faces.emplace(name, was.faces[f].id).second);
      }
    }
    UT_CHECK(faces.size() == now.size());
  }
  static std::string section_of(const std::string &station)
  {
    return station.substr(0, station.rfind(' ') + 1);
  }
};

/** A change of a road, and which names of stations it may change: those that begin with one of these. */
struct PlacedChange {
  const char *name;
  std::function<void(PlaceCase &)> change;
  std::vector<std::string> stations;
  /** Also those of the first and of the last section in the tile. */
  bool both_ends = false;
};
inline void shift_road(PlaceCase &c, double x, double y)
{
  for (Turn &p : c.road.points) {
    p.x += x;
    p.y += y;
  }
}
/** For roads with a first and a last point and at least two bends in between, whose heights follow the ground. */
inline std::vector<PlacedChange> placed_changes(const PlaceCase &of)
{
  const Turns &p = of.road.points;
  const auto along = [&](size_t from, size_t to, double by) {
    const double x = p[to].x - p[from].x, y = p[to].y - p[from].y, length = std::hypot(x, y);
    return std::array<double, 2>{x / length * by, y / length * by};
  };
  const std::string first = "after " + p[1].key + " ";
  const auto out = along(1, 0, 1), side = along(0, 1, 1),
             ahead = along(1, 2, 0.5 * std::hypot(p[2].x - p[1].x, p[2].y - p[1].y));
  return {
      {"30 cm higher", [](PlaceCase &c) { c.road.above += 0.3; }, {}},
      {"steeper slopes", [](PlaceCase &c) { c.road.fit.cut = 1, c.road.fit.fill = 1.5; }, {}},
      {"a wider lane", [](PlaceCase &c) { c.road.lanes[0].widths = {{0, 5}}; }, {}},
      {"other materials", [](PlaceCase &c) { c.road.lanes[2].material = "concrete"; }, {}},
      {"other ground",
       [](PlaceCase &c) {
         for (size_t i = 0; i < c.road.ground.z.size(); i++) {
           c.road.ground.z[i] += double(i % 7) / 16;
         }
       },
       {}},
      {"1 m to the side", [=](PlaceCase &c) { shift_road(c, -side[1], side[0]); }, {}},
      {"20 m to the side", [=](PlaceCase &c) { shift_road(c, -20 * side[1], 20 * side[0]); }, {}},
      {"the first point 1 m further out",
       [=](PlaceCase &c) {
         c.road.points[0].x += out[0];
         c.road.points[0].y += out[1];
       },
       {}},
      {"a bend moved by 5 m", [](PlaceCase &c) { c.road.points[1].y += 5; }, {"start ", first}},
      {"another radius", [](PlaceCase &c) { c.road.points[1].radius *= 0.9; }, {"start ", first}},
      {"another bend",
       [=](PlaceCase &c) {
         const Turn at = {"new", p[1].x + ahead[0] + 1, p[1].y + ahead[1] - 1, 60, 0};
         c.road.points.insert(c.road.points.begin() + 2, at);
       },
       {first, "after new "}},
      {"7 m along itself", [=](PlaceCase &c) { shift_road(c, 7 * side[0], 7 * side[1]); }, {"start "}, true},
  };
}

/** Makes one change. Names that both roads have belong to the same ids. A station's name may only change if the change
 * may do that, and the first and the last section may change by `ends` stations in any case. Returns what is wrong, or
 * nothing, also if the changed road is refused. */
inline std::string check_change(const PlaceCase &c, const PlacedNames &before, const PlacedChange &change, int ends,
                                bool &made)
{
  PlaceCase other = c;
  change.change(other);
  PlacedBench b(other);
  made = b.attempt();
  if (!made) {
    return "";
  }
  const PlacedNames after(b);
  for (const auto &[name, id] : before.faces) {
    const auto now = after.faces.find(name);
    if (now != after.faces.end() && !(now->second == id)) {
      return name + " has another id";
    }
  }
  std::vector<std::string> ground = {"ground left", "ground right"};
  if (b.corridor().has_gaps()) {
    ground = {"ground beside"};
  }
  for (const std::string &name : ground) {
    if (!after.faces.count(name)) {
      return name + " is gone";
    }
  }
  std::vector<std::string> changed;
  std::set_symmetric_difference(before.stations.begin(), before.stations.end(), after.stations.begin(),
                                after.stations.end(), std::back_inserter(changed));
  int at_ends = 0;
  for (const std::string &name : changed) {
    const auto begins = [&](const std::string &with) { return name.compare(0, with.size(), with) == 0; };
    const bool at_end = begins(before.first_section) || begins(before.last_section) || begins(after.first_section) ||
                        begins(after.last_section);
    if (std::any_of(change.stations.begin(), change.stations.end(), begins) || (change.both_ends && at_end)) {
      continue;
    }
    if (!at_end) {
      return "the station " + name + " appears or is gone";
    }
    at_ends++;
  }
  return at_ends > ends ? "too many stations change at the ends" : "";
}

} // namespace ubertopo::test
