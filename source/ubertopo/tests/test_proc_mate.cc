/* place.mate, which attaches parts to instances, connector to connector
 * (docs/plans/2026-12-24-placement-record/frames.md, "Attaching a part"; ops.md, "Placements").
 *
 *   test_proc_mate            the tests
 *   test_proc_mate --measure  times with 100,000 rows */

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

/** Connectors that point along no axis and lie beside the plane in which parts are mirrored. */
const std::vector<ConnectorEntry> kSkewPole = {{"seat", "arm", {0.3, 0.7, 5}, {1, 2, 3}, {-2, 0.5, 1}}};
const std::vector<ConnectorEntry> kSkewArm = {{"base", "base", {0.1, -0.4, 0.2}, {0.3, 1, 0}, {0.5, 0.25, -1}},
                                              {"inner", "insulator", {1, 0.6, 0.1}, {1, 1, 0.2}, {0.2, -1, 3}},
                                              {"outer", "insulator", {2, -0.6, 0.3}, {0, 1, 0.2}, {1, 0.1, 0.3}}};
const std::vector<ConnectorEntry> kSkewInsulator = {{"foot", "base", {0.05, 0.1, -0.2}, {1, -1, 0.5}, {0.1, 0.4, -2}}};

Frame frame_of(const ConnectorEntry &c)
{
  Frame out;
  UT_CHECK(frame_from_directions(c.at, c.x, c.z, out) == DirectionFault::None);
  return out;
}

/** Whether the connector @p own of a part meets the connector @p there of its parent, with @p gap between them. Only
 * matrices and the flags are used: a point beside the one connector has to be where the other one says that it is. */
bool meet(const Placements &parents, int parent, const ConnectorEntry &there, const Placements &items, int row,
          const ConnectorEntry &own, double gap, double most)
{
  /* the origin, a point along x and one along z; z is opposite, and so is y, which a mirror turns over again */
  constexpr double kBeside[][3] = {{0, 0, 0}, {2, 0, 0}, {0, 0, 2}, {1, 0, -3}};
  for (const auto &p : kBeside) {
    const double from_parent[3] = {p[0], 0, p[2] + gap}, from_part[3] = {p[0], 0, -p[2]};
    double in_parent[3], in_part[3], a[3], b[3];
    matrix_of(frame_of(there)).point(from_parent, in_parent);
    matrix_of(frame_of(own)).point(from_part, in_part);
    parents.matrix(parent).point(in_parent, a);
    items.matrix(row).point(in_part, b);
    if (!is_near(a, b, most)) {
      return false;
    }
  }
  return true;
}

/* ---- What it writes ---- */

void test_columns()
{
  DefMaker d = root_def();
  const std::string poles = add_instances(d, add_stations(d, kLine), add_part(d, 1, kPoleConnectors));
  const std::string arms = add_instances(d, add_connectors(d, poles, "seat"), add_part(d, 2, kArmConnectors));
  const std::string mated = add_mate(d, arms, poles, "base", {{"offset", number(0.25)}});
  for (const std::string &items : {poles, arms, mated, add_connectors(d, mated, "inner")}) {
    d.out("coll", items);
  }
  d.out("coll", d.add("place.at", {{"frames", mated}}));
  PlaceBench b({&d});
  b.run_ok();
  const Collection &before = b.coll(1), &after = b.coll(2);
  /* worked out by hand: 0.25 m further from the pole than the seat */
  UT_CHECK(is_text(frames_text(b.placements(2)),
                   "0,0.375,8 x 0,0,1 z 0,1,0\n10,-0.375,8 x 0,0,1 z 0,-1,0 mirrored\n"
                   "19.625,0,8 x 0,0,1 z -1,0,0\n19.625,10,8 x 0,0,1 z -1,0,0"));
  UT_CHECK(is_text(names_text(before), "connector connector_kind connector_of frame gap key mirrored next part "
                                       "prototype"));
  UT_CHECK(is_text(names_text(after), "attached_connector attached_to connector_kind frame gap key mate_connector "
                                      "mate_offset mirrored next part prototype"));
  UT_CHECK(is_text(refs_text(after, "attached_to", b.coll(0)), "ref 0 1 2 3"));
  UT_CHECK(is_text(cells_text(*after.find("attached_connector")), "string seat seat seat seat"));
  UT_CHECK(is_text(cells_text(*after.find("mate_connector")), "string base base base base"));
  UT_CHECK(is_text(cells_text(*after.find("mate_offset")), "float 0.25 0.25 0.25 0.25"));
  /* the rows and all other columns stay */
  UT_CHECK(after.ids()->hash() == before.ids()->hash() && after.draw_keys()->hash() == before.draw_keys()->hash());
  for (const char *name : {"connector_kind", "gap", "key", "mirrored", "next", "part", "prototype"}) {
    UT_CHECK(after.find(name) == before.find(name));
  }
  /* what is made from an attached part isn't attached */
  UT_CHECK(is_text(names_text(b.coll(3)), "connector connector_kind connector_of frame gap key mirrored next part"));
  UT_CHECK(is_text(refs_text(b.coll(3), "connector_of", after), "ref 0 1 2 3"));
  UT_CHECK(is_text(names_text(b.coll(4)), "connector_kind frame gap key mirrored next part prototype"));
}

