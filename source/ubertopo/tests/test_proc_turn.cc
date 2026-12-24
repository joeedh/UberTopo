/* place.turn and place.offset: the same instances, turned or shifted one by one
 * (docs/plans/2026-12-24-placement-record/record.md, "Turning"; ops.md, "Placements").
 *
 *   test_proc_turn            the tests
 *   test_proc_turn --measure  times with 100,000 rows */

#include "support/proc_op_times.h"

#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

DefMaker root_def(const char *label = "d1")
{
  return DefMaker(placement_table(), label);
}
bool fails(const DefMaker &d, const char *part)
{
  return PlaceBench({&d}).fails(ErrorCode::OpFailed, part);
}

/** The inputs of a frame.make. */
struct Directions {
  double at[3], x[3], z[3];
};
std::string add_directions(DefMaker &d, const Directions &f)
{
  return d.add("frame.make", {{"at", vector_value(f.at[0], f.at[1], f.at[2])},
                              {"x", vector_value(f.x[0], f.x[1], f.x[2])},
                              {"z", vector_value(f.z[0], f.z[1], f.z[2])}});
}
Frame frame_of(const Directions &f)
{
  Frame out;
  UT_CHECK(frame_from_directions(f.at, f.x, f.z, out) == DirectionFault::None);
  return out;
}
std::string add_turn(DefMaker &d, const std::string &items, const std::string &by)
{
  return d.add("place.turn", {{"items", items}, {"by", by}});
}
std::string add_poles(DefMaker &d, const std::vector<Station> &stations)
{
  return add_instances(d, add_stations(d, stations), add_part(d, 1, kPoleConnectors));
}

/** To the left about z, about x, about y, and one with a shift. The last isn't a quarter turn. */
const Directions kTurns[] = {{{0, 0, 0}, {0, 1, 0}, {0, 0, 1}},
                             {{0, 0, 0}, {1, 0, 0}, {0, -1, 0}},
                             {{0, 0, 0}, {0, 0, -1}, {1, 0, 0}},
                             {{1, 2, -0.5}, {0, -1, 0}, {0, 0, 1}},
                             {{0.3, -2, 0.1}, {1, 2, 0.5}, {0.5, -0.1, 1}}};

/* ---- place.turn ---- */

/** Each point is where the matrices put the part that was turned first. */
void test_turn()
{
  for (const auto *stations : {&kLine, &kSkew}) {
    for (const Directions &turn : kTurns) {
      const double most = stations == &kLine && &turn != &kTurns[4] ? 0 : 1e-12;
      DefMaker d = root_def();
      const std::string poles = add_poles(d, *stations);
      d.out("coll", poles);
      d.out("coll", add_turn(d, poles, add_directions(d, turn)));
      PlaceBench b({&d});
      b.run_ok();
      const Placements before = b.placements(0), after = b.placements(1);
      const FrameMatrix first = matrix_of(frame_of(turn));
      for (int row = 0; row < before.size(); row++) {
        for (int i = 0; i < kPoints; i++) {
          constexpr double kPlaces[kPoints][3] = {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {0.5, -2, 4}};
          double turned[3], want[3], got[3];
          first.point(kPlaces[i], turned);
          before.matrix(row).point(turned, want);
          after.matrix(row).point(kPlaces[i], got);
          UT_CHECK(is_near(got, want, most));
        }
        /* without a shift the origin stays */
        const bool shifts = turn.at[0] != 0;
        UT_CHECK(shifts != is_near(before.frame(row).at, after.frame(row).at, 0));
      }
      /* all but the frames stays */
      UT_CHECK(b.coll(0).ids()->hash() == b.coll(1).ids()->hash());
      UT_CHECK(b.coll(0).draw_keys()->hash() == b.coll(1).draw_keys()->hash());
      UT_CHECK(names_text(b.coll(0)) == names_text(b.coll(1)));
      for (const Collection::Column &c : b.coll(0).columns()) {
        UT_CHECK(view(c.name) == "frame" || b.coll(1).find(view(c.name)) == c.cells.get());
      }
    }
  }
  /* worked out by hand: the second pole is mirrored, so it turns to the right */
  DefMaker d = root_def();
  d.out("coll", add_turn(d, add_poles(d, kLine), add_directions(d, kTurns[0])));
  PlaceBench b({&d});
  b.run_ok();
  UT_CHECK(is_text(frames_text(b.placements(0)), "0,0,0 x 0,1,0 z 0,0,1\n10,0,0 x 0,-1,0 z 0,0,1 mirrored\n"
                                                 "20,0,0 x -1,0,0 z 0,0,1\n20,10,0 x -1,0,0 z 0,0,1"));
}

