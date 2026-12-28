/* A hanging wire and a joined body in an assembly that is copied with poses, and both made after the copying
 * (docs/plans/2026-12-28-small-site/poses.md, section 8). They are calculated from frames: in the assembly they keep
 * what they were made from, and after the copying they fit the poses. */

#include "support/proc_gate.h"
#include "support/proc_poses.h"
#include "support/shape_joins.h"
#include "support/shape_wires.h"

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

const OpTable &ops()
{
  static const OpTable table = [] {
    OpTable t = product_table();
    add_pose_test_ops(t);
    return t;
  }();
  return table;
}

struct Copy {
  const char *key;
  double x, y, direction, pan;
};
constexpr double kMade = 15; /* the pan of the original */
const std::vector<Copy> kCopies = {
    {"a", 10, 0, 0, 0}, {"b", 20, 3, 30, 90}, {"c", 30, -2, -100, -37}, {"d", 40, 0, 0, kMade}};

struct Crane {
  std::string poles, arms;
};
/** A pole, and an arm of 2 m that turns on it. */
Crane add_crane(DefMaker &d, double pan)
{
  const std::string at = d.add("place.points", {{"points", place_list({{"o"}}, ops())}});
  const std::string pole =
      add_box_part(d, {0.2, 0.2, 3}, 0, {{"head", "", {0.1, 0.1, 3}}, {"eye", "", {0.2, 0.1, 1.5}}});
  const std::string arm = add_box_part(
      d, {2, 0.1, 0.1}, 0, {{"base", "", {0.05, 0.05, 0}, {1, 0, 0}, {0, 0, -1}}, {"eye", "", {2, 0.05, 0}}});
  Crane c;
  c.poles = add_instances(d, at, pole);
  c.arms = add_joint(d, add_instances(d, add_connectors(d, c.poles, "head"), arm), c.poles, "base", pan,
                     {{"name", text_value("pan")}});
  return c;
}
/** A wire from the pole to the end of the arm. */
std::string add_stay(DefMaker &d, const Crane &c)
{
  const std::string from = add_connectors(d, c.poles, "eye"), to = add_connectors(d, c.arms, "eye");
  const std::string pairs = add_change(
      d, from,
      [](Collection &c, const Collection *ends) {
        for (const Collection::Column &column : ends->columns()) {
          if (view(column.name) == "frame") {
            c.set("to_frame", column.cells);
          }
        }
      },
      to);
  return d.add("wire.span", {{"pairs", pairs}, {"sag", number(0.1)}, {"radius", number(0.01)}});
}
std::string add_joined(DefMaker &d, const std::string &parts)
{
  return d.add("body.realize", {{"parts", parts}});
}
std::string add_frames(DefMaker &d, const std::vector<Copy> &copies)
{
  std::vector<Place> places;
  TextNumbers pan;
  for (const Copy &c : copies) {
    places.push_back({c.key, c.x, c.y, c.direction});
    pan.push_back({c.key, c.pan});
  }
  const std::string at = d.add("place.points", {{"points", place_list(places, ops())}});
  return set_column(d, at, "pan", add_numbers(d, at, pan, "key", ops()));
}

struct Bench : PoseBench {
  explicit Bench(const DefMaker &d) : PoseBench()
  {
    table = &ops();
    use_defs(*this, {&d});
  }
  const Body &body(int output) const { return static_cast<const Body &>(*r.outputs[output].object()); }
};
/** The two ends of the wire of row @p row, in the world. */
std::array<std::array<double, 3>, 2> ends_of(const Placements &wires, int row)
{
  const shape::BodyParts parts =
      BodyFacts::parts_in(static_cast<const Body &>(*wires.prototype(row).content().object()));
  std::array<std::array<double, 3>, 2> out{};
  UT_CHECK(parts.wires.size() == 1);
  for (int end = 0; end < 2; end++) {
    const auto p = geom::to_double3<geom::Lattice>(parts.vertices[end ? parts.wires[0].to : parts.wires[0].from].at);
    const double at[3] = {p[0] * shape::kStep, p[1] * shape::kStep, p[2] * shape::kStep};
    wires.matrix(row).point(at, out[size_t(end)].data());
  }
  return out;
}

