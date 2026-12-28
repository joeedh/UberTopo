/* What has to hold for the whole stand and not only for an op of it (docs/plans/2026-12-27-vegetation-stand/proof.md).
 * Each change of the graph `stand` changes the plants that it has to change and no others.
 *
 * - The clearing moves (S2), the road moves where nothing stands (S4), and the tile is cut in half (S5).
 * - A lower limit of the noise only adds plants (S1), and the spacing leaves no plant out that has room (S6).
 * - The seedlings in another order give the same plants and the same record (S8).
 *
 * The other checks: test_proc_stand_masks (S3), test_proc_stand_record (S7, S8), test_dcc_proc_stand (S9, S12),
 * test_shape_scale and test_dcc_proc_generated_sizes (S11), test_proc_stand_graphs (S13). */

#include "support/shape_lines.h"
#include "support/stand_bench.h"

#include "ubertopo/proc/nodes/scatter/spacing.h"
#include "ubertopo/shape/profile/profile.h"

#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

using Corners = std::vector<std::array<double, 2>>;

Value corners(const Corners &points)
{
  const TypeId type = product_table().find_type(shape::kCornerType);
  ListBuilder b(product_table().type(type)->list);
  for (size_t i = 0; i < points.size(); i++) {
    const Value v[4] = {text_value(std::string(1, char('a' + i)).c_str()), number(points[i][0]), number(points[i][1]),
                        whole(0)};
    b.append(v);
  }
  return list_value(type, b.finish());
}
/* None of these tests has a plant on a side. */
bool is_inside(double x, double y, const Corners &of)
{
  bool inside = false;
  for (size_t i = 0; i < of.size(); i++) {
    const auto &a = of[i], &b = of[(i + 1) % of.size()];
    inside ^= (a[1] > y) != (b[1] > y) && x < a[0] + (y - a[1]) / (b[1] - a[1]) * (b[0] - a[0]);
  }
  return inside;
}

const Corners kClearing = {{60, -150}, {110, -165}, {150, -130}, {140, -80}, {90, -70}, {55, -105}};

/* The plants as they are placed, those that the masks leave, all that have room, and the seedlings with their sizes. */
enum Out { kPlaced, kLeft, kRoom, kSeedlings };
struct ProofBench : StandBench {
  explicit ProofBench(const std::vector<Change> &changes = {})
      : StandBench("stand", {{"coll", "103 41"}, {"coll", "102 41"}, {"coll", "101 41"}}, changes)
  {
    heights();
    run_ok();
  }
  void again(int64_t node, const Value &v)
  {
    set("d9", node, v);
    run_ok();
  }
  void again(int64_t node, int64_t input, const Value &v)
  {
    set("d9", node, v, ValueSlot::Kind::Input, input);
    run_ok();
  }
  /* The ops that ran, and how often: "corridor.clearance 1, logic 1" */
  std::string ran() const
  {
    std::map<std::string, int64_t> by_name;
    for (int i = 0; i < table->op_count(); i++) {
      if (r.stats.runs_of[i] > 0) {
        by_name[table->op(i)->name.c_str()] = r.stats.runs_of[i];
      }
    }
    std::string out;
    for (const auto &[name, count] : by_name) {
      out += (out.empty() ? "" : ", ") + name + " " + std::to_string(count);
    }
    return out;
  }
};

/* A table that stays when the bench runs again. */
struct Kept {
  Collection rows;
  Hash128 hash;
  std::map<PersistentId, int> at;

  Kept(const StandBench &b, int output) : rows(b.rows(output)), hash(b.r.outputs[output].hash())
  {
    const auto &ids = rows.ids()->all();
    for (int i = 0; i < rows.size(); i++) {
      at[ids[i]] = i;
    }
    UT_CHECK(int(at.size()) == rows.size());
  }
  double x(int row) const
  {
    return rows.find("frame")->number(row, 0);
  }
  double y(int row) const
  {
    return rows.find("frame")->number(row, 1);
  }
};

/* The rows with these ids are equal in both tables: in place, turn, size, species and body. */
bool same_plants(const Kept &a, const Kept &b, const std::vector<PersistentId> &ids)
{
  Vector<int, 1> in_a, in_b;
  for (const PersistentId &id : ids) {
    const auto p = a.at.find(id), q = b.at.find(id);
    if (p == a.at.end() || q == b.at.end()) {
      return false;
    }
    in_a.append(p->second);
    in_b.append(q->second);
  }
  const Collection x = a.rows.some_rows(in_a), y = b.rows.some_rows(in_b);
  bool same = true;
  for (const char *name : {"frame", "scale", "species", "prototype"}) {
    same = same && x.find(name) && y.find(name) && x.find(name)->hash() == y.find(name)->hash();
  }
  return same;
}
/* The ids of @p a that @p b has or doesn't have. */
std::vector<PersistentId> ids_of(const Kept &a, const Kept &b, bool in_both)
{
  std::vector<PersistentId> out;
  for (const auto &[id, row] : a.at) {
    if ((b.at.count(id) > 0) == in_both) {
      out.push_back(id);
    }
  }
  return out;
}

