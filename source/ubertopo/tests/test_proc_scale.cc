/* The size of an instance, which is the column `scale` (docs/plans/2026-12-27-vegetation-stand/ops.md, "The size of an
 * instance"): what is refused, where points and connectors go, and what each op does with the column. The expected
 * places are calculated here from the frames, the flags and the sizes, without Placements::matrix(). */

#include "support/proc_placements.h"

#include <array>
#include <cstring>
#include <limits>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

constexpr double kSizes[] = {0.01, 0.5, 1, 2, 100};

const OpTable &table()
{
  static const OpTable table = [] {
    OpTable t = placement_table();
    string why;
    UT_CHECK(add_assembly_ops(t, why));
    return t;
  }();
  return table;
}
struct ScaleBench : PlaceBench {
  explicit ScaleBench(const DefMaker &d)
  {
    table = &::table();
    use_defs(*this, {&d});
  }
};
DefMaker root_def()
{
  return DefMaker(table(), "d1");
}

/* ---- Pieces of a graph ---- */

/** @p items with their own column `gap` as the size. */
std::string add_sizes(DefMaker &d, const std::string &items)
{
  return copy_column(d, items, "gap", kScaleColumn);
}
/** A column with @p v in each row of @p items, which have the column `key`. */
std::string add_constant(DefMaker &d, const std::string &items, double v)
{
  const std::string zero =
      d.add("column.math", {{"a", get_column(d, items, "key")}, {"number", number(0)}, {"op", "mul"}});
  return d.add("column.math", {{"a", zero}, {"number", number(v)}, {"op", "add"}});
}
std::string add_size(DefMaker &d, const std::string &items, double size)
{
  return set_column(d, items, kScaleColumn, add_constant(d, items, size));
}

struct Directions {
  double at[3], x[3], z[3];
};
std::string add_directions(DefMaker &d, const Directions &f)
{
  return d.add("frame.make", {{"at", vector_value(f.at[0], f.at[1], f.at[2])},
                              {"x", vector_value(f.x[0], f.x[1], f.x[2])},
                              {"z", vector_value(f.z[0], f.z[1], f.z[2])}});
}

/** Connectors that point along no axis and lie beside the plane in which parts are mirrored. */
const std::vector<ConnectorEntry> kSkewPole = {{"seat", "arm", {0.3, 0.7, 5}, {1, 2, 3}, {-2, 0.5, 1}}};
const std::vector<ConnectorEntry> kSkewArm = {{"base", "base", {0.1, -0.4, 0.2}, {0.3, 1, 0}, {0.5, 0.25, -1}},
                                              {"inner", "insulator", {1, 0.6, 0.1}, {1, 1, 0.2}, {0.2, -1, 3}}};
const std::vector<ConnectorEntry> kSkewInsulator = {{"foot", "base", {0.05, 0.1, -0.2}, {1, -1, 0.5}, {0.1, 0.4, -2}}};

/* ---- Places by hand ---- */

/** Where a part stands: a point p in metres along its own axes is at `at` + turn * p, once p is mirrored. */
struct Stand {
  double turn[3][3], at[3];
  bool mirrored = false;
  double size = 1;

  void point(double x, double y, double z, double out[3]) const
  {
    y = mirrored ? -y : y;
    for (int r = 0; r < 3; r++) {
      out[r] = at[r] + (turn[r][0] * x + turn[r][1] * y + turn[r][2] * z);
    }
  }
  /** A point of the prototype. */
  void of_prototype(const double p[3], double out[3]) const
  {
    point(size * p[0], size * p[1], size * p[2], out);
  }
  /** A point beside the connector @p c, @p beside metres along the directions of the connector. */
  void beside(const ConnectorEntry &c, const double beside[3], double out[3]) const
  {
    Frame f;
    const double origin[3] = {0, 0, 0};
    UT_CHECK(frame_from_directions(origin, c.x, c.z, f) == DirectionFault::None);
    double p[3];
    matrix_of(f).point(beside, p);
    point(size * c.at[0] + p[0], size * c.at[1] + p[1], size * c.at[2] + p[2], out);
  }
};
Stand stand_of(const Placements &items, int row, double size)
{
  Stand out;
  const FrameMatrix m = matrix_of(items.frame(row));
  for (int r = 0; r < 3; r++) {
    std::copy_n(m.m[r], 3, out.turn[r]);
    out.at[r] = m.m[r][3];
  }
  out.mirrored = items.is_mirrored(row);
  out.size = size;
  return out;
}
constexpr double kPlaces[][3] = {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {0.5, -2, 4}};

