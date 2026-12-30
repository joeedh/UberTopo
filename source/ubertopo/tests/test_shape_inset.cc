/* shape/: the op profile.inset, and the calculation behind it (docs/plans/2026-12-30-other-outlines.md, stage 1).
 *
 *   test_shape_inset          all tests
 *   test_shape_inset --hash   prints the hash that every compiler has to give, after a change */

#include "support/shape_insets.h"

#include "ubertopo/shape/skeleton/skeleton.h"

#include <cmath>
#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

using Corners = std::vector<CornerEntry>;

const Corners kBlock = lettered({{0, 0}, {10, 0}, {10, 8}, {0, 8}});
/* two rooms with a corridor 1 m wide */
const Corners kRooms = lettered({{0, 0}, {4, 0}, {4, 1.5}, {8, 1.5}, {8, 0}, {14, 0}, {14, 6}, {8, 6}, {8, 2.5},
                                 {4, 2.5}, {4, 4}, {0, 4}});
/* a wing 1 m wide on the right */
const Corners kWing = lettered({{0, 0}, {10, 0}, {10, 3}, {14, 3}, {14, 4}, {10, 4}, {10, 8}, {0, 8}});
/* a courtyard 3 m from the side a */
const Corners kCourt = lettered({{0, 0}, {20, 0}, {20, 14}, {0, 14}}, {{8, 3}, {12, 3}, {12, 7}, {8, 7}});
/* a yard that opens to the right through a mouth 1 m wide */
const Corners kMouth = lettered({{0, 0}, {10, 0}, {10, 4}, {6, 4}, {6, 2}, {2, 2}, {2, 8}, {6, 8}, {6, 5}, {10, 5},
                                 {10, 10}, {0, 10}});

Corners circle(int corners, double radius)
{
  Corners out;
  for (int i = 0; i < corners; i++) {
    const double angle = i * (6.283185307179586 / corners);
    out.push_back({std::to_string(i), radius * std::cos(angle), radius * std::sin(angle)});
  }
  return out;
}

/* ---- What happens to sides ---- */

void test_blocks()
{
  InsetBench b;
  UT_CHECK(is_text(b.of(kBlock, 1), "a 1,1 b 9,1 c 9,7 d 1,7"));
  UT_CHECK(is_text(b.of(kBlock, -1), "a -1,-1 b 11,-1 c 11,9 d -1,9"));
  for (const double none : {0.0, -0.0}) {
    b.of(kBlock, none);
    UT_CHECK(b.r.outputs[1].hash() == b.r.outputs[0].hash());
  }
  /* the narrow wing vanishes without an error */
  UT_CHECK(is_text(b.of(kWing, 0.25), "a 0.25,0.25 b 9.75,0.25 c 9.75,3.25 d 13.75,3.25 e 13.75,3.75 f 9.75,3.75 "
                                      "g 9.75,7.75 h 0.25,7.75"));
  UT_CHECK(is_text(b.of(kWing, 0.75), "a 0.75,0.75 b 9.25,0.75 f 9.25,3.5 g 9.25,7.25 h 0.75,7.25"));
}

void test_courtyards()
{
  InsetBench b;
  UT_CHECK(is_text(b.of(kCourt, 1), "a 1,1 b 19,1 c 19,13 d 1,13 | p 7,2 s 7,8 r 13,8 q 13,2"));
  /* it meets the outside, and cuts the side a */
  UT_CHECK(is_text(b.of(kCourt, 2), "a 2,2 p 6,2 s 6,9 r 14,9 a:2 14,2 b 18,2 c 18,12 d 2,12"));
  /* it shrinks to nothing */
  UT_CHECK(is_text(b.of(kCourt, -1), "a -1,-1 b 21,-1 c 21,15 d -1,15 | p 9,4 s 9,6 r 11,6 q 11,4"));
  UT_CHECK(is_text(b.of(kCourt, -2.5), "a -2.5,-2.5 b 22.5,-2.5 c 22.5,16.5 d -2.5,16.5"));
  /* the mouth closes, and a new courtyard is there */
  UT_CHECK(is_text(b.of(kMouth, -1), "a -1,-1 b 11,-1 j 11,4.5 k 11,11 l -1,11 | d 5,4.5 e 5,3 f 3,3 g 3,7 h 5,7"));
}

