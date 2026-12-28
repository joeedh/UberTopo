/* place.joint, which attaches parts so that they can turn or slide
 * (docs/plans/2026-12-28-small-site/ops.md, "place.joint"). test_proc_joint_reports.cc has read_assembly().
 *
 *   test_proc_joint            the tests
 *   test_proc_joint --hashes   prints the hashes that every compiler has to give, after a change
 *   test_proc_joint --measure  times with 100,000 rows */

#include "support/proc_joints.h"
#include "support/proc_op_times.h"

#include "ubertopo/proc/nodes/place/joint.h"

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

const char *const kNine = "attached_connector attached_to connector_kind frame gap key mate mate_connector mate_max "
                          "mate_min mate_name mate_offset mate_value mirrored next part prototype";

/** Poles on the stations, and arms that were placed on their seats and aren't attached yet. */
struct Loose {
  std::string poles, arms;
};
Loose add_loose(DefMaker &d, const std::vector<Station> &stations = kLine,
                const std::vector<ConnectorEntry> &pole = kPoleConnectors,
                const std::vector<ConnectorEntry> &arm = kArmConnectors)
{
  Loose out;
  out.poles = add_instances(d, add_stations(d, stations), add_part(d, 1, pole));
  out.arms = add_instances(d, add_connectors(d, out.poles, "seat"), add_part(d, 2, arm));
  return out;
}

/* ---- What it writes ---- */

void test_columns()
{
  DefMaker d = root_def();
  const Loose a = add_loose(d);
  const std::string jointed = add_joint(
      d, a.arms, a.poles, "base", 90,
      {{"offset", number(0.25)}, {"least", number(-10)}, {"most", number(110)}, {"name", text_value("left")}});
  d.out("coll", a.poles);
  d.out("coll", a.arms);
  d.out("coll", jointed);
  d.out("coll", add_joint(d, a.arms, a.poles, "base", -0.0, {{"kind", "slider"}}));
  /* 4 to 9: the columns stay when all move, and go when the part gets another place */
  const std::string by = d.add("frame.make", {{"at", vector_value(3, 2, 1)}, {"x", vector_value(1, 2, 3)}});
  d.out("coll", add_move(d, jointed, by));
  d.out("coll", add_mate(d, jointed, a.poles, "base", {{"offset", number(0.25)}}));
  d.out("coll", add_mate(d, a.arms, a.poles, "base", {{"offset", number(0.25)}}));
  d.out("coll", add_connectors(d, jointed, "inner"));
  d.out("coll", d.add("place.at", {{"frames", jointed}}));
  d.out("coll", add_joint(d, jointed, a.poles, "base", 1, {{"kind", "slider"}, {"most", number(2)}}));
  PlaceBench b({&d});
  b.run_ok();
  const Collection &before = b.coll(1), &after = b.coll(2);
  UT_CHECK(is_text(names_text(after), kNine));
  const struct {
    const char *name, *cells;
  } want[] = {{"attached_connector", "string seat seat seat seat"},
              {"mate_connector", "string base base base base"},
              {"mate_offset", "float 0.25 0.25 0.25 0.25"},
              {"mate", "string revolute revolute revolute revolute"},
              {"mate_value", "float 90 90 90 90"},
              {"mate_min", "float -10 -10 -10 -10"},
              {"mate_max", "float 110 110 110 110"},
              {"mate_name", "string left left left left"}};
  for (const auto &w : want) {
    UT_CHECK(is_text(cells_text(*after.find(w.name)), w.cells));
  }
  UT_CHECK(is_text(refs_text(after, "attached_to", b.coll(0)), "ref 0 1 2 3"));
  /* worked out by hand: the arm's insulators point up at 0, and at 90 degrees to the left of someone who faces the pole
   */
  UT_CHECK(is_text(frames_text(b.placements(2)), "0,0.375,8 x 1,0,0 z 0,1,0\n10,-0.375,8 x 1,0,0 z 0,-1,0 mirrored\n"
                                                 "19.625,0,8 x 0,1,0 z -1,0,0\n19.625,10,8 x 0,1,0 z -1,0,0"));
  /* the rows and all other columns stay */
  UT_CHECK(after.ids()->hash() == before.ids()->hash() && after.draw_keys()->hash() == before.draw_keys()->hash());
  for (const char *name : {"connector_kind", "gap", "key", "mirrored", "next", "part", "prototype"}) {
    UT_CHECK(after.find(name) == before.find(name));
  }

  /* what isn't given, and no -0 */
  const Collection &plain = b.coll(3);
  UT_CHECK(is_text(cells_text(*plain.find("mate")), "string slider slider slider slider"));
  UT_CHECK(is_text(cells_text(*plain.find("mate_value")), "float 0 0 0 0"));
  UT_CHECK(is_text(cells_text(*plain.find("mate_min")), "float -180 -180 -180 -180"));
  UT_CHECK(is_text(cells_text(*plain.find("mate_max")), "float 180 180 180 180"));
  UT_CHECK(is_text(cells_text(*plain.find("mate_name")), "string    "));

  UT_CHECK(is_text(names_text(b.coll(4)), kNine));
  UT_CHECK(b.coll(4).find("mate_name") == after.find("mate_name"));
  UT_CHECK(b.r.outputs[5].hash() == b.r.outputs[6].hash());
  UT_CHECK(is_text(names_text(b.coll(7)), "connector connector_kind connector_of frame gap key mirrored next part"));
  UT_CHECK(is_text(names_text(b.coll(8)), "connector_kind frame gap key mirrored next part prototype"));
  UT_CHECK(is_text(cells_text(*b.coll(9).find("mate_value")), "float 1 1 1 1"));
  UT_CHECK(is_text(cells_text(*b.coll(9).find("mate_name")), "string    "));
  UT_CHECK(is_text(reports_text({&b.coll(0), &b.coll(2)}), "") && is_text(reports_text({&b.coll(0), &b.coll(9)}), ""));
}

