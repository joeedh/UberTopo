/* Placements in documents: the tests' bodies as prototypes, and the types `frame`, `proto` and `connector` as sockets
 * (docs/plans/2026-12-24-placement-record/tests.md, "Test bodies and the bridge"). What the ops on placements do is in
 * test_proc_placements.cc, test_proc_mate.cc, test_proc_turn.cc and test_proc_assembly.cc, without coredcc.
 * tests/support/proc/placement_ops.h has the tests' own ops.
 *
 * Also the proof graph of docs/plans/2026-12-24-placement-record/proof.md. test_proc_placement_proof runs the same
 * graph from tests/data/proc/placement.*, without coredcc, and has to agree with the same hashes.
 *
 *   test_dcc_proc_placement              all tests
 *   test_dcc_proc_placement --write DIR  writes placement.graph.txt, placement.values.txt and placement.expected.txt */

#include "proc_generators.h"
#include "proc_placement_proof.h"

#include "ubertopo/proc/run.h"

#include <cmath>
#include <cstring>

namespace {

using ubertopo::test::cells_text, ubertopo::test::is_text;

/* A body of four triangles with the volume 1. Triangles stay flat in every turn. */
void wedge(proc::OpCall &call)
{
  spike::BodyArrays a;
  for (const double x : {0, 0, 0, 1, 0, 0, 0, 2, 0, 0, 0, 3}) {
    a.mesh.positions.append(x);
  }
  for (const uint32_t v : {0, 2, 1, 0, 1, 3, 0, 3, 2, 1, 2, 3}) {
    a.mesh.loops.append(v);
  }
  for (int i = 0; i < 4; i++) {
    a.vert_ids.append(call.make_id("vert", i));
    a.face_ids.append(call.make_id("face", i));
    a.mesh.loop_sizes.append(3);
    a.mesh.face_loops.append(1);
  }
  spike::Body out;
  proc::string why;
  if (!spike::build_body(a, out.k, why)) {
    return call.fail(std::move(why));
  }
  call.give(0, proc::make_object(std::move(out)));
}

proc::OpTable placement_table()
{
  proc::OpTable t;
  proc::string why;
  spike::SpikeTypes types;
  auto check = [&](bool good) {
    if (!good) {
      fprintf(stderr, "%s\n", why.c_str());
      UT_CHECK(false);
    }
  };
  check(proc::add_number_ops(t, why) && proc::add_compare_op(t, why) && proc::add_collection_ops(t, why));
  check(spike::add_spike_ops(t, types, why) && spike::add_body_placements(t, types.body, why));
  check(proc::add_prototypes(t, types.points, why) >= 0 && spike::add_test_stations(t, why));
  check(spike::add_op(t, "test.wedge", {}, {{"body", types.body}}, wedge, why));
  /* where something stands, for tests that need frames of all kinds */
  proc::ListDef stand;
  stand.name = "stand";
  stand.key = "name";
  const std::pair<const char *, proc::TypeId> fields[] = {
      {"name", proc::kString}, {"part", proc::kString}, {"at", proc::kVec3},
      {"x", proc::kVec3},      {"z", proc::kVec3},      {"mirrored", proc::kBool}};
  for (const auto &[name, type] : fields) {
    stand.fields.append(proc::FieldDef{name, type, proc::Value()});
  }
  const proc::TypeId list = t.add_list(stand, why);
  check(list >= 0 && proc::add_list_rows(t, list, why) >= 0);
  return t;
}

/* Everything that the table needs apart from the types `frame`, `proto` and `connector`. */
cd::Status register_others(cd::Runtime &rt)
{
  CDCC_TRY(register_spike(rt));
  return dcc::add_proc_payloads<"coll", "column", "choice", "column_name", "stand">(rt);
}
cd::Status register_placements(cd::Runtime &rt)
{
  CDCC_TRY(register_others(rt));
  return dcc::add_proc_payloads<"frame", "proto", "connector">(rt);
}

struct PlacementDoc : Doc {
  PlacementDoc() : Doc(placement_table(), path_snapshots(), register_placements) {}
};

/* The strict run of a document's graph. */
struct Run {
  proc::Cache cache;
  proc::RunResult r;