/* What is narrower than 1 cm after the move is gone, and the corners are still at the distance. */
void test_narrow()
{
  InsetBench b;
  b.of(kCourt, 1.49);
  UT_CHECK(b.profile(1).rings() == 2);
  UT_CHECK(is_text(b.of(kCourt, 1.5), "a 1.5,1.5 p 6.5,1.5 s 6.5,8.5 r 13.5,8.5 a:2 13.5,1.5 b 18.5,1.5 c 18.5,12.5 "
                                      "d 1.5,12.5"));
  UT_CHECK(is_text(b.of(kMouth, -0.5), "a -0.5,-0.5 b 10.5,-0.5 j 10.5,4.5 k 10.5,10.5 l -0.5,10.5 | d 5.5,4.5 "
                                       "e 5.5,2.5 f 2.5,2.5 g 2.5,7.5 h 5.5,7.5"));
  const Corners ell = lettered({{0, 0}, {10, 0}, {10, 5}, {6, 5}, {6, 14}, {0, 14}});
  UT_CHECK(is_text(b.of(ell, 2.5), "a 2.5,2.5 d 3.5,2.5 e 3.5,11.5 f 2.5,11.5"));
  /* a wing in the middle of a side */
  const Corners tee = lettered({{0, 0}, {18, 0}, {18, 8}, {12, 8}, {12, 14}, {8, 14}, {8, 8}, {0, 8}});
  UT_CHECK(is_text(b.of(tee, 2), "a 2,2 b 16,2 c 16,6 g 10,6 h 2,6"));
  for (const double distance : {1.4951, 1.496, 1.4999}) {
    b.of(kCourt, distance);
    const Profile &p = b.profile(1);
    UT_CHECK(p.rings() == 1 && p.size() == 8 && std::fabs(p.x(0) - distance) < 1e-9 &&
             std::fabs(p.x(p.next(0)) - (8 - distance)) < 1e-9 && std::fabs(p.y(p.next(0)) - distance) < 1e-9);
  }
}

/* Many things that happen at the same time and place. */
void test_equal_events()
{
  const Corners plus = lettered({{2, 0}, {4, 0}, {4, 2}, {6, 2}, {6, 4}, {4, 4}, {4, 6}, {2, 6}, {2, 4}, {0, 4},
                                 {0, 2}, {2, 2}});
  const Corners frame = lettered({{0, 0}, {10, 0}, {10, 10}, {0, 10}}, {{3, 3}, {7, 3}, {7, 7}, {3, 7}});
  InsetBench b;
  b.of(plus, 0.75);
  UT_CHECK(b.profile(1).size() == 12 && std::fabs(profile_area(b.profile(1)) - 4.25) < 1e-9);
  UT_CHECK(b.refuses(plus, 1.25, "at 1 m nothing is left"));
  UT_CHECK(is_text(b.of(frame, 1), "a 1,1 b 9,1 c 9,9 d 1,9 | p 2,2 s 2,8 r 8,8 q 8,2"));
  UT_CHECK(b.refuses(frame, 2, "at 1.5 m nothing is left"));
  b.of(circle(12, 50), 45);
  UT_CHECK(b.profile(1).size() == 12);
  UT_CHECK(b.refuses(circle(12, 50), 60, "at 48.296291 m nothing is left")); /* 50 * cos(15 degrees) */
}

void test_corners()
{
  InsetBench b;
  /* a corner of 10 degrees moves by 11.5 times the distance */
  const double t = std::tan(5 * 3.14159265358979323846 / 180), far = 0.5 / std::sin(5 * 3.14159265358979323846 / 180);
  const Corners tip = lettered({{0, 0}, {20, -20 * t}, {20, 20 * t}});
  for (const double distance : {0.5, -0.5}) {
    b.of(tip, distance);
    UT_CHECK(std::fabs(b.profile(1).x(0) - (distance > 0 ? far : -far)) < 1e-9 && far > 5.7 && far < 5.8);
  }
  /* a side shorter than 1 cm is left out, and its neighbours meet */
  const Corners cut = lettered({{0.1, 0}, {10, 0}, {10, 8}, {0, 8}, {0, 0.1}});
  b.of(cut, 0.14);
  UT_CHECK(b.profile(1).size() == 5);
  for (const double distance : {0.165, 0.17, 0.18}) {
    b.of(cut, distance);
    const Profile &p = b.profile(1);
    UT_CHECK(p.size() == 4 && p.key(0) == "a" && p.key(3) == "d" && std::fabs(p.x(0) - distance) < 1e-9 &&
             std::fabs(p.y(0) - distance) < 1e-9);
  }
  /* not if a corner would move by more than 5 cm */
  const Corners blunt = lettered({{0, 0}, {20, -0.8}, {20, 0.86}, {0, 0.06}});
  UT_CHECK(b.refuses(blunt, 0.0265, "the side from \"d\" to \"a\" is 0.009077"));
  b.of(blunt, 0.02);
  b.of(blunt, 0.0305);
}