/** A gate leaf on a post, whose hinge points up: its far corner is where sine and cosine say. */
void test_gate_leaf()
{
  constexpr double kDegree = 3.14159265358979323846 / 180, kWidth = 3.6;
  for (int degrees = -180; degrees <= 180; degrees += 5) {
    DefMaker d = root_def();
    const std::vector<ConnectorEntry> post = {{"seat", "hinge", {0.1, 0, 1}}};
    const std::vector<ConnectorEntry> leaf = {{"hinge", "hinge", {0, 0, 0.9}, {1, 0, 0}, {0, 0, -1}}};
    const Loose a = add_loose(d, {{1, {5, 6, 7}}, {2, {50, 6, 7}, {1, 0, 0}, {0, 0, 1}, true}}, post, leaf);
    d.out("coll", add_joint(d, a.arms, a.poles, "hinge", degrees));
    PlaceBench b({&d});
    b.run_ok();
    for (const int row : {0, 1}) {
      const double corner[3] = {kWidth, 0, 0};
      double got[3];
      b.placements(0).matrix(row).point(corner, got);
      const double side = row == 1 ? -1 : 1;
      const double want[3] = {(row == 1 ? 50.1 : 5.1) + kWidth * std::cos(degrees * kDegree),
                              6 + side * kWidth * std::sin(degrees * kDegree), 7.1};
      UT_CHECK(is_near(got, want, 1e-14 * 1000));
    }
  }
}

