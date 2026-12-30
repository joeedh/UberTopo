/* What stands where on the fenced site (docs/plans/2026-12-28-small-site/proof.md, F1 and F9 to F12): several sites are
 * made from data/proc/small_site.*, and the triangles that a host draws are compared.
 *   test_small_site_checks              the sites of site_sample() and join_sample(), chosen by hand
 *   test_small_site_checks --whole      all of them
 *   test_small_site_checks --mistakes   prints what a user is told about mistakes in the tables
 *   test_small_site_checks --triangles  writes the triangles of a site to a file */

#include "support/site_checks.h"
#include "support/site_plans.h"

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

bool print(const char *check, const Faults &faults)
{
  for (size_t i = 0; i < faults.size() && i < 8; i++) {
    printf("  %s: %s\n", check, faults[i].c_str());
  }
  if (faults.size() > 8) {
    printf("  %s: %d more\n", check, int(faults.size()) - 8);
  }
  return faults.empty();
}

/** Returns the id of the piece between the drive and the road. */
PersistentId test_site(SiteBench &b, const NamedPlan &n)
{
  b.use_plan(n.plan);
  b.run_ok();
  SiteScene s(b);
  printf("%s: %d parts, %d trees, %d shrubs\n", n.name.c_str(), int(s.parts.size()), int(s.trees.size()),
         int(s.shrubs.size()));
  UT_CHECK(print("F1", same_ids(s)));
  UT_CHECK(print("joints", reports(b)));
  UT_CHECK(print("F9", uneven_places(b, n.plan)));
  UT_CHECK(print("F10", overlaps(s)));
  PlantRoom room;
  UT_CHECK(print("F10b", plants_too_close(s, &room)));
  std::map<std::string, Depths> depths;
  UT_CHECK(print("F11", badly_founded(s, &depths)));
  Gaps g;
  UT_CHECK(print("gaps", bad_gaps(s, n.plan, &g)));
  DriveEnd end;
  UT_CHECK(print("the drive's end", bad_drive_end(s, n.plan, &end)));
  UT_CHECK(print("the join", bad_join(b, s)));
  std::vector<double> gaps;
  UT_CHECK(print("F12", gate_gaps(s, n.plan.gate_angle == 0, &gaps)));
  printf("  least room beside crowns %.3f m, trunks %.3f m; at the gate", room.crown, room.trunk);
  for (const double gap : gaps) {
    printf(" %.3f", gap);
  }
  printf(" m\n  drive %.3f to %.3f m above the ground, fence %.3f to %.3f, gate from %.3f\n", g.drive_least, g.drive_most,
         g.fence_least, g.fence_most, g.gate_least);
  printf("  the drive's end covers %.2f m, %.4f to %.3f m above the ground, with steps of at most %.4f m\n  depths:",
         end.shortest, end.least, end.most, end.step);
  for (const auto &[table, d] : depths) {
    printf(" %s %.3f to %.3f;", table.c_str(), d.least, d.most);
  }
  printf("\n");
  int buildings = 0;
  for (const SitePlan::Place &p : n.plan.places) {
    buildings += p.storeys > 0;
  }
  UT_CHECK(int(s.table("buildings").size()) == buildings && s.table("arms").size() == n.plan.lamps.size() &&
           s.table("cameras").size() == n.plan.masts.size());
  return s.part("drive end", 0).id;
}

/** Returns the id of the piece between the drive and the road in the first site. */
PersistentId test_sites(SiteBench &b, bool whole)
{
  PersistentId first;
  for (const NamedPlan &n : whole ? all_plans() : plans_named(all_plans(), site_sample())) {
    const PersistentId id = test_site(b, n);
    first = n.name == "as in the file" ? id : first;
  }
  return first;
}

/* The road moves without the drive, or the drive's end without the road. The piece between them follows, and stays the
 * same part. */
