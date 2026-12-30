/* The road across the fenced site (docs/plans/2026-12-28-small-site-outcome/stage-5b-roads.md): it is moved, turned and
 * bent, and the drawn triangles under each building and under the entrance are compared with what corridor.keep_clear
 * says.
 *   test_small_site_roads --look [N]  prints what N times as many roads show
 *   test_small_site_roads --last      prints how near the road can come to the entrance */

#include "support/clear_road.h"
#include "support/site_checks.h"
#include "support/site_plans.h"

#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

/* The site as if the op didn't exist: whatever reads its corridor gets the one of corridor.fit. */
std::string without_the_op(std::string text)
{
  for (size_t at = 0; (at = text.find("= 46 corridor", at)) != std::string::npos; at += 5) {
    text.replace(at, 13, "= 41 corridor");
  }
  return text;
}

/* The site as if the drive ended before the road, as it did until 2026-12-30. Then roads that the drive can't reach are
 * compared too. */
std::string without_the_mouth(std::string text)
{
  const std::pair<const char *, const char *> changes[] = {
      {"= 130 terrain", "= 125 terrain"}, {"= 129 line", "= 120 curve"},  {"= 129 drive", "= 120 curve"},
      {"= 18 313", "= 34 lanes"},         {"= 56 parts", "= 18 302"},     {"  out 803 mouth \"mouth\"\n", ""},
      {"  result 803 = 18 315\n", ""}};
  for (const auto &[from, to] : changes) {
    size_t at = text.find(from);
    UT_CHECK(at != std::string::npos);
    for (; at != std::string::npos; at = text.find(from, at)) {
      text.replace(at, strlen(from), to);
    }
  }
  return text;
}

std::vector<NamedPlan> roads(int fold)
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

/* What the site keeps free around its level places, in metres: two samples of its ground. */
constexpr double kFree = 4;

struct Seen {
  int roads = 0, refused = 0, places = 0, covered = 0, near = 0, roads_with_error = 0;
  double off_at[20] = {};
  double least_covered = 1e30, most_clear = -1e30, worst_off = 0;
};

