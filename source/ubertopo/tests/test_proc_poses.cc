/* The poses of assembly.place: each copy of an assembly has its own values for the joints
 * (docs/plans/2026-12-28-small-site/poses.md). test_proc_assembly_place.cc has the copying and the messages.
 *
 * The random test makes assemblies of up to seven tables, and compares each copy with an assembly that place.joint made
 * directly with the values of that copy.
 *
 *   test_proc_poses            the tests, with 300 assemblies in each half
 *   test_proc_poses 5000       with that many
 *   test_proc_poses --hashes   prints the hashes that every compiler has to give, after a change */

#include "support/proc_poses.h"
#include "support/splitmix64.h"

#include "ubertopo/proc/nodes/place/joint.h"

#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

constexpr double kDegree = 3.14159265358979323846 / 180;

DefMaker root_def()
{
  return DefMaker(pose_table(), "d1");
}

/* ---- Random assemblies ---- */

enum class Kind { Fastened, Revolute, Slider, Placed };
struct RandomTable {
  /** The table that it stands on, or -1. */
  int parent = -1;
  Kind kind = Kind::Fastened;
  const char *there = "a";
  /** The joint's name. If each row has its own, that is the key of its root. */
  const char *name = "";
  bool rows_have_names = false, is_scaled = false;
  /** Turned by place.turn after it was put there. */
  bool is_turned = false;
  std::vector<ConnectorEntry> connectors;
};
constexpr const char *kRoots[] = {"r0", "r1", "r2"};
constexpr const char *kCopies[] = {"c0", "c1", "c2", "c3"};
constexpr const char *kTables[] = {"t0", "t1", "t2", "t3", "t4", "t5", "t6"};

struct RandomPose {
  double times = 1, plus = 0;
  std::vector<double> numbers; /**< By copy. */

  double value(int copy) const
  {
    const double product = numbers[size_t(copy)] * times;
    return product + plus + 0.0;
  }
};
struct RandomCase {
  std::vector<Station> roots, copies;
  std::vector<RandomTable> tables;
  std::vector<int> order;              /**< Of the tables in the assembly. */
  std::map<std::string, double> first; /**< The original's value for each name of a joint. */
  std::map<std::string, RandomPose> poses;
  bool is_moved = false; /**< All tables were moved together. */
};

class CaseMaker {
public:
  explicit CaseMaker(uint64_t seed) : rng_(seed * 7919 + 17) {}

  /** @p touched: something moved the parts after they were attached. */
  RandomCase make(bool touched)
  {
    RandomCase c;
    c.roots = stations(1 + below(3), kRoots);
    c.copies = stations(1 + below(4), kCopies);
    const int count = 2 + below(6);
    for (int t = 0; t < count; t++) {
      constexpr const char *kNames[] = {"pan", "tilt", "slide", "", "open"};
      constexpr Kind kKinds[] = {Kind::Fastened, Kind::Revolute, Kind::Slider,
                                 Kind::Placed,   Kind::Revolute, Kind::Revolute};
      RandomTable r;
      r.parent = t > 0 ? below(t) : -1;
      r.kind = t > 0 ? kKinds[below(6)] : Kind::Fastened;
      r.there = below(2) ? "a" : "b";
      r.rows_have_names = below(3) == 0;
      r.is_scaled = below(3) == 0;
      r.is_turned = touched && (t == 0 || r.kind == Kind::Placed) && below(3) > 0;
      r.name = kNames[below(5)];
      r.connectors = {connector("base"), connector("a"), connector("b")};
      c.tables.push_back(r);
      c.order.insert(c.order.begin() + below(t + 1), t);
      if (r.kind == Kind::Revolute || r.kind == Kind::Slider) {
        for (size_t i = 0; r.rows_have_names && i < c.roots.size(); i++) {
          c.first[kRoots[i]] = 0;
        }
        if (!r.rows_have_names) {
          c.first[r.name] = 0;
        }
      }
    }
    c.is_moved = touched && below(2) == 0;
    for (auto &[name, value] : c.first) {
      value = below(3) == 0 ? 0 : below(2) ? 90 * (below(9) - 4) : from_to(-200, 200);
      if (name.empty() || below(4) == 0) {
        continue;
      }
      RandomPose p;
      p.times = below(2) ? 1 : below(2) ? -1 : 0.37;
      p.plus = below(3) ? 0 : from_to(-90, 90);
      for (size_t i = 0; i < c.copies.size(); i++) {
        /* now and then the number that gives the original's value, if nothing is rounded */
        p.numbers.push_back(below(4) == 0 ? (value - p.plus) / p.times :
                            below(2)      ? 45 * (below(17) - 8) :
                                            from_to(-400, 400));
      }
      c.poses[name] = p;
    }
    return c;
  }

private:
  litestl::test::SplitMix64 rng_;

