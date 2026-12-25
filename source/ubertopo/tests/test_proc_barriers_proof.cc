/* What docs/plans/2026-12-24-barriers-and-power-lines/proof.md promises, P1 to P9, on the graphs of
 * data/proc/power_line.*, barriers.* and joined_pole.*, without coredcc. test_dcc_proc_barriers makes the same graphs
 * in documents.
 *
 *   test_proc_barriers_proof                all tests
 *   test_proc_barriers_proof --dump FOLDER  writes the scenes as JSON, for pictures
 *   test_proc_barriers_proof --times        measures; nothing is compared with a limit
 *   test_proc_barriers_proof --hashes       prints the hashes that every compiler has to give, after a change */

#include "support/proc_barriers_proof.h"
#include "support/proc_run_times.h"
#include "support/proc_scene_dump.h"
#include "support/proc_sizes.h"

#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

using Kind = ValueSlot::Kind;

/* Of output_hashes(). Every compiler has to give these bits. */
struct Pinned {
  const char *name, *hash;
};
constexpr Pinned kPinned[] = {{"power_line", "320cfce09c5aa39374b1edccfa5b6682"},
                              {"barriers", "2652d13e0cd80df2d86e6e111e6a250e"},
                              {"joined_pole", "6a15f1175e2cc74de153da8a669d925f"}};

std::string text_hash(const std::string &text)
{
  return hash_text(ident::derive(ident::tag::TestOnly, std::string_view(text)));
}

/* One of the graphs with the values of its file. */
struct Site : Bench {
  std::string name, root;

  explicit Site(const std::string &graph, const OpTable &ops = product_table(), const std::string &changed = "")
      : name(graph)
  {
    table = &ops;
    options.tier = RunTier::Strict;
    const std::string text = read_file(name + ".graph.txt");
    use(text);
    Error error;
    if (!read_values(read_file(name + ".values.txt"), program, *table, layout, hash_graph_text(text), Limits(), values,
                     error))
    {
      fprintf(stderr, "%s\n", error.describe().c_str());
      UT_CHECK(false);
      exit(1);
    }
    root = view(program.defs[program.root].label);
  }
  /* Another value for an input of a node in the root. */
  Site &give(int input, Value v, int64_t node = kGroupNode)
  {
    set(root.c_str(), node, std::move(v), Kind::Input, input);
    return *this;
  }
  Site &path(const PathPoints &points, int64_t node = kPathNode)
  {
    set(root.c_str(), node, waypoint_list(points, *table));
    return *this;
  }
  Site &spacing(double v)
  {
    return give(kSpacingInput, number(v), kStationsNode);
  }
  /* 0 is flat ground. */
  Site &rise(double v)
  {
    return give(kRiseInput, number(v), kHillsNode);
  }
  const Collection &rows(int output) const
  {
    return static_cast<const Collection &>(*r.outputs[output].object());
  }
};

const PathPoints kLinePath = {{"a", 0, 0}, {"b", 72, 21}, {"c", 132, 66}, {"d", 204, 87}, {"e", 264, 42}};
const PathPoints kFencePath = {
    {"a", 0, 0, 0}, {"b", 24, 0, 0.6}, {"c", 30, 14, 1.5}, {"d", 12, 22, 1.8}, {"e", -4, 12, 0.6}};
PathPoints fence_with_c_at(double x, double y)
{
  PathPoints points = kFencePath;
  points[2].x = x;
  points[2].y = y;
  return points;
}

Placements placed(const Collection &items)
{
  Placements p;
  string why;
  if (!read_placements(items, "items", PlacementRows::Instances, p, why)) {
    fprintf(stderr, "%s\n", why.c_str());
    UT_CHECK(false);
    exit(1);
  }
  return p;
}
const Body &body_in(const Collection &items, int row = 0)
{
  return static_cast<const Body &>(*placed(items).prototype(row).content().object());
}
bool same_frame(const Frame &a, const Frame &b)
{
  return std::equal(a.at, a.at + 3, b.at) && std::equal(a.turn, a.turn + 4, b.turn);
}
std::map<PersistentId, int> by_id(const Collection &items)
{
  std::map<PersistentId, int> out;
  for (int i = 0; i < items.size(); i++) {
    out.emplace((*items.ids())[i], i);
  }
  return out;
}

