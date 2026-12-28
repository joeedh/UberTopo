/* shape/: the op body.realize (docs/plans/2026-12-24-barriers-and-power-lines/ops.md). test_shape_realize_random.cc
 * has random placements.
 *
 *   test_shape_realize             all tests
 *   test_shape_realize --hashes    prints the hashes that every compiler has to give, after a change
 *   test_shape_realize --times     measures; nothing is compared with a limit
 *   test_shape_realize --dump DIR  writes bodies as JSON into the folder DIR, in the form of support/shape_dump.h */

#include "support/proc_op_times.h"
#include "support/proc_sizes.h"
#include "support/shape_joins.h"

#include "ubertopo/shape/join/placed_part.h"

#include <chrono>
#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

using Faces = std::map<PersistentId, BodyFacts::Face>;

/** A quarter turn about z, to the left. */
const std::array<double, 4> kLeft = {1, 0, 0, 1};
/** About no axis of the grid. */
const std::array<double, 4> kSkewTurn = {1, 0.3, -0.2, 0.45};

/** The spaces of the body, which has to pass the full check. */
std::string spaces_text(const Body &body)
{
  UT_CHECK(passes_full_check(body));
  return BodyFacts(body).text();
}
/** How many elements of @p a are in @p b too, with the same id and value. */
template <class V> int same_in(const std::map<PersistentId, V> &a, const std::map<PersistentId, V> &b)
{
  int count = 0;
  for (const auto &[id, value] : a) {
    const auto other = b.find(id);
    count += other != b.end() && other->second == value ? 1 : 0;
  }
  return count;
}
/** How many ids of @p a are in @p b. */
template <class V> int ids_in(const std::map<PersistentId, V> &a, const std::map<PersistentId, V> &b)
{
  int count = 0;
  for (const auto &[id, value] : a) {
    count += int(b.count(id));
  }
  return count;
}
/** A block of 1 m. */
Mesh cube(const char *material = "")
{
  return made_of(box({0, 0, 0}, {1, 1, 1}), material);
}
/** An L, which differs from its mirror image. */
Mesh angle()
{
  return prism({{0, 0}, {2, 0}, {2, 1}, {1, 1}, {1, 3}, {0, 3}}, 0, 0.5);
}

/* ---- A pole ---- */

void test_pole()
{
  JoinBench b;
  const Body &body = b.of(poles_at({{0, 0, 0}}), true);
  /* the pole goes through the arm, which is two pieces then, and an insulator stands on each of the three */
  UT_CHECK(is_text(spaces_text(body), "solid 0.3969 wood 39\n"
                                      "solid 0.01324 wood 12\n"
                                      "solid 0.01324 wood 12\n"
                                      "solid 0.0007367 glass 81 wood 1\n"
                                      "solid 0.0007367 glass 81 wood 1\n"
                                      "solid 0.0007367 glass 81 wood 1"));
  UT_CHECK(body.k.faces.live_count() == 294);
  /* the sides of the pole and of the insulators aren't exactly flat */
  UT_CHECK(b.whole_number(1) > 0 && b.whole_number(1) < 294);
  const BodyFacts facts(body);
  UT_CHECK(facts.equal_draw_keys() == 0);
  /* the same in a group, where every id is another one */
  const BodyFacts nested(b.body(3));
  UT_CHECK(facts.without_ids() == nested.without_ids() && ids_in(facts.faces, nested.faces) == 0);
  UT_CHECK(b.whole_number(4) == b.whole_number(1));

  /* the part of the pole in the steel arm stays wood */
  UT_CHECK(is_text(spaces_text(b.of(poles_at({{0, 0, 0}}, "steel"))), "solid 0.3969 wood 39\n"
                                                                      "solid 0.01324 steel 6 wood 6\n"
                                                                      "solid 0.01324 steel 6 wood 6\n"
                                                                      "solid 0.0007367 glass 81 steel 1\n"
                                                                      "solid 0.0007367 glass 81 steel 1\n"
                                                                      "solid 0.0007367 glass 81 wood 1"));
  /* the first table keeps its volume: if that is the arm, then it is whole and goes through the pole */
  std::vector<PartRows> tables = poles_at({{0, 0, 0}}, "steel");
  std::swap(tables[0], tables[1]);
  UT_CHECK(is_text(spaces_text(b.of(tables)), "solid 0.3946 steel 6 wood 27\n"
                                             "solid 0.02883 steel 18\n"
                                             "solid 0.0007367 glass 81 steel 1\n"
                                             "solid 0.0007367 glass 81 steel 1\n"
                                             "solid 0.0007367 glass 81 wood 1"));
}

/* Parts that overlap by 1 cm, touch exactly and are 1 cm apart. The face between two parts is that of the first. */
void test_near()
{
  JoinBench b;
  const auto two = [](double at) {
    return std::vector<PartRows>{{"low", cube("wood"), placed_at({{0, 0, 0}})},
                                 {"high", cube("steel"), placed_at({{0, 0, at}})}};
  };
  UT_CHECK(is_text(spaces_text(b.of(two(0.99))), "solid 1 wood 6\nsolid 0.99 steel 5 wood 1"));
  UT_CHECK(is_text(spaces_text(b.of(two(1))), "solid 1 steel 5 wood 1\nsolid 1 wood 6"));
  UT_CHECK(is_text(spaces_text(b.of(two(1.01))), "solid 1 steel 6\nsolid 1 wood 6"));
  /* the smallest step of the grid apart: two bodies again */
  UT_CHECK(is_text(spaces_text(b.of(two(1 + shape::kStep))), "solid 1 steel 6\nsolid 1 wood 6"));
}