  int below(int n) { return int(rng_.below(uint64_t(n))); }
  double from_to(double a, double b) { return a + (b - a) * rng_.unit(); }
  void direction(double out[3])
  {
    for (int i = 0; i < 3; i++) {
      out[i] = from_to(-1, 1);
    }
  }
  ConnectorEntry connector(const char *name)
  {
    ConnectorEntry c{name};
    if (below(4) > 0) {
      direction(c.x);
      direction(c.z);
    }
    for (double &x : c.at) {
      x = from_to(-3, 3);
    }
    return c;
  }
  std::vector<Station> stations(int count, const char *const *names)
  {
    std::vector<Station> out;
    for (int i = 0; i < count; i++) {
      Station s;
      s.key = i + 1;
      for (double &x : s.at) {
        x = from_to(-500, 500);
      }
      if (below(3) > 0) {
        direction(s.x);
        direction(s.z);
      }
      s.mirrored = below(2) == 0;
      s.part = names[i];
      out.push_back(s);
    }
    return out;
  }
};

/** The assembly, whose joints have the values @p values by their names. */
std::string add_original(DefMaker &d, const RandomCase &c, const std::map<std::string, double> &values)
{
  std::vector<std::string> made;
  for (size_t t = 0; t < c.tables.size(); t++) {
    const RandomTable &r = c.tables[t];
    const std::string at = r.parent < 0 ? add_stations(d, c.roots) : add_connectors(d, made[size_t(r.parent)], r.there);
    std::string items = add_instances(d, at, add_part(d, double(t + 1), r.connectors));
    if (r.is_scaled) {
      items = set_column(d, items, "scale", add_numbers(d, items, {{"r0", 0.5}, {"r1", 1.7}, {"r2", 2.25}}, "part"));
    }
    if (r.parent >= 0 && r.kind == Kind::Fastened) {
      items = add_mate(d, items, made[size_t(r.parent)], "base", {{"offset", number(0.125)}});
    }
    if (r.kind == Kind::Revolute || r.kind == Kind::Slider) {
      std::map<std::string, From> more = {{"type", r.kind == Kind::Revolute ? "revolute" : "slider"},
                                          {"offset", number(-0.3)},
                                          {"least", number(-1e6)},
                                          {"most", number(1e6)}};
      double value = 0;
      if (r.rows_have_names) {
        TextNumbers numbers;
        for (size_t i = 0; i < c.roots.size(); i++) {
          numbers.push_back({kRoots[i], values.at(kRoots[i])});
        }
        more.emplace("names", get_column(d, items, "part"));
        more.emplace("values", add_numbers(d, items, numbers, "part"));
      }
      else {
        more.emplace("name", text_value(r.name));
        value = values.at(r.name);
      }
      items = add_joint(d, items, made[size_t(r.parent)], "base", value, more);
    }
    if (r.is_turned) {
      const std::string by =
          d.add("frame.make",
                {{"at", vector_value(0.5, 1, -2)}, {"x", vector_value(1, 2, 0.5)}, {"z", vector_value(0, 0.3, 1)}});
      items = d.add("place.turn", {{"items", items}, {"by", by}});
    }
    made.push_back(items);
  }
  std::vector<std::pair<const char *, std::string>> tables;
  for (const int t : c.order) {
    std::string items = made[size_t(t)];
    if (c.is_moved) {
      const std::string by =
          d.add("frame.make",
                {{"at", vector_value(100, -20, 3)}, {"x", vector_value(1, 3, 0.1)}, {"z", vector_value(0.2, 0, 1)}});
      items = add_move(d, items, by);
    }
    tables.push_back({kTables[t], items});
  }
  return add_tables(d, tables);
}