/** Mirrored and unmirrored parts on mirrored and unmirrored parents. */
void test_all_mirrors()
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
  DefMaker d = root_def();
  const std::string poles = add_instances(d, add_stations(d, stations), add_part(d, 1, kSkewPole));
  std::string seats = add_connectors(d, poles, "seat");
  const std::string flags =
      d.add("column.is", {{"a", get_column(d, seats, "part")}, {"text", text_value("mirrored")}});
  seats = set_column(d, seats, "mirrored", flags);
  const std::string arms = add_instances(d, seats, add_part(d, 2, kSkewArm));
  d.out("coll", poles);
  d.out("coll", add_mate(d, arms, poles, "base", {{"offset", number(kGap)}}));
  PlaceBench b({&d});
  b.run_ok();
  const Placements parents = b.placements(0), parts = b.placements(1);
  UT_CHECK(is_text(cells_text(*parents.mirrored), "bool false true false true"));
  UT_CHECK(is_text(cells_text(*parts.mirrored), "bool false false true true"));
  for (int row = 0; row < 4; row++) {
    UT_CHECK(meet(parents, row, kSkewPole[0], parts, row, kSkewArm[0], kGap, 1e-12));
    UT_CHECK(!meet(parents, row, kSkewPole[0], parts, row, kSkewArm[0], -kGap, 1e-3)); /* the check notices it */
  }
  UT_CHECK(is_text(reports_text({&b.coll(0), &b.coll(1)}), ""));
}

/** A sign with text on a mirrored pole: place.at with `mirror` = false, then the mate. */
void test_not_mirrored()
{
  DefMaker d = root_def();
  const std::string poles = add_instances(d, add_stations(d, kSkew), add_part(d, 1, kSkewPole));
  const std::string signs = d.add("place.at", {{"frames", add_connectors(d, poles, "seat")},
                                               {"prototype", add_part(d, 2, kSkewArm)},
                                               {"mirror", flag_value(false)}});
  d.out("coll", poles);
  d.out("coll", add_mate(d, signs, poles, "base"));
  PlaceBench b({&d});
  b.run_ok();
  UT_CHECK(b.placements(0).is_mirrored(1) && !b.placements(1).is_mirrored(1));
  for (int row = 0; row < 2; row++) {
    UT_CHECK(meet(b.placements(0), row, kSkewPole[0], b.placements(1), row, kSkewArm[0], 0, 1e-12));
  }
}

/* ---- Parents ---- */