/** Mirrored and unmirrored parts on mirrored and unmirrored parents, all of them turned some way. */
void test_connectors_meet()
{
  std::vector<Station> stations;
  for (int i = 0; i < 4; i++) {
    Station s = kSkew[size_t(i / 2)];
    s.key = i + 1;
    s.mirrored = i % 2 == 1;
    s.part = i / 2 == 1 ? "mirrored" : "";
    stations.push_back(s);
  }
  constexpr double kGap = 0.75;
  for (const bool slides : {false, true}) {
    for (int value = -100; value <= 100; value += 20) {
      DefMaker d = root_def();
      const std::string poles = add_instances(d, add_stations(d, stations), add_part(d, 1, kSkewPole));
      std::string seats = add_connectors(d, poles, "seat");
      const std::string flags =
          d.add("column.is", {{"a", get_column(d, seats, "part")}, {"text", text_value("mirrored")}});
      seats = set_column(d, seats, "mirrored", flags);
      const std::string arms = add_instances(d, seats, add_part(d, 2, kSkewArm));
      d.out("coll", poles);
      d.out("coll", add_joint(d, arms, poles, "base", value,
                              {{"offset", number(kGap)}, {"kind", slides ? "slider" : "revolute"}}));
      PlaceBench b({&d});
      b.run_ok();
      const Placements parents = b.placements(0), parts = b.placements(1);
      const double gap = kGap + (slides ? value : 0), degrees = slides ? 0 : value;
      for (int row = 0; row < 4; row++) {
        UT_CHECK(meet(parents, row, kSkewPole[0], parts, row, kSkewArm[0], gap, 1e-12, degrees));
        /* the check notices another value */
        UT_CHECK(
            !meet(parents, row, kSkewPole[0], parts, row, kSkewArm[0], gap + slides * 0.01, 1e-3, degrees + !slides));
      }
      UT_CHECK(is_text(reports_text({&b.coll(0), &b.coll(1)}), ""));
    }
  }
}

/** Parts on connectors of poles that are twice as large. */
void test_sizes()
{
  std::vector<Station> stations = kLine;
  for (Station &s : stations) {
    s.gap = 2;
  }
  DefMaker d = root_def();
  const std::string poles =
      add_instances(d, copy_column(d, add_stations(d, stations), "gap", "scale"), add_part(d, 1, kPoleConnectors));
  const std::string arms = add_instances(d, add_connectors(d, poles, "top"), add_part(d, 2, kInsulatorConnectors));
  d.out("coll", poles);
  d.out("coll", add_joint(d, arms, poles, "foot", 0.5, {{"kind", "slider"}, {"offset", number(0.25)}}));
  PlaceBench b({&d});
  b.run_ok();
  /* the connector is at 2 * 8.25 m, and the gap and the shift aren't doubled */
  UT_CHECK(b.placements(1).frame(0).at[2] == 17.25 && b.placements(1).scale(0) == 1);
  UT_CHECK(is_text(reports_text({&b.coll(0), &b.coll(1)}), ""));
}

/* ---- Bits ---- */

/** Each multiple of 90 degrees gives frames without rounding, and whole turns change nothing. */
void test_quarter_turns()
{
  const char *const kX[] = {"0,0,1", "1,0,0", "0,0,-1", "-1,0,0"};
  for (int quarters = -8; quarters <= 8; quarters++) {
    DefMaker d = root_def();
    const Loose a = add_loose(d, {{1}});
    const std::map<std::string, From> wide = {{"least", number(-1e6)}, {"most", number(1e6)}};
    d.out("coll", add_joint(d, a.arms, a.poles, "base", 90 * quarters, wide));
    d.out("coll", add_joint(d, a.arms, a.poles, "base", 90 * ((quarters + 8) % 4), wide));
    d.out("coll", add_joint(d, a.arms, a.poles, "base", 90 * quarters + 17.3, wide));
    d.out("coll", add_joint(d, a.arms, a.poles, "base", 90 * quarters + 17.3 + 360 * 1024.0, wide));
    PlaceBench b({&d});
    b.run_ok();
    const std::string want = std::string("0,0.125,8 x ") + kX[(quarters + 8) % 4] + " z 0,1,0";
    UT_CHECK(is_text(frames_text(b.placements(0)), want.c_str()));
    UT_CHECK(b.coll(0).find("frame")->hash() == b.coll(1).find("frame")->hash());
    /* the sum itself is rounded, but by far less than this */
    UT_CHECK(same_places(b.placements(2), b.placements(3), 1e-9));
  }
}