/* ---- P1 ---- */

/* The texts run without coredcc and give the results of the documents. test_dcc_proc_barriers has the other half. */
void test_p1()
{
  for (const Pinned &want : kPinned) {
    Site s(want.name);
    const std::string graph = read_file(s.name + ".graph.txt");
    UT_CHECK(view(write_graph(s.program, *s.table, s.layout).text) == graph);
    UT_CHECK(view(write_values(s.program, *s.table, s.layout, s.values, hash_graph_text(graph))) ==
             read_file(s.name + ".values.txt"));
    s.run_ok();
    const std::string hashes = output_hashes(s.r);
    UT_CHECK(is_text(hashes, read_file(s.name + ".expected.txt").c_str()));
    UT_CHECK(is_text(text_hash(hashes), want.hash));
    s.run_ok();
    UT_CHECK(s.r.stats.op_runs == 0);
  }
  Site line("power_line"), barriers("barriers"), joined("joined_pole");
  line.run_ok();
  UT_CHECK(line.rows(kStationRows).size() == 9 && line.rows(kPoleRows).size() == 9 && line.rows(kArmRows).size() == 9);
  UT_CHECK(line.rows(kInsulatorRows).size() == 27 && line.rows(kConductorRows).size() == 24);
  UT_CHECK(line.rows(kEarthRows).size() == 8);
  barriers.run_ok();
  printf("  P1: %d posts and %d signs\n", barriers.rows(kPostRows).size(), barriers.rows(kMarkerRows).size());
  UT_CHECK(barriers.rows(kPostRows).size() == 39 && barriers.rows(kMarkerRows).size() == 4);
  joined.run_ok();
  UT_CHECK(joined.rows(kJoinedPoleRows).size() == 9 && joined.rows(kJoinedConductorRows).size() == 24);
}

/* ---- P2 ---- */

/* Another corner at the end changes no id. Only what stands at the old end turns, and what leads there. */
void test_p2()
{
  for (const char *name : {"power_line", "joined_pole"}) {
    Site s(name);
    s.run_ok();
    const RunResult before = s.r;
    PathPoints longer = kLinePath;
    longer.push_back({"f", 330, 60});
    s.path(longer).run_ok();
    const int outputs = s.name == "power_line" ? 6 : 4;
    for (int output = 0; output < outputs; output++) {
      const Collection &old = static_cast<const Collection &>(*before.outputs[output].object());
      const Collection &now = s.rows(output);
      const std::map<PersistentId, int> at = by_id(now);
      const int stations = 9, per_station = old.size() / (old.size() % stations == 0 ? stations : stations - 1);
      int moved = 0;
      for (int row = 0; row < old.size(); row++) {
        const auto found = at.find((*old.ids())[row]);
        UT_CHECK(found != at.end() && (*old.draw_keys())[row] == (*now.draw_keys())[found->second]);
        if (found != at.end()) {
          const bool same = same_frame(station_frame(old, row), station_frame(now, found->second));
          moved += !same;
          UT_CHECK(same || row >= old.size() - per_station);
        }
        if (old.find("material")) {
          UT_CHECK(old.find("material")->text(row) == now.find("material")->text(found->second));
        }
      }
      UT_CHECK(now.size() > old.size() && moved <= per_station);
    }
  }
}

/* ---- P3 ---- */

/* The key of the corner at which the run of each post starts. */
std::vector<std::string> runs_of(const Collection &posts)
{
  std::vector<std::string> out;
  for (int row = 0; row < posts.size(); row++) {
    const std::string corner(posts.find("corner")->text(row));
    out.push_back(corner.empty() ? out.back() : corner);
  }
  return out;
}