/* ---- Keys and ids ---- */

void test_keys()
{
  /* a number that another corner has is left out */
  Corners taken = kCourt;
  taken[2].key = "a:2";
  InsetBench b;
  UT_CHECK(is_text(b.of(taken, 2), "a 2,2 p 6,2 s 6,9 r 14,9 a:3 14,2 b 18,2 a:2 18,12 d 2,12"));

  /* the pieces of a side keep the id of the side, or get one from it and their number */
  const auto id_of = [&](int output, std::string_view key) {
    const Profile &p = b.profile(output);
    for (int i = 0; i < p.size(); i++) {
      if (p.key(i) == key) {
        return p.id(i);
      }
    }
    UT_CHECK(false);
    return PersistentId();
  };
  b.of(kCourt, 2);
  const PersistentId piece = id_of(1, "a:2");
  std::set<PersistentId> ids;
  for (int i = 0; i < b.profile(1).size(); i++) {
    const std::string_view key = b.profile(1).key(i);
    UT_CHECK(key == "a:2" || id_of(1, key) == id_of(0, key));
    UT_CHECK(b.profile(1).draw_key(i) == shape::corner_draw_key(key));
    ids.insert(b.profile(1).id(i));
  }
  UT_CHECK(int(ids.size()) == b.profile(1).size());
  b.of(kCourt, 1.75);
  UT_CHECK(id_of(1, "a:2") == piece);

  /* three courtyards. The first move cuts the side once, the second one cuts what is left twice */
  Corners three = lettered({{0, 0}, {30, 0}, {30, 14}, {0, 14}}, {{4, 3}, {6, 3}, {6, 6}, {4, 6}});
  int ring = 2;
  for (const double x : {12.0, 22.0}) {
    const std::string name = ring == 2 ? "t" : "u";
    three.push_back({name + "0", x, 4, ring});
    three.push_back({name + "1", x + 2, 4, ring});
    three.push_back({name + "2", x + 2, 6, ring});
    three.push_back({name + "3", x, 6, ring});
    ring++;
  }
  InsetBench two(true);
  UT_CHECK(is_text(two.of(three, 1.75, 0.5),
                   "s 2.25,8.25 r 8.25,8.25 a:2 8.25,2.25 t0 9.75,2.25 t3 9.75,8.25 t2 16.25,8.25 a:2:2 16.25,2.25 "
                   "u0 19.75,2.25 u3 19.75,8.25 u2 26.25,8.25 a:2:3 26.25,2.25 b 27.75,2.25 c 27.75,11.75 d 2.25,11.75"));
}

void test_ids_of_groups()
{
  DefMaker d(shape_table(), "d1");
  const std::string made = d.add("profile.make", {{"corners", corner_list(kCourt)}});
  d.out("profile", d.add("profile.inset", {{"profile", made}, {"distance", number(2)}}));
  ShapeBench b;
  use_two_depths(b, d, {"profile"});
  b.run_ok();
  UT_CHECK(same_but_ids(b.profile(0).corners(), b.profile(1).corners()));
  std::set<PersistentId> ids;
  for (int output = 0; output < 2; output++) {
    for (int i = 0; i < b.profile(output).size(); i++) {
      ids.insert(b.profile(output).id(i));
    }
  }
  UT_CHECK(int(ids.size()) == 2 * b.profile(0).size());
}

/* ---- Errors ---- */

void test_refusals()
{
  InsetBench b;
  b.of(kRooms, 0.25);
  UT_CHECK(b.refuses(kRooms, 0.496, "which is less than 1 cm"));
  for (const double distance : {0.5, 0.501, 0.75, 1.75, 2.5, 100.0}) {
    UT_CHECK(b.refuses(kRooms, distance, "m, but at 0.5 m the outline falls apart, and a profile holds only one."));
  }
  UT_CHECK(b.refuses(kRooms, 0.75, "profile.inset: the distance is 0.75 m, but at 0.5 m"));
  b.of(kRooms, -3);
  for (const double distance : {4.0, 4.5, 1e300}) {
    UT_CHECK(b.refuses(kBlock, distance, "m, but at 4 m nothing is left of the outline."));
  }
  UT_CHECK(b.refuses(kBlock, 3.998, "which is less than 1 cm"));
  UT_CHECK(b.refuses(kBlock, -1e300, "but outwards 67108864 m are the most"));
  UT_CHECK(b.refuses(kBlock, -67108860, "is more than 67108864 m from the origin"));

  b.of(circle(256, 50), 1);
  UT_CHECK(b.profile(1).size() == 256);
  UT_CHECK(b.refuses(circle(257, 50), 1,
                     "profile.inset: the distance is 1 m, but the outline has 257 corners, and only 256 are allowed"));
}