void test_joins(SiteBench &b, const PersistentId &id, bool whole)
{
  for (const NamedPlan &n : whole ? join_plans() : plans_named(join_plans(), join_sample())) {
    b.use_plan(n.plan);
    b.run_ok();
    SiteScene s(b);
    DriveEnd end;
    UT_CHECK(print("the drive's end", bad_drive_end(s, n.plan, &end)));
    UT_CHECK(print("the join", bad_join(b, s)));
    UT_CHECK(print("gaps", bad_gaps(s, n.plan)));
    UT_CHECK(print("F10", overlaps(s)));
    UT_CHECK(print("F10b", plants_too_close(s)));
    UT_CHECK(s.part("drive end", 0).id == id);
    printf("%s: the drive's end is %.4f to %.3f m above the ground, with steps of at most %.4f m\n", n.name.c_str(),
           end.least, end.most, end.step);
  }
  /* One number is the width of the bed, of both parts, and of the mouth, and the gate follows it. The plants' distance
   * is another one. */
  for (const double width : whole ? std::vector<double>{3.5, 7.0} : std::vector<double>{7.0}) {
    SitePlan plan;
    plan.drive_width = width;
    plan.gate_angle = 0;
    b.use_plan(plan);
    b.run_ok();
    SiteScene s(b);
    for (const char *table : {"drive", "drive end"}) {
      const Box &box = s.part(table, 0).box;
      UT_CHECK(std::fabs(box.lo[0] - (12 - width / 2)) < 0.001 && std::fabs(box.hi[0] - (12 + width / 2)) < 0.001);
    }
    UT_CHECK(print("the drive's end", bad_drive_end(s, plan, nullptr, width / 2 - 0.02)));
    UT_CHECK(print("the join", bad_join(b, s)));
    UT_CHECK(print("gaps", bad_gaps(s, plan)));
    const double half = width / 2 + plan.gate_room;
    for (const int i : {0, 1}) {
      const Piece &post = s.part("gate posts", i);
      UT_CHECK(std::fabs(post.at[0] - (12 + (i ? half : -half))) < 1e-9 && std::fabs(post.at[1] + 10) < 1e-9);
    }
    UT_CHECK(print("F12", gate_gaps(s, true)));
    UT_CHECK(print("F10", overlaps(s)));
  }
}

/* ---- Faults on purpose ---- */

bool finds(const Faults &faults, const std::string &part)
{
  for (const std::string &f : faults) {
    if (f.find(part) != std::string::npos) {
      return true;
    }
  }
  printf("not found: %s\n", part.c_str());
  print("instead", faults);
  return false;
}