/* Moving the corner c: b to c and c to d change. The posts at b and d only turn. */
void test_p3()
{
  Site s("barriers");
  s.run_ok();
  const RunResult before = s.r;
  const Collection &old = static_cast<const Collection &>(*before.outputs[kPostRows].object());
  const std::vector<std::string> runs = runs_of(old);
  for (const auto &[x, y] : {std::pair(30.6, 14.8), std::pair(36.0, 17.0)}) {
    s.path(fence_with_c_at(x, y)).run_ok();
    const Collection &now = s.rows(kPostRows);
    UT_CHECK(x == 30.6 ? now.size() == old.size() : now.size() > old.size());
    const std::map<PersistentId, int> at = by_id(now);
    int kept = 0, others = 0;
    for (int row = 0; row < old.size(); row++) {
      const auto found = at.find((*old.ids())[row]);
      UT_CHECK(found != at.end());
      if (found == at.end()) {
        continue;
      }
      const Frame a = station_frame(old, row), b = station_frame(now, found->second);
      const std::string corner(old.find("corner")->text(row));
      if (runs[size_t(row)] == "b" || runs[size_t(row)] == "c" || corner == "d") {
        UT_CHECK(!same_frame(a, b));
        UT_CHECK((corner == "b" || corner == "d") == std::equal(a.at, a.at + 3, b.at));
        others++;
      }
      else {
        UT_CHECK(same_frame(a, b));
        kept++;
      }
    }
    UT_CHECK(others == 1 + 7 + 8 && kept == old.size() - others);

    /* the sheet: a face for each run, of which two change */
    const Body &sheet = body_in(static_cast<const Collection &>(*before.outputs[kFenceRows].object()));
    const BodyFacts then(sheet), after(body_in(s.rows(kFenceRows)));
    int changed = 0;
    UT_CHECK(then.faces.size() == 5 && after.faces.size() == 5);
    for (const auto &[id, face] : then.faces) {
      UT_CHECK(after.faces.count(id) == 1);
      changed += after.faces.count(id) && !(after.faces.at(id) == face);
    }
    UT_CHECK(changed == 2);
  }
}

/* ---- P4 ---- */

using Ends = std::array<std::array<double, 3>, 2>;

/* Where the wires of a table should start and end: for each row with a `next`, the connectors of the kind @p kind. */
std::vector<Ends> wanted_ends(const Collection &items, const char *kind)
{
  const Placements p = placed(items);
  const std::map<PersistentId, int> at = by_id(items);
  const Cells &next = *items.find("next");
  const auto where = [&](int row, const Connector &c) {
    std::array<double, 3> out;
    p.matrix(row).point(c.frame.at, out.data());
    return out;
  };
  std::vector<Ends> out;
  for (int row = 0; row < items.size(); row++) {
    const PersistentId to = (*next.refs())[row];
    if (to == PersistentId()) {
      continue;
    }
    for (const Connector &c : p.prototype(row).connectors()) {
      if (view(c.kind) == kind) {
        const int other = at.at(to);
        out.push_back({where(row, c), where(other, *p.prototype(other).find(view(c.name)))});
      }
    }
  }
  return out;
}
std::vector<Ends> ends_of(const Collection &wires)
{
  const Placements p = placed(wires);
  std::vector<Ends> out;
  for (int row = 0; row < wires.size(); row++) {
    const WireShape wire(body_in(wires, row));
    Ends ends;
    for (int end = 0; end < 2; end++) {
      p.matrix(row).point(wire.ends[end], ends[size_t(end)].data());
    }
    out.push_back(ends);
  }
  return out;
}
/* The largest distance in one axis. */
double miss(const std::vector<Ends> &a, const std::vector<Ends> &b)
{
  UT_CHECK(a.size() == b.size() && a.size() > 0);
  double most = 0;
  for (size_t i = 0; i < a.size() && i < b.size(); i++) {
    for (int end = 0; end < 2; end++) {
      for (int c = 0; c < 3; c++) {
        most = std::max(most, std::fabs(a[i][size_t(end)][size_t(c)] - b[i][size_t(end)][size_t(c)]));
      }
    }
  }
  return most;
}