/* ---- Ids and draw keys ---- */

void test_ids_of_copies()
{
  JoinBench b;
  const auto cubes = [&](std::vector<Placed> rows) {
    return BodyFacts(b.of({{"cubes", cube("wood"), std::move(rows)}}));
  };
  const BodyFacts one = cubes({{7, frame_at(5, 0, 0)}});
  UT_CHECK(one.faces.size() == 6 && one.points.size() == 8 && one.spaces.size() == 1);
  UT_CHECK(is_text(one.text(), "solid 1 wood 6"));
  /* an added or a moved part leaves the others alone */
  const BodyFacts three = cubes({{1, frame_at(0, 0, 0)}, {7, frame_at(5, 0, 0)}, {8, frame_at(9, 0, 0)}});
  UT_CHECK(three.faces.size() == 18 && three.equal_draw_keys() == 0);
  UT_CHECK(same_in(one.faces, three.faces) == 6 && same_in(one.points, three.points) == 8);
  const BodyFacts moved = cubes({{8, frame_at(9, 1, 0)}, {7, frame_at(5, 0, 0)}, {1, frame_at(0, 0, 0)}});
  UT_CHECK(same_in(three.faces, moved.faces) == 12 && ids_in(three.faces, moved.faces) == 18);
  /* the draw keys of the moved one stay too */
  int equal = 0;
  for (const auto &[id, face] : three.faces) {
    equal += moved.faces.at(id).draw_key == face.draw_key ? 1 : 0;
  }
  UT_CHECK(equal == 18);
  /* the name of the table is in the draw keys, and not in the ids */
  const BodyFacts renamed(b.of({{"blocks", cube("wood"), {{7, frame_at(5, 0, 0)}}}}));
  UT_CHECK(ids_in(one.faces, renamed.faces) == 6 && same_in(one.faces, renamed.faces) == 0);
}

void test_ids_of_joined()
{
  JoinBench b;
  const auto pole = [&](double arm_at, bool third) {
    std::vector<PartRows> tables = poles_at({{0, 0, 0}});
    tables[1].rows[0].frame.at[2] = arm_at;
    tables.pop_back();
    tables.push_back({"caps", made_of(box({-0.2, -0.2, 0}, {0.2, 0.2, 0.05}), "zinc"), {}});
    if (third) {
      tables.back().rows = placed_at({{0, 0, 9}});
    }
    return BodyFacts(b.of(tables));
  };
  const BodyFacts first = pole(8.7, false);
  UT_CHECK(first.faces.size() == 48);
  /* the arm 1 cm lower: all faces and spaces keep their ids */
  const BodyFacts lower = pole(8.69, false);
  UT_CHECK(ids_in(first.faces, lower.faces) == int(first.faces.size()) && lower.faces.size() == first.faces.size());
  UT_CHECK(ids_in(first.spaces, lower.spaces) == 3 && ids_in(first.points, lower.points) == int(first.points.size()));
  /* a cap joins: what was there keeps its ids, also the top of the pole, which is under the cap now */
  const BodyFacts capped = pole(8.7, true);
  UT_CHECK(capped.faces.size() == 48 + 6 && capped.spaces.size() == 4 && capped.equal_draw_keys() == 0);
  UT_CHECK(ids_in(first.faces, capped.faces) == 48 && ids_in(first.spaces, capped.spaces) == 3);
  UT_CHECK(ids_in(first.points, capped.points) == int(first.points.size()));
  for (const auto &[id, face] : first.faces) {
    UT_CHECK(capped.faces.at(id).draw_key == face.draw_key);
  }

  /* one prototype many times in one group, and in several */
  std::vector<std::array<double, 3>> row;
  for (int i = 0; i < 12; i++) {
    row.push_back({i * 1.0 + (i >= 8 ? 1 : 0), 0, 0});
  }
  const BodyFacts line(b.of({{"cubes", cube("wood"), placed_at(row)}}));
  UT_CHECK(line.spaces.size() == 12 && line.faces.size() == 72 - 10 && line.equal_draw_keys() == 0);
}

/* ---- Placing ---- */

/** The faces that a part has to have, worked out from its points. */
std::multiset<std::vector<std::array<int64_t, 3>>> expected_faces(const Mesh &m, const Placed &p)
{
  const FrameMatrix to = matrix_of(p.frame);
  const BodyParts parts = parts_from(m);
  std::multiset<std::vector<std::array<int64_t, 3>>> out;
  for (const Mesh::Face &f : m.faces) {
    std::vector<std::array<int64_t, 3>> corners;
    for (const std::vector<int> &loop : f.loops) {
      for (const int i : loop) {
        const auto v = geom::to_double3<geom::Lattice>(parts.vertices[i].at);
        const double from[3] = {v[0], p.mirrored ? -v[1] : v[1], v[2]};
        std::array<int64_t, 3> at;
        for (int r = 0; r < 3; r++) {
          at[r] = int64_t(std::floor(to.m[r][0] * from[0] + to.m[r][1] * from[1] + to.m[r][2] * from[2] +
                                     p.frame.at[r] / shape::kStep + 0.5));
        }
        corners.push_back(at);
      }
    }
    std::sort(corners.begin(), corners.end());
    out.insert(corners);
  }
  return out;
}