/** Whether the row's matrix puts points of the prototype where @p want does. */
bool stands(const Placements &items, int row, const Stand &want, double most)
{
  for (const auto &p : kPlaces) {
    double a[3], b[3];
    items.matrix(row).point(p, a);
    want.of_prototype(p, b);
    if (!is_near(a, b, most)) {
      fprintf(stderr, "row %d: %g %g %g instead of %g %g %g\n", row, a[0], a[1], a[2], b[0], b[1], b[2]);
      return false;
    }
  }
  return true;
}
/** Whether the connector @p own of a part meets @p there of its parent, with a gap of @p gap metres. */
bool meet(const Stand &parent, const ConnectorEntry &there, const Stand &part, const ConnectorEntry &own, double gap,
          double most)
{
  /* the origin, a point along x and one along z, which is opposite. y turns over once more if one is mirrored. */
  constexpr double kBeside[][2] = {{0, 0}, {2, 0}, {0, 2}, {1, -3}};
  for (const auto &p : kBeside) {
    const double from_parent[3] = {p[0], 0, p[1] + gap}, from_part[3] = {p[0], 0, -p[1]};
    double a[3], b[3];
    parent.beside(there, from_parent, a);
    part.beside(own, from_part, b);
    if (!is_near(a, b, most)) {
      return false;
    }
  }
  return true;
}

/** Stations in all sizes. Each stands mirrored and not, for parts that are mirrored (`part` says so) and not. */
std::vector<Station> stations_in_sizes(const std::vector<Station> &places)
{
  std::vector<Station> out;
  for (const Station &place : places) {
    for (const double size : kSizes) {
      for (int flags = 0; flags < 4; flags++) {
        Station s = place;
        s.key = int64_t(out.size()) + 1;
        s.mirrored = flags % 2 == 1;
        s.part = flags / 2 == 1 ? "mirrored" : "";
        s.gap = size;
        out.push_back(s);
      }
    }
  }
  return out;
}

/* ---- What is refused ---- */

void test_refused()
{
  const struct {
    double size;
    const char *says; /* null: allowed */
  } cases[] = {{0.01, nullptr},
               {100, nullptr},
               {1, nullptr},
               {0, "0"},
               {-1, "-1"},
               {-0.5, "-0.5"},
               {0.00999, "0.00999"},
               {std::nextafter(0.01, 0.0), ""},
               {std::nextafter(100.0, 200.0), ""},
               {101, "101"},
               {1e300, "1e+300"}};
  for (const auto &c : cases) {
    DefMaker d = root_def();
    std::vector<Station> line = kLine;
    for (Station &s : line) {
      s.gap = 1;
    }
    line[2].gap = c.size;
    d.out("coll", add_instances(d, add_sizes(d, add_stations(d, line)), add_part(d, 1, {})));
    ScaleBench b(d);
    if (!c.says) {
      b.run_ok();
      UT_CHECK(b.placements(0).scale(2) == c.size && b.placements(0).scale(1) == 1);
      continue;
    }
    UT_CHECK(b.fails(ErrorCode::OpFailed, "place.at: row 2 (id "));
    UT_CHECK(b.fails(ErrorCode::OpFailed, (std::string(") of frames has the size ") + c.says).c_str()));
    UT_CHECK(b.fails(ErrorCode::OpFailed, " in the column \"scale\", but a size has to be from 0.01 to 100"));
  }
  /* a column can't even hold a number that isn't finite */
  for (const double v : {std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity()}) {
    CellsBuilder cells(CellType::Float, 1);
    cells.add_float(v);
    string why;
    UT_CHECK(!cells.finish(why));
  }
  /* whole numbers are another type */
  DefMaker d = root_def();
  d.out("coll", add_instances(d, copy_column(d, add_stations(d, kLine), "key", kScaleColumn), add_part(d, 1, {})));
  UT_CHECK(ScaleBench(d).fails(ErrorCode::OpFailed, "place.at: frames has the column \"scale\" with values of the type "
                                                    "int, not float; it has "));
  UT_CHECK(ScaleBench(d).fails(ErrorCode::OpFailed, "; column.math makes such values"));
}