/* Each wire ends on the connectors of its two poles, and the line of joined poles has its wires at the same places. */
void test_p4()
{
  double most = 0;
  for (const double rise : {0.0, 3.0}) {
    for (const double spacing : {40.0, 27.3, 11.0}) {
      Site line("power_line"), joined("joined_pole");
      line.rise(rise).spacing(spacing).run_ok();
      joined.rise(rise).spacing(spacing).run_ok();
      const std::vector<Ends> conductors = ends_of(line.rows(kConductorRows));
      const double misses[] = {
          miss(conductors, wanted_ends(line.rows(kInsulatorRows), "conductor")),
          miss(ends_of(line.rows(kEarthRows)), wanted_ends(line.rows(kPoleRows), "earth")),
          miss(ends_of(joined.rows(kJoinedConductorRows)), wanted_ends(joined.rows(kJoinedPoleRows), "conductor")),
          miss(ends_of(joined.rows(kJoinedEarthRows)), wanted_ends(joined.rows(kJoinedPoleRows), "earth"))};
      for (const double m : misses) {
        most = std::max(most, m);
      }
      UT_CHECK(miss(conductors, ends_of(joined.rows(kJoinedConductorRows))) <= 2 * shape::kStep);
    }
  }
  printf("  P4: a wire ends at most %.3f mm from its connector in one axis; a step is %.3f mm\n", most * 1000,
         shape::kStep * 1000);
  UT_CHECK(most <= shape::kStep);
}

/* ---- P5 ---- */

/* How many prototypes the wires have. Two wires have the same one exactly if their spans and rises are equal. */
int shared_prototypes(const Collection &wires)
{
  const Placements p = placed(wires);
  std::map<std::pair<int64_t, int64_t>, const Prototype *> by_span;
  std::set<const Prototype *> all;
  for (int row = 0; row < wires.size(); row++) {
    const WireShape wire(body_in(wires, row));
    const std::pair<int64_t, int64_t> span = {shape::to_steps(wire.ends[1][0]), shape::to_steps(wire.ends[1][2])};
    const Prototype *own = &p.prototype(row);
    UT_CHECK(by_span.emplace(span, own).first->second == own);
    all.insert(own);
  }
  UT_CHECK(all.size() == by_span.size());
  return int(all.size());
}
void test_p5()
{
  /* straight lines in many directions: 26 poles, one kind of conductor and one of earth wire */
  for (const auto &[c, s] : {std::pair(1.0, 0.0), std::pair(0.6, 0.8), std::pair(-5 / 13.0, 12 / 13.0),
                             std::pair(20 / 29.0, -21 / 29.0), std::pair(-35 / 37.0, -12 / 37.0), std::pair(0.0, 1.0)})
  {
    Site line("power_line");
    line.rise(0).path({{"a", 3, 4}, {"b", 3 + 1000 * c, 4 + 1000 * s}}).run_ok();
    UT_CHECK(line.rows(kConductorRows).size() == 75 && shared_prototypes(line.rows(kConductorRows)) == 1);
    UT_CHECK(line.rows(kEarthRows).size() == 25 && shared_prototypes(line.rows(kEarthRows)) == 1);
  }
  /* four runs of 75 m with six spans each: at a corner the arms are turned, so that the outer wires have other spans */
  Site line("power_line");
  line.rise(0).spacing(12.5).run_ok();
  const int conductors = shared_prototypes(line.rows(kConductorRows)), earth = shared_prototypes(line.rows(kEarthRows));
  UT_CHECK(line.rows(kConductorRows).size() == 72 && earth == 1);
  line.rise(3).run_ok();
  const int uneven = shared_prototypes(line.rows(kConductorRows));
  printf("  P5: 72 conductors have %d prototypes on flat ground and %d on uneven ground\n", conductors, uneven);
  UT_CHECK(conductors <= 10 && uneven > 24);
}