/* ---- Against slow calculations ---- */

/* Outlines with right angles against cells: areas, courtyards, and the distances that the errors name. */
void test_random_blocks()
{
  InsetBench b;
  Random rng(5);
  int made = 0, ends = 0, close = 0;
  for (int round = 0; round < 250; round++) {
    const Corners corners = random_blocks(rng, 3 + rng.below(3), 0.25);
    const OutlineCells cells = cells_of(corners);
    bool gone = false;
    const double end = cells.first_end(gone);
    const Corners turned = round % 2 ? turned_exactly(corners, 7, 1 + round % 6, 300, -200) : corners;
    /* the distance that is named is right: it works before that, and not after */
    if (end > 0.02) {
      b.of(turned, end - 0.0052);
    }
    string text = "m, but at ";
    append_float(text, end);
    append(text, gone ? " m nothing is left" : " m the outline falls apart");
    UT_CHECK(b.refuses(turned, end + 0.0005, text.c_str()));
    for (int i = 0; i < 4; i++) {
      const double distance = (1 + rng.below(400)) * (i % 2 ? -0.005 : 0.005);
      b.give(turned, distance);
      if (distance > end - 1e-9) {
        UT_CHECK(!b.attempt());
        ends++;
        continue;
      }
      double nearest = 1;
      for (const double event : cells.events()) {
        nearest = std::min(nearest, std::fabs(event - std::fabs(distance)));
      }
      if (!b.attempt()) {
        const std::string why = b.r.error.describe().c_str();
        UT_CHECK(nearest < 0.0051 && (why.find("less than 1 cm") != std::string::npos ||
                                      why.find("cross or touch") != std::string::npos));
        close++;
        continue;
      }
      const OutlineCells::Moved want = cells.moved(distance);
      /* beside an event, what is narrower than 1 cm can be missing */
      const bool beside = nearest < 0.0056;
      UT_CHECK(want.parts == 1 && (beside || b.profile(1).rings() == want.holes + 1));
      UT_CHECK(std::fabs(profile_area(b.profile(1)) - want.area) < (beside ? 1 : 1e-6));
      made++;
    }
  }
  printf("  profile.inset: %d moves of outlines with right angles, %d beyond the end, %d too close\n", made, ends, close);
  UT_CHECK(made > 600 && ends > 20);
}

/* Slanted outlines: every corner is at the distance from the side that its key names, and two half moves are one. */
void test_random_stars()
{
  InsetBench b;
  Random rng(6);
  int made = 0;
  for (int round = 0; round < 600; round++) {
    Corners corners;
    const int size = 5 + rng.below(20);
    for (int i = 0; i < size; i++) {
      const double angle = (i + rng.below(500) * 0.001) * (6.283185307179586 / size), far = 8 + rng.below(1200) * 0.01;
      corners.push_back({std::to_string(i), far * std::cos(angle), far * std::sin(angle)});
    }
    const double distance = (1 + rng.below(200)) * (round % 2 ? -0.01 : 0.01);
    b.give(corners, distance);
    if (!b.attempt()) {
      continue;
    }
    made++;
    const Profile p = b.profile(1);
    for (int i = 0; i < p.size(); i++) {
      const int side = std::atoi(std::string(p.key(i)).c_str()); /* also of 3:2 */
      const CornerEntry &from = corners[side], &to = corners[(side + 1) % size];
      const double x = to.x - from.x, y = to.y - from.y, length = std::hypot(x, y);
      for (const int end : {i, p.next(i)}) {
        UT_CHECK(std::fabs((x * (p.y(end) - from.y) - y * (p.x(end) - from.x)) / length - distance) < 1e-3);
      }
      UT_CHECK((p.x(p.next(i)) - p.x(i)) * x + (p.y(p.next(i)) - p.y(i)) * y > 0);
    }
    b.give(corners, distance / 2);
    if (b.attempt()) {
      const Profile half = b.profile(1);
      Corners again;
      for (int i = 0; i < half.size(); i++) {
        again.push_back({std::string(half.key(i)), half.x(i), half.y(i), half.ring(i)});
      }
      b.give(again, distance / 2);
      UT_CHECK(b.attempt());
      /* a short side that was left out can make a difference */
      UT_CHECK(b.profile(1).size() != p.size() || std::fabs(profile_area(b.profile(1)) - profile_area(p)) < 0.01);
    }
  }
  printf("  profile.inset: %d moves of slanted outlines\n", made);
  UT_CHECK(made > 400);
}