Seen look(int fold, bool print, bool with_mouth)
{
  const auto change = [=](std::string text) { return with_mouth ? text : without_the_mouth(std::move(text)); };
  SiteBench site(true, product_table(), change);
  SiteBench free(true, product_table(), [=](std::string text) { return without_the_op(change(std::move(text))); });
  Seen seen;
  int count = 0;
  for (const NamedPlan &n : roads(fold)) {
    if (!with_mouth && !print && count++ % 2 != 0) {
      continue; /* half of them, as fewer are refused */
    }
    free.use_plan(n.plan);
    if (!free.attempt()) {
      seen.refused++;
      if (print) {
        printf("%s: %.170s\n", n.name.c_str(), free.r.error.describe().c_str());
      }
      continue;
    }
    site.use_plan(n.plan);
    const bool clear = site.attempt();
    const std::string message = clear ? "" : site.r.error.describe().c_str();
    if (!clear && message.find("corridor.keep_clear: the road with its slopes covers") == std::string::npos) {
      fprintf(stderr, "%s: %s\n", n.name.c_str(), message.c_str());
      UT_CHECK(false);
      continue;
    }
    seen.roads++;
    seen.roads_with_error += !clear;
    Placements tile;
    string why;
    UT_CHECK(read_placements(free.rows(small_site::kTile), "items", PlacementRows::Instances, tile, why));
    const DrawnTop top(tile.prototype(0).content().shared_object(), false, "grass");
    const curves::HeightfieldView surface(&free.ground().field());
    if (print) {
      printf("%s: %s\n", n.name.c_str(), clear ? "no error" : message.c_str());
    }
    bool any = false;
    for (const SitePlan::Place &p : n.plan.places) {
      if (!p.level) {
        continue;
      }
      LevelPlace place{p.key, p.x, p.y, p.width, p.depth, 0, p.direction};
      place.height = surface.height(p.x * 8192, p.y * 8192) / 8192;
      const DrawnPlace d = top.under(place);
      const bool named = names(message, place);
      any = any || named;
      seen.places++;
      seen.covered += named;
      seen.near += !named && d.road > -kFree - 1;
      if (named) {
        seen.least_covered = std::min(seen.least_covered, d.road + kFree);
      }
      else {
        seen.most_clear = std::max(seen.most_clear, d.road + kFree);
        if (p.storeys > 0) {
          double &most = seen.off_at[std::min(int(-d.road / 0.5), 19)];
          most = std::max(most, d.off);
        }
        /* the drive's bed is cut into the entrance */
        seen.worst_off = std::max(seen.worst_off, p.storeys > 0 ? d.off : 0);
      }
      if (print && (named || d.road > -DrawnPlace::kFar)) {
        printf("  %s: the drawn road is %.3f m inside, the ground is %.4f m off\n", p.key.c_str(), d.road, d.off);
      }
      if (named ? d.road + kFree < 0 : d.road + kFree > 0.012) {
        fprintf(stderr, "%s: the drawn road is %g m inside \"%s\", and there is %s\n", n.name.c_str(), d.road,
                p.key.c_str(), named ? "an error" : "no error");
        UT_CHECK(false);
      }
    }
    UT_CHECK(any == !clear);
    if (clear) {
      UT_CHECK(uneven_places(site, n.plan).empty());
    }
  }
  printf("%d roads with %d errors, and %d refused by others; %d places: %d covered, %d less than 1 m away from that\n"
         "  with an error the drawn road is at least %.4f m inside, without one at most %.4f m\n"
         "  the drawn ground under buildings without an error is at most %.5f m off\n",
         seen.roads, seen.roads_with_error, seen.refused, seen.places, seen.covered, seen.near, seen.least_covered,
         seen.most_clear, seen.worst_off);
  for (int i = 0; print && i < 20; i++) {
    printf("  %4.1f m beside: %.5f m off\n", 0.5 * i, seen.off_at[i]);
  }
  return seen;
}

/* A place that is outside of the terrain is named by its key. */
void test_outside()
{
  SitePlan p;
  p.places[1].x = 300;
  SiteBench b;
  b.use_plan(p);
  UT_CHECK(b.fails(ErrorCode::OpFailed, "ground.height: the place \"store\" is at x 300 and y 26 m, outside the samples "
                                        "of the terrain, which go to 120 and 120 m"));
}

/* How far the road can move to the north before the first error, to 1 cm. */
void print_last()
{
  SiteBench b;
  int last = 0, first = 6000;
  while (first - last > 1) {
    const int middle = (first + last) / 2;
    SitePlan p;
    p.move_road(0.01 * middle);
    b.use_plan(p);
    (b.attempt() ? last : first) = middle;
  }
  SitePlan p;
  p.move_road(0.01 * first);
  b.use_plan(p);
  UT_CHECK(!b.attempt());
  printf("the road can move by %.2f m, and with %.2f m: %s\n", 0.01 * last, 0.01 * first, b.r.error.describe().c_str());
}

} // namespace

int main(int argc, char **argv)
{
  if (argc > 1 && !strcmp(argv[1], "--look")) {
    for (const bool with_mouth : {true, false}) {
      look(argc > 2 ? atoi(argv[2]) : 1, true, with_mouth);
    }
    return ut_test_end();
  }
  if (argc == 2 && !strcmp(argv[1], "--last")) {
    print_last();
    return ut_test_end();
  }
  for (const bool with_mouth : {true, false}) {
    const Seen seen = look(1, false, with_mouth);
    /* a body has steps of 0.12 mm */
    UT_CHECK(seen.worst_off < 0.0002);
    UT_CHECK(seen.roads > 20 && seen.roads_with_error > 8 && seen.covered > 12 && seen.places - seen.covered > 30);
  }
  test_outside();
  return ut_test_end();
}
