/* gen/road: the type `lanes` and the op road.lane (docs/plans/2026-12-25-terrain-and-road/ops.md, "The road"), without
 * coredcc.
 *
 *   test_road_lanes           all tests
 *   test_road_lanes --hashes  prints what kHashes has to be */

#include "support/road_corridor.h"

#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;
using road::kLeft;
using road::kRight;

namespace {

/** The output 0 is the lanes. */
struct LanesBench : RoadBench {
  explicit LanesBench(const LanesOf &lanes)
  {
    DefMaker d(*table, "d1");
    d.out("lanes", add_lanes(d, lanes));
    use_defs(*this, {&d});
  }
  const Lanes &lanes() const
  {
    return static_cast<const Lanes &>(*r.outputs[0].object());
  }
};
Lanes lanes_of(const LanesOf &lanes)
{
  LanesBench b(lanes);
  b.run_ok();
  return b.lanes();
}
std::string hash_of(const Object &lanes)
{
  return hash_text(SavedForm(road::kLanesType, line_table()).hash(lanes));
}

/* A road whose left lane becomes wider, with a path on one side only. */
const LanesOf &mixed()
{
  static const LanesOf lanes = {{"in", kRight, {{0, 3.25}}},
                                {"out", kLeft, {{0, 3.25}, {40, 3.25}, {60.5, 6.5}}, 0.025},
                                {"path", kRight, {{-10, 1.5}, {200, 2}}, 0, "sidewalk", "paving"},
                                {"edge", kLeft, {{0, 0.1}}, -1, "shoulder", ""}};
  return lanes;
}

void test_values()
{
  const Lanes lanes = lanes_of(mixed());
  UT_CHECK(lanes.size() == 4 && lanes.side[kLeft].size() == 2 && lanes.side[kRight].size() == 2);
  const road::Lane &out = lanes.side[kLeft][0], &path = lanes.side[kRight][1], &edge = lanes.side[kLeft][1];
  UT_CHECK(view(out.key) == "out" && view(out.lane_class) == "lane" && view(out.material) == "asphalt");
  UT_CHECK(out.crossfall == 0.025 && out.widths.size() == 3);
  UT_CHECK(out.widths[2].distance == 60.5 && out.widths[2].width == 6.5);
  UT_CHECK(view(path.key) == "path" && view(path.lane_class) == "sidewalk" && view(path.material) == "paving");
  UT_CHECK(path.crossfall == 0 && path.widths.size() == 2 && path.widths[0].distance == -10);
  UT_CHECK(view(edge.key) == "edge" && edge.crossfall == -1 && edge.widths[0].width == 0.1);
  UT_CHECK(lanes.find("path") == &path && !lanes.find("Path") && !lanes.find(""));

  /* only the order on each side matters */
  const LanesOf &m = mixed();
  const std::string hash = hash_of(lanes);
  UT_CHECK(hash_of(lanes_of({m[1], m[3], m[0], m[2]})) == hash);
  UT_CHECK(hash_of(lanes_of({m[2], m[0], m[1], m[3]})) != hash);
  std::set<std::string> hashes = {hash};
  const auto changed = [&](const std::function<void(LaneOf &)> &change) {
    LanesOf other = m;
    change(other[1]);
    hashes.insert(hash_of(lanes_of(other)));
  };
  changed([](LaneOf &l) { l.key = "Out"; });
  changed([](LaneOf &l) { l.side = kRight; });
  changed([](LaneOf &l) { l.crossfall = 0.03; });
  changed([](LaneOf &l) { l.lane_class = "bus"; });
  changed([](LaneOf &l) { l.material = "concrete"; });
  changed([](LaneOf &l) { l.widths[1].distance = 41; });
  changed([](LaneOf &l) { l.widths[1].width = 3.5; });
  changed([](LaneOf &l) { l.widths.pop_back(); });
  UT_CHECK(hashes.size() == 9);
}

/* The widths of a group's input come before those of the node itself. */
void test_widths_before()
{
  const OpTable &table = line_table();
  DefMaker group(table, "d1"), root(table, "d2");
  const std::string widths = group.in(road::kLaneWidthType);
  const std::string lane = group.add("road.lane", {{"key", text_value("a")},
                                                   {"side", side_value(kLeft)},
                                                   {"widths", width_list({{50, 4}})},
                                                   {"widths_before", widths}});
  group.out("lanes", lane);
  const std::string width =
      root.add("lane_width.add", {{"key", text_value("0")}, {"distance", number(10)}, {"width", number(3)}});
  root.out("lanes", root.group("d1", 1, {width})[0]);
  RoadBench b({&group, &root});
  /* the row of the node itself has the key 0 too */
  UT_CHECK(!b.attempt());
  UT_CHECK(std::string(b.r.error.describe().c_str()).find("entries 0 and 1 have the key \"0\"") != std::string::npos);
  b.set("d2", 1, text_value("first"), ValueSlot::Kind::Input, 1);
  b.run_ok();
  const road::Lane &made = static_cast<const Lanes &>(*b.r.outputs[0].object()).side[kLeft][0];
  UT_CHECK(made.widths.size() == 2 && made.widths[0].width == 3 && made.widths[1].width == 4);
}

void test_refused()
{
  const auto refuses = [](const LanesOf &lanes, const char *part) {
    return LanesBench(lanes).fails(ErrorCode::OpFailed, part);
  };
  const LaneOf good = {"a", kLeft, {{0, 3}}};
  const auto one = [&](const std::function<void(LaneOf &)> &change) {
    LaneOf lane = good;
    change(lane);
    return LanesOf{lane};
  };
  UT_CHECK(refuses(one([](LaneOf &l) { l.key = ""; }), "road.lane: the lane has no key"));
  UT_CHECK(refuses(one([](LaneOf &l) { l.widths = {}; }), "road.lane: the lane \"a\" has no width"));
  UT_CHECK(refuses(one([](LaneOf &l) { l.widths[0].width = 0.0999; }),
                   "road.lane: the lane \"a\" is 0.0999 m wide at the distance 0 m, and only 0.1 to 100 m are"));
  UT_CHECK(refuses(one([](LaneOf &l) { l.widths = {{0, 3}, {12.5, 100.5}}; }),
                   "is 100.5 m wide at the distance 12.5 m"));
  UT_CHECK(refuses(one([](LaneOf &l) { l.widths[0].distance = 1e9; }), "a width at the distance 1e+09 m, which"));
  UT_CHECK(refuses(one([](LaneOf &l) { l.widths = {{0, 3}, {20, 3}, {20, 4}}; }),
                   "the lane \"a\" has a width at the distance 20 m after one at 20 m, but the distances have to "
                   "increase"));
  UT_CHECK(refuses(one([](LaneOf &l) { l.widths = {{0, 3}, {0.005, 4}}; }), "by at least 1 cm"));
  UT_CHECK(refuses(one([](LaneOf &l) { l.widths = {{30, 3}, {20, 4}}; }), "at the distance 20 m after one at 30 m"));
  UT_CHECK(refuses(one([](LaneOf &l) { l.crossfall = -1.01; }), "the lane \"a\" has the crossfall -1.01"));
  UT_CHECK(refuses({good, {"b", kRight, {{0, 3}}}, {"a", kRight, {{0, 2}}}},
                   "road.lane: the lane \"a\" is there twice; each lane of a road needs a key of its own"));
  LanesOf many;
  for (int i = 0; i < road::kMostLanes; i++) {
    many.push_back({"lane " + std::to_string(i), i % 2, {{0, 1}}});
  }
  LanesBench full(many);
  full.run_ok();
  many.push_back({"one more", kLeft, {{0, 1}}});
  UT_CHECK(refuses(many, "the lane \"one more\" is one too many"));
}

void test_saved()
{
  const SavedForm form(road::kLanesType, line_table());
  const Lanes lanes = lanes_of(mixed());
  UT_CHECK(form.check(lanes, 1) > 100);
  /* there is nothing to rename */
  string why;
  IdList ids;
  form.fns.ids(lanes, ids);
  const ObjectPtr renamed = form.fns.rename(lanes, IdMap(), why);
  UT_CHECK(ids.elements.size() == 0 && ids.mentions.size() == 0);
  UT_CHECK(renamed && form.hash(*renamed) == form.hash(lanes));
  /* what no op makes */
  const auto refuses = [&](const std::function<void(Lanes &)> &change, const char *part) {
    Lanes other = lanes;
    change(other);
    return form.refuses(other, part);
  };
  UT_CHECK(refuses([](Lanes &l) { l.side[kLeft][0].widths[1].width = 0; }, "wide"));
  UT_CHECK(refuses([](Lanes &l) { l.side[kLeft][1].key = "in"; }, "twice"));
  UT_CHECK(refuses([](Lanes &l) { l.side[kLeft][0].crossfall = 2; }, "crossfall"));
  UT_CHECK(refuses([](Lanes &l) { l.side[kRight][0].widths.clear(); }, "no width"));
  UT_CHECK(refuses([](Lanes &l) { l.side[kRight][0].widths[0].distance = std::nan(""); }, ""));
  UT_CHECK(refuses([](Lanes &l) { l = Lanes(); }, ""));

  const int64_t before = allocated_bytes();
  const ObjectPtr again = form.read(form.bytes(lanes), why);
  const Size size = {form.fns.bytes(*again), allocated_bytes() - before};
  UT_CHECK(good_size("four lanes", size));
}

const char *const kHashes[] = {
    "74b08e20f39d6fe89f70edd5042b79d7",
};

} // namespace

int main(int argc, char **argv)
{
  const std::string got = hash_of(lanes_of(mixed()));
  if (argc == 2 && !strcmp(argv[1], "--hashes")) {
    printf("    \"%s\",\n", got.c_str());
    return 0;
  }
  test_values();
  test_widths_before();
  test_refused();
  test_saved();
  UT_CHECK(is_text(got, kHashes[0]));
  return ut_test_end();
}