void test_places()
{
  JoinBench b;
  const std::array<double, 3> at = {12.34567, -3.21, 0.777};
  const Frame here = frame_at(at[0], at[1], at[2]);
  for (const bool mirrored : {false, true}) {
    for (const std::array<double, 4> &turn : std::vector<std::array<double, 4>>{
             {1, 0, 0, 0}, kLeft, {1, 1, 1, 1}, {0, 1, 0, 0}, kSkewTurn})
    {
      const Placed p = {3, turned_by(here, turn), mirrored};
      const BodyFacts facts(b.of({{"angles", made_of(angle(), "steel"), {p}}}));
      UT_CHECK(passes_full_check(b.body(0)));
      std::multiset<std::vector<std::array<int64_t, 3>>> got;
      for (const auto &[id, face] : facts.faces) {
        got.insert(face.corners);
        UT_CHECK(face.side[0] == PersistentId() && !(face.side[1] == PersistentId()));
      }
      UT_CHECK(got == expected_faces(angle(), p));
      /* a face turned the wrong way round would make the volume negative */
      const bool exact = turn != kSkewTurn;
      UT_CHECK(near(facts.volume(Occupancy::Solid), 2, exact ? 1e-12 : 1e-4));
      UT_CHECK(b.whole_number(1) == (exact ? 0 : 8)); /* the points of all faces are rounded */
    }
  }
}

/* A mirrored part that is joined with one that isn't. */
void test_mirrored_pair()
{
  JoinBench b;
  const std::vector<PartRows> pair = {
      {"angles", made_of(angle(), "steel"), {{0, frame_at(0, 0, 0)}, {1, frame_at(0, 0, 0), true}}}};
  const BodyFacts facts(b.of(pair));
  UT_CHECK(is_text(spaces_text(b.body(0)), "solid 2 steel 8\nsolid 2 steel 8"));
  UT_CHECK(facts.faces.size() == 15); /* the one between them once */
}

/* ---- Spaces ---- */

/** Six boards around 3.6 x 3.6 x 2 m. */
std::vector<PartRows> six_boards(std::array<double, 3> at = {0, 0, 0})
{
  const std::vector<Placed> rows = placed_at({at});
  return {{"front", box({0, 0, 0}, {4, 0.2, 2}), rows, "oak"},
          {"back", box({0, 3.8, 0}, {4, 4, 2}), rows, "oak"},
          {"left", box({0, 0.2, 0}, {0.2, 3.8, 2}), rows, "oak"},
          {"right", box({3.8, 0.2, 0}, {4, 3.8, 2}), rows, "oak"},
          {"floor", box({0, 0, -0.2}, {4, 4, 0}), rows, "oak"},
          {"lid", box({0, 0, 2}, {4, 4, 2.2}), rows, "oak"}};
}

void test_six_boards()
{
  JoinBench b;
  std::vector<PartRows> tables = six_boards();
  UT_CHECK(is_text(spaces_text(b.of(tables)), "empty 25.92 oak 6\n"
                                              "solid 3.199 oak 10\n"
                                              "solid 3.199 oak 10\n"
                                              "solid 1.6 oak 8\n"
                                              "solid 1.6 oak 8\n"
                                              "solid 1.44 oak 6\n"
                                              "solid 1.44 oak 6"));
  /* a thing in the box that touches nothing is in the gap, and not outside */
  tables.push_back({"things", cube("clay"), placed_at({{1, 1, 0.5}})});
  UT_CHECK(is_text(spaces_text(b.of(tables)), "empty 24.92 clay 6 oak 6\n"
                                              "solid 3.199 oak 10\n"
                                              "solid 3.199 oak 10\n"
                                              "solid 1.6 oak 8\n"
                                              "solid 1.6 oak 8\n"
                                              "solid 1.44 oak 6\n"
                                              "solid 1.44 oak 6\n"
                                              "solid 1 clay 6"));
  /* without the lid it is outside */
  tables.erase(tables.begin() + 5);
  UT_CHECK(is_text(spaces_text(b.of(tables)), "solid 3.199 oak 10\n"
                                              "solid 1.6 oak 8\n"
                                              "solid 1.6 oak 8\n"
                                              "solid 1.44 oak 6\n"
                                              "solid 1.44 oak 6\n"
                                              "solid 1 clay 6"));
}