/** Each op that reads placements refuses a bad size, and names the input. */
void test_ops_check()
{
  const struct {
    const char *op, *input;
  } ops[] = {{"place.at", "frames"},    {"place.connectors", "items"}, {"place.mate", "items"}, {"place.mate", "parents"},
             {"place.move", "items"},   {"place.offset", "items"},     {"place.turn", "items"}, {"assembly.add", "items"}};
  for (const auto &op : ops) {
    DefMaker d = root_def();
    const Assembly a = add_assembly(d, add_stations(d, kLine));
    const bool parents = !strcmp(op.input, "parents");
    const std::string bad = add_size(d, !strcmp(op.op, "place.mate") && !parents ? a.arms : a.poles, 200);
    std::map<std::string, From> given = {{op.input, bad}};
    const std::string name = op.op;
    if (name == "place.move" || name == "place.turn") {
      given.emplace("by", d.add("frame.make", {}));
    }
    std::string made;
    if (name == "place.mate") {
      made = add_mate(d, parents ? a.arms : bad, parents ? bad : a.poles, "base");
    }
    else {
      if (name == "assembly.add") {
        given.emplace("name", text_value("poles"));
      }
      made = d.add(op.op, given);
    }
    d.out(name == "assembly.add" ? "assembly" : "coll", made);
    ScaleBench b(d);
    UT_CHECK(b.fails(ErrorCode::OpFailed, (name + ": row 0 (id ").c_str()));
    UT_CHECK(b.fails(ErrorCode::OpFailed, (std::string(") of ") + op.input + " has the size 200").c_str()));
  }
}

/* ---- Points ---- */

void test_matrix()
{
  /* worked out by hand: x goes to y and y to -x, and the mirrored one has y on the other side */
  Frame f;
  const double at[3] = {1, 2, 3}, x[3] = {0, 1, 0}, z[3] = {0, 0, 1}, point[3] = {1, 4, 0.5};
  UT_CHECK(frame_from_directions(at, x, z, f) == DirectionFault::None);
  double got[3];
  placement_matrix(f, false, 2).point(point, got);
  const double plain[3] = {1 - 8, 2 + 2, 3 + 1}, turned[3] = {1 + 8, 2 + 2, 3 + 1};
  UT_CHECK(is_near(got, plain, 0));
  placement_matrix(f, true, 2).point(point, got);
  UT_CHECK(is_near(got, turned, 0));
}

void test_points()
{
  for (const auto *places : {&kLine, &kSkew}) {
    const std::vector<Station> stations = stations_in_sizes(*places);
    DefMaker d = root_def();
    const std::string poles = add_instances(d, add_sizes(d, add_stations(d, stations)), add_part(d, 1, kSkewPole));
    d.out("coll", poles);
    d.out("coll", add_connectors(d, poles, "seat"));
    ScaleBench b(d);
    b.run_ok();
    const Placements items = b.placements(0), seats = b.placements(1);
    AssemblyList list;
    string why;
    UT_CHECK(read_assembly(tables_of({&b.coll(0)}), list, why) && list.instances.size() == stations.size());
    for (int row = 0; row < items.size(); row++) {
      const Stand want = stand_of(items, row, stations[size_t(row)].gap);
      UT_CHECK(want.mirrored == stations[size_t(row)].mirrored && is_near(want.at, stations[size_t(row)].at, 0));
      UT_CHECK(stands(items, row, want, 1e-12));
      /* what a host gets */
      const AssemblyInstance &one = list.instances[row];
      UT_CHECK(one.scale == want.size && one.mirrored == want.mirrored);
      for (const auto &p : kPlaces) {
        double from_list[3], from_table[3];
        one.matrix().point(p, from_list);
        items.matrix(row).point(p, from_table);
        UT_CHECK(is_near(from_list, from_table, 0));
      }
      /* the connector: its position grows and its directions stay */
      const Stand seat = stand_of(seats, row, 1);
      UT_CHECK(seat.mirrored == want.mirrored);
      for (const auto &p : kPlaces) {
        double by_hand[3], by_op[3];
        want.beside(kSkewPole[0], p, by_hand);
        seat.point(p[0], p[1], p[2], by_op);
        UT_CHECK(is_near(by_hand, by_op, 1e-11));
      }
    }
  }
}

