/* The masks of the proof graph `stand` (docs/plans/2026-12-27-vegetation-stand/proof.md, S3): which plants the outline,
 * the clearing, the power line, the road and the noise take away. Every plant is checked with formulas of this file.
 *
 *   test_proc_stand_masks          the tile of 600 m
 *   test_proc_stand_masks --large  the tile of 2 km */

#include "support/second_road.h"
#include "support/stand_bench.h"

#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

/* What the texts of the values say of a tile, and a second road. */
struct Tile {
  const char *values;
  Heights ground;
  Places outline, clearing;
  Place2 line[2];
  Turns road, moved;
  /* how many plants stay after each mask, from the outline to the noise */
  int left[5];
};
Tile small_tile()
{
  return {"stand",
          stand_heights(),
          {{-280, -290}, {270, -280}, {290, 120}, {180, 285}, {-285, 270}},
          {{60, -150}, {110, -165}, {150, -130}, {140, -80}, {90, -70}, {55, -105}},
          {{-250, -295}, {-60, 295}},
          {{"a", -360, -130}, {"b", -110, -60, 140, 40}, {"c", 110, 80, 140, 40}, {"d", 360, 70}},
          {{"a", -360, -130}, {"b", -110, -60, 140, 40}, {"c", 110, 110, 140, 40}, {"d", 360, 70}},
          {4493, 4406, 4282, 4102, 3198}};
}
Tile large_tile()
{
  return {"stand.large",
          large_heights(),
          {{-960, -980}, {950, -960}, {980, 400}, {600, 970}, {-970, 930}},
          {{200, -500}, {370, -550}, {500, -430}, {470, -270}, {300, -230}, {180, -350}},
          {{-830, -990}, {-200, 990}},
          {{"a", -1060, -400}, {"b", -350, -150, 350, 80}, {"c", 300, 350, 300, 80}, {"d", 1060, 250}},
          {{"a", -1060, -400}, {"b", -350, -150, 350, 80}, {"c", 300, 390, 300, 80}, {"d", 1060, 250}},
          {52600, 51518, 51036, 50406, 39744}};
}

double from_line(Place2 p, Place2 a, Place2 b)
{
  const double x = b.x - a.x, y = b.y - a.y;
  const double along = std::clamp(((p.x - a.x) * x + (p.y - a.y) * y) / (x * x + y * y), 0.0, 1.0);
  return std::hypot(p.x - a.x - along * x, p.y - a.y - along * y);
}
/* The distance from the sides of an area, less than 0 inside of it. */
double from_area(Place2 p, const Places &corners)
{
  double least = INFINITY;
  bool inside = false;
  for (size_t i = 0; i < corners.size(); i++) {
    const Place2 a = corners[i], b = corners[(i + 1) % corners.size()];
    least = std::min(least, from_line(p, a, b));
    inside ^= (a.y > p.y) != (b.y > p.y) && p.x < a.x + (p.y - a.y) / (b.y - a.y) * (b.x - a.x);
  }
  return inside ? -least : least;
}

constexpr double kBesideRoad = 3, kBesideLine = 8;
/* The two ways may differ this much, so a plant that is this close to a limit may stay or go. */
constexpr double kNear = 0.001;

/* How far a plant is inside of what the first four masks allow: more than 0 if it stays. */
struct Room {
  double outline, clearing, line, road;
  double least() const
  {
    return std::min({outline, clearing, line, road});
  }
};

struct Plants {
  std::vector<PersistentId> ids;
  Places places;
};
Plants plants_of(const Collection &rows)
{
  Plants out;
  const Cells *frames = rows.find("frame");
  UT_CHECK(frames);
  for (int i = 0; frames && i < rows.size(); i++) {
    out.ids.push_back(rows.ids()->all()[i]);
    out.places.push_back({frames->number(i, 0), frames->number(i, 1)});
  }
  return out;
}

std::vector<Room> rooms(const Tile &tile, const Plants &all, const Corridor &corridor)
{
  const SecondRoad road(corridor, 0.5);
  std::vector<Room> out;
  for (const Place2 p : all.places) {
    out.push_back({-from_area(p, tile.outline), from_area(p, tile.clearing),
                   from_line(p, tile.line[0], tile.line[1]) - kBesideLine, road.distance(p) - kBesideRoad});
  }
  return out;
}

struct MaskBench : StandBench {
  explicit MaskBench(const Tile &of, const std::vector<Change> &changes = {})
      : StandBench("stand", {{"coll", "102 41"}, {"coll", "101 41"}, {"corridor", "41 corridor"}, {"coll", "103 41"}},
                  changes, "", "", of.values)
  {
    set("d9", tile::kGrid, heights_value(of.ground, *table));
  }
  const Corridor &corridor() const
  {
    return static_cast<const Corridor &>(*r.outputs[2].object());
  }
};
StandBench::Change only(const char *flags)
{
  return {"    items = in 1\n    flags = 113 flags\n", std::string("    items = in 1\n    flags = ") + flags + " flags\n"};
}

/* The plants that stay are those that all masks keep, and no others. */
std::vector<Room> check_masks(const Tile &tile, const MaskBench &b, const std::set<PersistentId> &in_noise)
{
  const Plants all = plants_of(b.rows(1)), left = plants_of(b.rows(0));
  const std::set<PersistentId> stays(left.ids.begin(), left.ids.end());
  UT_CHECK(stays.size() == left.ids.size());
  const std::vector<Room> room = rooms(tile, all, b.corridor());
  int wrong = 0, near = 0;
  size_t found = 0;
  for (size_t i = 0; i < room.size(); i++) {
    const bool is_there = stays.count(all.ids[i]) > 0;
    found += is_there;
    if (std::fabs(room[i].least()) < kNear) {
      near++;
      continue;
    }
    wrong += is_there != (room[i].least() > 0 && in_noise.count(all.ids[i]) > 0);
  }
  UT_CHECK(wrong == 0 && near <= 20 && found == stays.size());
  return room;
}