void test_wire()
{
  DefMaker d(ops(), "d1");
  const Crane c = add_crane(d, kMade);
  const std::string parts = add_tables(d, {{"wires", add_stay(d, c)}, {"arms", c.arms}, {"poles", c.poles}});
  const std::string copies = add_copies(d, parts, add_frames(d, kCopies), {{"pan"}}, ops());
  const auto table = [&](int at) { return d.add("test.table", {{"parts", copies}, {"at", whole(at)}}); };
  d.out("coll", table(0));                           /* 0: the wires that were copied */
  d.out("coll", add_stay(d, {table(2), table(1)}));  /* 1: wires between the copied parts */
  d.out("coll", add_connectors(d, table(2), "eye")); /* 2 and 3: where they should be */
  d.out("coll", add_connectors(d, table(1), "eye"));
  Bench b(d);
  b.run_ok();
  const Placements inside = placements_of(b.coll(0)), after = placements_of(b.coll(1));
  const Placements from = placements_of(b.coll(2), PlacementRows::FramesOnly),
                   to = placements_of(b.coll(3), PlacementRows::FramesOnly);
  UT_CHECK(inside.size() == 4 && after.size() == 4);
  constexpr double kNear = 2 * shape::kStep;
  for (int row = 0; row < 4; row++) {
    const auto made = ends_of(after, row), kept = ends_of(inside, row);
    UT_CHECK(is_near(made[0].data(), from.frame(row).at, kNear) && is_near(made[1].data(), to.frame(row).at, kNear));
    /* the wire in the assembly starts at the pole, and ends where the original's arm is */
    UT_CHECK(is_near(kept[0].data(), from.frame(row).at, kNear));
    UT_CHECK(is_near(kept[1].data(), to.frame(row).at, kNear) == (kCopies[size_t(row)].pan == kMade));
    double length[2] = {0, 0};
    for (int k = 0; k < 3; k++) {
      length[0] += (kept[1][k] - kept[0][k]) * (kept[1][k] - kept[0][k]);
      length[1] +=
          (ends_of(inside, 3)[1][k] - ends_of(inside, 3)[0][k]) * (ends_of(inside, 3)[1][k] - ends_of(inside, 3)[0][k]);
    }
    UT_CHECK(std::fabs(std::sqrt(length[0]) - std::sqrt(length[1])) < kNear);
  }
}

void test_joined()
{
  DefMaker d(ops(), "d1");
  const Crane c = add_crane(d, kMade);
  const std::string both = add_tables(d, {{"arms", c.arms}, {"poles", c.poles}});
  const std::string block = d.add("proto.make.body", {{"content", add_joined(d, both)}});
  const std::string blocks =
      add_instances(d, d.add("place.points", {{"points", place_list({{"o", 0, 5}}, ops())}}), block);
  const std::string all = add_tables(d, {{"arms", c.arms}, {"poles", c.poles}, {"blocks", blocks}});
  const std::string frames = add_frames(d, kCopies);
  d.out("coll", blocks);
  d.out("coll", d.add("test.table", {{"parts", add_copies(d, all, frames, {{"pan"}}, ops())}, {"at", whole(2)}}));
  /* one body of all copies, and for each copy one of a crane that was made in this pose */
  d.out("body", add_joined(d, add_copies(d, both, frames, {{"pan"}}, ops())));
  std::vector<std::pair<std::string, std::string>> made;
  for (const Copy &copy : kCopies) {
    const Crane posed = add_crane(d, copy.pan);
    const std::string parts = add_tables(d, {{"arms", posed.arms}, {"poles", posed.poles}});
    d.out("body", add_joined(d, add_copies(d, parts, add_frames(d, {copy}), {}, ops())));
  }
  Bench b(d);
  b.run_ok();
  const Placements original = placements_of(b.coll(0)), copied = placements_of(b.coll(1));
  UT_CHECK(copied.size() == 4);
  for (int row = 0; row < 4; row++) {
    UT_CHECK(&copied.prototype(row) == &original.prototype(0));
  }
  std::multiset<std::string> want;
  for (int copy = 0; copy < 4; copy++) {
    const std::multiset<std::string> one = BodyFacts(b.body(3 + copy)).without_ids();
    UT_CHECK(one.size() >= 12);
    want.insert(one.begin(), one.end());
  }
  UT_CHECK(BodyFacts(b.body(2)).without_ids() == want);
}

} // namespace

int main()
{
  test_wire();
  test_joined();
  return ut_test_end();
}