/* ---- What the ops do with the column ---- */

void test_columns()
{
  DefMaker d = root_def();
  std::vector<Station> line = kLine;
  for (size_t i = 0; i < line.size(); i++) {
    line[i].gap = kSizes[i];
  }
  const std::string stations = add_sizes(d, add_stations(d, line));
  const std::string poles = add_instances(d, stations, add_part(d, 1, kPoleConnectors));
  const std::string seats = add_connectors(d, poles, "seat");
  const std::string arms = add_instances(d, seats, add_part(d, 2, kArmConnectors));
  const std::string sized = add_size(d, arms, 0.5);
  const std::string by = add_directions(d, {{1, 2, 3}, {0, 1, 0}, {0, 0, 1}});
  const std::vector<std::string> outputs = {
      stations,
      poles,
      /* 2 to 4: a mate changes neither size, and a part without the column doesn't get one */
      sized,
      add_mate(d, sized, poles, "base"),
      add_mate(d, arms, poles, "base"),
      /* 5 to 7 */
      add_move(d, poles, by, true),
      d.add("place.offset", {{"items", poles}, {"heights", get_column(d, poles, "gap")}}),
      d.add("place.turn", {{"items", poles}, {"by", by}}),
      /* 8 and 9 */
      seats,
      add_connectors(d, poles),
  };
  for (const std::string &items : outputs) {
    d.out("coll", items);
  }
  ScaleBench b(d);
  b.run_ok();
  const auto sizes = [&](int output) { return b.coll(output).find(kScaleColumn); };
  UT_CHECK(is_text(cells_text(*sizes(0)), "float 0.01 0.5 1 2"));
  for (const int output : {1, 5, 6, 7}) {
    UT_CHECK(sizes(output) == sizes(0));
  }
  UT_CHECK(is_text(cells_text(*sizes(2)), "float 0.5 0.5 0.5 0.5") && sizes(3) == sizes(2));
  UT_CHECK(!sizes(4) && !sizes(8) && !sizes(9));
  UT_CHECK(is_text(names_text(b.coll(8)), "connector connector_kind connector_of frame gap key mirrored next part"));
}

/** Lengths that a user types stay in metres: the ops that move give the same frames for every size. */
void test_moves()
{
  const std::vector<Station> stations = stations_in_sizes(kSkew);
  const Directions turn = {{0.3, -2, 0.1}, {1, 2, 0.5}, {0.5, -0.1, 1}};
  DefMaker d = root_def();
  const std::string plain = add_instances(d, add_stations(d, stations), add_part(d, 1, kSkewPole));
  const std::string by = add_directions(d, turn);
  for (const std::string &items : {plain, add_sizes(d, plain)}) {
    d.out("coll", items);
    d.out("coll", d.add("place.turn", {{"items", items}, {"by", by}}));
    d.out("coll", add_move(d, items, by, true));
    d.out("coll", d.add("place.offset", {{"items", items}, {"heights", get_column(d, items, "gap")}}));
  }
  ScaleBench b(d);
  b.run_ok();
  for (int i = 0; i < 4; i++) {
    UT_CHECK(b.coll(i).find("frame")->hash() == b.coll(4 + i).find("frame")->hash());
    UT_CHECK(b.coll(i).find("mirrored")->hash() == b.coll(4 + i).find("mirrored")->hash());
  }
  /* by hand: the shift of the turn, along the axes of the part */
  for (int row = 0; row < b.coll(4).size(); row++) {
    double want[3];
    stand_of(b.placements(4), row, stations[size_t(row)].gap).point(0.3, -2, 0.1, want);
    UT_CHECK(is_near(want, b.placements(5).frame(row).at, 1e-12));
  }
}

/* ---- Attached parts ---- */