/* ---- P6 ---- */

/* A joined pole is one valid body, and has a region for each part. The faces keep their classes and materials. */
void test_p6()
{
  const std::map<std::string, std::string> materials = {{"foot", "wood"}, {"pole", "wood"}, {"top", "wood"},
                                                        {"arm", "steel"}, {"cap", "steel"}, {"insulator", "porcelain"}};
  for (const bool cap : {true, false}) {
    Site s("joined_pole");
    s.give(kJoinedCap, flag_value(cap)).run_ok();
    const Collection &poles = s.rows(kJoinedPoleRows);
    UT_CHECK(poles.find(kPrototypeColumn)->prototypes().size() == 1);
    const Body &body = body_in(poles);
    UT_CHECK(topo::validate(body.k, topo::ValidateLevel::Global).ok());
    const BodyFacts facts(body);
    std::set<std::string> classes;
    for (const auto &[id, face] : facts.faces) {
      const auto want = materials.find(face.name);
      UT_CHECK(want != materials.end() && want->second == face.material);
      classes.insert(face.name);
    }
    UT_CHECK(classes.size() == (cap ? 6 : 5)); /* the cap covers the whole top of the pole */
    UT_CHECK(facts.equal_draw_keys() == 0);
    /* the pole, the arm on both sides of it, three insulators and the cap */
    UT_CHECK(facts.spaces.size() == (cap ? 7 : 6));
    printf("  P6: %d faces, of which %d are bent, in %d solids\n", int(facts.faces.size()),
           int(s.r.outputs[kJoinedPoleBent].value().i), int(facts.spaces.size()));
  }
}

/* ---- P7 ---- */

/* A column of the faces that a graph has added: every value in it, once. */
std::set<double> column_values(const Body &body, const char *name)
{
  BodyParts parts;
  UT_CHECK(shape::parts_of(body, parts));
  std::set<double> out;
  for (const BodyParts::Column &c : parts.columns) {
    for (int i = 0; view(c.name) == name && i < c.cells->size(); i++) {
      out.insert(c.cells->number(i));
    }
  }
  return out;
}
/* The porosity comes through body.set_columns, the join, and saving and loading. test_dcc_proc_barriers saves and loads
 * the document. */
void test_p7()
{
  Site s("barriers");
  for (const double porosity : {kFencePorosity, 0.35}) {
    s.give(kPorosity, number(porosity)).run_ok();
    const SavedForm form(shape::kBodyType, product_table());
    for (const int output : {kFenceRows, kJoinedRows}) {
      const Body &body = body_in(s.rows(output));
      const std::set<double> want = output == kFenceRows ? std::set<double>{porosity} : std::set<double>{0, porosity};
      UT_CHECK(column_values(body, "porosity") == want);
      string why;
      const ObjectPtr again = form.read(form.bytes(body), why);
      UT_CHECK(again && form.hash(*again) == form.hash(body));
      UT_CHECK(again && column_values(static_cast<const Body &>(*again), "porosity") == want);
    }
  }
}

/* ---- P8 ---- */