/* ---- S1 ---- */

void test_noise(ProofBench &b, const Kept &before)
{
  b.again(stand::kMasks, 6, number(-0.3));
  const Kept after(b, kPlaced);
  UT_CHECK(ids_of(before, after, false).empty() && after.rows.size() > before.rows.size() + 100);
  UT_CHECK(same_plants(before, after, ids_of(before, after, true)));
  b.again(stand::kMasks, 6, number(-0.2));
  UT_CHECK(b.r.outputs[kPlaced].hash() == before.hash && b.r.stats.op_runs == 0);
}

/* ---- S2 ---- */

void test_clearing(ProofBench &b, const Kept &before)
{
  /* what would stand without a clearing: one that is outside of the stand */
  b.again(stand::kClearing, corners({{296, -299}, {299, -299}, {299, -296}}));
  const Kept all(b, kPlaced);
  Corners moved = kClearing;
  for (auto &p : moved) {
    p[0] += 25;
    p[1] += 18;
  }
  b.again(stand::kClearing, corners(moved));
  /* only the clearing's mask is measured again. The rest joins the masks and places the plants */
  UT_CHECK(is_text(b.ran(), "attr.get 1, attr.set 1, column.join_text 1, column.lookup 1, filter 1, ground.height 1, "
                            "logic 5, place.at 1, place.offset 1, place.turn 1, profile.make 1, query.inside 1, "
                            "random.pick 1, random.turn 1"));
  const Kept after(b, kPlaced);

  int wrong = 0, went = 0, came = 0;
  for (const auto &[id, row] : all.at) {
    const double x = all.x(row), y = all.y(row);
    const bool was = before.at.count(id) > 0, is = after.at.count(id) > 0;
    wrong += was == is_inside(x, y, kClearing);
    wrong += is == is_inside(x, y, moved);
    went += was && !is;
    came += !was && is;
  }
  UT_CHECK(wrong == 0 && went > 10 && came > 10);
  UT_CHECK(ids_of(before, all, false).empty() && ids_of(after, all, false).empty());
  UT_CHECK(same_plants(before, after, ids_of(before, after, true)));
  printf("  the clearing moved: %d plants went and %d came, and %d stayed as they were\n", went, came,
         int(ids_of(before, after, true).size()));
  b.again(stand::kClearing, corners(kClearing));
  UT_CHECK(b.r.outputs[kPlaced].hash() == before.hash);
}

/* ---- S4 ---- */

Turns road(double y_of_c)
{
  return {{"a", -360, -130}, {"b", -110, -60, 140, 40}, {"c", 110, y_of_c, 140, 40}, {"d", 360, 70}};
}

void test_quiet_road(ProofBench &b, const Kept &before)
{
  /* by so little that no plant loses or gets its 3 m: nothing after the flags of the road */
  b.again(tile::kLine, turn_list(road(80.0001), *b.table));
  UT_CHECK(is_text(b.ran(), "column.compare 1, corridor.clearance 1, corridor.fit 1, curve.alignment 1, ground.follow 1"));
  UT_CHECK(b.r.outputs[kPlaced].hash() == before.hash);

  /* The clearing goes over all of the road but its west end. There the road moves by 10 m, and other seedlings get
   * their 3 m, but they are in the clearing. */
  b.again(tile::kLine, turn_list(road(80), *b.table));
  b.again(stand::kClearing, corners({{-150, -299}, {299, -299}, {299, 299}, {-150, 299}}));
  const Kept west(b, kPlaced);
  UT_CHECK(west.rows.size() > 300);
  b.again(tile::kLine, turn_list(road(90), *b.table));
  UT_CHECK(is_text(b.ran(), "column.compare 1, corridor.clearance 1, corridor.fit 1, curve.alignment 1, "
                            "ground.follow 1, logic 1"));
  UT_CHECK(b.r.outputs[kPlaced].hash() == west.hash);
  b.again(stand::kClearing, corners(kClearing));
  b.again(tile::kLine, turn_list(road(80), *b.table));
  UT_CHECK(b.r.outputs[kPlaced].hash() == before.hash);
}

/* ---- S5 ---- */

/* The tile ends at x = @p cut now, on one side. */
void test_half(ProofBench &b, const Kept &before, const Kept &room, double cut, bool west)
{
  const double lo = west ? -300 : cut, hi = west ? cut : 300;
  b.again(stand::kTileArea, corners({{lo, -300}, {hi, -300}, {hi, 300}, {lo, 300}}));
  const Kept after(b, kPlaced), has_room(b, kRoom);
  const auto far_from_cut = [&](const Kept &of, double least) {
    std::vector<PersistentId> out;
    for (const auto &[id, row] : of.at) {
      if (west ? of.x(row) < cut - least : of.x(row) > cut + least) {
        out.push_back(id);
      }
    }
    return out;
  };
  const std::vector<PersistentId> was = far_from_cut(before, 40), is = far_from_cut(after, 40);
  UT_CHECK(was == is && was.size() > 1000 && same_plants(before, after, is));
  UT_CHECK(far_from_cut(room, 40) == far_from_cut(has_room, 40));
  /* how far the cut is noticed */
  double farthest = 0;
  int other = 0;
  for (const auto &[a, z] : {std::pair(&room, &has_room), std::pair(&has_room, &room)}) {
    for (const PersistentId &id : ids_of(*a, *z, false)) {
      const double x = a->x(a->at.at(id)), inside = west ? cut - x : x - cut;
      if (inside >= 0) {
        farthest = std::max(farthest, inside);
        other++;
      }
    }
  }
  printf("  cut at x = %g: %d plants differ in the %s half, up to %.1f m from the cut\n", cut, other,
         west ? "west" : "east", farthest);
  UT_CHECK(other > 0 && farthest < 40);
}