struct Totals {
  int copies = 0, as_original = 0, tables = 0, moved = 0, mirrored = 0, still = 0, reports = 0;
  double at = 0, turn = 0;
};

/** Runs one case and adds the frames and values of its copies to @p hash. */
void run_case(uint64_t seed, bool touched, Totals &sum, Hasher128 &hash)
{
  const RandomCase c = CaseMaker(seed).make(touched);
  const int copies = int(c.copies.size());
  DefMaker d = root_def();
  std::string frames = add_stations(d, c.copies);
  std::vector<std::string> columns;
  for (const auto &[name, p] : c.poses) {
    columns.push_back(columns.size() % 2 ? "v_" + name : name);
  }
  std::vector<PoseEntry> poses;
  for (const auto &[name, p] : c.poses) {
    TextNumbers numbers;
    for (int i = 0; i < copies; i++) {
      numbers.push_back({kCopies[i], p.numbers[size_t(i)]});
    }
    const std::string &column = columns[poses.size()];
    frames = set_column(d, frames, column.c_str(), add_numbers(d, frames, numbers, "part"));
    poses.push_back({name.c_str(), column == name ? "" : column.c_str(), p.times, p.plus});
  }
  const std::string original = add_original(d, c, c.first);
  d.out("assembly", original);
  d.out("assembly", add_copies(d, original, frames, poses));
  d.out("assembly", add_copies(d, original, frames));
  for (int i = 0; i < copies; i++) {
    std::map<std::string, double> values = c.first;
    for (const auto &[name, p] : c.poses) {
      values[name] = p.value(i);
    }
    d.out("assembly", add_copies(d, add_original(d, c, values), add_filter(d, frames, "part", kCopies[i])));
  }
  PoseBench b({&d});
  b.run_ok();
  const AssemblyTables &got = b.tables(1), &plain = b.tables(2);
  bool good = true;
  for (int i = 0; i < copies; i++) {
    const AssemblyTables &want = b.tables(3 + i);
    bool as_original = true;
    for (const auto &[name, p] : c.poses) {
      as_original &= p.value(i) == c.first.at(name);
    }
    sum.copies++;
    sum.as_original += as_original;
    good &= same_refs(got, i, want);
    for (int t = 0; t < got.size(); t++) {
      const int size = want.items(t).size();
      const TableDifference x = compare_rows(got.items(t), i * size, want.items(t));
      good &= x.keys && x.mirrored && x.columns && (touched ? x.at < 1e-8 && x.turn < 1e-10 : x.bits);
      sum.tables++;
      sum.at = std::max(sum.at, x.at);
      sum.turn = std::max(sum.turn, x.turn);
      /* against a copy without a pose: a copy with the original's values has all its bits */
      const Placements p = placements_of(got.items(t)), q = placements_of(plain.items(t));
      for (int row = i * size; row < (i + 1) * size; row++) {
        const bool same = same_frame(p.frame(row), q.frame(row));
        good &= same || !as_original;
        (same ? sum.still : sum.moved)++;
        sum.mirrored += !same && p.is_mirrored(row);
      }
      good &= (*got.items(t).draw_keys()).hash() == (*plain.items(t).draw_keys()).hash();
    }
  }
  for (int t = 0; t < got.size(); t++) {
    hash.h128(got.items(t).find("frame")->hash());
    if (const Cells *values = got.items(t).find("mate_value")) {
      hash.h128(values->hash());
    }
  }
  /* What was turned away in the original is turned away in each copy. A part that is off by hardly more than
   * kMostApart can be within it in a copy, so the numbers of rows aren't compared. */
  const bool was_good = reports_text(b.tables(0)) == "", is_good = reports_text(got) == "";
  sum.reports += !is_good;
  good &= was_good ? is_good : touched;
  if (!good) {
    fprintf(stderr, "seed %d, touched %d\n", int(seed), touched);
  }
  UT_CHECK(good);
}