/** An assembly can be mirrored before or after its parts are turned. */
void test_turn_and_mirror()
{
  for (const auto *stations : {&kLine, &kSkew}) {
    for (const Directions &turn : kTurns) {
      DefMaker d = root_def();
      const std::string poles = add_poles(d, *stations), by = add_directions(d, turn);
      const std::string shift = d.add("frame.make", {{"at", vector_value(0, 50, 0)}});
      d.out("coll", add_move(d, add_turn(d, poles, by), shift, true));
      d.out("coll", add_turn(d, add_move(d, poles, shift, true), by));
      PlaceBench b({&d});
      b.run_ok();
      const double most = stations == &kLine && &turn != &kTurns[4] ? 0 : 1e-12;
      UT_CHECK(same_places(b.placements(0), b.placements(1), most));
    }
  }
}

/** record.md, "Turning": about a point of the part, by two nodes. It is the hinge of a gate. */
void test_turn_about_a_point()
{
  std::vector<Station> gates = {{1, {5, 0, 0}}, {2, {5, 0, 0}, {1, 0, 0}, {0, 0, 1}, true}};
  gates.insert(gates.end(), kSkew.begin(), kSkew.end());
  for (size_t i = 0; i < gates.size(); i++) {
    gates[i].key = int64_t(i + 1);
  }
  const double hinge[3] = {0, 0.5, 0}, end[3] = {0, -1.5, 0};
  DefMaker d = root_def();
  const std::string items = add_poles(d, gates);
  const std::string there = d.add("frame.make", {{"at", vector_value(0, 0.5, 0)}, {"x", vector_value(0, 1, 0)}});
  const std::string back = d.add("frame.make", {{"at", vector_value(0, -0.5, 0)}});
  d.out("coll", items);
  d.out("coll", add_turn(d, add_turn(d, items, there), back));
  PlaceBench b({&d});
  b.run_ok();
  const Placements before = b.placements(0), after = b.placements(1);
  for (int row = 0; row < 4; row++) {
    double was[3], is[3];
    before.matrix(row).point(hinge, was);
    after.matrix(row).point(hinge, is);
    UT_CHECK(is_near(was, is, row < 2 ? 0 : 1e-12));
    before.matrix(row).point(end, was);
    after.matrix(row).point(end, is);
    UT_CHECK(!is_near(was, is, 1));
  }
  /* the end of the gate: 2 m from the hinge, forward now */
  double at[3];
  after.matrix(1).point(end, at);
  const double want[3] = {7, -0.5, 0};
  UT_CHECK(is_near(at, want, 0));
}