/** A joint at 0 gives the frames of place.mate, to the last bit. */
void test_joint_at_zero()
{
  for (const bool skew : {false, true}) {
    DefMaker d = root_def();
    const Loose a = skew ? add_loose(d, kSkew, kSkewPole, kSkewArm) : add_loose(d);
    for (const double gap : {0.0, 0.1, -3.7}) {
      const std::map<std::string, From> more = {{"offset", number(gap)}};
      d.out("coll", add_mate(d, a.arms, a.poles, "base", more));
      for (const char *kind : {"revolute", "slider"}) {
        d.out("coll", add_joint(d, a.arms, a.poles, "base", 0, {{"offset", number(gap)}, {"kind", kind}}));
      }
    }
    PlaceBench b({&d});
    b.run_ok();
    for (int i = 0; i < 9; i++) {
      for (const char *name : {"frame", "attached_to", "attached_connector", "mate_connector", "mate_offset"}) {
        UT_CHECK(b.coll(i).find(name)->hash() == b.coll(i - i % 3).find(name)->hash());
      }
    }
  }
}

/** Frames whose bits come from sine and cosine. */
Hash128 hash_of_frames()
{
  Hasher128 h(ident::tag::ProcColumn);
  for (int i = 0; i < 40; i++) {
    DefMaker d = root_def();
    const Loose a = add_loose(d, kSkew, kSkewPole, kSkewArm);
    d.out("coll", add_joint(d, a.arms, a.poles, "base", i * 9.1 - 179, {{"offset", number(0.1 * i)}}));
    d.out("coll", add_joint(d, a.arms, a.poles, "base", i * 0.7 - 20, {{"kind", "slider"}}));
    PlaceBench b({&d});
    b.run_ok();
    h.h128(b.coll(0).find("frame")->hash());
    h.h128(b.coll(1).find("frame")->hash());
  }
  return h.finish();
}
std::string hash_text()
{
  string out;
  append_hash(out, hash_of_frames());
  return out.c_str();
}

/* ---- Columns with a value for each row ---- */

void test_each_row()
{
  DefMaker d = root_def();
  std::vector<Station> stations = kLine;
  const char *const kParts[] = {"a", "b", "", "a"};
  for (int i = 0; i < 4; i++) {
    stations[size_t(i)].part = kParts[i];
    stations[size_t(i)].gap = 0.5 * i;
  }
  const Loose a = add_loose(d, stations);
  const std::string wholes = get_column(d, a.arms, "key"), gaps = get_column(d, a.arms, "gap");
  /* the columns win over the numbers, whole numbers are taken, and the rows are found by their ids */
  const std::string all = add_joint(d, a.arms, a.poles, "base", 1000,
                                    {{"values", d.add("x.turn", {{"items", wholes}})},
                                     {"offsets", wholes},
                                     {"offset", number(9)},
                                     {"leasts", gaps},
                                     {"least", number(2000)},
                                     {"mosts", wholes},
                                     {"names", get_column(d, a.arms, "part")},
                                     {"name", text_value("no")}});
  d.out("coll", a.poles);
  d.out("coll", all);
  d.out("coll", add_joint(d, a.arms, a.poles, "base", 1, {{"offsets", gaps}, {"values", gaps}}));
  for (int key = 1; key <= 4; key++) {
    d.out("coll", add_joint(d, a.arms, a.poles, "base", key, {{"offset", number(key)}}));
  }
  PlaceBench b({&d});
  b.run_ok();
  const Collection &made = b.coll(1);
  UT_CHECK(is_text(cells_text(*made.find("mate_value")), "float 1 2 3 4"));
  UT_CHECK(is_text(cells_text(*made.find("mate_offset")), "float 1 2 3 4"));
  UT_CHECK(is_text(cells_text(*made.find("mate_min")), "float 0 0.5 1 1.5"));
  UT_CHECK(is_text(cells_text(*made.find("mate_max")), "float 1 2 3 4"));
  UT_CHECK(is_text(cells_text(*made.find("mate_name")), "string a b  a"));
  UT_CHECK(is_text(cells_text(*b.coll(2).find("mate_value")), "float 0 0.5 1 1.5"));
  for (int row = 0; row < 4; row++) {
    UT_CHECK(frame_text(b.placements(1).frame(row)) == frame_text(b.placements(3 + row).frame(row)));
  }
  UT_CHECK(is_text(reports_text({&b.coll(0), &made}), ""));

  const struct {
    const char *input, *column, *says;
  } wrong[] = {{"values", "part", "place.joint: values is a column of string, not of int or float"},
               {"offsets", "part", "place.joint: offsets is a column of string"},
               {"leasts", "mirrored", "place.joint: leasts is a column of bool"},
               {"mosts", "part", "place.joint: mosts is a column of string"},
               {"names", "key", "place.joint: names is a column of int, not of string"}};
  for (const auto &w : wrong) {
    for (const bool missing : {false, true}) {
      DefMaker bad = root_def();
      const Loose l = add_loose(bad);
      const char *column = !missing ? w.column : !strcmp(w.input, "names") ? "part" : "gap";
      const std::string values = get_column(bad, missing ? add_linked(bad, l.arms) : l.arms, column);
      bad.out("coll", add_joint(bad, l.arms, l.poles, "base", 0, {{w.input, values}}));
      UT_CHECK(fails(bad, missing ? "place.joint: row 3 (id " : w.says));
      UT_CHECK(!missing || fails(bad, (std::string(") of items has no value in ") + w.input).c_str()));
    }
  }
}