/** Every size on every size, mirrored and unmirrored parts on both kinds of parents, with gaps. */
void test_mate()
{
  const std::vector<Station> stations = stations_in_sizes(kSkew);
  for (const double size : kSizes) {
    for (const double gap : {0.0, 0.75, -0.3}) {
      DefMaker d = root_def();
      const std::string poles = add_sizes(d, add_instances(d, add_stations(d, stations), add_part(d, 1, kSkewPole)));
      std::string seats = add_connectors(d, poles, "seat");
      const std::string flags =
          d.add("column.is", {{"a", get_column(d, seats, "part")}, {"text", text_value("mirrored")}});
      seats = set_column(d, seats, "mirrored", flags);
      const std::string arms = add_size(d, add_instances(d, seats, add_part(d, 2, kSkewArm)), size);
      d.out("coll", poles);
      d.out("coll", add_mate(d, arms, poles, "base", {{"offset", number(gap)}}));
      ScaleBench b(d);
      b.run_ok();
      const Placements parents = b.placements(0), parts = b.placements(1);
      int different = 0;
      for (int row = 0; row < parents.size(); row++) {
        const Stand parent = stand_of(parents, row, stations[size_t(row)].gap), part = stand_of(parts, row, size);
        different += parent.mirrored != part.mirrored ? 1 : 0;
        UT_CHECK(meet(parent, kSkewPole[0], part, kSkewArm[0], gap, 1e-11));
        UT_CHECK(!meet(parent, kSkewPole[0], part, kSkewArm[0], gap + 0.001, 1e-4)); /* the check notices it */
        UT_CHECK(stands(parts, row, part, 1e-11));
      }
      UT_CHECK(different == parents.size() / 2);
      UT_CHECK(is_text(reports_text({&b.coll(0), &b.coll(1)}), ""));
    }
  }
}

/** Two levels, worked out by hand: a pole in size 2, an arm in size 0.5 and an insulator in size 4. */
void test_two_levels_by_hand()
{
  DefMaker d = root_def();
  const std::string poles = add_size(d, add_instances(d, add_stations(d, kLine), add_part(d, 1, kPoleConnectors)), 2);
  const std::string arms =
      add_size(d, add_instances(d, add_connectors(d, poles, "seat"), add_part(d, 2, kArmConnectors)), 0.5);
  const std::string mated = add_mate(d, arms, poles, "base", {{"offset", number(0.25)}});
  const std::string insulators =
      add_size(d, add_instances(d, add_connectors(d, mated, "outer"), add_part(d, 3, kInsulatorConnectors)), 4);
  const std::string last = add_mate(d, insulators, mated, "foot", {{"offset", number(1)}});
  for (const std::string &items : {poles, mated, last, add_connectors(d, last, "wire")}) {
    d.out("coll", items);
  }
  ScaleBench b(d);
  b.run_ok();
  /* the seat is at 0.25, 16 now, and the gap adds 0.25 */
  UT_CHECK(is_text(frames_text(b.placements(1)),
                   "0,0.5,16 x 0,0,1 z 0,1,0\n10,-0.5,16 x 0,0,1 z 0,-1,0 mirrored\n"
                   "19.5,0,16 x 0,0,1 z -1,0,0\n19.5,10,16 x 0,0,1 z -1,0,0"));
  /* outer: 1.25 further out and 0.125 up, and the gap adds 1 upwards */
  UT_CHECK(is_near(b.placements(2).frame(0).at, std::array<double, 3>{0, 1.75, 17.125}.data(), 0));
  UT_CHECK(is_near(b.placements(2).frame(1).at, std::array<double, 3>{10, -1.75, 17.125}.data(), 0));
  UT_CHECK(is_near(b.placements(2).frame(3).at, std::array<double, 3>{18.25, 10, 17.125}.data(), 0));
  /* the wire is 0.5 above the foot of a normal insulator */
  UT_CHECK(is_near(b.placements(3).frame(0).at, std::array<double, 3>{0, 1.75, 19.125}.data(), 0));
  UT_CHECK(is_text(reports_text({&b.coll(0), &b.coll(1), &b.coll(2)}), ""));
}