/* A box in a box in a box, each made of boards: the innermost gap counts. */
void test_nested_gaps()
{
  JoinBench b;
  std::vector<PartRows> tables = six_boards();
  const auto add_boards = [&](const char *name, double low, double high) {
    const double w = 0.05;
    std::vector<PartRows> boards = {
        {"front", box({low, low, low}, {high, low + w, high}), placed_at({{0, 0, 0}})},
        {"back", box({low, high - w, low}, {high, high, high}), placed_at({{0, 0, 0}})},
        {"left", box({low, low + w, low}, {low + w, high - w, high}), placed_at({{0, 0, 0}})},
        {"right", box({high - w, low + w, low}, {high, high - w, high}), placed_at({{0, 0, 0}})},
        {"floor", box({low, low, low - w}, {high, high, low}), placed_at({{0, 0, 0}})},
        {"lid", box({low, low, high}, {high, high, high + w}), placed_at({{0, 0, 0}})}};
    for (PartRows &t : boards) {
      t.name += name;
      tables.push_back(t);
    }
  };
  add_boards(" 2", 0.4, 1.8);
  add_boards(" 3", 0.6, 1.6);
  tables.push_back({"thing", box({1, 1, 1}, {1.1, 1.1, 1.1}), placed_at({{0, 0, 0}}), "clay"});
  for (int order = 0; order < 2; order++) {
    const BodyFacts facts(b.of(tables));
    UT_CHECK(passes_full_check(b.body(0)) && facts.spaces.size() == 18 + 3 + 1);
    std::set<std::string> gaps;
    for (const auto &[id, space] : facts.spaces) {
      if (space.inside == Occupancy::Empty) {
        char volume[40];
        snprintf(volume, sizeof(volume), "%.3f%s", space.volume, space.materials.count("clay") > 0 ? " clay" : "");
        gaps.insert(volume);
      }
    }
    UT_CHECK(gaps == std::set<std::string>({"22.981", "1.266", "0.809 clay"}));
    std::reverse(tables.begin(), tables.end());
  }
}

/* Sheets that divide a room, or the gap between six boards. Two pieces can have the same face as the smallest one of
 * all around them, and still need ids of their own. */
void test_divided()
{
  JoinBench b;
  const std::vector<PartRows> boards = {
      {"floor", box({-0.2, -0.2, -0.2}, {2.2, 2.2, 0}), placed_at({{0, 0, 0}, {0, 0, 2.2}})},
      {"left", box({-0.2, -0.2, 0}, {0, 2.2, 2}), placed_at({{0, 0, 0}, {2.2, 0, 0}})},
      {"front", box({0, -0.2, 0}, {2, 0, 2}), placed_at({{0, 0, 0}, {0, 2.2, 0}})}};
  const std::vector<PartRows> room = {
      {"rooms", hollow_box({-0.2, -0.2, -0.2}, {2.2, 2.2, 2.2}, 0.2), placed_at({{0, 0, 0}})}};
  for (const bool gap : {false, true}) {
    int shared = 0;
    for (int key = 0; key < 8; key++) {
      std::vector<PartRows> tables = gap ? boards : room;
      PartRows sheets("sheets", standing_sheet({{-0.1, 0}, {2.1, 0}}, -0.1, 2.1), {});
      for (int i = 1; i <= 4; i++) {
        sheets.rows.push_back({10 * key + i, frame_at(0, 0.25 * i, 0)});
      }
      tables.push_back(sheets);
      const BodyFacts facts(b.of(tables));
      UT_CHECK(passes_full_check(b.body(0)) && near(facts.volume(Occupancy::Empty), 8, 1e-9));
      std::map<PersistentId, PersistentId> smallest; /* by space */
      for (const auto &[id, face] : facts.faces) {
        smallest.emplace(face.side[0], id);
        smallest.emplace(face.side[1], id);
      }
      std::set<PersistentId> different;
      int empty = 0;
      for (const auto &[id, space] : facts.spaces) {
        if (space.inside == Occupancy::Empty) {
          empty++;
          different.insert(smallest[id]);
        }
      }
      UT_CHECK(empty == 5);
      shared += empty - int(different.size());
    }
    UT_CHECK(shared > 0);
  }
}

/* One part inside another, whose faces aren't near. */
void test_inside()
{
  JoinBench b;
  const PartRows big = {"big", made_of(box({0, 0, 0}, {4, 4, 4}), "stone"), placed_at({{0, 0, 0}})};
  const PartRows small = {"small", cube("gold"), placed_at({{1, 1, 1}})};
  /* the first keeps its volume: the small one is lost, or lies in a hole */
  UT_CHECK(is_text(spaces_text(b.of({big, small})), "solid 64 stone 6"));
  UT_CHECK(is_text(spaces_text(b.of({small, big})), "solid 63 gold 6 stone 6\nsolid 1 gold 6"));
  /* in the room of a hollow box, it stands free */
  const PartRows hollow = {"hollow", made_of(hollow_box({0, 0, 0}, {4, 4, 4}, 0.5), "stone"), placed_at({{0, 0, 0}})};
  for (const std::vector<PartRows> &tables : {std::vector<PartRows>{hollow, small}, {small, hollow}}) {
    UT_CHECK(is_text(spaces_text(b.of(tables)), "solid 37 stone 12\nempty 26 gold 6 stone 6\nsolid 1 gold 6"));
  }
}

/* A region whose content nobody knows stays so, alone and joined. */
void test_unknown()
{
  JoinBench b;
  Mesh unknown = cube("wood");
  unknown.spaces[0] = Occupancy::Unknown;
  UT_CHECK(is_text(spaces_text(b.of({{"a", unknown, placed_at({{0, 0, 0}})}})), "unknown 1 wood 6"));
  UT_CHECK(is_text(spaces_text(b.of({{"a", unknown, placed_at({{0, 0, 0}, {1, 0, 0}})}})),
                   "unknown 1 wood 6\nunknown 1 wood 6"));
}

/* ---- Sheets ---- */