/* ---- Limits ---- */

void test_limits()
{
  const struct {
    const char *kind;
    double value, least, most;
    /** Empty: it is allowed, and the value is `becomes`. */
    const char *says;
    double becomes = 0;
  } cases[] = {
      {"revolute", 180, -180, 180, "", 180},
      {"revolute", -180, -180, 180, "", -180},
      {"revolute", 181, -180, 180, "): its joint \"left\" has the value 181, but -180 to 180 degrees are allowed"},
      {"slider", -0.5, 0, 2, "): its joint \"left\" has the value -0.5, but 0 to 2 m are allowed"},
      {"revolute", 750, 0, 1000, "", 750},
      {"revolute", 5, 5, 5, "", 5},
      /* 110.00000000000001 */
      {"revolute", 100 * 1.1, 0, 110, "", 110},
      {"revolute", 1 + 0.9e-9, 0, 1, "", 1},
      {"revolute", 1 + 1.1e-9, 0, 1, "but 0 to 1 degrees are allowed"},
      {"slider", 1 - 0.9e-9, 1, 2, "", 1},
      {"slider", 1 - 1.1e-9, 1, 2, "but 1 to 2 m are allowed"},
      /* inside a limit by less than that, nothing changes */
      {"slider", 1 + 0.5e-9, 1, 2, "", 1 + 0.5e-9},
      {"revolute", 5, 10, -10,
       "): its joint \"left\" has the least value 10 and the most value -10, but the least can't be above the most"},
      {"revolute", 1, 1 + 0.5e-9, 1, "but the least can't be above the most"},
  };
  for (const auto &c : cases) {
    for (const bool columns : {false, true}) {
      DefMaker d = root_def();
      std::vector<Station> stations = {{1}, {2, {10, 0, 0}}};
      const Loose a = add_loose(d, stations);
      std::map<std::string, From> more = {{"kind", c.kind}, {"name", text_value("left")}};
      const auto give = [&](const char *one, const char *each, double v) {
        if (!columns) {
          more.emplace(one, number(v));
          return;
        }
        const std::string zero =
            d.add("column.math", {{"a", get_column(d, a.arms, "key")}, {"number", number(0)}, {"op", "mul"}});
        more.emplace(each, d.add("column.math", {{"a", zero}, {"number", number(v)}, {"op", "add"}}));
      };
      give("least", "leasts", c.least);
      give("most", "mosts", c.most);
      give("value", "values", c.value);
      d.out("coll", add_joint(d, a.arms, a.poles, "base", 0, more));
      if (*c.says) {
        UT_CHECK(fails(d, "place.joint: row 0 (id ") && fails(d, c.says));
        continue;
      }
      PlaceBench b({&d});
      b.run_ok();
      UT_CHECK(b.coll(0).find("mate_value")->number(0) == c.becomes);
    }
  }
  /* without a name, and with the limits that are there if none is given */
  DefMaker d = root_def();
  const Loose a = add_loose(d);
  d.out("coll", add_joint(d, a.arms, a.poles, "base", -200, {{"kind", "slider"}}));
  UT_CHECK(fails(d, "): its joint has the value -200, but -180 to 180 m are allowed"));

  /* what no column can hold */
  constexpr double kInfinite = std::numeric_limits<double>::infinity();
  Joint joint{JointKind::Revolute, kInfinite, 0, kInfinite};
  UT_CHECK(check_joint(joint) == JointFault::Beyond);
  joint = {JointKind::Slider, std::nan(""), -1, 1};
  UT_CHECK(check_joint(joint) == JointFault::Beyond);
  joint = {JointKind::Slider, 0, std::nan(""), 1};
  UT_CHECK(check_joint(joint) == JointFault::NoRange);
  joint = {JointKind::Fastened, 5, 1, -1};
  UT_CHECK(check_joint(joint) == JointFault::None && joint.value == 5);
}