/** The check of assemblies finds a part whose size, or whose parent's, changed after it was attached or placed. */
void test_resized_afterwards()
{
  DefMaker d = root_def();
  const std::string poles = add_size(d, add_instances(d, add_stations(d, kLine), add_part(d, 1, kPoleConnectors)), 2);
  const std::string signs = add_instances(d, add_connectors(d, poles, "seat"), add_part(d, 2, kSkewArm));
  const std::string arms = add_mate(d, add_size(d, signs, 0.5), poles, "base");
  for (const std::string &items : {poles, arms, signs, add_size(d, poles, 2.5), add_size(d, arms, 0.75),
                                   remove_column(d, poles, kScaleColumn), add_size(d, signs, 3)})
  {
    d.out("coll", items);
  }
  ScaleBench b(d);
  b.run_ok();
  const auto reports = [&](int parents, int parts) { return reports_text({&b.coll(parents), &b.coll(parts)}); };
  UT_CHECK(is_text(reports(0, 1), "") && is_text(reports(0, 2), ""));
  UT_CHECK(is_text(reports(3, 1), "1 apart: 0 1 2 3") && is_text(reports(3, 2), "1 placed, apart: 0 1 2 3"));
  UT_CHECK(is_text(reports(0, 4), "1 apart: 0 1 2 3"));
  UT_CHECK(is_text(reports(5, 1), "1 apart: 0 1 2 3") && is_text(reports(5, 2), "1 placed, apart: 0 1 2 3"));
  UT_CHECK(is_text(reports(0, 6), "")); /* a placed part stands with its origin on the connector */
}

/* ---- Only ones ---- */

/** A column of ones gives the same frames, points and draw keys, bit for bit, as no column. The ids differ, as the
 * nodes that make the column get numbers of their own. */
void test_ones()
{
  for (const auto *places : {&kLine, &kSkew}) {
    std::vector<std::vector<std::string>> hashes;
    for (const bool ones : {false, true}) {
      DefMaker d = root_def();
      const auto sized = [&](const std::string &items) { return ones ? add_size(d, items, 1) : items; };
      const std::string by = add_directions(d, {{0.3, -2, 0.1}, {1, 2, 0.5}, {0.5, -0.1, 1}});
      const std::string poles = sized(add_instances(d, sized(add_stations(d, *places)), add_part(d, 1, kSkewPole)));
      const std::string turned = d.add("place.turn", {{"items", poles}, {"by", by}});
      const std::string seats = add_connectors(d, turned);
      const std::string arms = sized(add_instances(d, seats, add_part(d, 2, kSkewArm)));
      const std::string mated = add_mate(d, arms, turned, "base", {{"offset", number(0.3)}});
      const std::string ends = add_connectors(d, mated, "inner");
      const std::string last =
          add_mate(d, sized(add_instances(d, ends, add_part(d, 3, kSkewInsulator))), mated, "foot");
      const std::vector<std::string> outputs = {poles, turned, seats, mated, ends, last, add_move(d, last, by, true)};
      for (const std::string &items : outputs) {
        d.out("coll", items);
      }
      ScaleBench b(d);
      b.run_ok();
      std::vector<std::string> all;
      for (int i = 0; i < int(outputs.size()); i++) {
        string text;
        append_hash(text, b.coll(i).find("frame")->hash());
        append_hash(text, b.coll(i).draw_keys()->hash());
        const Placements items = b.placements(i);
        for (int row = 0; row < items.size(); row++) {
          double p[3];
          items.matrix(row).point(kPlaces[4], p);
          for (const double v : p) {
            append(text, " ");
            append_float(text, v);
          }
        }
        all.push_back(text.c_str());
      }
      UT_CHECK((b.coll(5).find(kScaleColumn) != nullptr) == ones);
      hashes.push_back(all);
    }
    UT_CHECK(hashes[0].size() == 7 && hashes[0] == hashes[1]);
  }
}

/* ---- Where the column comes from ---- */