/* One part after the other is moved, and then moved back. */
void test_moved_parts(SiteBench &b)
{
  SitePlan closed;
  closed.gate_angle = 0;
  b.use_plan(closed);
  b.run_ok();
  SiteScene s(b);
  const auto moved = [&](Piece &p, const Vec &by, auto &&check) {
    const Piece before = p;
    p.move(by);
    check();
    p = before;
  };
  const auto overlap_with = [&](Piece &p, const Vec &by, const char *want) {
    moved(p, by, [&] { UT_CHECK(finds(overlaps(s), want)); });
  };
  Piece &office = s.part("buildings", 0), &pole = s.part("poles", 0), &mast = s.part("masts", 0);
  Piece &post = s.part("fence posts", 5), &leaf = s.part("gate leaves", 0);
  overlap_with(office, {-9, 0, 0}, "buildings \"office\" and fence \"0\" stand in each other");
  overlap_with(office, {40, 1, 0}, "buildings \"office\" and buildings \"store\" stand in each other");
  /* a pole that is all inside the building */
  overlap_with(pole, {-14, 33, 0}, "buildings \"office\" and poles \"0\" stand in each other");
  /* put on the ground beside the middle of the drive */
  overlap_with(mast, {31, -14, s.ground.at(10, -20).z - s.ground.at(-21, -6).z},
               "drive \"0\" and masts \"0\" stand in each other");
  overlap_with(leaf, {-0.05, 0, 0}, "gate posts \"left\" and gate leaves \"left\" stand in each other");
  overlap_with(leaf, {0.06, 0, 0}, "gate leaves \"left\" and gate leaves \"right\" stand in each other");
  overlap_with(leaf, {0, 0, -0.06}, "gate leaves \"left\" and drive \"0\" stand in each other");
  /* the camera in the middle of its own mast, one metre down */
  Piece &camera = s.part("cameras", 0);
  overlap_with(camera, {mast.at[0] - camera.at[0], mast.at[1] - camera.at[1], -1}, "cameras \"0\"");

  const auto founded = [&](Piece &p, double up, const char *want) {
    moved(p, {0, 0, up}, [&] { UT_CHECK(finds(badly_founded(s), want)); });
  };
  founded(post, 0.42, "fence posts \"5\" hangs above the ground");
  founded(post, -0.35, "fence posts \"5\" is too deep");
  founded(office, 0.01, "buildings \"office\" hangs above the ground");
  founded(office, -0.01, "buildings \"office\" is too deep");
  founded(s.trees[3], 0.5, "trees");

  const auto gap = [&](Piece &p, const Vec &by, const char *want) {
    moved(p, by, [&] { UT_CHECK(finds(gate_gaps(s, true), want)); });
  };
  gap(s.part("gate posts", 0), {0.04, 0, 0}, "between the fence and gate posts \"left\" are");
  gap(leaf, {-0.02, 0, 0}, "between the closed leaves are");

  Piece &drive = s.part("drive", 0);
  moved(drive, {0, 0.6, 0}, [&] { UT_CHECK(finds(bad_drive_end(s, closed), "there is ground between the drive")); });
  moved(drive, {0, -0.6, 0}, [&] { UT_CHECK(finds(bad_drive_end(s, closed), "the drive reaches over its end")); });
  moved(drive, {0, 0, 0.2}, [&] { UT_CHECK(finds(bad_drive_end(s, closed), "there is a step between")); });
  Piece &end = s.part("drive end", 0);
  moved(end, {0, -0.6, 0}, [&] { UT_CHECK(finds(bad_drive_end(s, closed), "there is ground between the drive")); });
  moved(end, {0, -0.6, 0.1}, [&] { UT_CHECK(finds(bad_drive_end(s, closed), "the drive's end lies on the road")); });
  moved(end, {0, 0, -0.008}, [&] { UT_CHECK(finds(bad_join(b, s), "other ground is seen between")); });
  moved(end, {0, 0, 0.03}, [&] { UT_CHECK(finds(bad_join(b, s), "a step where the piece meets the lane")); });
  moved(end, {0, 0, 0.03}, [&] { UT_CHECK(finds(bad_drive_end(s, closed), "there is a step between")); });
  moved(end, {0, 0, -0.1}, [&] { UT_CHECK(finds(bad_drive_end(s, closed), "ground comes through the drive's end")); });
  moved(end, {0, 0, 0.3}, [&] { UT_CHECK(finds(bad_drive_end(s, closed), "the drive's end hangs above the ground")); });
  overlap_with(mast, {33, -31, s.ground.at(12, -37).z - s.ground.at(-21, -6).z},
               "drive end \"0\" and masts \"0\" stand in each other");
  moved(drive, {0, 0, -0.1}, [&] { UT_CHECK(finds(bad_gaps(s, closed), "ground comes through the drive")); });
  moved(drive, {0, 0, 0.4}, [&] { UT_CHECK(finds(bad_gaps(s, closed), "the drive hangs above the ground")); });
  moved(s.part("fence", 0), {0, 0, -0.4},
        [&] { UT_CHECK(finds(bad_gaps(s, closed), "the fence's lower edge is in the ground")); });

  const auto near_plant = [&](Piece &p, const Piece &plant, double beside, const char *want) {
    moved(p, {plant.at[0] + beside - p.at[0], plant.at[1] - p.at[1], 0},
          [&] { UT_CHECK(finds(plants_too_close(s), want)); });
  };
  near_plant(mast, s.trees[0], reach_of(s.trees[0], true) + 0.1, "reaches over masts \"0\"");
  near_plant(pole, s.shrubs[0], reach_of(s.shrubs[0], true), "reaches over poles \"0\"");
  near_plant(post, s.trees[0], 0.2, "has its trunk in fence posts \"5\"");
  moved(s.trees[0], {-s.trees[0].at[0], -44 - s.trees[0].at[1], 0},
        [&] { UT_CHECK(finds(plants_too_close(s), "stands on the road")); });

  /* the same id twice */
  const PersistentId id = pole.id;
  pole.id = mast.id;
  UT_CHECK(finds(same_ids(s), "poles \"0\" and masts \"0\" have one id"));
  pole.id = id;
  UT_CHECK(overlaps(s).empty() && badly_founded(s).empty() && gate_gaps(s, true).empty() && plants_too_close(s).empty() &&
           same_ids(s).empty());
}

/* ---- F10b: plants with other seeds ---- */