/* Prints what each mask does, alone and after the ones before it. */
void check_counts(const Tile &tile, const MaskBench &all, const std::vector<Room> &room)
{
  const char *const kNames[] = {"outline", "clearing", "power line", "road", "noise"};
  const char *const kAlone[] = {"103", "105", "109", "107", "102"}, *const kAfter[] = {"103", "110", "111", "112", "113"};
  printf("  %d seedlings with room\n", all.rows(1).size());
  for (int mask = 0; mask < 5; mask++) {
    MaskBench alone(tile, {only(kAlone[mask])}), after(tile, {only(kAfter[mask])});
    alone.run_ok();
    after.run_ok();
    const int stay = alone.rows(0).size(), left = after.rows(0).size();
    printf("  %-10s alone keeps %6d, and after those before it %6d\n", kNames[mask], stay, left);
    int low = 0, high = 0, low_left = 0, high_left = 0;
    for (const Room &r : room) {
      const double of[4] = {r.outline, r.clearing, r.line, r.road};
      if (mask < 4) {
        const double least = *std::min_element(of, of + mask + 1);
        low += of[mask] > kNear;
        high += of[mask] > -kNear;
        low_left += least > kNear;
        high_left += least > -kNear;
      }
    }
    UT_CHECK(mask == 4 || (stay >= low && stay <= high && left >= low_left && left <= high_left));
    UT_CHECK(left == tile.left[mask]);
  }
}

void test_tile(const Tile &of)
{
  MaskBench noise(of, {only("102")});
  noise.run_ok();
  const Plants kept = plants_of(noise.rows(0));
  const std::set<PersistentId> in_noise(kept.ids.begin(), kept.ids.end());

  MaskBench b(of);
  b.run_ok();
  const std::vector<Room> first = check_masks(of, b, in_noise);
  check_counts(of, b, first);
  const Plants before = plants_of(b.rows(0));
  const ObjectPtr left_before = b.r.outputs[0].shared_object(), placed_before = b.r.outputs[3].shared_object();
  const Hash128 hash_before = b.r.outputs[3].hash();

  /* another limit of the noise runs nothing that measures */
  const auto same_as_before = [&](std::initializer_list<const char *> ops) {
    for (const char *op : ops) {
      if (b.runs(op) != 0) {
        fprintf(stderr, "  %s runs %d times\n", op, int(b.runs(op)));
        UT_CHECK(false);
      }
    }
  };
  b.set("d9", stand::kMasks, number(-0.1), ValueSlot::Kind::Input, 6);
  b.run_ok();
  same_as_before({"field.noise", "query.inside", "query.distance", "corridor.clearance", "prune.spacing", "corridor.fit"});
  UT_CHECK(b.runs("column.compare") == 1 && b.runs("logic") == 1 && b.runs("filter") == 1);
  UT_CHECK(b.rows(0).size() < int(before.ids.size()));
  b.set("d9", stand::kMasks, number(-0.2), ValueSlot::Kind::Input, 6);
  b.run_ok();
  UT_CHECK(b.r.outputs[3].hash() == hash_before);

  /* S3: the road moves */
  b.set("d9", tile::kLine, turn_list(of.moved, *b.table));
  b.run_ok();
  same_as_before({"sample.lattice", "random.value", "prune.spacing", "field.noise", "query.inside",
                  "query.distance", "revolve"});
  UT_CHECK(b.runs("corridor.clearance") == 1 && b.runs("column.compare") == 1 && b.runs("logic") == 2);
  UT_CHECK(b.runs("filter") == 1 && b.runs("place.at") == 1);
  const std::vector<Room> second = check_masks(of, b, in_noise);
  const Collection &old_rows = static_cast<const Collection &>(*placed_before), &new_rows = b.rows(3);
  /* the group that places them gives them other ids, but the rows keep their order */
  const auto &old_ids = static_cast<const Collection &>(*left_before).ids()->all();
  const auto &new_ids = b.rows(0).ids()->all();
  UT_CHECK(int(old_ids.size()) == old_rows.size() && int(new_ids.size()) == new_rows.size());
  const Plants all = plants_of(b.rows(1));
  int gone = 0, came = 0, wrong = 0;
  Vector<int, 1> in_old, in_new;
  for (size_t i = 0; i < all.ids.size(); i++) {
    const int was = int(old_ids.index_of(all.ids[i])), is = int(new_ids.index_of(all.ids[i]));
    gone += was >= 0 && is < 0;
    came += was < 0 && is >= 0;
    if ((was >= 0) != (is >= 0)) {
      wrong += first[i].road > kNear && second[i].road > kNear;
    }
    else if (was >= 0) {
      wrong += first[i].road < -kNear || second[i].road < -kNear;
      in_old.append(was);
      in_new.append(is);
    }
  }
  printf("  the road moved: %d plants went and %d came\n", gone, came);
  UT_CHECK(wrong == 0 && gone > 30 && came > 30);
  /* the others are equal in everything */
  const Collection was = old_rows.some_rows(in_old), is = new_rows.some_rows(in_new);
  for (const char *name : {"frame", "scale", "species", "prototype"}) {
    UT_CHECK(was.find(name) && is.find(name) && was.find(name)->hash() == is.find(name)->hash());
  }
}

} // namespace

int main(int argc, char **argv)
{
  test_tile(argc == 2 && !strcmp(argv[1], "--large") ? large_tile() : small_tile());
  return ut_test_end();
}