/* ---- The calculation itself ---- */

/* The faces of a whole run, as a roof needs them. */
void test_faces()
{
  shape::Outline block;
  for (const CornerEntry &c : kBlock) {
    block.points.append(shape::OutlinePoint(c.x, c.y, 0));
  }
  block.starts = {0, 4};
  for (const double tolerance : shape::kSkeletonTolerances) {
    shape::Skeleton s;
    const char *why = "";
    UT_CHECK(shape::make_skeleton(block, {tolerance}, s, why));
    /* four corners and the two ends of the ridge */
    UT_CHECK(s.nodes.size() == 6 && s.sides() == 4 && s.rest.size() == 0 && s.reached == 4 && s.fell_apart < 0);
    for (int side = 0; side < 4; side++) {
      const std::span<const int> face = s.face(side);
      UT_CHECK(face.size() == (side % 2 ? 3 : 4) && face[0] == side && face[1] == (side + 1) % 4);
      for (const int node : face) {
        UT_CHECK(std::fabs(s.distance_to(side, s.nodes[node].at) - s.nodes[node].distance) < 1e-9);
        UT_CHECK(s.nodes[node].distance == (node < 4 ? 0 : 4));
      }
    }
  }
  /* around the outline there is no end */
  std::reverse(block.points.begin(), block.points.end());
  shape::Skeleton s;
  const char *why = nullptr;
  UT_CHECK(!shape::make_skeleton(block, {}, s, why) && why);
  UT_CHECK(shape::make_skeleton(block, {3e-4, 2}, s, why) && s.rest.size() == 4 && s.reached == 2);
}

/* ---- Saving, and the same bits ---- */

void test_saved()
{
  InsetBench b;
  b.of(kCourt, 2);
  const Hash128 hash = b.r.outputs[1].hash();
  b.cache.clear();
  b.run_ok();
  UT_CHECK(b.r.outputs[1].hash() == hash);

  const TypeFns &fns = b.table->type(b.table->find_type(shape::kProfileType))->fns;
  const ReadContext context{*b.table, Limits().max_depth};
  for (const double distance : {2.0, 1.49, -1.0, -2.5}) {
    b.of(turned_exactly(kCourt, 5, 2, 1000, -3000), distance);
    string bytes, back, why;
    fns.write(b.profile(1), bytes);
    const ObjectPtr again = fns.read(context, view(bytes), why);
    UT_CHECK(again && corners_text(static_cast<const Profile &>(*again)) == corners_text(b.profile(1)));
    if (again) {
      fns.write(*again, back);
      UT_CHECK(back == bytes);
    }
  }

  /* through the state of a graph */
  DefMaker d(shape_table(), "d1");
  const std::string made = d.add("profile.make", {{"corners", corner_list(kCourt)}});
  const std::string moved = d.add("profile.inset", {{"profile", made}, {"distance", number(2)}});
  const std::string read = d.add("feedback.read.profile", {{"initial", made}});
  d.add("feedback.write.profile", {{"pair", other_output(read, "pair")}, {"value", moved}});
  d.out("profile", read);
  ShapeBench f(d);
  f.run_ok();
  State state;
  Error error;
  UT_CHECK(read_state(view(write_state(*f.table, f.state)), *f.table, f.limits, state, error));
  f.state = state;
  f.run_ok();
  UT_CHECK(is_text(corners_text(f.profile(0)), "a 2,2 p 6,2 s 6,9 r 14,9 a:2 14,2 b 18,2 c 18,12 d 2,12"));
}

void test_table()
{
  UT_CHECK(shape_table().op(shape_table().find_op("profile.inset"))->tier == OpTier::Exact);
}

const char *const kHash = "0488f3738819bd59e3e698c06b6d07d3";

} // namespace

int main(int argc, char **argv)
{
  if (argc == 2 && !strcmp(argv[1], "--hash")) {
    printf("%s\n", inset_hash().c_str());
    return ut_test_end();
  }
  test_blocks();
  test_courtyards();
  test_narrow();
  test_equal_events();
  test_corners();
  test_keys();
  test_ids_of_groups();
  test_refusals();
  test_random_blocks();
  test_random_stars();
  test_faces();
  test_saved();
  test_table();
  UT_CHECK(is_text(inset_hash(), kHash));
  return ut_test_end();
}