/** A fence of 10 m and five posts, in its line or beside it. */
std::vector<PartRows> fence(bool beside, bool posts_first)
{
  const double y = beside ? 0 : -0.05;
  std::vector<PartRows> out = {
      {"sheets", made_of(standing_sheet({{0, 0}, {10, 0}}, 0, 2), "mesh"), placed_at({{0, 0, 0}})},
      {"posts", made_of(box({-0.05, y, 0}, {0.05, y + 0.1, 2.2}), "steel"),
       placed_at({{0, 0, 0}, {2.5, 0, 0}, {5, 0, 0}, {7.5, 0, 0}, {10, 0, 0}})}};
  out[0].body = [sheet = made_of(standing_sheet({{0, 0}, {10, 0}}, 0, 2), "mesh")] {
    Mesh m = sheet;
    m.thickness = 0.003;
    return parts_from(m);
  };
  if (posts_first) {
    std::swap(out[0], out[1]);
  }
  return out;
}
/** How far the faces with the material reach along x together, in metres. */
double sheet_length(const BodyFacts &facts, const char *material)
{
  double sum = 0;
  for (const auto &[id, face] : facts.faces) {
    if (face.material == material) {
      UT_CHECK(face.thickness == 0.003);
      sum += double(face.corners.back()[0] - face.corners.front()[0]) * shape::kStep;
    }
  }
  return sum;
}

void test_fence()
{
  JoinBench b;
  for (const bool beside : {false, true}) {
    for (const bool posts_first : {false, true}) {
      const BodyFacts facts(b.of(fence(beside, posts_first)));
      /* posts in the line of the sheet take its place, in both orders. Beside it, their faces do. */
      UT_CHECK(facts.spaces.size() == 5 && near(facts.volume(Occupancy::Solid), 5 * 0.022, 1e-3));
      UT_CHECK(facts.faces.size() == (beside ? 4 + 5 * 6 : 4 + 2 * 7 + 3 * 8) && facts.equal_draw_keys() == 0);
      UT_CHECK(near(sheet_length(facts, "mesh"), 9.6, 1e-3) && passes_full_check(b.body(0)));
    }
  }
  /* a sheet alone, and two that cross */
  const Mesh sheet = made_of(standing_sheet({{0, 0}, {10, 0}}, 0, 2), "mesh");
  const BodyFacts alone(b.of({{"sheets", sheet, placed_at({{0, 0, 0}, {0, 1, 0}})}}));
  UT_CHECK(alone.faces.size() == 2 && alone.spaces.empty() && passes_full_check(b.body(0)));
  const BodyFacts cross(
      b.of({{"sheets", sheet, {{0, frame_at(0, 0, 0)}, {1, turned_by(frame_at(5, -5, 0), kLeft)}}}}));
  UT_CHECK(cross.faces.size() == 4 && cross.spaces.empty() && passes_full_check(b.body(0)));
}

/* ---- Columns ---- */

void test_materials()
{
  JoinBench b;
  Mesh half = cube();
  /* the column fills what has no material, and nothing else */
  const auto names = [&](Mesh mesh, const char *column) {
    std::set<std::string> out;
    for (const auto &[id, face] : BodyFacts(b.of({{"a", std::move(mesh), placed_at({{0, 0, 0}}), column}})).faces) {
      out.insert(face.material);
    }
    return out;
  };
  UT_CHECK(names(half, "zinc") == std::set<std::string>{"zinc"});
  UT_CHECK(names(made_of(half, "oak"), "zinc") == std::set<std::string>{"oak"});
  UT_CHECK(names(half, "") == std::set<std::string>{""});
}

void test_columns()
{
  JoinBench b;
  Mesh with = cube("wood"), without = cube("steel");
  with.numbers["user.age"] = 7.5;
  with.wholes["user.lot"] = 12;
  without.numbers["user.age"] = 3;
  for (const double at : {1.0, 5.0}) { /* joined and copied */
    const BodyFacts facts(
        b.of({{"a", with, placed_at({{0, 0, 0}})}, {"b", without, placed_at({{at, 0, 0}})}}));
    UT_CHECK(facts.parts.columns.size() == 2);
    UT_CHECK(is_text(facts.parts.columns[0].name.c_str(), "user.age"));
    UT_CHECK(is_text(facts.parts.columns[1].name.c_str(), "user.lot"));
    const Cells &age = *facts.parts.columns[0].cells, &lot = *facts.parts.columns[1].cells;
    for (int i = 0; i < int(facts.parts.faces.size()); i++) {
      const bool wood = facts.faces.at(facts.parts.faces[i].id).material == "wood";
      UT_CHECK(age.as_float(i) == (wood ? 7.5 : 3) && lot.whole(i) == (wood ? 12 : 0));
    }
  }
}

/* ---- Groups ---- */

/* What is joined doesn't depend on the order of the rows. */
void test_groups()
{
  JoinBench b;
  /* the third touches the first two, which don't touch each other; the fourth is alone */
  std::vector<Placed> rows = placed_at({{0, 0, 0}, {1.75, 0, 0}, {0.875, 0.5, 0}, {1, 3, 0}});
  const auto by_key = [](const Placed &x, const Placed &y) { return x.key < y.key; };
  int orders = 0;
  do {
    const BodyFacts facts(b.of({{"cubes", cube(), rows}}));
    UT_CHECK(facts.spaces.size() == 4 && near(facts.volume(Occupancy::Solid), 4 - 2 * 0.0625, 1e-9));
    /* of two that overlap, the first one is whole */
    double least = 1;
    for (const auto &[id, space] : facts.spaces) {
      least = std::min(least, space.volume);
    }
    int place[4];
    for (int i = 0; i < 4; i++) {
      place[rows[i].key] = i;
    }
    UT_CHECK(near(least, place[2] > place[0] && place[2] > place[1] ? 0.875 : 0.9375, 1e-9));
    orders++;
  } while (std::next_permutation(rows.begin(), rows.end(), by_key));
  UT_CHECK(orders == 24);
}