/** A lamp takes over the size of its pole by an attr.join with a prefix. */
void test_joins()
{
  DefMaker d = root_def();
  std::vector<Station> line = kLine;
  for (size_t i = 0; i < line.size(); i++) {
    line[i].gap = kSizes[4 - i];
  }
  const std::string poles =
      add_sizes(d, add_instances(d, add_stations(d, line), add_part(d, 1, kPoleConnectors)));
  const std::string lamps = add_instances(d, add_connectors(d, poles, "top"), add_part(d, 2, kSkewArm));
  const std::string joined =
      d.add("attr.join", {{"items", lamps}, {"from", poles}, {"by", "connector_of"}, {"prefix", "pole_"}});
  const std::string moved = remove_column(d, joined, "pole_frame");
  d.out("coll", moved);
  d.out("coll", copy_column(d, moved, "pole_scale", kScaleColumn));
  d.out("coll", poles);
  /* lamps that are attached in the size of their poles */
  d.out("coll", add_mate(d, set_column(d, lamps, kScaleColumn, get_column(d, moved, "pole_scale")), poles, "base"));
  ScaleBench b(d);
  b.run_ok();
  /* `pole_scale` alone says nothing about the lamp */
  UT_CHECK(b.placements(0).scale(0) == 1 && b.coll(0).find("pole_scale") && !b.coll(0).find(kScaleColumn));
  for (int row = 0; row < 4; row++) {
    UT_CHECK(b.placements(1).scale(row) == line[size_t(row)].gap);
    UT_CHECK(stands(b.placements(1), row, stand_of(b.placements(1), row, line[size_t(row)].gap), 1e-12));
    const Stand pole = stand_of(b.placements(2), row, line[size_t(row)].gap);
    const Stand lamp = stand_of(b.placements(3), row, line[size_t(row)].gap);
    UT_CHECK(meet(pole, kPoleConnectors[1], lamp, kSkewArm[0], 0, 1e-11));
  }
}

/* ---- Random orders ---- */

struct Random {
  uint32_t state;
  uint32_t next()
  {
    state = state * 1664525u + 1013904223u;
    return state >> 8;
  }
  int below(int count)
  {
    return int(next() % uint32_t(count));
  }
  double from(double least, double most)
  {
    return least + (most - least) * double(next()) * 0x1p-24;
  }
};

Directions random_directions(Random &random)
{
  for (;;) {
    Directions out;
    for (int c = 0; c < 3; c++) {
      out.at[c] = random.from(-20, 20);
      out.x[c] = random.from(-1, 1);
      out.z[c] = random.from(-1, 1);
    }
    Frame f;
    if (frame_from_directions(out.at, out.x, out.z, f) == DirectionFault::None) {
      return out;
    }
  }
}

/** The reference: a point p of the prototype is at `at` + size * linear * p. The mirroring is in `linear`. */
struct Reference {
  double linear[3][3], at[3], size = 1;

  void turn(const FrameMatrix &by)
  {
    double was[3][3], shift[3] = {0, 0, 0};
    std::memcpy(was, linear, sizeof(was));
    for (int r = 0; r < 3; r++) {
      for (int c = 0; c < 3; c++) {
        linear[r][c] = was[r][0] * by.m[0][c] + was[r][1] * by.m[1][c] + was[r][2] * by.m[2][c];
        shift[r] += was[r][c] * by.m[c][3];
      }
      at[r] += shift[r];
    }
  }
  void move(const FrameMatrix &by, bool mirror)
  {
    if (mirror) {
      at[1] = -at[1];
      for (double &v : linear[1]) {
        v = -v;
      }
    }
    double was[3][3], old[3];
    std::memcpy(was, linear, sizeof(was));
    std::memcpy(old, at, sizeof(old));
    for (int r = 0; r < 3; r++) {
      for (int c = 0; c < 3; c++) {
        linear[r][c] = by.m[r][0] * was[0][c] + by.m[r][1] * was[1][c] + by.m[r][2] * was[2][c];
      }
      at[r] = by.m[r][0] * old[0] + by.m[r][1] * old[1] + by.m[r][2] * old[2] + by.m[r][3];
    }
  }
};

/** Poles get sizes, turns, moves and heights in a random order, and then arms and insulators in sizes of their own. All
 * three are moved together at the end. */