/* ---- S6 ---- */

/* Every seedling that went has a neighbour that stayed, is too close, and comes before it. */
void test_room(const Kept &room)
{
  StandBench seedlings("stand", {{"coll", "101 41"}}, {{"  result 41 = 108 match\n", "  result 41 = 106 items\n"}});
  seedlings.run_ok();
  const auto circles = [](const Collection &rows) {
    std::vector<Circle> out;
    for (int i = 0; i < rows.size(); i++) {
      const std::string_view name = rows.find("species")->text(i);
      const double radius = name == "oak" ? 4 : name == "pine" ? 3 : 1.5;
      out.push_back({rows.find("frame")->number(i, 0), rows.find("frame")->number(i, 1),
                     radius * rows.find("scale")->number(i)});
    }
    return out;
  };
  const std::vector<Circle> all = circles(seedlings.rows(0)), stay = circles(room.rows);
  const auto &ids = seedlings.rows(0).ids()->all();
  UT_CHECK(all.size() > 39000 && all.size() < 41000 && stay.size() > 5000);
  int found = 0, no_reason = 0, pairs = 0;
  for (size_t i = 0; i < all.size(); i++) {
    const auto self = room.at.find(ids[i]);
    bool taken = false;
    for (int k = 0; k < int(stay.size()); k++) {
      const bool close = too_close(all[i], stay[size_t(k)]);
      pairs += close && self != room.at.end() && k != self->second;
      taken = taken || (close && stay[size_t(k)].radius >= all[i].radius);
    }
    found += self != room.at.end();
    no_reason += self == room.at.end() && !taken;
  }
  UT_CHECK(found == int(stay.size()) && no_reason == 0 && pairs == 0);
}

/* ---- S8 ---- */

const OpTable &reverse_table()
{
  static const OpTable table = [] {
    OpTable t = product_table();
    OpDef op;
    op.name = "x.reverse";
    op.inputs.append(InputDef{"items", t.find_type(kCollType), false, Value()});
    op.outputs.append(OutputDef{"items", t.find_type(kCollType)});
    op.fn = test::detail::reverse_rows;
    op.tier = OpTier::Exact;
    string why;
    UT_CHECK(t.add_op(std::move(op), why) >= 0);
    return t;
  }();
  return table;
}

/* The seedlings are turned round before anything looks at them. */
void test_order(const Kept &before)
{
  const std::vector<StandBench::Out> outs = {{"coll", "103 41"}, {"coll", "104 41"}, {"coll", "104 42"}, {"coll", "104 43"}};
  StandBench as_it_is("stand", outs);
  StandBench turned("stand", outs,
                    {{"    param name \"species\"\n    items = 101 items\n    seed = in 3\n",
                      "    param name \"species\"\n    items = 110 items\n    seed = in 3\n"},
                     {"    items = 101 items\n    values = 102 values\n", "    items = 110 items\n    values = 102 values\n"},
                     {"  result 41 = 108 match\n",
                      "  node 110 x.reverse\n    items = 101 items\n  result 41 = 108 match\n"},
                     {"\ndef d1 ", "\nop x.reverse 1\ndef d1 "}},
                    "", "", "", reverse_table());
  for (StandBench *b : {&as_it_is, &turned}) {
    b->heights();
    b->run_ok();
  }
  UT_CHECK(turned.runs("x.reverse") == 1);
  const Kept plants(turned, 0);
  const auto &a = before.rows.ids()->all(), &z = plants.rows.ids()->all();
  UT_CHECK(a.size() == z.size() && a[0] == z[int(z.size()) - 1] && !(a[0] == z[0]));
  const std::vector<PersistentId> both = ids_of(before, plants, true);
  UT_CHECK(both.size() == size_t(a.size()) && same_plants(before, plants, both));
  for (int i = 1; i < 4; i++) {
    UT_CHECK(turned.r.outputs[i].content_hash() == as_it_is.r.outputs[i].content_hash());
  }
}

} // namespace

int main()
{
  ProofBench b;
  const Kept before(b, kPlaced), room(b, kRoom);
  printf("  %d plants of %d that have room\n", before.rows.size(), room.rows.size());
  test_noise(b, before);
  test_clearing(b, before);
  test_quiet_road(b, before);
  test_half(b, before, room, 0, true);
  test_half(b, before, room, 0, false);
  test_half(b, before, room, -71.3, false);
  test_room(room);
  test_order(before);
  return ut_test_end();
}