/** An attached part is attached again, to poles that were moved or to another connector of theirs. */
void test_again()
{
  DefMaker d = root_def();
  const Assembly a = add_mated_assembly(d, add_stations(d, kLine));
  const std::string heights =
      d.add("column.math", {{"a", get_column(d, a.poles, "key")}, {"number", number(1)}, {"op", "mul"}});
  const std::string raised = d.add("place.offset", {{"items", a.poles}, {"heights", heights}});
  const std::string again = add_mate(d, a.arms, raised, "base", {{"offset", number(0.5)}});
  d.out("coll", raised);
  d.out("coll", again);
  d.out("coll", add_mate(d, a.arms, raised, "inner", {{"parent_connector", text_value("top")}}));
  /* the insulators don't follow by themselves */
  d.out("coll", a.insulators);
  d.out("coll", add_mate(d, a.insulators, again, "foot"));
  PlaceBench b({&d});
  b.run_ok();
  UT_CHECK(is_text(frames_text(b.placements(1)),
                   "0,0.625,9 x 0,0,1 z 0,1,0\n10,-0.625,10 x 0,0,1 z 0,-1,0 mirrored\n"
                   "19.375,0,11 x 0,0,1 z -1,0,0\n19.375,10,12 x 0,0,1 z -1,0,0"));
  UT_CHECK(is_text(refs_text(b.coll(1), "attached_to", b.coll(0)), "ref 0 1 2 3"));
  UT_CHECK(is_text(cells_text(*b.coll(1).find("attached_connector")), "string seat seat seat seat"));
  UT_CHECK(is_text(cells_text(*b.coll(1).find("mate_offset")), "float 0.5 0.5 0.5 0.5"));
  UT_CHECK(is_text(cells_text(*b.coll(2).find("attached_connector")), "string top top top top"));
  UT_CHECK(is_text(cells_text(*b.coll(2).find("mate_connector")), "string inner inner inner inner"));
  for (int row = 0; row < 4; row++) {
    UT_CHECK(meet(b.placements(0), row, kPoleConnectors[1], b.placements(2), row, kArmConnectors[1], 0, 0));
  }
  UT_CHECK(is_text(reports_text({&b.coll(0), &b.coll(1), &b.coll(3)}), "2 apart: 0 1 2 3 4 5 6 7"));
  UT_CHECK(is_text(reports_text({&b.coll(0), &b.coll(1), &b.coll(4)}), ""));
}

/** Parents are found by their ids, and not by their places. */
void test_order()
{
  DefMaker d = root_def();
  const Assembly a = add_mated_assembly(d, add_stations(d, kLine));
  const std::string poles = d.add("x.reverse", {{"items", a.poles}});
  const std::string arms = add_instances(d, a.seats, add_part(d, 2, kArmConnectors));
  d.out("coll", a.arms);
  d.out("coll", add_mate(d, arms, poles, "base"));
  d.out("coll", d.add("x.reverse", {{"items", add_mate(d, d.add("x.reverse", {{"items", arms}}), a.poles, "base")}}));
  PlaceBench b({&d});
  b.run_ok();
  for (const int other : {1, 2}) {
    UT_CHECK(frames_text(b.placements(0)) == frames_text(b.placements(other)));
  }
}