/* The whole graph as a group, used by the root and by a group in the root, with one set of values. */
Bench two_depths(const Site &file)
{
  std::string text = read_file(file.name + ".graph.txt");
  const std::string own = " " + file.root + " ", root = "def" + own + "root\n";
  const size_t from = text.find(root);
  UT_CHECK(from != std::string::npos && text.substr(text.size() - 4) == "end\n");
  const int number = std::stoi(file.root.substr(1));
  const auto label = [&](int more) { return "d" + std::to_string(number + more); };
  std::string outs, results[2];
  int count = 0;
  for (size_t at = text.find("  out ", from); at != std::string::npos; at = text.find("  out ", at + 1)) {
    const size_t space = text.find(' ', at + 6), end = text.find('\n', at);
    const std::string rest = text.substr(space, end - space) + "\n";
    count++;
    outs += "  out " + std::to_string(count) + rest;
  }
  std::string root_outs;
  for (int copy = 0, out = 0; copy < 2; copy++) {
    size_t at = 0;
    for (int i = 1; i <= count; i++) {
      const size_t space = outs.find(' ', at + 6), end = outs.find('\n', at);
      root_outs += "  out " + std::to_string(++out) + outs.substr(space, end - space) + "\n";
      results[0] += copy == 0 ? "  result " + std::to_string(i) + " = 101 " + std::to_string(i) + "\n" : "";
      results[1] +=
          "  result " + std::to_string(out) + " = " + std::to_string(101 + copy) + " " + std::to_string(i) + "\n";
      at = end + 1;
    }
  }
  text.replace(from, root.size(), "def" + own + "group\n");
  text.resize(text.size() - 4);
  text +=
      "def " + label(1) + " group\n" + outs + "  node 101 group" + own.substr(0, own.size() - 1) + "\n" + results[0];
  text += "def " + label(2) + " root\n" + root_outs + "  node 101 group" + own.substr(0, own.size() - 1) +
          "\n  node 102 group " + label(1) + "\n" + results[1] + "end\n";
  Bench b;
  b.table = file.table;
  b.options.tier = RunTier::Strict;
  b.use(text);
  for (int d : file.layout.order) {
    Vector<ValueSlot> slots;
    value_slots(file.program, *file.table, d, slots);
    for (size_t i = 0; i < slots.size(); i++) {
      b.set(file.program.defs[d].label.c_str(), file.program.defs[d].nodes[slots[i].at].id, file.values.defs[d][i],
            slots[i].kind, slots[i].key);
    }
  }
  return b;
}

/* A group at two depths draws the same random choices: here the materials of the poles. Its ids differ. */
void test_p8()
{
  std::set<std::string> seen;
  for (const int64_t seed : {1, 2, 3}) {
    Site s("power_line");
    Bench b = two_depths(s.give(kPoleSeed, whole(seed)).spacing(20));
    b.run_ok();
    const int count = int(b.r.outputs.size()) / 2;
    const auto rows = [&](int output) -> const Collection & {
      return static_cast<const Collection &>(*b.r.outputs[output].object());
    };
    UT_CHECK(count == 6);
    for (int i = 0; i < count; i++) {
      const Collection &a = rows(i), &c = rows(count + i);
      UT_CHECK(a.size() == c.size() && a.draw_keys()->hash() == c.draw_keys()->hash());
      const std::map<PersistentId, int> ids = by_id(a);
      for (int row = 0; row < c.size(); row++) {
        UT_CHECK(ids.count((*c.ids())[row]) == 0 && same_frame(station_frame(a, row), station_frame(c, row)));
      }
    }
    const std::string kinds = cells_text(*rows(kPoleRows).find("material"));
    UT_CHECK(kinds == cells_text(*rows(count + kPoleRows).find("material")));
    UT_CHECK(kinds.find("wood") != std::string::npos && kinds.find("concrete") != std::string::npos);
    UT_CHECK(seen.insert(kinds).second);
  }
}

/* ---- P9 ---- */

/* Fence, posts and wall in one body pass the full check, also with other values. */
void test_p9()
{
  const auto check = [](Site &s, const char *what) {
    s.run_ok();
    const Collection &joined = s.rows(kJoinedRows);
    const Body &body = body_in(joined);
    UT_CHECK(topo::validate(body.k, topo::ValidateLevel::Global).ok());
    const BodyFacts facts(body);
    std::set<std::string> materials;
    for (const auto &[id, face] : facts.faces) {
      materials.insert(face.material);
    }
    UT_CHECK(materials.count("mesh") && materials.count("steel") && materials.count("concrete"));
    /* the wall is one solid and each post at least one */
    UT_CHECK(int(facts.spaces.size()) >= s.rows(kPostRows).size() + 1);
    printf("  P9: %-26s %4d faces, %3d solids, %d bent\n", what, int(facts.faces.size()), int(facts.spaces.size()),
           int(s.r.outputs[kJoinedBent].value().i));
  };
  Site s("barriers");
  check(s, "as in the file");
  check(s.give(kCoping, flag_value(false), kWallNode), "without a coping");
  check(s.give(kCoping, flag_value(true), kWallNode).give(0, flag_value(true), kWallSwitchNode),
        "with a straight wall");
  check(s.path(fence_with_c_at(30.6, 14.8)), "with a moved corner");
  check(s.give(kPostSpacing, number(1.1)).give(kPostRadius, number(0.06)), "with more posts");
}