/* ---- Few parts ---- */

void test_nothing()
{
  JoinBench b;
  const BodyFacts none(b.of({{"cubes", cube(), {}}}));
  UT_CHECK(none.faces.empty() && none.points.empty() && none.spaces.empty() && b.whole_number(1) == 0);
  const BodyFacts one(b.of({{"none", cube("wood"), {}}, {"cubes", cube("clay"), placed_at({{0, 0, 0}})}}));
  UT_CHECK(is_text(one.text(), "solid 1 clay 6") && one.parts.materials.size() == 1);
}

/* ---- Several steps ---- */

/* A body that was joined becomes a prototype, whose copies are joined again. */
void test_chain()
{
  JoinBench b;
  b.start();
  DefMaker d(*b.table, "d1");
  const std::string pole = d.add("body.realize", {{"parts", add_parts(d, poles_at({{0, 0, 0}}, "steel"))}});
  const std::string prototype = d.add("proto.make.body", {{"content", pole}});
  const PartRows places = {"poles", cube(), {{0, frame_at(0, 0, 0)},
                                             {1, turned_by(frame_at(10, 0, 0), kSkewTurn), true},
                                             {2, turned_by(frame_at(20, 0, 0), kLeft)}}};
  const PartRows ground = {"ground", made_of(box({-1, -3, -1}, {30, 3, 0}), "grass"), placed_at({{0, 0, 0}})};
  const std::string poles = add_instances_of(d, places, prototype);
  const std::string base = add_instances_of(d, ground, add_prototype_of(d, ground));
  d.out("body", d.add("body.realize", {{"parts", add_assembly_of(d, {{"poles", poles}, {"ground", base}})}}));
  d.out("body", pole);
  use_defs(b, {&d});
  b.run_ok();
  const BodyFacts facts(b.body(0)), one(b.body(1));
  UT_CHECK(passes_full_check(b.body(0)) && facts.equal_draw_keys() == 0);
  /* the turned one goes through the ground, and the others stand on it */
  UT_CHECK(facts.spaces.size() == 3 * one.spaces.size() + 1);
  std::map<std::string, int> materials;
  for (const auto &[id, face] : facts.faces) {
    materials[face.material]++;
  }
  UT_CHECK(materials.size() == 4 && materials["glass"] == 3 * 3 * 81);
}

/* Tables whose instances and prototypes come from a group that is used twice. */
void test_from_groups()
{
  JoinBench b;
  b.start();
  DefMaker d1(*b.table, "d1"), d2(*b.table, "d2"), root(*b.table, "d3");
  for (const PartRows &table : poles_at({{0, 0, 0}})) {
    d1.out("coll", add_instances_of(d1, table, add_prototype_of(d1, table)));
  }
  for (const std::string &from : d2.group("d1", 3)) {
    d2.out("coll", from);
  }
  std::vector<std::pair<std::string, std::string>> tables;
  const std::vector<std::string> near_by = root.group("d1", 3), far = root.group("d2", 3);
  const std::string by = root.add("frame.make", {{"at", vector_value(5, 0, 0)}});
  for (int i = 0; i < 3; i++) {
    tables.push_back({"near " + std::to_string(i), near_by[i]});
    tables.push_back({"far " + std::to_string(i), add_move(root, far[i], by)});
  }
  root.out("body", root.add("body.realize", {{"parts", add_assembly_of(root, tables)}}));
  use_defs(b, {&d1, &d2, &root});
  b.run_ok();
  const BodyFacts facts(b.body(0)); /* checks that no id is there twice */
  UT_CHECK(passes_full_check(b.body(0)) && facts.faces.size() == 2 * 294 && facts.spaces.size() == 12);
  UT_CHECK(facts.equal_draw_keys() == 0);
}

/* ---- The saved form, and memory ---- */

void test_saved()
{
  JoinBench b;
  Mesh stone = cube("stone");
  stone.numbers["user.age"] = 7.5;
  const std::vector<PartRows> tables = {
      {"stones", stone, placed_at({{0, 0, 0}, {0.5, 0.25, 0.5}, {5, 0, 0}})},
      {"sheets", made_of(standing_sheet({{-1, 0.5}, {3, 0.5}}, 0, 2), "mesh"), placed_at({{0, 0, 0}})}};
  const Body &body = b.of(tables);
  const SavedForm form(shape::kBodyType, join_table());
  UT_CHECK(form.check(body, 21) > 0);
  form.check_rename(body);
}

void test_sizes()
{
  JoinBench b;
  std::vector<std::array<double, 3>> places;
  for (int i = 0; i < 20; i++) {
    places.push_back({5.0 * i, 0, 0});
  }
  b.of(poles_at(places));
  UT_CHECK(good_size("20 joined poles", measure(b)));
}

/* ---- Refusals ---- */