/* ---- Errors ---- */

/** The checks of place.mate, which has the same code. */
void test_parent_errors()
{
  DefMaker none = root_def();
  const Loose n = add_loose(none);
  none.out("coll", add_joint(none, n.poles, n.poles, "seat", 0));
  UT_CHECK(fails(none, "place.joint: items has neither a column \"connector_of\" nor \"attached_to\""));

  DefMaker loop = root_def();
  const Loose l = add_loose(loop);
  const std::string own = copy_column(loop, loop.add("x.self", {{"items", l.arms}}), "self", "connector_of");
  loop.out("coll", add_joint(loop, own, l.arms, "base", 0));
  UT_CHECK(fails(loop, ") is itself a row of items; a part can only be attached to the rows of an earlier collection"));

  DefMaker gone = root_def();
  const Loose g = add_loose(gone);
  gone.out("coll", add_joint(gone, g.arms, add_linked(gone, g.poles), "base", 0));
  UT_CHECK(fails(gone, "place.joint: row 3 (id ") && fails(gone, "): parents has no row with the id "));

  const struct {
    const char *own, *there, *says;
  } names[] = {{"bases", "", "): its prototype has no connector \"bases\""},
               {"base", "seats", " of parents, whose prototype has no connector \"seats\""}};
  for (const auto &c : names) {
    DefMaker d = root_def();
    const Loose a = add_loose(d);
    d.out("coll", add_joint(d, a.arms, a.poles, c.own, 0, {{"parent_connector", text_value(c.there)}}));
    UT_CHECK(fails(d, "place.joint: row 0 (id ") && fails(d, c.says));
  }

  DefMaker far = root_def();
  const Loose f = add_loose(far, {{1, {0, 0, 1.7e308}}}, {{"seat", "", {0, 0, 1}}});
  far.out("coll", add_joint(far, f.arms, f.poles, "base", 1.7e308, {{"kind", "slider"}, {"most", number(1.7e308)}}));
  UT_CHECK(fails(far, "): its new position is too large for a number"));

  DefMaker second = root_def();
  const Loose s = add_loose(second);
  const std::string joined =
      second.add("attr.join", {{"items", s.arms}, {"from", s.poles}, {"by", "connector_of"}, {"prefix", "to_"}});
  second.out("coll", add_joint(second, joined, s.poles, "base", 0));
  UT_CHECK(fails(second, "place.joint: items has a second column of frames, \"to_frame\""));
}