void test_parent_errors()
{
  /* no column that names a parent */
  DefMaker none = root_def();
  const std::string poles = add_instances(none, add_stations(none, kLine), add_part(none, 1, kPoleConnectors));
  none.out("coll", add_mate(none, poles, poles, "seat"));
  UT_CHECK(fails(none, "place.mate: items has neither a column \"connector_of\" nor \"attached_to\", which would name "
                       "the parents; it has \"frame\", "));

  /* a parent that is an item: also if it isn't in `parents` */
  for (const bool own : {false, true}) {
    DefMaker d = root_def();
    const Assembly a = add_assembly(d, add_stations(d, kLine));
    const std::string loop = copy_column(d, d.add("x.self", {{"items", a.arms}}), "self", "connector_of");
    d.out("coll", add_mate(d, loop, own ? a.arms : a.poles, "base"));
    UT_CHECK(fails(d, "place.mate: row 0 (id "));
    UT_CHECK(fails(d, ") is itself a row of items; a part can only be attached to the rows of an earlier collection"));
  }

  /* a null ref, before and after the part was attached */
  for (const char *name : {"connector_of", "attached_to"}) {
    DefMaker d = root_def();
    const Assembly a = add_mated_assembly(d, add_stations(d, {{1}}));
    const bool attached = !strcmp(name, "attached_to");
    const std::string arms = attached ? a.arms : add_instances(d, a.seats, add_part(d, 2, kArmConnectors));
    d.out("coll", add_mate(d, copy_column(d, arms, "next", name), a.poles, "base"));
    UT_CHECK(fails(d, (std::string("): its \"") + name + "\" is null, so it has no parent").c_str()));
  }

  /* a parent that was filtered out */
  DefMaker gone = root_def();
  const Assembly a = add_assembly(gone, add_stations(gone, kLine));
  gone.out("coll", add_mate(gone, a.arms, add_linked(gone, a.poles), "base"));
  UT_CHECK(fails(gone, "place.mate: row 3 (id "));
  UT_CHECK(fails(gone, "): parents has no row with the id "));
  UT_CHECK(fails(gone, ", which its \"connector_of\" names"));
}

/* ---- Other errors ---- */

void test_connector_errors()
{
  const struct {
    const char *own, *there, *says;
  } cases[] = {
      {"bases", "", "): its prototype has no connector \"bases\"; it has \"base\", \"inner\", \"outer\""},
      {"", "", "): its prototype has no connector \"\"; it has \"base\""},
      {"base", "seats", " of parents, whose prototype has no connector \"seats\"; it has \"seat\", \"top\""},
  };
  for (const auto &c : cases) {
    DefMaker d = root_def();
    const Assembly a = add_assembly(d, add_stations(d, kLine));
    d.out("coll", add_mate(d, a.arms, a.poles, c.own, {{"parent_connector", text_value(c.there)}}));
    UT_CHECK(fails(d, "place.mate: row 0 (id ") && fails(d, c.says));
  }
}

void test_column_errors()
{
  /* both collections are checked */
  for (const bool parents : {false, true}) {
    DefMaker d = root_def();
    const Assembly a = add_assembly(d, add_stations(d, kLine));
    const std::string bad = copy_column(d, parents ? a.poles : a.arms, "part", "mate_value");
    d.out("coll", add_mate(d, parents ? a.arms : bad, parents ? bad : a.poles, "base"));
    UT_CHECK(fails(d, parents ? "place.mate: parents has the column \"mate_value\", a name that is reserved" :
                                "place.mate: items has the column \"mate_value\", a name that is reserved"));
  }
  DefMaker frames = root_def();
  const std::string stations = add_stations(frames, kLine);
  frames.out("coll", add_mate(frames, add_assembly(frames, stations).arms, stations, "base"));
  UT_CHECK(fails(frames, "place.mate: parents has no column \"prototype\""));

  /* a second column of frames */
  for (const bool removed : {false, true}) {
    DefMaker d = root_def();
    const Assembly a = add_assembly(d, add_stations(d, kLine));
    std::string arms =
        d.add("attr.join", {{"items", a.arms}, {"from", a.poles}, {"by", "connector_of"}, {"prefix", "to_"}});
    arms = removed ? remove_column(d, arms, "to_frame") : arms;
    d.out("coll", add_mate(d, arms, a.poles, "base"));
    if (removed) {
      PlaceBench b({&d});
      b.run_ok();
      continue;
    }
    UT_CHECK(fails(d, "place.mate: items has a second column of frames, \"to_frame\", which would stay where it is; "
                      "take it out with attr.remove, or do this before the attr.join"));
  }
}

/** A sum of two large positions names its row. */
void test_too_far()
{
  constexpr double kFar = 1.7e308;
  DefMaker d = root_def();
  const std::string poles =
      add_instances(d, add_stations(d, {{1}, {2, {kFar, 0, 0}}}),
                    add_part(d, 1, {{"far", "", {0, 0, 0}, {0, 1, 0}, {1, 0, 0}}}));
  const std::string arms = add_instances(d, add_connectors(d, poles, "far"), add_part(d, 2, kArmConnectors));
  d.out("coll", add_mate(d, arms, poles, "base", {{"offset", number(kFar)}}));
  UT_CHECK(fails(d, "place.mate: row 1 (id ") && fails(d, "): its new position is too large for a number"));
}