/** A frame for each row, whose rows are in another order. */
void test_turn_each()
{
  DefMaker d = root_def();
  std::vector<Station> stations = kSkew;
  stations.push_back({3, {7, 8, 9}, {0, 1, 0}});
  /* rows without a prototype, turned by frames of their own */
  const std::string items = add_stations(d, stations), frames = get_column(d, items, "frame");
  const std::string other = d.add("x.turn", {{"items", frames}});
  d.out("coll", items);
  d.out("coll", d.add("place.turn", {{"items", items}, {"each", frames}}));
  d.out("coll", d.add("place.turn", {{"items", items}, {"each", other}}));
  d.out("column", other);
  PlaceBench b({&d});
  b.run_ok();
  const Placements before = b.placements(0), after = b.placements(1);
  UT_CHECK(!before.prototypes && frames_text(after) == frames_text(b.placements(2)));
  UT_CHECK(b.column(3).cells().hash() != before.frames->hash());
  for (int row = 0; row < 3; row++) {
    const Frame own = before.frame(row);
    const Frame want = compose(own, row == 1 ? mirror_image(own) : own);
    UT_CHECK(is_text(frame_text(after.frame(row)), frame_text(want).c_str()));
  }
}

void test_turn_errors()
{
  /* both inputs, neither, another cell type, and a row without a value */
  for (const int fault : {0, 1, 2, 3}) {
    DefMaker d = root_def();
    const std::string items = add_poles(d, kLine), by = d.add("frame.make", {});
    std::map<std::string, From> given = {{"items", items}};
    if (fault == 0) {
      given.emplace("by", by);
    }
    if (fault != 1) {
      given.emplace("each", get_column(d, fault == 3 ? add_linked(d, items) : items, fault == 2 ? "key" : "frame"));
    }
    d.out("coll", d.add("place.turn", given));
    const char *const says[] = {"place.turn: the inputs by and each are both given",
                                "place.turn: neither the input by nor the input each is given",
                                "place.turn: each is a column of int, not of frame", ") of items has no value in each"};
    UT_CHECK(fails(d, says[fault]) && (fault != 3 || fails(d, "place.turn: row 3 (id ")));
  }
  DefMaker far = root_def();
  const std::string by = far.add("frame.make", {{"at", vector_value(1.7e308, 0, 0)}});
  far.out("coll", add_turn(far, add_stations(far, {{1}, {2, {1.7e308, 0, 0}}}), by));
  UT_CHECK(fails(far, "place.turn: row 1 (id ") && fails(far, "): its new position is too large for a number"));
}

void test_turn_attached()
{
  DefMaker d = root_def();
  const Assembly a = add_mated_assembly(d, add_stations(d, kLine));
  const std::string by = add_directions(d, kTurns[4]);
  d.out("coll", add_turn(d, a.arms, by));
  UT_CHECK(fails(d, "place.turn: row 0 (id "));
  UT_CHECK(fails(d, "): it is attached by its connector \"base\"; attr.remove of attached_to, attached_connector, "
                    "mate_connector and mate_offset detaches it"));

  DefMaker free = root_def();
  const Assembly f = add_mated_assembly(free, add_stations(free, kLine));
  const Value names = name_list({"attached_to", "attached_connector", "mate_connector", "mate_offset"});
  free.out("coll", f.poles);
  free.out("coll", add_turn(free, free.add("attr.remove", {{"items", f.arms}, {"names", names}}),
                            add_directions(free, kTurns[4])));
  PlaceBench b({&free});
  b.run_ok();
  UT_CHECK(is_text(reports_text({&b.coll(0), &b.coll(1)}), ""));

  /* rows that have the columns and no parent */
  for (const bool two : {false, true}) {
    DefMaker null = root_def();
    std::vector<Station> stations(kLine.begin(), kLine.begin() + (two ? 2 : 1));
    const Assembly n = add_mated_assembly(null, add_stations(null, stations));
    /* the last row of `next` is null */
    const std::string arms = null.add("x.reverse", {{"items", copy_column(null, n.arms, "next", "attached_to")}});
    null.out("coll", add_turn(null, arms, add_directions(null, kTurns[0])));
    if (two) {
      UT_CHECK(fails(null, "place.turn: row 1 (id "));
      continue;
    }
    PlaceBench one({&null});
    one.run_ok();
    UT_CHECK(is_text(reports_text({&one.coll(0)}), ""));
  }
}