void test_random()
{
  Random random{7};
  for (int round = 0; round < 60; round++) {
    DefMaker d = root_def();
    std::vector<Reference> want;
    std::string poles = add_instances(d, add_stations(d, kSkew), add_part(d, 1, kSkewPole));
    for (const Station &s : kSkew) {
      Frame f;
      UT_CHECK(frame_from_directions(s.at, s.x, s.z, f) == DirectionFault::None);
      const FrameMatrix m = matrix_of(f);
      Reference r;
      for (int i = 0; i < 3; i++) {
        for (int c = 0; c < 3; c++) {
          r.linear[i][c] = c == 1 && s.mirrored ? -m.m[i][c] : m.m[i][c];
        }
        r.at[i] = m.m[i][3];
      }
      want.push_back(r);
    }
    const auto random_frame = [&](FrameMatrix &m) {
      const Directions by = random_directions(random);
      Frame f;
      UT_CHECK(frame_from_directions(by.at, by.x, by.z, f) == DirectionFault::None);
      m = matrix_of(f);
      return add_directions(d, by);
    };
    for (int step = 0; step < 6; step++) {
      FrameMatrix by;
      const int kind = random.below(4);
      if (kind == 0) {
        const double size = kSizes[random.below(5)];
        poles = add_size(d, poles, size);
        for (Reference &r : want) {
          r.size = size;
        }
      }
      else if (kind == 1) {
        poles = d.add("place.turn", {{"items", poles}, {"by", random_frame(by)}});
        for (Reference &r : want) {
          r.turn(by);
        }
      }
      else if (kind == 2) {
        const bool mirror = random.below(2) == 1;
        poles = add_move(d, poles, random_frame(by), mirror);
        for (Reference &r : want) {
          r.move(by, mirror);
        }
      }
      else {
        const double height = random.from(-5, 5);
        poles = d.add("place.offset", {{"items", poles}, {"heights", add_constant(d, poles, height)}});
        for (Reference &r : want) {
          r.at[2] += height;
        }
      }
    }
    const double arm_size = random.from(0.01, 100), insulator_size = kSizes[random.below(5)];
    const double gap = random.from(-1, 1);
    const std::string arms = add_mate(
        d, add_size(d, add_instances(d, add_connectors(d, poles, "seat"), add_part(d, 2, kSkewArm)), arm_size), poles,
        "base", {{"offset", number(gap)}});
    const std::string insulators = add_mate(
        d,
        add_size(d, add_instances(d, add_connectors(d, arms, "inner"), add_part(d, 3, kSkewInsulator)), insulator_size),
        arms, "foot");
    FrameMatrix all;
    const std::string by = random_frame(all);
    const bool mirror = random.below(2) == 1;
    for (const std::string &items : {poles, arms, insulators, add_move(d, poles, by, mirror),
                                     add_move(d, arms, by, mirror), add_move(d, insulators, by, mirror)})
    {
      d.out("coll", items);
    }
    ScaleBench b(d);
    b.run_ok();
    for (int row = 0; row < 2; row++) {
      const Reference &r = want[size_t(row)];
      for (const auto &p : kPlaces) {
        double got[3], by_hand[3];
        b.placements(0).matrix(row).point(p, got);
        for (int i = 0; i < 3; i++) {
          by_hand[i] = r.at[i] + r.size * (r.linear[i][0] * p[0] + r.linear[i][1] * p[1] + r.linear[i][2] * p[2]);
        }
        UT_CHECK(is_near(got, by_hand, 1e-9));
      }
      const Stand pole = stand_of(b.placements(0), row, r.size), arm = stand_of(b.placements(1), row, arm_size);
      const Stand insulator = stand_of(b.placements(2), row, insulator_size);
      UT_CHECK(meet(pole, kSkewPole[0], arm, kSkewArm[0], gap, 1e-9));
      UT_CHECK(meet(arm, kSkewArm[1], insulator, kSkewInsulator[0], 0, 1e-9));
    }
    UT_CHECK(is_text(reports_text({&b.coll(0), &b.coll(1), &b.coll(2)}), ""));
    UT_CHECK(is_text(reports_text({&b.coll(3), &b.coll(4), &b.coll(5)}), ""));
  }
}

} // namespace

int main()
{
  test_refused();
  test_ops_check();
  test_matrix();
  test_points();
  test_columns();
  test_moves();
  test_mate();
  test_two_levels_by_hand();
  test_resized_afterwards();
  test_ones();
  test_joins();
  test_random();
  return ut_test_end();
}