/** The hash of the first cases of a half. */
std::string run_cases(int count, bool touched)
{
  Totals sum;
  Hasher128 h(ident::tag::ProcColumn);
  string out;
  for (int i = 0; i < count; i++) {
    run_case(uint64_t(i), touched, sum, h);
    if (i == 19) {
      append_hash(out, Hasher128(h).finish());
    }
  }
  printf("%s: %d copies of %d assemblies, %d with the values of the original; %d parts moved by a pose (%d mirrored), "
         "%d not; differences up to %.3g m and %.3g in a direction; %d assemblies with reports\n",
         touched ? "touched" : "as made", sum.copies, count, sum.as_original, sum.moved, sum.mirrored, sum.still,
         sum.at, sum.turn, sum.reports);
  UT_CHECK(count < 100 || (sum.as_original > 20 && sum.moved > count && sum.mirrored > count / 4 && sum.still > count));
  return out.c_str();
}

/* ---- The values ---- */

/** The value that the arm's joint gets from @p from by an entry with @p times and @p plus, or the error. */
std::string value_of(double from, double times, double plus, double least, double most, const char *type = "revolute")
{
  DefMaker d = root_def();
  Masts m = add_masts(d, add_origin(d));
  m.arms = add_joint(d, m.arms, m.masts, "base", least,
                     {{"name", text_value("pan")}, {"least", number(least)}, {"most", number(most)}, {"type", type}});
  const std::string at = add_origin(d);
  const std::string frames = set_column(d, at, "x", add_numbers(d, at, {{"o", from}}));
  d.out("assembly",
        add_copies(d, add_tables(d, {{"arms", m.arms}, {"masts", m.masts}}), frames, {{"pan", "x", times, plus}}));
  PoseBench b({&d});
  if (!b.attempt()) {
    return b.r.error.describe().c_str();
  }
  UT_CHECK(reports_text(b.tables(0)) == "");
  const double v = b.tables(0).items(0).find("mate_value")->number(0);
  string out;
  append_float(out, v);
  return std::string(std::signbit(v) && v == 0 ? "-" : "") + out.c_str();
}

void test_values()
{
  UT_CHECK(is_text(value_of(30, 1, 0, -180, 180), "30"));
  UT_CHECK(is_text(value_of(30, -1, 0, -180, 180), "-30"));
  UT_CHECK(is_text(value_of(0, -1, 0, -180, 180), "0"));
  UT_CHECK(is_text(value_of(0.25, -90, 90, 0, 90), "67.5"));
  /* 10 * 0.1 is 1 after rounding. Before that it is a little more, and a fused multiply-add would leave that. */
  UT_CHECK(is_text(value_of(10, 0.1, -1, -180, 180), "0"));
  UT_CHECK(is_text(value_of(3, 0.1, 0, -180, 180), "0.30000000000000004"));
  UT_CHECK(is_text(value_of(3, 0.1, -0.3, -180, 180), "5.551115123125783e-17"));
  /* rounded past a limit: the limit, also in the column */
  UT_CHECK(is_text(value_of(100, 1.1, 0, 0, 110), "110"));
  UT_CHECK(is_text(value_of(-100, 1.1, 0, -110, 0), "-110"));
  UT_CHECK(is_text(value_of(3, 0.1, 0, 0, 0.3), "0.3"));
  const auto beyond = [](const std::string &text, const char *part) {
    if (text.find(part) == std::string::npos) {
      fprintf(stderr, "  got:    %s\n  wanted: %s\n", text.c_str(), part);
      return false;
    }
    return true;
  };
  UT_CHECK(beyond(
      value_of(110.00001, 1, 0, 0, 110),
      "the joint \"pan\" has the value 110.00001, but 0 to 110 degrees are allowed; the joint is that of row 0"));
  UT_CHECK(beyond(value_of(1, 1, 1.5, 0, 2, "slider"), "has the value 2.5, but 0 to 2 m are allowed"));
  UT_CHECK(beyond(value_of(1e300, 1e300, 0, -180, 180), "the joint \"pan\" has the value inf, but"));
  UT_CHECK(beyond(value_of(1e300, 1e300, -1e300, -180, 180), "the joint \"pan\" has the value inf, but"));
}