/** Poles that are turned before their arms are attached take them along. */
void test_turn_first()
{
  DefMaker d = root_def();
  const std::string poles = add_poles(d, kLine);
  const std::string turned = add_turn(d, poles, add_directions(d, kTurns[0]));
  const auto add_arms = [&](const std::string &from, const std::string &to) {
    return add_mate(d, add_instances(d, add_connectors(d, from, "seat"), add_part(d, 2, kArmConnectors)), to, "base");
  };
  d.out("coll", turned);
  d.out("coll", add_arms(turned, turned));
  d.out("coll", add_arms(poles, turned)); /* the mate alone decides where a part stands */
  d.out("coll", add_arms(poles, poles));
  PlaceBench b({&d});
  b.run_ok();
  UT_CHECK(is_text(frames_text(b.placements(1)),
                   "-0.125,0,8 x 0,0,1 z -1,0,0\n9.875,0,8 x 0,0,1 z -1,0,0 mirrored\n"
                   "20,-0.125,8 x 0,0,1 z 0,-1,0\n20,9.875,8 x 0,0,1 z 0,-1,0"));
  UT_CHECK(frames_text(b.placements(1)) == frames_text(b.placements(2)));
  UT_CHECK(is_text(reports_text({&b.coll(0), &b.coll(1)}), ""));
  UT_CHECK(is_text(reports_text({&b.coll(0), &b.coll(3)}), "1 apart: 0 1 2 3"));
}

/* ---- A random turn ---- */

/** ops.md, "A random turn for each tree". */
std::string add_random_turn(DefMaker &d, const std::string &trees)
{
  std::vector<Station> headings;
  std::vector<std::pair<const char *, double>> choices;
  const char *const names[] = {"e", "ne", "n", "nw", "w", "sw", "s", "se"};
  const double x[][2] = {{1, 0}, {1, 1}, {0, 1}, {-1, 1}, {-1, 0}, {-1, -1}, {0, -1}, {1, -1}};
  for (int i = 0; i < 8; i++) {
    headings.push_back({i + 1, {0, 0, 0}, {x[i][0], x[i][1], 0}, {0, 0, 1}, false, names[i]});
    choices.push_back({names[i], 1});
  }
  const std::string table = d.add("station.rows", {{"items", station_list(headings)}});
  const std::string pick = d.add("random.pick", {{"items", trees}, {"seed", whole(5)}, {"name", "heading"},
                                                 {"choices", choice_list(choices)}});
  const std::string found =
      d.add("column.lookup", {{"keys", pick}, {"from", table}, {"key", "part"}, {"value", "x"}});
  const std::string zero =
      d.add("column.math", {{"a", get_column(d, trees, "key")}, {"number", number(0)}, {"op", "mul"}});
  const std::string at = d.add("column.vec3", {{"x", zero}, {"y", zero}, {"z", zero}});
  return d.add("place.turn", {{"items", trees}, {"each", d.add("column.frame", {{"at", at}, {"x", found}})}});
}

void test_random_turn()
{
  constexpr int kTrees = 12;
  std::vector<Station> stations;
  for (int i = 0; i < kTrees; i++) {
    stations.push_back({i + 1, {i * 4.0, 1, 0}, {1, 0, 0}, {0, 0, 1}, i % 4 == 1});
  }
  DefMaker few = root_def(), all = root_def();
  few.out("coll", add_random_turn(few, add_poles(few, {stations.begin() + 1, stations.end()})));
  all.out("coll", add_random_turn(all, add_poles(all, stations)));
  PlaceBench a({&few}), b({&all});
  a.run_ok();
  b.run_ok();
  /* a tree in front changes nothing for the others */
  std::set<std::string> turns;
  for (int row = 0; row + 1 < kTrees; row++) {
    UT_CHECK((*a.coll(0).ids())[row] == (*b.coll(0).ids())[row + 1]);
    const std::string text = frame_text(a.placements(0).frame(row));
    UT_CHECK(is_text(text, frame_text(b.placements(0).frame(row + 1)).c_str()));
    UT_CHECK(is_near(a.placements(0).frame(row).at, stations[size_t(row) + 1].at, 0));
    turns.insert(text.substr(text.find(" x ")));
  }
  UT_CHECK(turns.size() > 3);
}