/* ---- What can go wrong ---- */

/* The errors that people get from inputs that don't fit. The guide docs/design/procedural-barriers.md lists them. */
void test_wrong_inputs()
{
  const PathPoints crossing = {{"a", 0, 0}, {"b", 30, 0}, {"c", 30, 20}, {"d", 5, -10}, {"e", -10, -10}};
  PathPoints twice = kLinePath;
  twice[2].key = "b";
  const struct {
    const char *graph;
    std::function<void(Site &)> change;
    const char *part;
  } wrong[] = {
      {"power_line", [](Site &s) { s.spacing(0); }, "curve.stations: "},
      {"power_line", [&](Site &s) { s.path(twice); }, "entries 1 and 2 have the key \"b\""},
      {"power_line", [](Site &s) { s.path({{"a", 0, 0}, {"b", 50, 0}, {"c", 10, 0}}); }, "curve.stations: "},
      {"power_line", [](Site &s) { s.give(kSag, number(0)); }, "wire.span: "},
      {"power_line", [](Site &s) { s.give(kSag, number(50)); }, "wire.span: "},
      {"power_line", [](Site &s) { s.give(kPoleHeight, number(0)); }, "section.make: "},
      {"power_line", [](Site &s) { s.give(kPoleRadius, number(0.001)); }, "section.make: "},
      {"power_line", [](Site &s) { s.give(kPoleSegments, whole(2)); }, "revolve: "},
      {"power_line", [](Site &s) { s.give(kOtherShare, number(-1)); }, "random.pick: "},
      {"power_line", [](Site &s) { s.give(kArmWidth, number(0)); }, "profile.make: "},
      {"barriers", [&](Site &s) { s.path(crossing); }, "sweep: "},
      {"barriers", [](Site &s) { s.path(fence_with_c_at(24, 0.005)); }, "curve.polyline: "},
      {"barriers", [](Site &s) { s.give(kThickness, number(0.4), kWallNode); }, "section.make: "},
      {"barriers", [](Site &s) { s.give(kWallHeight, number(-1), kWallNode); }, "section.make: "},
      {"barriers", [](Site &s) { s.path({{"p", 24, 8}, {"q", 40, 5}, {"r", 25, 7.5}}, kWallPathNode); }, "sweep: "},
      {"joined_pole", [](Site &s) { s.give(kJoinedArmMaterial, text_value("")).give(kJoinedOfSpan, number(1)); },
       "wire.span: "},
  };
  for (const auto &w : wrong) {
    Site s(w.graph);
    w.change(s);
    UT_CHECK(s.fails(ErrorCode::OpFailed, w.part));
    printf("  %s\n", s.r.error.describe().c_str());
  }
}

/* What the cache says it takes is close to what it takes. */
void test_size()
{
  for (const Pinned &p : kPinned) {
    Site s(p.name);
    s.run_ok();
    UT_CHECK(good_size(p.name, measure(s)));
  }
}

/* ---- By hand ---- */