void test_plants(bool all)
{
  using namespace small_site;
  SiteBench b;
  PlantRoom room;
  int plants = 0;
  const int seeds = all ? 3 : 1, woods = all ? 2 : 1;
  for (int64_t seed = 101; seed < 101 + seeds; seed++) {
    for (const int64_t node : {kTreePoints, kShrubPoints}) {
      b.set(kRoot, node, whole(seed), ValueSlot::Kind::Input, 3);
      b.set(kRoot, node + 1, whole(seed + 20), ValueSlot::Kind::Input, 9); /* the noise */
    }
    b.set(kRoot, kTreePoints + 3, whole(seed), ValueSlot::Kind::Input, 4); /* which body, and how it is turned */
    b.set(kRoot, kShrubPoints + 4, whole(seed), ValueSlot::Kind::Input, 4);
    b.run_ok();
    const SiteScene s(b);
    plants += int(s.trees.size() + s.shrubs.size());
    UT_CHECK(print("F10b", plants_too_close(s, &room)));
  }
  printf("%d seeds with %d plants: the least room beside crowns is %.3f m, beside trunks %.3f m\n", seeds, plants,
         room.crown, room.trunk);
  /* without a clearing the trees grow in the compound too, and their own masks keep everything free */
  SitePlan wild;
  wild.clearing = {{-100, 90}, {-99, 90}, {-99, 91}, {-100, 91}};
  SiteBench w;
  w.use_plan(wild);
  w.set(kRoot, kTreePoints + 1, number(-3), ValueSlot::Kind::Input, 6); /* a dense wood */
  int trees = 0;
  for (int64_t seed = 1; seed <= woods; seed++) {
    w.set(kRoot, kTreePoints, whole(seed), ValueSlot::Kind::Input, 3);
    w.run_ok();
    const SiteScene s(w);
    trees += int(s.trees.size());
    UT_CHECK(print("F10b", plants_too_close(s)));
  }
  printf("%d dense woods without a clearing: %d trees\n", woods, trees);
  UT_CHECK(trees > woods * 430);

  /* the masks are needed: with half the distance from the buildings, some crowns reach over them */
  b.set(kRoot, kShrubPoints + 2, number(6), ValueSlot::Kind::Input, 5);
  b.run_ok();
  UT_CHECK(finds(plants_too_close(SiteScene(b)), "reaches over buildings"));
}

/* ---- What a user is told about a mistake ---- */

struct Mistake {
  const char *what;
  SitePlan plan;
};
std::vector<Mistake> mistakes()
{
  std::vector<Mistake> out;
  const auto add = [&](const char *what, const std::function<void(SitePlan &)> &change) {
    SitePlan p;
    change(p);
    out.push_back({what, p});
  };
  add("a building on the fence", [](SitePlan &p) { p.places[0].x = -20; });
  add("two buildings in each other", [](SitePlan &p) { p.places[1].x = 2; });
  add("two buildings side by side", [](SitePlan &p) { p.places[1].x = 5; });
  add("a building in the drive", [](SitePlan &p) { p.places[2].x = 12; p.places[2].y = -8; });
  add("a building outside, in the drive", [](SitePlan &p) { p.places[1].x = 12; p.places[1].y = -28; });
  add("a mast in the drive", [](SitePlan &p) { p.masts[0] = {"south_west", 12, -20, 35, 20}; });
  add("a lamp in a building", [](SitePlan &p) { p.lamps[2] = {"l3", -10, 25, 0}; });
  add("the gate at 120 degrees", [](SitePlan &p) { p.gate_angle = 120; });
  add("a camera at 95 degrees", [](SitePlan &p) { p.masts[2].tilt = 95; });
  add("the road through the compound", [](SitePlan &p) { for (Turn &t : p.road) { t.y += 60; } });
  add("the road over the buildings", [](SitePlan &p) { for (Turn &t : p.road) { t.y += 72; } });
  add("hills six times as high", [](SitePlan &p) { p.hills = 6; });
  add("hills twelve times as high", [](SitePlan &p) { p.hills = 12; });
  add("two places with one name", [](SitePlan &p) { p.places[1].key = "office"; });
  add("a building without a width", [](SitePlan &p) { p.places[1].width = 0; });
  add("a building outside of the tile", [](SitePlan &p) { p.places[1].x = 300; });
  add("nothing in the table of places", [](SitePlan &p) { p.places.clear(); });
  add("no lamps and no masts", [](SitePlan &p) { p.lamps.clear(); p.masts.clear(); });
  add("one gate post", [](SitePlan &p) { p.gate_posts.pop_back(); });
  add("a gate post with another name", [](SitePlan &p) { p.gate_posts[1].key = "east"; });
  SitePlan p = twelve_buildings();
  p.hills = 2;
  out.push_back({"twelve buildings on hills twice as high", p});
  return out;
}