/* ---- place.offset ---- */

void test_offset()
{
  for (const bool attached : {false, true}) {
    DefMaker d = root_def();
    const std::string stations = add_stations(d, kLine);
    /* rows without prototypes, and parts that keep their attachment */
    const std::string items = attached ? add_mated_assembly(d, stations).arms : stations;
    const std::string key = get_column(d, items, "key");
    const std::string by = d.add("column.vec3", {{"x", key}, {"y", key}, {"z", key}});
    const std::string heights = d.add("column.math", {{"a", key}, {"number", number(-0.5)}, {"op", "mul"}});
    const std::string by_turned = d.add("x.turn", {{"items", by}});
    const std::string heights_turned = d.add("x.turn", {{"items", heights}});
    d.out("coll", items);
    d.out("coll", d.add("place.offset", {{"items", items}}));
    d.out("coll", d.add("place.offset", {{"items", items}, {"by", by}}));
    d.out("coll", d.add("place.offset", {{"items", items}, {"heights", heights}}));
    d.out("coll", d.add("place.offset", {{"items", items}, {"by", by_turned}, {"heights", heights_turned}}));
    PlaceBench b({&d});
    b.run_ok();
    UT_CHECK(b.r.outputs[0].object() == b.r.outputs[1].object());
    const Placements from = b.placements(0);
    for (int row = 0; row < 4; row++) {
      const double n = row + 1;
      const double shifts[][3] = {{0, 0, 0}, {n, n, n}, {0, 0, -0.5 * n}, {n, n, 0.5 * n}};
      for (int i = 0; i < 4; i++) {
        Frame want = from.frame(row);
        for (int c = 0; c < 3; c++) {
          want.at[c] += shifts[i][c];
        }
        UT_CHECK(is_text(frame_text(b.placements(1 + i).frame(row)), frame_text(want).c_str()));
      }
    }
    for (int i = 1; i < 5; i++) {
      UT_CHECK(b.coll(i).ids()->hash() == from.items->ids()->hash());
      UT_CHECK(b.coll(i).draw_keys()->hash() == from.items->draw_keys()->hash());
      for (const Collection::Column &c : from.items->columns()) {
        UT_CHECK(view(c.name) == "frame" || b.coll(i).find(view(c.name)) == c.cells.get());
      }
    }
  }
}

/** A group with an optional input for the ground can pass it on. */
void test_optional_ground()
{
  DefMaker line = root_def("d1"), root = root_def("d2");
  const std::string stations = line.in("coll"), ground = line.in("column");
  line.out("coll", line.add("place.offset", {{"items", stations}, {"heights", ground}}));
  const std::string items = add_stations(root, kLine);
  const std::string heights =
      root.add("column.math", {{"a", get_column(root, items, "key")}, {"number", number(0.5)}, {"op", "mul"}});
  root.out("coll", root.group("d1", 1, {items, "none"})[0]);
  root.out("coll", root.group("d1", 1, {items, heights})[0]);
  PlaceBench b({&line, &root});
  b.run_ok();
  UT_CHECK(is_text(frame_text(b.placements(0).frame(1)), "10,0,0 x 1,0,0 z 0,0,1"));
  UT_CHECK(is_text(frame_text(b.placements(1).frame(1)), "10,0,1 x 1,0,0 z 0,0,1"));
}

