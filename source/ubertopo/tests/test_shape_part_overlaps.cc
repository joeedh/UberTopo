/* Parts that stand in each other (shape/overlap/part_overlaps.h): boxes with known answers, and the fenced site. */

#include "support/overlap_parts.h"
#include "support/site_plans.h"

using namespace ubertopo;
using namespace ubertopo::test;

namespace {

const std::array<double, 3> kRoom = {4, 4, 4}, kChair = {1, 1, 1}, kBeam = {8, 0.5, 0.5};

void check_groups(const char *what, const OverlapParts &parts, const std::string &want)
{
  const PartOverlaps got = find_overlaps(parts);
  const std::string text = groups_text(got);
  if (text != want) {
    printf("%s:\n%swanted:\n%s", what, text.c_str(), want.c_str());
  }
  UT_CHECK(text == want);
  UT_CHECK(got.rest.isEmpty());
}

void test_boxes()
{
  const OverlapPart room = box_part("room", kRoom, {0, 0, 0});
  check_groups("nothing", {}, "");
  check_groups("inside", {room, box_part("chair", kChair, {1, 1, 1})}, "chair 1/1 inside 1 | room 1/1: 1\n");
  check_groups("touching",
               {room, box_part("chair", kChair, {1, 1, 4}), box_part("next", kRoom, {4, 0, 0})}, "");
  /* faces in one plane aren't crossed, also when their corners are rounded */
  for (const double turned : {30., 77.}) {
    const double angle = turned * 3.14159265358979323846 / 180, c = std::cos(angle), s = std::sin(angle);
    check_groups("turned",
                 {box_part("room", kRoom, {0, 0, 0}, turned), box_part("next", kRoom, {4 * c, 4 * s, 0}, turned),
                  box_part("chair", kChair, {c - s, s + c, 0}, turned)},
                 "chair 1/1 inside 1 | room 1/1: 1\n");
  }
  check_groups("0.5 mm into the floor", {room, box_part("chair", kChair, {1, 1, -0.0005})},
               "chair 1/1 inside 1 | room 1/1: 1\n");
  check_groups("2 mm into the floor", {room, box_part("chair", kChair, {1, 1, -0.002})},
               "chair 1/1 [chair paint] | room 1/1 [room paint]: 1\n");
  check_groups("mirrored and scaled",
               {room, box_part("beam", kBeam, {-1, 1, 1}), box_part("mirrored", kBeam, {-1, 3, 2}, 0, 1, true),
                box_part("large", kBeam, {-1, 1, 2.5}, 0, 2)},
               "beam 1/1 [beam paint] | room 1/1 [room paint]: 1\n"
               "large 1/1 [large paint] | room 1/1 [room paint]: 1\n"
               "mirrored 1/1 [mirrored paint] | room 1/1 [room paint]: 1\n");
  check_groups("mirrored, turned and scaled", {room, box_part("chair", kChair, {2, 2, 1}, 200, 1.5, true)},
               "chair 1/1 inside 1 | room 1/1: 1\n");

  /* the largest ball in both */
  const PartOverlaps beam = find_overlaps({room, box_part("beam", kBeam, {-1, 1, 1})});
  UT_CHECK(beam.groups.size() == 1 && std::abs(beam.groups[0].widest - 0.5) < 0.002);
}

void test_one_place()
{
  OverlapPart one = box_part("lamp", {1, 1, 3}, {0, 0, 0}), other = one;
  other.id = ident::derive(ident::tag::TestOnly, "other");
  check_groups("two in one place", {one, other}, "lamp 2/2 | lamp 2/2: 1\n");

  /* single bodies have no keys and can share the null ID */
  OverlapPart first = box_part("first", kRoom, {0, 0, 0}), second = box_part("second", kChair, {0, 0, 0}, 45);
  first.id = second.id = {};
  check_groups("two single bodies", {first, second}, "first 1/1 [first paint] | second 1/1 [second paint]: 1\n");
}

void test_objects()
{
  OverlapParts parts;
  for (const int object : {1, 2}) {
    for (OverlapPart p : {box_part("room", kRoom, {0, 0, 0}), box_part("beam", kBeam, {-1, 1, 1})}) {
      p.object = object;
      parts.push_back(p);
    }
  }
  const PartOverlaps same = find_overlaps(parts);
  UT_CHECK(same.same_place.size() == 1 && same.same_place[0].parts == 2 && same.groups.size() == 4);
  /* pairs that have no part of an object asked for are left out */
  for (OverlapPart &p : parts) {
    p.asked = p.object == 2;
    p.matrix.m[0][3] += p.object == 2 ? 1 : 0;
  }
  const PartOverlaps moved = find_overlaps(parts);
  UT_CHECK(moved.same_place.isEmpty() && moved.groups.size() == 5);
  for (const PartOverlaps::Group &group : moved.groups) {
    UT_CHECK(moved.tables[group.side[0].table].object == 2 || moved.tables[group.side[1].table].object == 2);
  }
}

void test_limits()
{
  OverlapParts row;
  for (int i = 0; i < 30; i++) {
    row.push_back(box_part("row", kChair, {i * 0.5, 0, 0}));
  }
  shape::PartOverlapOptions options;
  options.total_work = 3000;
  const PartOverlaps some = find_overlaps(row, options);
  UT_CHECK(some.rest.size() == 1 && some.rest[0].skipped == some.pairs - some.compared && some.compared > 0);
  options = {};
  options.pair_work = 1;
  const PartOverlaps none = find_overlaps(row, options);
  UT_CHECK(none.groups.isEmpty() && none.rest.size() == 1 && none.rest[0].undecided == 29);
  options = {};
  options.pairs_per_group = 0;
  const PartOverlaps plain = find_overlaps(row, options);
  UT_CHECK(plain.groups.size() == 1 && plain.groups[0].pairs == 29 && plain.groups[0].examples.isEmpty());

  OverlapPart infinite = row[0];
  infinite.matrix.m[0][3] = INFINITY;
  const PartOverlaps broken = find_overlaps({infinite, row[0]});
  UT_CHECK(broken.tables.size() == 1 && broken.tables[0].broken == 1 && broken.pairs == 0);
}

/* A graph in tests/data/proc/. */
OverlapParts parts_of_graph(const std::string &name)
{
  Bench b;
  b.table = &product_table();
  const std::string text = read_file(name + ".graph.txt");
  b.use(text);
  proc::Error error;
  UT_CHECK(proc::read_values(read_file(name + ".values.txt"), b.program, *b.table, b.layout,
                             proc::hash_graph_text(text), proc::Limits(), b.values, error));
  b.run_ok();
  return parts_of(b);
}

void test_open_and_wires()
{
  int open = 0;
  uint64_t wires = 0;
  for (const PartOverlaps::Table &t : find_overlaps(parts_of_graph("barriers")).tables) {
    open += t.open;
  }
  for (const PartOverlaps::Table &t : find_overlaps(parts_of_graph("power_line")).tables) {
    wires += t.wires;
    UT_CHECK(t.wires == 0 || t.parts == 0);
  }
  UT_CHECK(open == 1 && wires == 32);
}

/* What is right on a site: groups that every one has. */
const char *const kFence = "fence 1/1 [fence] | fence posts 95/95 [steel]: 95\n";
const char *const kDrive = "drive 1/1 [asphalt] | tile 1/1 [grass]: 1\n";
const char *const kDriveEnd = "drive end 1/1 [asphalt] | tile 1/1 [asphalt, bank, grass, gravel]: 1\n";

bool has_line(const std::string &text, const std::string &line)
{
  return text.find(line) == 0 || text.find("\n" + line) != std::string::npos;
}

void check_site(const char *what, const SitePlan &plan, size_t groups, const std::vector<std::string> &want)
{
  const PartOverlaps got = find_overlaps(site_parts(plan));
  const std::string text = groups_text(got);
  bool ok = got.groups.size() == groups && got.rest.isEmpty() && has_line(text, kFence) && has_line(text, kDrive) &&
            has_line(text, kDriveEnd);
  for (const std::string &line : want) {
    ok = ok && has_line(text, line + "\n");
  }
  if (!ok) {
    printf("%s:\n%s", what, text.c_str());
  }
  UT_CHECK(ok);
  UT_CHECK(got.work < 10'000'000);
}

void test_sites()
{
  check_site("clean", {}, 10, {"trees 6/419 [leaves] | trees 6/419 [leaves]: 3", "poles 6/6 [steel] | tile 1/1 [grass]: 6"});
  SitePlan plan;
  plan.lamps[5].x = -10;
  plan.lamps[5].y = 22.75; /* the middle of the wing, away from the windows */
  check_site("a lamp in the office", plan, 12,
             {"arms 1/6 inside 1 | buildings 1/3: 1", "buildings 1/3 [concrete] | poles 1/6 [steel]: 1"});
  /* the fence has corners exactly in the planes of the office's walls */
  plan = {};
  plan.places[0].x = -20;
  check_site("the office on the fence", plan, 13,
             {"buildings 1/3 [brick, concrete] | fence posts 2/95 [steel]: 2",
              "buildings 1/3 [concrete] | fence posts 3/95 [steel]: 3", "buildings 1/3 [brick] | fence 1/1 [fence]: 1"});
  plan = {};
  plan.lamps[5].x = plan.lamps[4].x;
  plan.lamps[5].y = plan.lamps[4].y;
  plan.lamps[5].direction = plan.lamps[4].direction;
  check_site("two lamps in one place", plan, 12, {"arms 2/6 | arms 2/6: 1", "poles 2/6 | poles 2/6: 1"});
  plan = {};
  plan.lamps[5].x = 30;
  plan.lamps[5].y = -49;
  check_site("a lamp on the road", plan, 11,
             {"poles 1/6 [steel] | tile 1/1 [asphalt]: 1", "poles 5/6 [steel] | tile 1/1 [grass]: 5"});
}

/* The order of the parts doesn't matter, also when the work runs out, and many trees don't hide a lamp in the drive. */
void test_order_and_forest()
{
  SitePlan plan;
  plan.lamps[5].x = 12;
  plan.lamps[5].y = -25;
  OverlapParts parts = site_parts(plan);
  add_forest(parts, 60, 1.5, 300, 300, 100);
  shape::PartOverlapOptions options;
  options.total_work = 8'000'000;
  const PartOverlaps got = find_overlaps(parts, options);
  UT_CHECK(has_line(groups_text(got), "drive 1/1 [asphalt] | poles 1/6 [steel]: 1\n"));
  UT_CHECK(got.rest.size() == 1 && got.rest[0].skipped > 100'000);
  UT_CHECK(got.work < options.total_work + options.pair_work + options.measure_work);
  const OverlapParts other = mixed(parts, 3);
  UT_CHECK(answer_text(got, parts) == answer_text(find_overlaps(other, options), other));
}

} // namespace

int main()
{
  test_boxes();
  test_one_place();
  test_objects();
  test_limits();
  test_open_and_wires();
  test_sites();
  test_order_and_forest();
  return ut_test_end();
}
