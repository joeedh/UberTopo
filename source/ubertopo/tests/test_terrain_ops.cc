/* The ops terrain.grid, terrain.body and ground.height in graphs (docs/design/procedural-terrain.md), without coredcc:
 * heights and normals under a table of frames, what the ops share, what each refuses, and a power line whose poles
 * stand on the ground. test_terrain.cc has the body itself. */

#include "support/proc_barriers_proof.h"
#include "support/proc_placements.h"
#include "support/splitmix64.h"
#include "support/terrain_ground.h"
#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;
using Kind = ValueSlot::Kind;

namespace {

/* What every compiler has to give for the columns `height` and `normal` of test_heights(). */
constexpr const char *kColumnHashes[] = {"be7264b63d257c5691b179487488ed11", "70c9c2c1a3b2fc97c4695cc83a4c44b2"};

/* ---- ground.height ---- */

const OpTable &frames_table()
{
  /* the product's ops with `station.rows`, which makes rows of what a test writes */
  static const OpTable table = [] {
    OpTable t = make_product_table();
    string why;
    ListDef station = {};
    station.name = "station";
    station.key = "key";
    station.fields.append(FieldDef{"key", kInt, Value()});
    station.fields.append(FieldDef{"at", kVec3, Value()});
    const TypeId stations = t.add_list(station, why);
    UT_CHECK(stations >= 0 && add_list_rows(t, stations, why) >= 0);
    return t;
  }();
  return table;
}
struct Place {
  double x, y;
};
Value places_value(const std::vector<Place> &places)
{
  const TypeId type = frames_table().find_type("station");
  ListBuilder b(frames_table().type(type)->list);
  for (size_t i = 0; i < places.size(); i++) {
    const Value v[2] = {whole(int64_t(i) + 1), vector_value(places[i].x, places[i].y, 3)};
    b.append(v);
  }
  return list_value(type, b.finish());
}

/* The outputs 0 and 1 are the columns, and 2 the rows. */
struct HeightBench : Bench {
  HeightBench(const Heights &h, const GroundOptions &o, const std::vector<Place> &places, bool with_frames = true)
  {
    table = &frames_table();
    options.tier = RunTier::Strict;
    DefMaker d(*table, "d1");
    const std::string ground =
        d.add("terrain.grid",
              {{"heights", heights_value(h, *table)}, {"spacing", number(o.spacing)}, {"margin", whole(o.margin)}});
    const std::string rows = d.add("station.rows", {{"items", places_value(places)}});
    std::string framed = rows;
    if (with_frames) {
      framed = set_column(d, rows, "frame", d.add("column.frame", {{"at", get_column(d, rows, "at")}}));
    }
    const std::string height = d.add("ground.height", {{"terrain", ground}, {"at", framed}});
    d.out("column", height);
    d.out("column", other_output(height, "normal"));
    d.out("coll", framed);
    use_defs(*this, {&d});
  }
  const ColumnValues &column(int output) const
  {
    return static_cast<const ColumnValues &>(*r.outputs[output].object());
  }
};

void test_heights()
{
  const Heights h(11, 14, hill);
  GroundOptions o;
  o.spacing = 2.5;
  o.margin = 2;
  std::vector<Place> places;
  litestl::test::SplitMix64 random(5);
  /* anywhere on the samples, also in the margin */
  for (int i = 0; i < 200; i++) {
    const double x = double(random.next() >> 11) * 0x1p-53;
    const double y = double(random.next() >> 11) * 0x1p-53;
    places.push_back({(x - 0.5) * 32.5, (y - 0.5) * 25});
  }
  /* on samples, and on the corners of the whole grid */
  for (const Place &p : {Place{1.25, 0}, Place{-13.75, 7.5}, Place{16.25, 12.5}, Place{-16.25, -12.5}}) {
    places.push_back(p);
  }
  HeightBench b(h, o, places);
  b.run_ok();
  const ColumnValues &heights = b.column(0), &normals = b.column(1);
  const Collection &rows = static_cast<const Collection &>(*b.r.outputs[2].object());
  UT_CHECK(heights.cells().size() == int(places.size()) && normals.cells().size() == int(places.size()));
  for (int i = 0; i < int(places.size()); i++) {
    UT_CHECK((*heights.rows())[i] == (*rows.ids())[i] && (*normals.rows())[i] == (*rows.ids())[i]);
    const Surface want = surface_at(h, o.spacing, places[size_t(i)].x, places[size_t(i)].y);
    UT_CHECK(std::fabs(heights.cells().as_float(i) - want.height) < 1e-11);
    const double length = std::sqrt(want.along_x * want.along_x + want.along_y * want.along_y + 1);
    UT_CHECK(std::fabs(normals.cells().number(i, 0) + want.along_x / length) < 1e-11);
    UT_CHECK(std::fabs(normals.cells().number(i, 1) + want.along_y / length) < 1e-11);
    UT_CHECK(std::fabs(normals.cells().number(i, 2) - 1 / length) < 1e-11);
  }
  UT_CHECK(heights.cells().as_float(200) == h.z[5 * 14 + 7] && heights.cells().as_float(201) == h.z[8 * 14 + 1]);
  UT_CHECK(heights.cells().as_float(202) == h.z[10 * 14 + 13] && heights.cells().as_float(203) == h.z[0]);
  for (int i = 0; i < 2; i++) {
    UT_CHECK(is_text(hash_text(b.r.outputs[i].content_hash()), kColumnHashes[i]));
  }

  /* outside, by a little */
  places[7] = {16.26, 0};
  UT_CHECK(HeightBench(h, o, places).fails(ErrorCode::OpFailed, "ground.height: row 7 (id "));
  UT_CHECK(HeightBench(h, o, places)
               .fails(ErrorCode::OpFailed, "is at x 16.26 and y 0 m, outside the samples of the "
                                           "terrain, which go to 16.25 and 12.5 m"));
  UT_CHECK(HeightBench(h, o, {{0, -12.6}}).fails(ErrorCode::OpFailed, "ground.height: row 0 (id "));
  UT_CHECK(HeightBench(h, o, {{1, 1}}, false).fails(ErrorCode::OpFailed, "\"frame\""));
  /* no rows are fine */
  HeightBench none(h, o, {});
  none.run_ok();
  UT_CHECK(none.column(0).cells().size() == 0);
}

/* ---- What is run again, and groups ---- */

void test_shared()
{
  Heights h(13, 13, hill);
  GroundBench b(h, {});
  b.run_ok();
  UT_CHECK(b.runs("terrain.grid") == 1 && b.runs("terrain.body") == 1);
  const Object *terrain = &b.terrain();
  /* another depth: the terrain is the same object, whose samples nobody has copied */
  b.set("d1", 2, number(30), Kind::Input, 3);
  b.run_ok();
  UT_CHECK(b.runs("terrain.grid") == 0 && b.runs("terrain.body") == 1 && &b.terrain() == terrain);
  /* the same heights in another grid */
  b.heights(h);
  b.run_ok();
  UT_CHECK(b.r.stats.op_runs == 0);
  h.at(0, 0) += 1;
  b.heights(h);
  b.run_ok();
  UT_CHECK(b.runs("terrain.grid") == 1 && b.runs("terrain.body") == 1);

  /* in a group twice: the terrain is made once, as it has no ids, and each body has ids of its own */
  const OpTable &table = product_table();
  DefMaker group(table, "d1"), root(table, "d2");
  group.out("body", add_ground(group, add_terrain(group, h, {}), {}));
  for (int i = 0; i < 2; i++) {
    root.out("body", root.group("d1", 1)[0]);
  }
  Bench twice;
  twice.table = &table;
  use_defs(twice, {&group, &root});
  twice.run_ok();
  UT_CHECK(twice.runs("terrain.grid") == 1);
  const Object &first = *twice.r.outputs[0].object(), &second = *twice.r.outputs[1].object();
  UT_CHECK(is_good_ground(static_cast<const Body &>(first)) && is_good_ground(static_cast<const Body &>(second)));
  const std::set<PersistentId> a = ids_of(first), c = ids_of(second);
  std::vector<PersistentId> both;
  std::set_intersection(a.begin(), a.end(), c.begin(), c.end(), std::back_inserter(both));
  UT_CHECK(a.size() == c.size() && both.empty());
}

/* ---- What is refused ---- */

void test_refused()
{
  const auto refuses = [](const Heights &h, const GroundOptions &o, const char *part) {
    return GroundBench(h, o).fails(ErrorCode::OpFailed, part);
  };
  const auto flat = [](int rows, int columns, double z = 0) {
    return Heights(rows, columns, [z](int, int) { return z; });
  };
  const Heights h = flat(9, 9);
  const auto with = [](const std::function<void(GroundOptions &)> &change) {
    GroundOptions o;
    change(o);
    return o;
  };

  /* terrain.grid */
  UT_CHECK(refuses(flat(0, 0), {}, "terrain.grid: there are no heights"));
  UT_CHECK(refuses(flat(3, 9), {}, "terrain.grid: the heights are 3 x 9 samples, and a terrain needs at least 4 x 4"));
  UT_CHECK(refuses(flat(9, 3), {}, "terrain.grid: the heights are 9 x 3 samples"));
  UT_CHECK(refuses(h, with([](GroundOptions &o) { o.spacing = 0.0999; }), "terrain.grid: the samples are 0.0999"));
  UT_CHECK(refuses(h, with([](GroundOptions &o) { o.spacing = -5; }), "at least 0.1 m is needed"));
  UT_CHECK(refuses(h, with([](GroundOptions &o) { o.margin = -1; }), "terrain.grid: the margin is below 0"));
  UT_CHECK(refuses(h, with([](GroundOptions &o) { o.margin = 4; }),
                   "terrain.grid: a margin of 4 samples on each side leaves no tile, as there are only 9 samples from "
                   "west to east"));
  UT_CHECK(refuses(h, with([](GroundOptions &o) { o.margin = INT64_MAX; }), "leaves no tile"));
  UT_CHECK(refuses(flat(9, 20), with([](GroundOptions &o) { o.margin = 5; }), "only 9 samples from south to north"));
  UT_CHECK(refuses(h, with([](GroundOptions &o) { o.spacing = 2048.5; }),
                   "terrain.grid: the tile is 16388 m wide from west to east, and at most 16384 m are possible"));
  UT_CHECK(refuses(flat(9, 5), with([](GroundOptions &o) { o.spacing = 2048.5; }), "16388 m long from south to north"));
  UT_CHECK(refuses(flat(9, 9), with([](GroundOptions &o) { o.margin = 3, o.spacing = 3000; }),
                   "terrain.grid: the margin is wider than 8192 m"));
  Heights high = h;
  high.at(2, 5) = 8192.5;
  UT_CHECK(refuses(high, {}, "terrain.grid: the height in row 2, column 5 (they count from 0) is 8192.5 m"));
  high.at(2, 5) = -9000;
  UT_CHECK(refuses(high, {}, "is -9000 m, and only -8192 to 8192 m are possible"));

  /* terrain.body */
  UT_CHECK(refuses(h, with([](GroundOptions &o) { o.block = 0; }), "terrain.body: a block has to be at least 1"));
  UT_CHECK(refuses(h, with([](GroundOptions &o) { o.block = 3; }),
                   "terrain.body: the tile is 8 sample distances wide from west to east, which isn't a whole number of "
                   "blocks of 3"));
  UT_CHECK(refuses(flat(10, 9), {}, "the tile is 9 sample distances long from south to north"));
  UT_CHECK(refuses(h, with([](GroundOptions &o) { o.block = INT64_MAX; }), "isn't a whole number"));
  UT_CHECK(
      refuses(h, with([](GroundOptions &o) { o.depth = 0.999; }), "terrain.body: the bottom has to be at least 1 m"));
  UT_CHECK(
      refuses(flat(9, 9, -8180), {}, "terrain.body: the bottom would be at -8200 m, and it can't be below -8192 m"));
  /* ground that goes above the limit between its samples */
  Heights top = flat(6, 6, 8192);
  for (int i = 0; i < 6; i++) {
    top.at(i, 0) = top.at(i, 5) = 8000;
  }
  UT_CHECK(surface_at(top, 5, -5, 0).height > 8200);
  UT_CHECK(refuses(top, with([](GroundOptions &o) { o.block = 5; }),
                   "terrain.body: between the samples near row 0, column 1 the ground can go above 8192 m"));
  /* the limits themselves are fine */
  GroundBench most(flat(9, 9, 8192), with([](GroundOptions &o) { o.spacing = 2048, o.depth = 16384; }));
  most.run_ok();
  UT_CHECK(is_good_ground(most.body()));
  /* more faces than a run may make */
  GroundBench many(flat(41, 41), with([](GroundOptions &o) { o.block = 1; }));
  many.options.limits.max_ids = 1000;
  UT_CHECK(!many.attempt());

  /* the table needs the types of others first */
  OpTable empty;
  string why;
  UT_CHECK(!terrain::add_terrain_ops(empty, why) &&
           std::string(why.c_str()).find("need the types coll") != std::string::npos);
}

/* ---- The power line of plan 6 on ground ---- */

/* The proof graph with ground.height in place of its group `hills`. */
std::string line_on_ground()
{
  std::string text = read_file("power_line.graph.txt");
  const auto swap = [&](const std::string &old, const std::string &now) {
    const size_t at = text.find(old);
    UT_CHECK(at != std::string::npos);
    text.replace(at, old.size(), now);
  };
  swap("  node 53 group d1\n    1 = 52 items\n    2 = value\n",
       "  node 53 ground.height\n    terrain = 54 terrain\n    at = 52 items\n"
       "  node 54 terrain.grid\n    spacing = value\n    margin = value\n");
  swap("    2 = 53 41\n", "    2 = 53 height\n");
  const size_t hills = text.find("def d1 group\n");
  text.erase(hills, text.find("def d2 group\n") - hills);
  /* the labels count from d1, so the definitions after `hills` move up */
  for (int i = 2; i <= 8; i++) {
    const std::string old = "d" + std::to_string(i), now = "d" + std::to_string(i - 1);
    for (const char *word : {"def ", " group "}) {
      for (size_t at = 0; (at = text.find(word + old + (word[0] == 'd' ? " " : "\n"), at)) != std::string::npos; at++) {
        text.replace(at + std::strlen(word), 2, now);
      }
    }
  }
  swap("op math.mul 1\n", "op ground.height 1\nop math.mul 1\n");
  swap("op vec.make3 1\n", "op terrain.grid 1\nop vec.make3 1\n");
  return text;
}

void test_power_line()
{
  Bench before, b;
  before.table = b.table = &product_table();
  b.options.tier = RunTier::Strict;
  const std::string old = read_file("power_line.graph.txt");
  before.use(old);
  Error error;
  UT_CHECK(read_values(read_file("power_line.values.txt"), before.program, *before.table, before.layout,
                       hash_graph_text(old), Limits(), before.values, error));
  b.use(line_on_ground());
  /* the values of the file, by definition, node and socket */
  for (int from = 0; from < int(before.program.defs.size()); from++) {
    Vector<ValueSlot> slots;
    value_slots(before.program, *before.table, from, slots);
    const std::string old_label(view(before.program.defs[from].label));
    const std::string label = "d" + std::to_string(std::stoi(old_label.substr(1)) - 1);
    for (size_t i = 0; i < slots.size(); i++) {
      const int64_t node = before.program.defs[from].nodes[slots[i].at].id;
      if (label != "d0" && !(label == "d7" && node == kHillsNode)) {
        b.set(label.c_str(), node, before.values.defs[from][i], slots[i].kind, slots[i].key);
      }
    }
  }
  /* 61 x 61 samples, 10 m apart: the line goes from the middle to 264 m east */
  const Heights h(61, 61, hill);
  b.set("d7", 54, heights_value(h));
  b.set("d7", 54, number(10), Kind::Input, 0);
  b.set("d7", 54, whole(0), Kind::Input, 1);
  b.run_ok();

  const auto rows = [&](int output) -> const Collection & {
    return static_cast<const Collection &>(*b.r.outputs[output].object());
  };
  const Cells &stations = *rows(kStationRows).find("frame"), &poles = *rows(kPoleRows).find("frame");
  UT_CHECK(stations.size() == poles.size() && poles.size() > 5);
  double low = 1e9, high = -1e9;
  for (int i = 0; i < poles.size(); i++) {
    const Frame from = frame_in(stations, i), to = frame_in(poles, i);
    UT_CHECK(from.at[0] == to.at[0] && from.at[1] == to.at[1] && from.at[2] == 0);
    UT_CHECK(std::fabs(to.at[2] - surface_at(h, 10, to.at[0], to.at[1]).height) < 1e-11);
    low = std::min(low, to.at[2]);
    high = std::max(high, to.at[2]);
  }
  UT_CHECK(high - low > 2);
  /* the arms and wires came along */
  UT_CHECK(rows(kArmRows).size() == poles.size() && rows(kConductorRows).size() == 3 * (poles.size() - 1));
  UT_CHECK(frame_in(*rows(kArmRows).find("frame"), 0).at[2] > low + 5);

  /* a changed height moves only the poles that are near, and all ids stay */
  const std::string shapes = hash_text(b.r.outputs[kStationRows].content_hash());
  Heights raised = h;
  raised.at(30, 30) += 2; /* in the middle, where the line starts */
  const IdArrayPtr ids = rows(kPoleRows).ids();
  const ObjectPtr kept = b.r.outputs[kPoleRows].shared_object();
  b.set("d7", 54, heights_value(raised));
  b.run_ok();
  UT_CHECK(hash_text(b.r.outputs[kStationRows].content_hash()) == shapes && b.runs("curve.stations") == 0);
  const Cells &moved = *rows(kPoleRows).find("frame"), &was = *static_cast<const Collection &>(*kept).find("frame");
  for (int i = 0; i < moved.size(); i++) {
    UT_CHECK((*rows(kPoleRows).ids())[i] == (*ids)[i]);
    UT_CHECK((frame_in(moved, i).at[2] != frame_in(was, i).at[2]) == (i == 0));
  }
  UT_CHECK(std::fabs(frame_in(moved, 0).at[2] - frame_in(was, 0).at[2] - 2) < 1e-12);
}

} // namespace

int main()
{
  test_heights();
  test_shared();
  test_refused();
  test_power_line();
  return ut_test_end();
}