/* One name on joints of two tables and on two rows of one: all get the value, and each has its own limits. */
void test_one_name()
{
  for (const double most : {60.0, 40.0}) {
    DefMaker d = root_def();
    const std::string at = add_row(d, 2), masts = add_instances(d, at, add_part(d, 1, kMast));
    const std::string loose = add_instances(d, add_connectors(d, masts, "head"), add_part(d, 2, kMastArm));
    const std::string arms =
        add_joint(d, loose, masts, "base", 10,
                  {{"name", text_value("x")}, {"mosts", add_numbers(d, loose, {{"m0", 100}, {"m1", most}})}});
    const std::string cameras = add_joint(d, add_instances(d, add_connectors(d, arms, "axle"), add_part(d, 3, kCamera)),
                                          arms, "base", 3, {{"name", text_value("x")}, {"type", "slider"}});
    const std::string frame =
        add_change(d, add_origin(d), [](Collection &c, const Collection *) { c = with_numbers(c, "x", {50}); });
    d.out("assembly",
          add_copies(d, add_tables(d, {{"masts", masts}, {"arms", arms}, {"cameras", cameras}}), frame, {{"x"}}));
    PoseBench b({&d});
    if (most < 50) {
      UT_CHECK(
          b.fails(ErrorCode::OpFailed,
                  "the joint \"x\" has the value 50, but -180 to 40 degrees are allowed; the joint is that of row 1"));
      continue;
    }
    b.run_ok();
    UT_CHECK(is_text(cells_text(*b.tables(0).items(1).find("mate_value")), "float 50 50"));
    UT_CHECK(is_text(cells_text(*b.tables(0).items(2).find("mate_value")), "float 50 50"));
    UT_CHECK(is_text(cells_text(*b.tables(0).items(1).find("mate_max")), "float 100 60"));
    UT_CHECK(reports_text(b.tables(0)) == "");
  }
}

/* ---- The examples of the plan ---- */

/* 12 masts. A lamp in front of each camera is where sine and cosine of its two angles put it. */
void test_masts()
{
  DefMaker d = root_def();
  std::string frames = add_row(d, 12);
  TextNumbers pan, tilt;
  for (int i = 0; i < 12; i++) {
    pan.push_back({"m" + std::to_string(i), 25.0 * i - 140});
    tilt.push_back({"m" + std::to_string(i), 10 + 2.5 * (i % 5)});
  }
  frames =
      set_column(d, set_column(d, frames, "pan", add_numbers(d, frames, pan)), "tilt", add_numbers(d, frames, tilt));
  const std::string parts = add_mast_tables(d, add_masts(d, add_origin(d)));
  d.out("assembly", add_copies(d, parts, frames, {{"pan"}, {"tilt"}}));
  d.out("assembly", d.add("assembly.place", {{"parts", parts},
                                             {"frames", frames},
                                             {"before", d.add("pose.add", {{"joint", text_value("pan")}})},
                                             {"poses", pose_list({{"tilt"}})}}));
  PoseBench b({&d});
  b.run_ok();
  const Placements lamps = placements_of(b.tables(0).items(0));
  for (int i = 0; i < 12; i++) {
    const double p = pan[size_t(i)].second * kDegree, t = tilt[size_t(i)].second * kDegree;
    /* the camera's connector `base` faces the arm's axle, which points to the left: a positive tilt looks down */
    const double lens[3] = {0.2 + 0.3 * std::cos(t), 0, 6.1 - 0.3 * std::sin(t)};
    const double want[3] = {5.0 * i + std::cos(p) * lens[0], 0.25 * i + std::sin(p) * lens[0], lens[2]};
    const Frame f = lamps.frame(i);
    UT_CHECK(is_near(f.at, want, 1e-12));
  }
  /* pose.add has the defaults of an entry, and makes the same entry */
  for (int t = 0; t < 4; t++) {
    const TableDifference x = compare_rows(b.tables(1).items(t), 0, b.tables(0).items(t));
    UT_CHECK(x.bits && x.columns && x.keys && x.mirrored);
  }
}