void test_offset_errors()
{
  const struct {
    const char *input, *column;
    bool fewer;
    const char *says;
  } cases[] = {{"by", "key", false, "place.offset: by is a column of int, not of vec3"},
               {"heights", "key", false, "place.offset: heights is a column of int, not of float"},
               {"heights", "gap", true, ") of items has no value in heights"}};
  for (const auto &c : cases) {
    DefMaker d = root_def();
    const std::string items = add_stations(d, kLine);
    const std::string values = get_column(d, c.fewer ? add_linked(d, items) : items, c.column);
    d.out("coll", d.add("place.offset", {{"items", items}, {c.input, values}}));
    UT_CHECK(fails(d, c.says));
  }
  DefMaker far = root_def();
  std::vector<Station> line(2);
  line[0].key = 1;
  line[1] = {2, {0, 0, 1.7e308}, {1, 0, 0}, {0, 0, 1}, false, "", 1.7e308};
  const std::string items = add_stations(far, line);
  far.out("coll", far.add("place.offset", {{"items", items}, {"heights", get_column(far, items, "gap")}}));
  UT_CHECK(fails(far, "place.offset: row 1 (id ") && fails(far, "): its new position is too large for a number"));
}

/* ---- Both ---- */

/** A second column of frames, and the check of the agreed columns. */
void test_collections()
{
  for (const char *op : {"place.turn", "place.offset"}) {
    const bool turns = !strcmp(op, "place.turn");
    const auto add = [&](DefMaker &d, const std::string &items) {
      std::map<std::string, From> given = {{"items", items}};
      if (turns) {
        given.emplace("by", add_directions(d, kTurns[0]));
      }
      d.out("coll", d.add(op, given));
    };
    DefMaker second = root_def(), removed = root_def(), reserved = root_def();
    for (DefMaker *d : {&second, &removed}) {
      const std::string stations = add_stations(*d, kLine);
      std::string items = d->add("x.self", {{"items", stations}});
      items = d->add("attr.join", {{"items", items}, {"from", stations}, {"by", "self"}, {"prefix", "to_"}});
      add(*d, d == &second ? items : remove_column(*d, items, "to_frame"));
    }
    UT_CHECK(fails(second, (std::string(op) + ": items has a second column of frames, \"to_frame\", which").c_str()));
    PlaceBench b({&removed});
    b.run_ok();
    add(reserved, copy_column(reserved, add_stations(reserved, kLine), "part", "mate_value"));
    UT_CHECK(fails(reserved, (std::string(op) + ": items has the column \"mate_value\", a name").c_str()));
  }
}

void print_times()
{
  constexpr int kRows = 100'000;
  for (const char *name : {"place.turn", "place.offset"}) {
    for (const bool first : {true, false}) {
      OpTimer timer(name);
      DefMaker d(timer.table(), "d1");
      const std::string trees = add_instances(d, add_many_frames(d, kRows), add_part(d, 1, kArmConnectors));
      std::map<std::string, From> given = {{"items", trees}};
      const char *input = first ? "by" : "each";
      if (!strcmp(name, "place.offset")) {
        input = first ? "by" : "heights";
        const std::string x = d.add("column.math", {{"a", get_column(d, trees, "number")}, {"number", number(0.5)},
                                                    {"op", "mul"}});
        given.emplace(input, first ? d.add("column.vec3", {{"x", x}, {"y", x}, {"z", x}}) : x);
      }
      else {
        given.emplace(input, first ? add_directions(d, kTurns[4]) : get_column(d, trees, "frame"));
      }
      const std::string made = d.add("timed", given);
      d.out("coll", made);
      timer.print(d, made, input);
    }
  }
}

} // namespace

int main(int argc, char **argv)
{
  if (argc == 2 && !strcmp(argv[1], "--measure")) {
    print_times();
    return ut_test_end();
  }
  test_turn();
  test_turn_and_mirror();
  test_turn_about_a_point();
  test_turn_each();
  test_turn_errors();
  test_turn_attached();
  test_turn_first();
  test_random_turn();
  test_offset();
  test_optional_ground();
  test_offset_errors();
  test_collections();
  return ut_test_end();
}