  bool run(const Doc &d, const Graph &root)
  {
    dcc::ProcBridge bridge(d.lib, d.table, d.snapshots);
    if (!bridge.translate(root.h)) {
      fprintf(stderr, "%s\n", bridge.error().describe().c_str());
      UT_CHECK(false);
      return false;
    }
    const dcc::ProcGraph &g = bridge.graph();
    proc::RunOptions strict;
    strict.tier = proc::RunTier::Strict;
    return proc::run(g.program, d.table, g.layout, g.values, proc::State(), cache, strict, r);
  }
  bool good(const Doc &d, const Graph &root)
  {
    const bool ran = run(d, root);
    if (!ran) {
      fprintf(stderr, "%s\n", r.error.describe().c_str());
    }
    UT_CHECK(ran);
    return ran;
  }
  bool fails(const Doc &d, const Graph &root, int64_t node, const char *with)
  {
    const bool ran = run(d, root);
    const std::string says = ran ? "it ran" : str(r.error.describe());
    const bool as_wanted = !ran && r.error.node == node && says.find(with) != std::string::npos;
    if (!as_wanted) {
      fprintf(stderr, "%s\n", says.c_str());
    }
    return as_wanted;
  }
  template <typename T> const T &output(int i) const
  {
    return static_cast<const T &>(*r.outputs[i].object());
  }
};

cd::PropValue text(const char *s)
{
  return cd::PropValue::ofString(s);
}

/* ---- rows and what body.realize makes of them ---- */

constexpr int64_t kRealize = 60;

struct Stand {
  const char *name, *part;
  double at[3], x[3], z[3];
  bool mirrored;
};
/* The nodes 40 to 48: a row for each stand, with the prototype whose name is its part. */
Arg add_stands(RecipeDef &d, const std::vector<Stand> &stands, const Arg &parts)
{
  std::vector<Entry> entries;
  const auto vec = [](const double *v) { return lit(v[0], v[1], v[2]); };
  for (const Stand &s : stands) {
    entries.push_back({{"name", lit(s.name)}, {"part", lit(s.part)}, {"at", vec(s.at)}, {"x", vec(s.x)},
                       {"z", vec(s.z)}, {"mirrored", lit(s.mirrored)}});
  }
  d.node(40, "stand.rows", {}, {entry_list(d, 0, "stand", "items", entries).rest});
  const char *const axes[] = {"at", "x", "z"};
  std::vector<NamedArg> frame;
  for (int i = 0; i < 3; i++) {
    d.node(41 + i, "attr.get", {{"items", at(40, "items")}}, {{"name", text(axes[i])}});
    frame.push_back({axes[i], at(41 + i, "values")});
  }
  d.node(44, "column.frame", frame);
  d.node(45, "attr.set", {{"items", at(40, "items")}, {"values", at(44, "values")}}, {{"name", text("frame")}});
  d.node(46, "attr.get", {{"items", at(40, "items")}}, {{"name", text("part")}});
  d.node(47, "column.lookup", {{"keys", at(46, "values")}, {"from", parts}},
         {{"key", text("name")}, {"value", text("prototype")}});
  d.node(48, "attr.set", {{"items", at(45, "items")}, {"values", at(47, "values")}}, {{"name", text("prototype")}});
  return at(48, "items");
}
/* The root's outputs 1, the instances, and 2, one body of them. */
void realize(RecipeDef &d, const Arg &items)
{
  d.out(1, "items", "coll");
  d.out(2, "body", "body");
  d.node(kRealize, "body.realize", {{"items", items}});
  d.result(1, items);
  d.result(2, at(kRealize, "body"));
}

/* The volume inside faces without holes. Negative if they point inwards. */
double add_volume(const spike::BodyArrays &a, size_t from, size_t count)
{
  double six = 0;
  const auto p = [&](size_t i) { return &a.mesh.positions[3 * a.mesh.loops[from + i]]; };
  for (size_t i = 2; i < count; i++) {
    const double *u = p(0), *v = p(i - 1), *w = p(i);
    six += u[0] * (v[1] * w[2] - v[2] * w[1]) + u[1] * (v[2] * w[0] - v[0] * w[2]) + u[2] * (v[0] * w[1] - v[1] * w[0]);
  }
  return six / 6;
}

/* Checks the body against the instances. Every vertex and face of every instance has to be there, named by the pair
 * (instance, inner id), each vertex where the matrix puts it, and nothing else. Returns each instance's volume. */
std::vector<double> check_realized(const proc::Collection &items, const spike::Body &body)
{
  proc::Placements placed;
  proc::string why;
  spike::BodyArrays all;
  UT_CHECK(proc::read_placements(items, "items", proc::PlacementRows::Instances, placed, why));
  UT_CHECK(spike::read_body(body.k, all, why));
  std::map<PersistentId, size_t> verts, faces, firsts;
  for (size_t i = 0; i < all.vert_ids.size(); i++) {
    verts[all.vert_ids[i]] = i;
  }
  size_t first = 0;
  for (size_t i = 0; i < all.face_ids.size(); i++) {
    UT_CHECK(all.mesh.face_loops[i] == 1);
    faces[all.face_ids[i]] = i;
    firsts[all.face_ids[i]] = first;
    first += all.mesh.loop_sizes[i];
  }
  std::vector<double> volumes;
  size_t found_verts = 0, found_faces = 0;
  for (int row = 0; row < placed.size(); row++) {
    spike::BodyArrays own;
    const proc::Object &content = *placed.prototype(row).content().object();
    UT_CHECK(spike::read_body(static_cast<const spike::Body &>(content).k, own, why));
    /* the root's own ids have the depth 0 */
    const auto outer = [&](const PersistentId &inner) {
      return ubertopo::ident::derive(ubertopo::ident::tag::ProcNode, 0, kRealize, placed.id(row), inner);
    };
    const proc::FrameMatrix matrix = placed.matrix(row);
    for (size_t i = 0; i < own.vert_ids.size(); i++) {
      const auto found = verts.find(outer(own.vert_ids[i]));
      UT_CHECK(found != verts.end());
      if (found == verts.end()) {
        continue;
      }
      found_verts++;
      double want[3];
      matrix.point(&own.mesh.positions[3 * i], want);
      const double *got = &all.mesh.positions[3 * found->second];
      UT_CHECK(got[0] == want[0] && got[1] == want[1] && got[2] == want[2]);
    }
    double volume = 0;
    for (const PersistentId &inner : own.face_ids) {
      const auto found = faces.find(outer(inner));
      UT_CHECK(found != faces.end());
      if (found != faces.end()) {
        found_faces++;
        volume += add_volume(all, firsts[found->first], all.mesh.loop_sizes[found->second]);
      }
    }
    volumes.push_back(volume);
  }
  UT_CHECK(found_verts == all.vert_ids.size() && found_faces == all.face_ids.size());
  return volumes;
}
bool is_near(double got, double want)
{
  const bool good = std::fabs(got - want) <= 1e-9 * std::fabs(want);
  if (!good) {
    fprintf(stderr, "%.17g, not %.17g\n", got, want);
  }
  return good;
}

/* A group that makes a part with a connector at its top. */
void add_pole(Recipe &r)
{
  RecipeDef &pole = r.def("pole");
  pole.in(1, "height", "float");
  pole.out(2, "prototype", "proto");
  pole.node(10, "body.box", {{"size_x", lit(1.0)}, {"size_y", lit(2.0)}, {"size_z", from_in(1)}});
  pole.node(11, "vec.make3", {{"x", lit(0.0)}, {"y", lit(0.0)}, {"z", from_in(1)}});
  make_part(pole, 13, 12, at(10, "body"),
            {connector("top", "", at(11, "value"), lit(1.0, 0.0, 0.0), lit(0.0, 0.0, 1.0))});
  pole.result(2, at(13, "prototype"));
}

/* Two prototypes from one group, so their elements have equal ids, and only their heights differ. */
void test_equal_inner_ids()
{
  Recipe r("street");
  add_pole(r);
  RecipeDef &root = r.def("street");
  root.group(10, "pole", {{key(1), lit(3.0)}});
  root.group(11, "pole", {{key(1), lit(5.0)}});
  root.node(12, "proto.entry", {{"name", lit("short")}, {"prototype", at(10, 2)}});
  root.node(13, "proto.entry", {{"before", at(12, "items")}, {"name", lit("tall")}, {"prototype", at(11, 2)}});
  realize(root, add_stands(root,
                           {{"a", "tall", {0, 0, 0}, {1, 0, 0}, {0, 0, 1}, false},
                            {"b", "short", {10, 0, 0}, {1, 0, 0}, {0, 0, 1}, false},
                            {"c", "tall", {20, 0, 0}, {0, 1, 0}, {0, 0, 1}, false}},
                           at(13, "items")));
  PlacementDoc d;
  Author author(d, r);
  Run run;
  if (!run.good(d, author.build())) {
    return;
  }
  const proc::Collection &items = run.output<proc::Collection>(0);
  const spike::Body &body = run.output<spike::Body>(1);
  UT_CHECK(body.k.faces.live_count() == 18 && body.k.verts.live_count() == 24);
  const std::vector<double> volumes = check_realized(items, body);
  UT_CHECK(volumes.size() == 3 && is_near(volumes[0], 10) && is_near(volumes[1], 6) && is_near(volumes[2], 10));

  /* the inner ids are equal indeed */
  const proc::Cells &prototypes = *items.find("prototype");
  spike::BodyArrays one[2];
  proc::string why;
  for (int i = 0; i < 2; i++) {
    const proc::Object &content = *proc::prototype_in(prototypes, i).content().object();
    UT_CHECK(spike::read_body(static_cast<const spike::Body &>(content).k, one[i], why));
    std::sort(one[i].face_ids.begin(), one[i].face_ids.end());
  }
  UT_CHECK(one[0].face_ids.size() == 6 &&
           std::equal(one[0].face_ids.begin(), one[0].face_ids.end(), one[1].face_ids.begin(), one[1].face_ids.end()));
}

/* The first 8 turns are along the axes, the others aren't. */
constexpr double kTurns[12][2][3] = {{{1, 0, 0}, {0, 0, 1}},  {{0, 1, 0}, {0, 0, 1}},   {{-1, 0, 0}, {0, 0, 1}},
                                     {{0, -1, 0}, {0, 0, 1}}, {{1, 0, 0}, {0, 0, -1}},  {{0, 0, 1}, {0, 1, 0}},
                                     {{0, 1, 0}, {1, 0, 0}},  {{0, 0, -1}, {-1, 0, 0}}, {{3, 4, 0}, {0, 0, 1}},
                                     {{3, -4, 1}, {0, 0, 1}}, {{1, 2, 2}, {-1, 3, -2}}, {{-5, 1, 1}, {0, 1, 0}}};

/* The box of `pole` or a wedge in the 8 turns from @p first on, not mirrored and then mirrored. */
Recipe turns_recipe(bool box, int first)
{
  const char *const names[16] = {"a", "b", "c", "d", "e", "f", "g", "h", "i", "j", "k", "l", "m", "n", "o", "p"};
  std::vector<Stand> stands;
  for (int i = 0; i < 16; i++) {
    const auto &[x, z] = kTurns[first + i % 8];
    stands.push_back({names[i], "part", {10.0 * i, 3, -2}, {x[0], x[1], x[2]}, {z[0], z[1], z[2]}, i >= 8});
  }
  Recipe r("turns");
  add_pole(r);
  RecipeDef &root = r.def("turns");
  root.group(10, "pole", {{key(1), lit(3.0)}});
  root.node(11, "test.wedge");
  root.node(12, "proto.make.body", {{"content", at(11, "body")}});
  root.node(13, "proto.entry", {{"name", lit("part")}, {"prototype", box ? at(10, 2) : at(12, "prototype")}});
  realize(root, add_stands(root, stands, at(13, "items")));
  return r;
}
void test_turns()
{
  for (const bool box : {true, false}) {
    PlacementDoc d;
    const Recipe r = turns_recipe(box, box ? 0 : 4);
    Author author(d, r);
    Run run;
    if (!run.good(d, author.build())) {
      continue;
    }
    const std::vector<double> volumes = check_realized(run.output<proc::Collection>(0), run.output<spike::Body>(1));
    UT_CHECK(volumes.size() == 16);
    for (const double volume : volumes) {
      UT_CHECK(is_near(volume, box ? 6 : 1));
    }
  }
  /* A side with four corners is no longer exactly flat after such a turn, and a body refuses that. Plan 5 decides what
   * the real op does (frames.md, "Frames and a body's grid"). */
  PlacementDoc d;
  const Recipe r = turns_recipe(true, 4);
  Author author(d, r);
  Run run;
  UT_CHECK(run.fails(d, author.build(), kRealize, "body.realize: the body can't be built: NonPlanarFace"));
}

void test_other_content()
{
  Recipe r("points");
  add_pole(r);
  RecipeDef &root = r.def("points");
  root.group(10, "pole", {{key(1), lit(3.0)}});
  root.node(11, "doc.curve");
  root.node(14, "proto.make.points", {{"content", at(11, "path")}});
  root.node(12, "proto.entry", {{"name", lit("pole")}, {"prototype", at(10, 2)}});
  root.node(13, "proto.entry",
            {{"before", at(12, "items")}, {"name", lit("path")}, {"prototype", at(14, "prototype")}});
  realize(root, add_stands(root,
                           {{"a", "pole", {0, 0, 0}, {1, 0, 0}, {0, 0, 1}, false},
                            {"b", "path", {9, 0, 0}, {1, 0, 0}, {0, 0, 1}, false}},
                           at(13, "items")));
  PlacementDoc d;
  Author author(d, r);
  const Graph g = author.build();
  cd::Result<cd::BlockHandle> path = dcc::create_complex_block<double>(d.lib, "path", fence_path());
  UT_CHECK(ok(path.status()));
  UT_CHECK(ok(g.def->setParam(cd::NodeId{11}, "block",
                              Doc::pointer(d.lib.get(*path)->id(), dcc::complex_type_name<double>()))));
  Run run;
  UT_CHECK(run.fails(d, g, kRealize, "its prototype holds a value of the type points, not body"));
  UT_CHECK(str(run.r.error.describe()).find("body.realize: row 1 ") != std::string::npos);
}

/* Without a row there is nothing to build. */
void test_no_rows()
{
  Recipe r("nothing");
  add_pole(r);
  RecipeDef &root = r.def("nothing");
  root.group(10, "pole", {{key(1), lit(3.0)}});
  root.node(12, "proto.entry", {{"name", lit("pole")}, {"prototype", at(10, 2)}});
  realize(root, add_stands(root, {}, at(12, "items")));
  PlacementDoc d;
  Author author(d, r);
  Run run;
  UT_CHECK(run.fails(d, author.build(), kRealize, "body.realize: items has no rows"));
}

/* ---- test.stations ---- */

Recipe path_recipe(int count, double gap, int turn_at)
{
  Recipe r("path");
  RecipeDef &root = r.def("path");
  root.out(1, "items", "coll");
  root.node(10, "test.stations", {{"count", lit(count)}, {"gap", lit(gap)}, {"turn_at", lit(turn_at)}});
  root.result(1, at(10, "items"));
  return r;
}

void test_stations()
{
  {
    PlacementDoc d;
    const Recipe r = path_recipe(4, 10, 2);
    Author author(d, r);
    Run run;
    if (!run.good(d, author.build())) {
      return;
    }
    const proc::Collection &items = run.output<proc::Collection>(0);
    UT_CHECK(items.size() == 4 && is_text(ubertopo::test::names_text(items), "frame is_last next number"));
    UT_CHECK(is_text(cells_text(*items.find("number")), "int 0 1 2 3"));
    UT_CHECK(is_text(cells_text(*items.find("is_last")), "bool false false false true"));
    const double wanted[4][4] = {{0, 0, 1, 0}, {10, 0, 1, 0}, {20, 0, 0, 1}, {20, 10, 0, 1}};
    for (int i = 0; i < items.size(); i++) {
      const double origin[3] = {0, 0, 0}, ahead[3] = {1, 0, 0};
      double here[3], there[3];
      const proc::FrameMatrix m = proc::placement_matrix(proc::frame_in(*items.find("frame"), i), false);
      m.point(origin, here);
      m.point(ahead, there);
      const double *want = wanted[i];
      UT_CHECK(here[0] == want[0] && here[1] == want[1] && here[2] == 0);
      UT_CHECK(there[0] - here[0] == want[2] && there[1] - here[1] == want[3] && there[2] == 0);
      const PersistentId next = i < 3 ? (*items.ids())[i + 1] : ubertopo::ident::kNoId;
      UT_CHECK((*items.find("next")->refs())[i] == next);
    }
  }
  const struct {
    int count;
    double gap;
    int turn_at;
    const char *error;
  } wrong[] = {{-1, 10, 0, "count is below 0"}, {2, 10, -1, "turn_at is below 0"},
               {9, 1e308, 9, "the path is too long for a number"}};
  for (const auto &w : wrong) {
    PlacementDoc d;
    const Recipe r = path_recipe(w.count, w.gap, w.turn_at);
    Author author(d, r);
    Run run;
    UT_CHECK(run.fails(d, author.build(), 10, w.error));
  }
}

/* ---- the types as sockets ---- */

/* Frames, prototypes and connectors go through links, into a group and out of it. */
void test_links()
{
  Recipe r("links");
  RecipeDef &fix = r.def("fix");
  fix.in(1, "body", "body");
  fix.in(2, "connectors", "connector");
  fix.in(3, "frame", "frame");
  fix.out(4, "items", "coll");
  fix.out(5, "prototype", "proto");
  fix.out(6, "turned", "frame");
  fix.out(7, "connectors", "connector");
  fix.node(10, "proto.make.body", {{"content", from_in(1)}, {"before", from_in(2)}});
  fix.node(11, "place.set", {{"prototype", at(10, "prototype")}, {"frame", from_in(3)}, {"key", lit(1)}});
  fix.node(12, "frame.make", {{"at", lit(0.0, 0.0, 7.0)}, {"x", lit(0.0, 1.0, 0.0)}});
  fix.node(13, "connector.add", {{"before", from_in(2)}, {"name", lit("second")}, {"at", lit(0.0, 1.0, 0.0)}});
  fix.result(4, at(11, "items"));
  fix.result(5, at(10, "prototype"));
  fix.result(6, at(12, "frame"));
  fix.result(7, at(13, "items"));

  RecipeDef &root = r.def("links");
  root.out(1, "first", "coll");
  root.out(2, "second", "coll");
  root.out(3, "both", "coll");
  root.node(10, "body.box", {{"size_x", lit(1.0)}, {"size_y", lit(1.0)}, {"size_z", lit(1.0)}});
  root.node(11, "connector.add", {{"name", lit("hook")}, {"at", lit(1.0, 0.0, 0.0)}});
  root.node(12, "frame.make", {{"at", lit(5.0, 0.0, 0.0)}});
  root.group(20, "fix", {{key(1), at(10, "body")}, {key(2), at(11, "items")}, {key(3), at(12, "frame")}});
  root.node(21, "place.set", {{"prototype", at(20, 5)}, {"frame", at(20, 6)}, {"key", lit(2)}});
  root.node(22, "proto.make.body", {{"content", at(10, "body")}, {"before", at(20, 7)}});
  root.node(23, "place.set", {{"prototype", at(22, "prototype")}, {"frame", at(20, 6)}, {"key", lit(3)}});
  root.node(30, "place.connectors", {{"items", at(20, 4)}});
  root.node(31, "place.connectors", {{"items", at(21, "items")}});
  root.node(32, "place.connectors", {{"items", at(23, "items")}});
  root.result(1, at(30, "items"));
  root.result(2, at(31, "items"));
  root.result(3, at(32, "items"));

  PlacementDoc d;
  Author author(d, r);
  Run run;
  if (!run.good(d, author.build())) {
    return;
  }
  const auto is_at = [&](int output, int row, double x, double y, double z) {
    const proc::Frame f = proc::frame_in(*run.output<proc::Collection>(output).find("frame"), row);
    return f.at[0] == x && f.at[1] == y && f.at[2] == z;
  };
  const auto names = [&](int output) { return cells_text(*run.output<proc::Collection>(output).find("connector")); };
  UT_CHECK(is_text(names(0), "string hook") && is_at(0, 0, 6, 0, 0));
  UT_CHECK(is_text(names(1), "string hook") && is_at(1, 0, 0, 1, 7));
  UT_CHECK(is_text(names(2), "string hook second") && is_at(2, 0, 0, 1, 7) && is_at(2, 1, -1, 0, 7));
}

/* A host that forgot one of the types. */
void test_missing_types()
{
  using Add = cd::Status (*)(cd::Runtime &);
  const struct {
    const char *name;
    Add type, rest;
  } types[] = {{"frame", dcc::add_proc_payloads<"frame">, dcc::add_proc_payloads<"proto", "connector">},
               {"proto", dcc::add_proc_payloads<"proto">, dcc::add_proc_payloads<"frame", "connector">},
               {"connector", dcc::add_proc_payloads<"connector">, dcc::add_proc_payloads<"frame", "proto">}};
  const proc::OpTable table = placement_table();
  for (const auto &t : types) {
    cd::Runtime rt;
    UT_CHECK(ok(cd::registerGraphBlocks(rt)) && ok(register_others(rt)) && ok(t.rest(rt)));
    const cd::Status s = dcc::register_proc_graphs(rt, table, path_snapshots());
    const std::string want = std::string("the socket type proc.") + t.name + " has to be registered first";
    UT_CHECK(s.code() == cd::StatusCode::FailedPrecondition &&
             std::string(s.message()).find(want) != std::string::npos);
    UT_CHECK(ok(t.type(rt)) && ok(dcc::register_proc_graphs(rt, table, path_snapshots())));
  }
}

/* ---- G2 ---- */

/* The text from a document, after reading and writing it once more. */
std::string generator_text(const Recipe &recipe)
{
  GeneratorDoc d;
  Author author(d, recipe);
  const Graph root = author.build();
  d.give_path(root, 10);
  const Text t = d.good(root.h);
  UT_CHECK(t.warnings.empty());
  proc::Program program;
  proc::Layout layout;
  proc::RunValues values;
  proc::Error error;
  UT_CHECK(proc::read_graph(t.graph, d.table, proc::Limits(), program, layout, error));
  UT_CHECK(proc::read_values(t.run, program, d.table, layout, proc::hash_graph_text(t.graph), proc::Limits(), values,
                             error));
  const proc::GraphText again = proc::write_graph(program, d.table, layout);
  UT_CHECK(same(str(again.text), t.graph));
  UT_CHECK(same(str(proc::write_values(program, d.table, layout, values, again.hash)), t.run));
  return t.graph;
}
/* test_dcc_proc_generators compares the one without a ground with its file. */
void test_power_line()
{
  const std::string flat = generator_text(g2_recipe()), hilly = generator_text(g2_recipe_on_ground());
  UT_CHECK(flat != hilly);
  UT_CHECK(flat.find("place.offset") != std::string::npos && flat.find("place.mate") != std::string::npos);
}

/* ---- the proof graph ---- */

namespace test = ubertopo::test;

/* A run of what the bridge gives, and one of its two texts, each with a cache of its own. */
struct ProofDoc : Doc {
  Recipe recipe = proof_recipe();
  Author author{*this, recipe};
  Graph root = author.build();
  KeptBridge bridge{*this};
  proc::Cache caches[2];
  proc::RunResult r, from_text;