bool dump(const std::string &folder)
{
  const auto write = [&](Site &s, const char *file, const std::vector<int> &outputs) {
    s.run_ok();
    SceneJson scene;
    for (const int output : outputs) {
      scene.add(s.rows(output));
    }
    return scene.write(folder + "/" + file + ".json");
  };
  /* 9 spans of 29.6 m to 37.5 m with two corners between the ends */
  const PathPoints path = {{"a", 0, 0}, {"b", 105, 36}, {"c", 210, 0}, {"d", 294, 28.8}};
  Site line("power_line"), joined("joined_pole"), barriers("barriers");
  return write(line.path(path), "power_line", {kPoleRows, kArmRows, kInsulatorRows, kConductorRows, kEarthRows}) &&
         write(joined.path(path), "power_line_joined", {kJoinedPoleRows, kJoinedConductorRows, kJoinedEarthRows}) &&
         write(barriers, "barriers", {kFenceRows, kPostRows, kWallRows, kMarkerRows}) &&
         write(barriers.path(fence_with_c_at(36, 17)), "barriers_moved",
               {kFenceRows, kPostRows, kWallRows, kMarkerRows});
}

/* A straight line along x with a pole every 40 m. With @p corners there is a waypoint at each pole. */
PathPoints straight(int poles, bool corners, double moved = 0)
{
  PathPoints out;
  for (int i = 0; i < poles; i += corners ? 1 : poles - 1) {
    out.push_back({"p" + std::to_string(i), i * 40.0, i == poles / 2 ? moved : 0});
  }
  return out;
}
/* The poles hardly differ in height, but no two spans do so equally. */
constexpr double kUneven = 3e-6;

void print_times()
{
  for (const int poles : {100, 1000}) {
    for (const char *name : {"power_line", "joined_pole"}) {
      for (const bool flat : {true, false}) {
        Site s(name, timed_table());
        s.options.tier = RunTier::Fast;
        s.rise(flat ? 0 : kUneven).path(straight(poles, false)).run_ok();
        const bool joined = s.name == "joined_pole";
        const int sag = joined ? int(kJoinedSag) : int(kSag), rounds = poles == 100 ? 21 : 9;
        UT_CHECK(s.rows(joined ? int(kJoinedPoleRows) : int(kPoleRows)).size() == poles);
        printf("%s, %d poles on %s ground, %d wires\n", name, poles, flat ? "flat" : "uneven",
               s.rows(joined ? int(kJoinedConductorRows) : int(kConductorRows)).size() + poles - 1);
        const auto clear = [&](int) {
          s.cache.clear();
          s.state = State();
        };
        /* The cache has only the run before, so that no round finds the result of an earlier one. */
        const auto change = [&](const char *what, auto &&from, auto &&to) {
          print_run(what, s, rounds, [&](int i) {
            clear(i);
            from();
            s.run_ok();
            to();
          });
          from();
        };
        print_run("a first run", s, rounds, clear);
        print_run("nothing changed", s, 101, [](int) {});
        change("another sag", [&] { s.give(sag, number(1.2)); }, [&] { s.give(sag, number(1.4)); });
        change("another spacing", [&] { s.spacing(40); }, [&] { s.spacing(39); });
        change("one pole moved", [&] { s.path(straight(poles, true)); }, [&] { s.path(straight(poles, true, 3)); });
        s.path(straight(poles, false));
        clear(0);
        s.run_ok();
        print("the cache after a first run", measure(s));
      }
    }
  }
}

} // namespace

int main(int argc, char **argv)
{
  if (argc == 3 && !strcmp(argv[1], "--dump")) {
    UT_CHECK(dump(argv[2]));
    return ut_test_end();
  }
  if (argc == 2 && !strcmp(argv[1], "--times")) {
    print_times();
    return ut_test_end();
  }
  if (argc == 2 && !strcmp(argv[1], "--hashes")) {
    for (const Pinned &p : kPinned) {
      Site s(p.name);
      s.run_ok();
      printf("%s %s\n", p.name, text_hash(output_hashes(s.r)).c_str());
    }
    return ut_test_end();
  }
  test_p1();
  test_p2();
  test_p3();
  test_p4();
  test_p5();
  test_p6();
  test_p7();
  test_p8();
  test_p9();
  test_wrong_inputs();
  test_size();
  return ut_test_end();
}