/** place.turn names all nine columns, and without them the part can be turned. */
void test_detach()
{
  DefMaker d = root_def();
  const Loose a = add_loose(d);
  const std::string jointed = add_joint(d, a.arms, a.poles, "base", 30);
  const std::string by = d.add("frame.make", {{"x", vector_value(0, 1, 0)}});
  d.out("coll", d.add("place.turn", {{"items", jointed}, {"by", by}}));
  UT_CHECK(fails(d, "): it is attached by its connector \"base\"; attr.remove of attached_to, attached_connector, "
                    "mate_connector, mate_offset, mate, mate_value, mate_min, mate_max and mate_name detaches it"));

  for (const bool all : {true, false}) {
    DefMaker free = root_def();
    const Loose f = add_loose(free);
    const Value names = all ? name_list({"attached_to", "attached_connector", "mate_connector", "mate_offset", "mate",
                                         "mate_value", "mate_min", "mate_max", "mate_name"}) :
                              name_list({"attached_to", "attached_connector", "mate_connector", "mate_offset"});
    const std::string parts = add_joint(free, f.arms, f.poles, "base", 30);
    const std::string detached = free.add("attr.remove", {{"items", parts}, {"names", names}});
    free.out("coll", free.add("place.turn",
                              {{"items", detached}, {"by", free.add("frame.make", {{"x", vector_value(0, 1, 0)}})}}));
    if (!all) {
      UT_CHECK(fails(free, "place.turn: items has the columns of a joint, but no column \"attached_to\" that says what "
                           "the part is attached to; take out mate, mate_value, mate_min, mate_max and mate_name with "
                           "attr.remove"));
      continue;
    }
    PlaceBench b({&free});
    b.run_ok();
    UT_CHECK(is_text(names_text(b.coll(0)), "connector_kind frame gap key mirrored next part prototype"));
  }
}

/** What read_placements() says about the five columns. */
void test_check()
{
  DefMaker d = root_def();
  const Loose a = add_loose(d);
  d.out("coll", add_joint(d, a.arms, a.poles, "base", 30));
  d.out("coll", a.arms);
  PlaceBench b({&d});
  b.run_ok();
  const Collection &items = b.coll(0);
  const auto fault = [](const Collection &c) {
    Placements out;
    string why;
    return read_placements(c, "items", PlacementRows::Instances, out, why) ? std::string() : std::string(why.c_str());
  };
  UT_CHECK(is_text(fault(items), ""));
  const std::vector<const char *> five = {"mate", "mate_value", "mate_min", "mate_max", "mate_name"};
  for (int there = 1; there < 31; there++) {
    Collection part = items;
    std::string first, missing;
    for (int i = 0; i < 5; i++) {
      const std::string name = std::string("\"") + five[size_t(i)] + "\"";
      if (there >> i & 1) {
        first = first.empty() ? name : first;
        continue;
      }
      missing += (missing.empty() ? "" : ", ") + name;
      part.remove(five[size_t(i)]);
    }
    const std::string got = fault(part), start = "items has the column " + first + " without " + missing + "; it has ";
    UT_CHECK(is_text(got.substr(0, start.size()), start.c_str()));
    UT_CHECK(got.find("; place.joint makes it") != std::string::npos);
  }
  /* each with another type */
  for (const char *name : five) {
    Collection wrong = items;
    wrong.set(name, CellsPtr(items.find("key")));
    const std::string start = std::string("items has the column \"") + name + "\" with values of the type int, not ";
    UT_CHECK(is_text(fault(wrong).substr(0, start.size()), start.c_str()));
  }
  Collection both = items;
  for (const char *name : {"connector_of", "connector"}) {
    both.set(name, CellsPtr(b.coll(1).find(name)));
  }
  UT_CHECK(is_text(fault(both), "items has the columns \"connector_of\" and \"attached_to\", which would both name a "
                                "parent; take out \"connector_of\" and \"connector\", or the nine columns of the "
                                "attachment, with attr.remove"));
  const std::string kinds = fault(with_text(items, "mate", {"fastened", "slider", "Slider", ""}));
  UT_CHECK(kinds.find("row 2 (id ") == 0);
  UT_CHECK(kinds.find(") of items has \"Slider\" in the column \"mate\", which can only be \"fastened\", "
                      "\"revolute\" or \"slider\"") != std::string::npos);
}