  ProofDoc() : Doc(test::make_proof_table(), path_snapshots(), register_types) {}
  static cd::Status register_types(cd::Runtime &rt)
  {
    CDCC_TRY(register_spike(rt));
    return dcc::add_proc_payloads<"coll", "column", "choice", "column_name", "frame", "proto", "connector">(rt);
  }
  /* Translates the document and runs it in both ways, strictly. */
  bool run()
  {
    UT_CHECK(bridge.translate(root.h) && bridge.good && bridge.b.warnings().size() == 0);
    const dcc::ProcGraph &g = bridge.b.graph();
    proc::RunOptions strict;
    strict.tier = proc::RunTier::Strict;
    const bool ran = proc::run(g.program, table, g.layout, g.values, proc::State(), caches[0], strict, r);
    proc::Program program;
    proc::Layout layout;
    proc::RunValues values;
    proc::Error error;
    UT_CHECK(proc::read_graph(proc::view(g.graph.text), table, proc::Limits(), program, layout, error));
    UT_CHECK(proc::read_values(proc::view(g.run), program, table, layout, g.graph.hash, proc::Limits(), values, error));
    UT_CHECK(ran == proc::run(program, table, layout, values, proc::State(), caches[1], strict, from_text));
    UT_CHECK(!ran || test::proof_hashes(r) == test::proof_hashes(from_text));
    return ran;
  }
  bool run_ok()
  {
    const bool ran = run();
    if (!ran) {
      fprintf(stderr, "%s\n", r.error.describe().c_str());
      UT_CHECK(false);
    }
    return ran;
  }
  /* One undo step. */
  bool set_literal(const char *graph, int64_t node, const std::string &input, const cd::PropValue &v)
  {
    return edit(author.graph(graph), "Change",
                [=](cd::GraphEdit &g) { return g.setLiteral(cd::NodeId{node}, input, v); });
  }
};

void test_proof()
{
  ProofDoc d;
  if (!d.run_ok()) {
    return;
  }
  test::check_proof(d.r);
  test::check_made_prototypes(d.r);
  const std::string expected = test::read_file("placement.expected.txt");
  UT_CHECK(same(str(d.bridge.b.graph().graph.text), test::read_file("placement.graph.txt")));
  UT_CHECK(same(str(d.bridge.b.graph().run), test::read_file("placement.values.txt")));
  UT_CHECK(same(test::proof_hashes(d.r), expected));

  /* a taller pole */
  const auto first = d.r.outputs;
  UT_CHECK(d.set_literal("root", test::kTimberNode, key(1), number(8.5)) && d.run_ok());
  test::check_proof(d.r, {8.5, 10});
  test::check_only_timber_changed(first, d.r);
  UT_CHECK(d.r.stats.runs_of[d.table.find_op("proto.make.body")] == 1);
  UT_CHECK(d.undo() && d.run_ok() && same(test::proof_hashes(d.r), expected) && d.r.stats.op_runs == 0);

  /* another name for the poles' connector, and the old one again */
  UT_CHECK(d.set_literal("pole", test::kSeatNode, "name", text("saddle")) && !d.run());
  for (const proc::RunResult *r : {&d.r, &d.from_text}) {
    const std::string says = str(r->error.describe());
    UT_CHECK(r->error.node == test::kSeatsNode && says.find("place.connectors: row 0 (id ") != std::string::npos);
    UT_CHECK(says.find("its prototype has no connector \"seat\"; it has \"saddle\"") != std::string::npos);
  }
  UT_CHECK(d.set_literal("pole", test::kSeatNode, "name", text("seat")) && d.run_ok());
  UT_CHECK(same(test::proof_hashes(d.r), expected) && d.r.stats.op_runs == 0);
}

/* By hand. */
void write_proof(const std::string &dir)
{
  ProofDoc d;
  if (!d.run_ok()) {
    return;
  }
  test::check_proof(d.r);
  test::check_made_prototypes(d.r);
  const std::pair<const char *, std::string> files[] = {{"graph", str(d.bridge.b.graph().graph.text)},
                                                        {"values", str(d.bridge.b.graph().run)},
                                                        {"expected", test::proof_hashes(d.r)}};
  for (const auto &[name, text] : files) {
    FILE *f = fopen((dir + "/placement." + name + ".txt").c_str(), "wb");
    UT_CHECK(f != nullptr);
    if (f) {
      fwrite(text.data(), 1, text.size(), f);
      fclose(f);
    }
  }
}

} // namespace

int main(int argc, char **argv)
{
  if (argc == 3 && !strcmp(argv[1], "--write")) {
    write_proof(argv[2]);
    return ut_test_end();
  }
  test_equal_inner_ids();
  test_turns();
  test_other_content();
  test_no_rows();
  test_stations();
  test_links();
  test_missing_types();
  test_power_line();
  test_proof();
  return ut_test_end();
}