void test_refusals()
{
  JoinBench b;
  const PartRows good = {"cubes", cube(), placed_at({{0, 0, 0}, {5, 0, 0}})};
  UT_CHECK(b.refuses({good, {"far", cube(), placed_at({{0, 5, 0}, {8191.5, 0, 0}})}},
                     "of \"far\": it reaches farther than 8192 m from the origin along an axis, and a body has no room "
                     "there; input parts is from"));
  UT_CHECK(b.refuses({{"far", cube(), {{0, turned_by(frame_at(0, 0, 8191.5), kSkewTurn)}}}}, "it reaches farther"));
  PartRows numbers = good;
  numbers.change = [](Collection &c) {
    CellsBuilder cells(CellType::Int, 2);
    cells.add_int(1);
    cells.add_int(2);
    string why;
    c.set("material", cells.finish(why));
  };
  UT_CHECK(b.refuses({numbers}, "body.realize: the column \"material\" of \"cubes\" has values of the type int, but it "
                                "has to be string; input"));
  /* CLAUDENOTE: stage 4 of plan 2026-12-27-vegetation-stand joins parts in other sizes */
  PartRows sized = good;
  sized.change = [](Collection &c) {
    CellsBuilder cells(CellType::Float, 2);
    cells.add_float(1);
    cells.add_float(2);
    string why;
    c.set("scale", cells.finish(why));
  };
  UT_CHECK(b.refuses({sized}, "of cubes has the size 2 in the column \"scale\", and parts with another size than 1 "
                              "can't be joined yet"));
  /* wires, also if there are faces */
  PartRows wires = good;
  wires.name = "wires";
  wires.body = [] { return fan_of_wires(2); };
  UT_CHECK(b.refuses({wires}, "of \"wires\": it is a body with wires, which can't be part of another body; input"));
  wires.body = [] {
    BodyParts parts = parts_from(cube());
    const BodyParts fan = fan_of_wires(1);
    for (const BodyParts::Vertex &v : fan.vertices) {
      parts.vertices.append(v);
    }
    for (BodyParts::Wire wire : fan.wires) {
      wire.from += 8;
      wire.to += 8;
      wire.material = 0;
      parts.wires.append(wire);
    }
    return parts;
  };
  UT_CHECK(b.refuses({good, wires}, "of \"wires\": it is a body with wires"));
  /* columns of two types */
  Mesh whole = cube(), number = cube();
  whole.wholes["user.lot"] = 1;
  number.numbers["user.lot"] = 1;
  UT_CHECK(b.refuses({{"a", whole, placed_at({{0, 0, 0}})}, {"b", number, placed_at({{0, 0, 0}, {5, 0, 0}})}},
                     "of \"b\": their faces have a column \"user.lot\", but the first has values of the type int there "
                     "and the second float; input"));
  /* a plate one step of the grid thick, turned so that a face has no area: alone, and touching a cube */
  const PartRows plate = {"plates", turned({{0.5, 0}, {0.5, shape::kStep}}, 16),
                          {{0, turned_by(frame_at(0, 0, 0), {1, 0.3, 0.3, 0.07})}}};
  for (const std::vector<PartRows> &tables : {std::vector<PartRows>{plate}, {good, plate}}) {
    UT_CHECK(b.refuses(tables, "of \"plates\": it isn't a valid body where it stands, with its points on the grid: a "
                               "face has a loop without area; input parts is from"));
  }
  /* more ids than a value may have: 15 for each cube */
  b.options.limits.max_ids = 29;
  UT_CHECK(b.refuses({good}, "body.realize: the parts have more points and faces than the 29 ids that a value may have; "
                             "input parts is from"));
  b.options.limits.max_ids = RunLimits().max_ids;
  /* a prototype of another type */
  b.start();
  DefMaker d(*b.table, "d1");
  const std::string ring = add_revolve(d, {{"a", 0, 0}, {"b", 1, 0}, {"c", 0, 1}}, 8);
  const std::string items = add_instances_of(d, good, d.add("proto.make.shape", {{"content", ring}}));
  d.out("body", d.add("body.realize", {{"parts", add_assembly_of(d, {{"shapes", items}})}}));
  use_defs(b, {&d});
  UT_CHECK(b.fails(ErrorCode::OpFailed,
                   "of \"shapes\": its prototype is of the type shape, but has to be a body; input parts is from"));
}

/* ---- Times, hashes, and bodies to be drawn ---- */

/** @p count places in rows of 32, @p apart metres apart. */
std::vector<std::array<double, 3>> field(int count, double apart)
{
  std::vector<std::array<double, 3>> out;
  for (int i = 0; i < count; i++) {
    out.push_back({apart * (i % 32), apart * (i / 32), 0});
  }
  return out;
}
void time_op(DefMaker &d, OpTimer &timer, const std::string &assembly, const char *what)
{
  const std::string made = d.add("timed", {{"parts", assembly}});
  d.out("body", made);
  timer.print(d, made, what);
}

/** Runs the whole graph three times, and prints the shortest time and what the results take. */
void time_graph(JoinBench &b, const char *what)
{
  double best = 1e9;
  for (int i = 0; i < 3; i++) {
    b.cache.clear();
    b.state = State();
    const auto start = std::chrono::steady_clock::now();
    b.run_ok();
    best = std::min(best, std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count());
  }
  printf("  %-52s %10.1f ms, %d faces\n", what, best * 1e3, int(BodyFacts::parts_in(b.body(0)).faces.size()));
  print("  the same", measure(b));
}