/* Five gates whose leaves open by the same amount to the same side. One column has the amount. */
void test_gates()
{
  const std::vector<ConnectorEntry> frame = {{"left"}, {"right", "", {4, 0, 0}, {-1, 0, 0}}};
  const std::vector<ConnectorEntry> leaf = {{"hinge", "", {0, 0, 0}, {1, 0, 0}, {0, 0, -1}}};
  DefMaker d = root_def();
  const std::string posts = add_instances(d, add_origin(d), add_part(d, 1, frame));
  const auto add_leaf = [&](const char *side, double least, double most) {
    return add_joint(d, add_instances(d, add_connectors(d, posts, side), add_part(d, 2, leaf)), posts, "hinge", 0,
                     {{"name", text_value(side)}, {"least", number(least)}, {"most", number(most)}});
  };
  const std::string parts =
      add_tables(d, {{"posts", posts}, {"left", add_leaf("left", 0, 110)}, {"right", add_leaf("right", -110, 0)}});
  const double open[5] = {0, 90, 45, 110, 10};
  std::string at = add_row(d, 5);
  at = set_column(d, at, "open", add_numbers(d, at, {{"m0", 0}, {"m1", 90}, {"m2", 45}, {"m3", 110}, {"m4", 10}}));
  d.out("assembly", add_copies(d, parts, at, {{"left", "open"}, {"right", "open", -1}}));
  PoseBench b({&d});
  b.run_ok();
  UT_CHECK(reports_text(b.tables(0)) == "");
  for (int i = 0; i < 5; i++) {
    const double c = std::cos(open[i] * kDegree), s = std::sin(open[i] * kDegree), end[3] = {1.9, 0, 0};
    double left[3], right[3];
    placements_of(b.tables(0).items(1)).matrix(i).point(end, left);
    placements_of(b.tables(0).items(2)).matrix(i).point(end, right);
    const double want_left[3] = {5.0 * i + 1.9 * c, 0.25 * i + 1.9 * s, 0};
    const double want_right[3] = {5.0 * i + 4 - 1.9 * c, 0.25 * i + 1.9 * s, 0};
    UT_CHECK(is_near(left, want_left, 1e-12) && is_near(right, want_right, 1e-12));
  }
}

/* A camera that place.offset shifted by 1 m along x after it was attached. The shift turns with the arm. */
void test_shifted()
{
  DefMaker d = root_def();
  Masts m = add_masts(d, add_origin(d));
  const std::string frame =
      add_change(d, add_origin(d), [](Collection &c, const Collection *) { c = with_numbers(c, "pan", {90}); });
  d.out("assembly", add_copies(d, add_mast_tables(d, m), frame, {{"pan"}}));
  const auto part = [&](double v) { return add_numbers(d, m.cameras, {{"o", v}}); };
  const std::string by = d.add("column.vec3", {{"x", part(1)}, {"y", part(0)}, {"z", part(0)}});
  m.cameras = d.add("place.offset", {{"items", m.cameras}, {"by", by}});
  d.out("assembly", add_copies(d, add_mast_tables(d, m), frame, {{"pan"}}));
  PoseBench b({&d});
  b.run_ok();
  const Frame plain = placements_of(b.tables(0).items(1)).frame(0),
              shifted = placements_of(b.tables(1).items(1)).frame(0);
  const double want[3] = {plain.at[0], plain.at[1] + 1, plain.at[2]};
  UT_CHECK(is_near(shifted.at, want, 1e-12) && is_near(shifted.turn, plain.turn, 1e-15));
}

} // namespace

int main(int argc, char **argv)
{
  if (argc == 2 && !strcmp(argv[1], "--hashes")) {
    for (const bool touched : {false, true}) {
      printf("%s\n", run_cases(20, touched).c_str());
    }
    return ut_test_end();
  }
  test_values();
  test_one_name();
  test_masts();
  test_gates();
  test_shifted();
  const int count = argc == 2 ? std::atoi(argv[1]) : 300;
  /* of the first 20 assemblies of each half, from --hashes */
  UT_CHECK(is_text(run_cases(count, false), "862022cfdfd593b1b8dc16d9575b399f"));
  UT_CHECK(is_text(run_cases(count, true), "ae6941fc1fc03833c46654dcf42be3f3"));
  return ut_test_end();
}