/* ---- A gap for each row ---- */

/** ops.md, "Several parts on each connector": strings of discs hang on the arms, and each kind of pole has its own
 * number of them. @p prefix is that of the attr.join. */
void test_discs(const char *prefix)
{
  std::vector<Station> line = kLine;
  for (size_t i = 0; i < line.size(); i++) {
    line[i].part = i % 2 ? "short" : "long";
  }
  std::vector<Cell> kinds(2);
  kinds[0].key = 1;
  kinds[0].s = "short";
  kinds[0].i = 1;
  kinds[1].key = 2;
  kinds[1].s = "long";
  kinds[1].i = 3;
  DefMaker d = root_def();
  const Assembly a = add_mated_assembly(d, add_stations(d, line));
  const std::string counts = d.add("column.lookup", {{"keys", get_column(d, a.ends, "part")},
                                                     {"from", d.add("cell.rows", {{"items", cell_list(kinds)}})},
                                                     {"key", "s"},
                                                     {"value", "i"}});
  const std::string seats = remove_column(d, a.ends, "next");
  std::string rows = d.add("series.each", {{"parents", seats}, {"counts", counts}});
  rows = d.add("attr.join", {{"items", rows}, {"from", seats}, {"by", "parent"}, {"prefix", prefix}});
  if (*prefix) {
    for (const char *name : {"frame", "mirrored", "connector_of", "connector"}) {
      rows = copy_column(d, rows, (std::string(prefix) + name).c_str(), name);
    }
    rows = remove_column(d, rows, (std::string(prefix) + "frame").c_str());
  }
  const std::string discs = add_instances(d, rows, add_part(d, 4, kInsulatorConnectors));
  const std::string gaps =
      d.add("column.math", {{"a", get_column(d, discs, "number")}, {"number", number(0.125)}, {"op", "mul"}});
  d.out("coll", a.arms);
  d.out("coll", a.ends);
  d.out("coll", add_mate(d, discs, a.arms, "foot", {{"offsets", gaps}, {"offset", number(100)}}));
  /* the same column with its rows in another order */
  d.out("coll", add_mate(d, discs, a.arms, "foot", {{"offsets", d.add("x.turn", {{"items", gaps}})}}));
  d.out("coll", a.poles);
  PlaceBench b({&d});
  b.run_ok();
  const Collection &made = b.coll(2);
  UT_CHECK(is_text(cells_text(*made.find("number")), "int 0 1 2 0 1 2 0 0 0 1 2 0 1 2 0 0"));
  UT_CHECK(is_text(refs_text(made, "attached_to", b.coll(0)), "ref 0 0 0 0 0 0 1 1 2 2 2 2 2 2 3 3"));
  /* series.each's own name for the row that a series was made for */
  UT_CHECK(is_text(refs_text(made, "parent", b.coll(1)), "ref 0 0 0 1 1 1 2 3 4 4 4 5 5 5 6 7"));
  UT_CHECK(is_text(cells_text(*made.find("mate_offset")), "float 0 0.125 0.25 0 0.125 0.25 0 0 0 0.125 0.25 0 0.125 "
                                                          "0.25 0 0"));
  const Placements ends = b.placements(1), discs_now = b.placements(2);
  for (int row = 0; row < made.size(); row++) {
    const int end = b.coll(1).ids()->all().index_of((*made.find("parent")->refs())[row]);
    Frame want = ends.frame(end);
    want.at[2] += 0.125 * double(made.find("number")->whole(row));
    UT_CHECK(is_text(frame_text(discs_now.frame(row)), frame_text(want).c_str()));
  }
  UT_CHECK(frames_text(b.placements(3)) == frames_text(discs_now));
  UT_CHECK(is_text(reports_text({&b.coll(4), &b.coll(0), &made}), ""));
}