/** A joined pole, and copies of it. */
void give_copies(JoinBench &b, int count)
{
  b.start();
  DefMaker d(*b.table, "d1");
  const std::string pole = d.add("body.realize", {{"parts", add_parts(d, poles_at({{0, 0, 0}}))}});
  const PartRows places = {"poles", cube(), placed_at(field(count, 5))};
  const std::string items = add_instances_of(d, places, d.add("proto.make.body", {{"content", pole}}));
  d.out("body", d.add("body.realize", {{"parts", add_assembly_of(d, {{"poles", items}})}}));
  use_defs(b, {&d});
}

void time_groups()
{
  JoinBench b;
  const shape::PartFaces pole(BodyFacts::parts_in(b.of(poles_at({{0, 0, 0}}))));
  for (const double apart : {5.0, 0.2}) {
    std::vector<shape::PlacedPart> parts;
    for (const auto &p : field(5000, apart)) {
      parts.emplace_back();
      UT_CHECK(shape::place_part(pole, placement_matrix(frame_at(p[0], p[1], p[2]), false, 1), false, parts.back()));
    }
    const auto start = std::chrono::steady_clock::now();
    const Vector<int> groups = shape::find_groups(std::span<const shape::PlacedPart>(parts.data(), parts.size()));
    const std::chrono::duration<double> time = std::chrono::steady_clock::now() - start;
    const std::set<int> different(groups.begin(), groups.end());
    printf("  groups of 5000 poles %.1f m apart: %.1f ms, %d groups\n", apart, time.count() * 1e3,
           int(different.size()));
  }
}

void print_times()
{
  JoinBench b;
  OpTimer timer("body.realize", join_table());
  b.start();
  DefMaker d(timer.table(), "d1");
  time_op(d, timer, add_parts(d, poles_at({{0, 0, 0}})), "one pole, joined");
  for (const int count : {10, 100, 1000}) {
    give_copies(b, count);
    time_graph(b, (std::to_string(count) + " copies, with the pole").c_str());
  }
  b.give(poles_at(field(100, 5)));
  time_graph(b, "100 poles, each joined from its parts");
  time_groups();
}

/** Writes the bodies for the pictures. */
bool dump_all(const std::string &folder)
{
  JoinBench b;
  std::vector<PartRows> steel = poles_at({{0, 0, 0}}, "steel");
  Mesh side = made_of(angle(), "steel");
  return dump_body(b.of(poles_at({{0, 0, 0}})), folder + "/joined_pole.json") &&
         dump_body(b.of(steel), folder + "/steel_arm.json") &&
         dump_body(b.of(fence(false, false)), folder + "/fence_posts.json") &&
         dump_body(b.of({{"angles", side, {{0, frame_at(0, 0.5, 0)}, {1, frame_at(0, -0.5, 0), true}}}}),
                   folder + "/mirrored_pair.json");
}

/* In the order of all_hashes(): two poles, two angles, a fence, a box of boards. */
const char *const kHashes[] = {
    "518a3608ca74f7eae65ed7fcc6acf576", "190061ad6fce0f6b851bbb933dbee443", "c47dabb117af8e6ec707c4a768686389",
    "02b467d7fec33a9e8f9ccf94f12e1a74",
};
std::vector<std::string> all_hashes()
{
  std::vector<std::string> out;
  JoinBench b;
  const auto add = [&](const std::vector<PartRows> &tables) {
    b.of(tables);
    string text;
    append_hash(text, b.r.outputs[0].hash());
    out.push_back(text.c_str());
  };
  add(poles_at({{0, 0, 0}, {5, 0, 0}}, "steel"));
  add({{"angles", angle(), {{0, turned_by(frame_at(1, 2, 3), kSkewTurn), true}, {1, frame_at(9, 0, 0)}}}});
  add(fence(true, false));
  std::vector<PartRows> tables = six_boards();
  tables.push_back({"things", cube("clay"), placed_at({{1, 1, 0.5}})});
  add(tables);
  return out;
}
void test_hashes()
{
  const std::vector<std::string> got = all_hashes();
  UT_CHECK(got.size() == std::size(kHashes));
  for (size_t i = 0; i < got.size() && i < std::size(kHashes); i++) {
    UT_CHECK(is_text(got[i], kHashes[i]));
  }
}

} // namespace

int main(int argc, char **argv)
{
  if (argc == 2 && !strcmp(argv[1], "--hashes")) {
    for (const std::string &h : all_hashes()) {
      printf("    \"%s\",\n", h.c_str());
    }
    return ut_test_end();
  }
  if (argc == 2 && !strcmp(argv[1], "--times")) {
    print_times();
    return ut_test_end();
  }
  if (argc == 3 && !strcmp(argv[1], "--dump")) {
    UT_CHECK(dump_all(argv[2]));
    return ut_test_end();
  }
  test_pole();
  test_near();
  test_ids_of_copies();
  test_ids_of_joined();
  test_places();
  test_mirrored_pair();
  test_six_boards();
  test_nested_gaps();
  test_divided();
  test_inside();
  test_unknown();
  test_fence();
  test_materials();
  test_columns();
  test_groups();
  test_nothing();
  test_chain();
  test_from_groups();
  test_saved();
  test_sizes();
  test_refusals();
  test_hashes();
  return ut_test_end();
}