/* ---- Ids ---- */

/** The same joints at the depths 1 and 2, and with another value: only frames and values differ. */
void test_ids()
{
  DefMaker line = root_def("d1"), site = root_def("d2"), root = root_def("d3");
  const Loose a = add_loose(line, kSkew);
  line.out("coll", add_joint(line, a.arms, a.poles, "base", 25));
  line.out("coll", add_joint(line, a.arms, a.poles, "base", 26));
  site.out("coll", site.group("d1", 2)[0]);
  root.out("coll", root.group("d1", 2)[0]);
  root.out("coll", root.group("d2", 1)[0]);
  root.out("coll", root.group("d1", 2)[1]);
  PlaceBench b({&line, &site, &root});
  b.run_ok();
  const Collection &one = b.coll(0), &deep = b.coll(1), &other = b.coll(2);
  UT_CHECK(one.ids()->hash() != deep.ids()->hash() && one.draw_keys()->hash() == deep.draw_keys()->hash());
  UT_CHECK(one.find("frame")->hash() == deep.find("frame")->hash());
  UT_CHECK(one.draw_keys()->hash() == other.draw_keys()->hash());
  UT_CHECK(!(one.find("frame")->hash() == other.find("frame")->hash()));
}

void test_table()
{
  OpTable t = prototype_table();
  string why;
  UT_CHECK(!add_place_joint(t, why));
  UT_CHECK(is_text(why.c_str(), "place.joint needs the ops on placements in the table first"));
  const OpTable &all = placement_table();
  const TypeDef &type = *all.type(all.find_type(kJointType));
  UT_CHECK(type.kind == TypeKind::Enum && type.items.size() == 2 && view(type.items[0]) == "revolute");
  const OpDef &op = *all.op(all.find_op("place.joint"));
  UT_CHECK(op.tier == OpTier::Exact && op.inputs.size() == 14 && op.params[0].structural);
}

/* ---- Times ---- */

void print_times()
{
  constexpr int kRows = 100'000;
  for (const bool each : {false, true}) {
    OpTimer timer("place.joint");
    DefMaker d(timer.table(), "d1");
    const std::string poles = add_instances(d, add_many_frames(d, kRows), add_part(d, 1, kPoleConnectors));
    const std::string arms = add_instances(d, add_connectors(d, poles, "seat"), add_part(d, 2, kArmConnectors));
    std::map<std::string, From> given = {
        {"items", arms},      {"parents", poles},      {"connector", text_value("base")},
        {"kind", "revolute"}, {"value", number(33.3)}, {"most", number(1e6)}};
    if (each) {
      given.emplace("values", get_column(d, arms, "number"));
    }
    const std::string made = d.add("timed", given);
    d.out("coll", made);
    timer.print(d, made, each ? "values" : "value");
  }
}

} // namespace

int main(int argc, char **argv)
{
  if (argc == 2 && !strcmp(argv[1], "--measure")) {
    print_times();
    return ut_test_end();
  }
  if (argc == 2 && !strcmp(argv[1], "--hashes")) {
    printf("%s\n", hash_text().c_str());
    return ut_test_end();
  }
  test_columns();
  test_gate_leaf();
  test_connectors_meet();
  test_sizes();
  test_quarter_turns();
  test_joint_at_zero();
  test_each_row();
  test_limits();
  test_parent_errors();
  test_detach();
  test_check();
  test_ids();
  test_table();
  UT_CHECK(is_text(hash_text(), "386eb6a74232dec3c49d099773a85f06"));
  return ut_test_end();
}