void test_offsets_errors()
{
  for (const bool missing : {false, true}) {
    DefMaker d = root_def();
    const Assembly a = add_assembly(d, add_stations(d, kLine));
    const std::string gaps = get_column(d, missing ? add_linked(d, a.arms) : a.arms, missing ? "gap" : "key");
    d.out("coll", add_mate(d, a.arms, a.poles, "base", {{"offsets", gaps}}));
    UT_CHECK(fails(d, missing ? "place.mate: row 3 (id " : "place.mate: offsets is a column of int, not of float"));
    UT_CHECK(!missing || fails(d, ") of items has no value in offsets"));
  }
}

/* ---- Assemblies ---- */

/** tests.md, P3: an assembly of three levels whose parts are attached is mirrored as a whole. */
void test_mirror_assembly()
{
  for (const bool skew : {false, true}) {
    const double most = skew ? 1e-12 : 0;
    DefMaker d = root_def();
    const std::string stations = add_stations(d, skew ? kSkew : kLine);
    const auto add = [&](const std::string &rows) {
      return skew ? add_mated_assembly(d, rows, kSkewPole, kSkewArm, kSkewInsulator) : add_mated_assembly(d, rows);
    };
    const std::string by = d.add("frame.make", {{"at", vector_value(0, 50, 0)}});
    const Assembly a = add(stations), other = add(add_move(d, stations, by, true));
    for (const auto level : {&Assembly::poles, &Assembly::arms, &Assembly::insulators}) {
      d.out("coll", a.*level);
      d.out("coll", add_move(d, a.*level, by, true));
      d.out("coll", other.*level);
    }
    PlaceBench b({&d});
    b.run_ok();
    for (const int level : {0, 3, 6}) {
      const Placements before = b.placements(level), image = b.placements(level + 1);
      UT_CHECK(before.size() == image.size() && before.size() == int(skew ? 2 : 4) * (level == 6 ? 2 : 1));
      for (int row = 0; row < before.size(); row++) {
        UT_CHECK(before.is_mirrored(row) != image.is_mirrored(row));
        for (int i = 0; i < kPoints; i++) {
          double from[3], to[3];
          point_of(before, row, i, from);
          point_of(image, row, i, to);
          const double want[3] = {from[0], 50 - from[1], from[2]};
          UT_CHECK(is_near(to, want, most));
        }
      }
      /* mirrored first and attached then */
      UT_CHECK(same_places(image, b.placements(level + 2), most));
    }
    for (const int moved : {0, 1, 2}) {
      UT_CHECK(is_text(reports_text({&b.coll(moved), &b.coll(3 + moved), &b.coll(6 + moved)}), ""));
    }
  }
}

std::vector<Station> long_line(int from, int to)
{
  std::vector<Station> out;
  for (int i = from; i <= to; i++) {
    out.push_back({i, {i * 10.0, 0, 0}, {1, 0, 0}, {0, 0, 1}, i % 3 == 0});
  }
  return out;
}
/** The three collections, and a choice for each insulator. */
void add_line(DefMaker &d, const std::vector<Station> &stations)
{
  const Assembly a = add_mated_assembly(d, add_stations(d, stations));
  const std::string pick = d.add("random.pick", {{"items", a.insulators}, {"seed", whole(3)}, {"name", "kind"},
                                                 {"choices", choice_list({{"a", 1}, {"b", 1}, {"c", 1}})}});
  d.out("coll", a.poles);
  d.out("coll", a.arms);
  d.out("coll", set_column(d, a.insulators, "pick", pick));
}