/* Where corridor.keep_clear lets the road pass, the ground under the buildings is level. test_small_site_roads.cc tests
 * that with more roads. */
void print_near_road(SiteBench &b)
{
  for (double by = 20; by <= 72; by += 4) {
    SitePlan p;
    for (Turn &t : p.road) {
      t.y += by;
    }
    b.use_plan(p);
    if (!b.attempt()) {
      printf("the road %g m to the north: %s\n", by, b.r.error.describe().c_str());
      continue;
    }
    std::map<std::string, Depths> depths;
    badly_founded(SiteScene(b), &depths);
    const Depths d = depths["buildings"];
    printf("the road %g m to the north: the ground is %.3f to %.3f m above the feet of the buildings\n", by, d.least, d.most);
  }
}

void print_mistakes()
{
  SiteBench b;
  print_near_road(b);
  for (const Mistake &m : mistakes()) {
    printf("%s\n", m.what);
    b.use_plan(m.plan);
    if (!b.attempt()) {
      printf("  error: %s\n", b.r.error.describe().c_str());
      continue;
    }
    SiteScene s(b);
    print("joints", reports(b));
    print("F9", uneven_places(b, m.plan));
    print("F10", overlaps(s));
    print("F10b", plants_too_close(s));
    print("F11", badly_founded(s));
    print("gaps", bad_gaps(s, m.plan));
    print("the drive's end", bad_drive_end(s, m.plan));
    print("the join", bad_join(b, s));
    if (!m.plan.gate_posts.empty()) {
      print("F12", gate_gaps(s, false));
    }
  }
}

} // namespace

int main(int argc, char **argv)
{
  if (argc == 2 && !strcmp(argv[1], "--mistakes")) {
    print_mistakes();
    return ut_test_end();
  }
  if (argc >= 4 && !strcmp(argv[1], "--triangles")) {
    /* Site number argv[2] as a file for pictures, with its road moved to the north by argv[4] metres: 21 floats for each
     * triangle, three times a place, the normal of the triangle and the number of the material. It prints the names of
     * the materials. */
    SitePlan plan = all_plans().at(size_t(atoi(argv[2]))).plan;
    plan.move_road(argc > 4 ? atof(argv[4]) : 0);
    SiteBench b;
    b.use_plan(plan);
    b.run_ok();
    const SiteScene s(b);
    std::vector<std::string> names;
    std::vector<float> out;
    const auto add = [&](const Piece &p) {
      for (const Triangle &t : p.triangles) {
        const std::string &m = p.materials[size_t(t.material)];
        size_t at = size_t(std::find(names.begin(), names.end(), m) - names.begin());
        if (at == names.size()) {
          names.push_back(m);
        }
        Vec n = cross(minus(t.v[1], t.v[0]), minus(t.v[2], t.v[0]));
        const double l = std::sqrt(dot(n, n));
        for (const Vec &v : t.v) {
          for (const double x : {v[0], v[1], v[2], n[0] / l, n[1] / l, n[2] / l, double(at)}) {
            out.push_back(float(x));
          }
        }
      }
    };
    add(s.ground.piece());
    for (const std::vector<Piece> *all : {&s.parts, &s.trees, &s.shrubs}) {
      for (const Piece &p : *all) {
        add(p);
      }
    }
    FILE *f = fopen(argv[3], "wb");
    UT_CHECK(f && fwrite(out.data(), sizeof(float), out.size(), f) == out.size());
    fclose(f);
    for (const std::string &name : names) {
      printf("%s%s", name.c_str(), &name == &names.back() ? "\n" : ",");
    }
    return ut_test_end();
  }
  const bool whole = argc == 2 && !strcmp(argv[1], "--whole");
  /* one bench, because it makes only what differs from the last sites */
  SiteBench b;
  const PersistentId id = test_sites(b, whole);
  test_moved_parts(b);
  test_joins(b, id, whole);
  test_plants(whole);
  return ut_test_end();
}