/** The same assembly at the depths 1, 2 and 3. */
void test_depths()
{
  DefMaker line = root_def("d1"), site = root_def("d2"), town = root_def("d3"), root = root_def("d4");
  add_line(line, long_line(1, 12));
  for (DefMaker *d : {&site, &town}) {
    for (const std::string &items : d->group(d == &site ? "d1" : "d2", 3)) {
      d->out("coll", items);
    }
  }
  for (const char *label : {"d1", "d2", "d3"}) {
    for (const std::string &items : root.group(label, 3)) {
      root.out("coll", items);
    }
  }
  PlaceBench b({&line, &site, &town, &root});
  b.run_ok();
  for (int i = 3; i < 9; i++) {
    const Collection &one = b.coll(i % 3), &other = b.coll(i);
    UT_CHECK(one.ids()->hash() != other.ids()->hash() && one.draw_keys()->hash() == other.draw_keys()->hash());
    UT_CHECK(one.find("frame")->hash() == other.find("frame")->hash());
    UT_CHECK(i % 3 != 2 || one.find("pick")->hash() == other.find("pick")->hash());
  }
  /* each part is attached to the parent in its own copy */
  for (int i = 0; i < 9; i += 3) {
    UT_CHECK(is_text(reports_text({&b.coll(i), &b.coll(i + 1), &b.coll(i + 2)}), ""));
  }
  UT_CHECK(is_text(refs_text(b.coll(7), "attached_to", b.coll(6)), "ref 0 1 2 3 4 5 6 7 8 9 10 11"));
}

/** A station in front changes nothing for the others. */
void test_new_row()
{
  DefMaker few = root_def(), more = root_def();
  add_line(few, long_line(2, 6));
  add_line(more, long_line(1, 6));
  PlaceBench a({&few}), b({&more});
  a.run_ok();
  b.run_ok();
  for (int i = 0; i < 3; i++) {
    const Collection &before = a.coll(i), &after = b.coll(i);
    const int shift = after.size() - before.size();
    UT_CHECK(shift == (i == 2 ? 2 : 1));
    for (int row = 0; row < before.size(); row++) {
      UT_CHECK((*before.ids())[row] == (*after.ids())[row + shift]);
      UT_CHECK((*before.draw_keys())[row] == (*after.draw_keys())[row + shift]);
      UT_CHECK(frame_text(b.placements(i).frame(row + shift)) == frame_text(a.placements(i).frame(row)));
      UT_CHECK(i != 2 || before.find("pick")->text(row) == after.find("pick")->text(row + shift));
    }
  }
}

void test_table()
{
  const OpTable &t = placement_table();
  const TypeDef &type = *t.type(t.find_type(kMateType));
  UT_CHECK(type.kind == TypeKind::Enum && type.items.size() == 1 && view(type.items[0]) == "fastened");
  const ParamDef &param = t.op(t.find_op("place.mate"))->params[0];
  UT_CHECK(view(param.name) == "type" && param.structural);
}

void print_times()
{
  constexpr int kRows = 100'000;
  for (const bool each : {false, true}) {
    OpTimer timer("place.mate");
    DefMaker d(timer.table(), "d1");
    const std::string poles = add_instances(d, add_many_frames(d, kRows), add_part(d, 1, kPoleConnectors));
    const std::string arms = add_instances(d, add_connectors(d, poles, "seat"), add_part(d, 2, kArmConnectors));
    std::map<std::string, From> given = {
        {"items", arms}, {"parents", poles}, {"connector", text_value("base")}, {"type", "fastened"}};
    if (each) {
      given.emplace("offsets", d.add("column.math", {{"a", get_column(d, arms, "number")},
                                                     {"number", number(0.125)},
                                                     {"op", "mul"}}));
    }
    const std::string made = d.add("timed", given);
    d.out("coll", made);
    timer.print(d, made, each ? "offsets" : "offset");
  }
}

} // namespace

int main(int argc, char **argv)
{
  if (argc == 2 && !strcmp(argv[1], "--measure")) {
    print_times();
    return ut_test_end();
  }
  test_columns();
  test_all_mirrors();
  test_not_mirrored();
  test_again();
  test_order();
  test_parent_errors();
  test_connector_errors();
  test_column_errors();
  test_too_far();
  test_discs("");
  test_discs("s_");
  test_offsets_errors();
  test_mirror_assembly();
  test_depths();
  test_new_row();
  test_table();
  return ut_test_end();
}
