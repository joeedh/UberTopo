/* The proof graphs of plan 8 as text, data/proc/stand.* and hedge.* (docs/plans/2026-12-27-vegetation-stand/proof.md),
 * before all of their ops are built. The missing ones are declared in proc_planned_ops.h.
 *
 *   test_proc_stand_graphs           all tests
 *   test_proc_stand_graphs --hashes  prints the hashes that the texts of the values need, after a change of a graph */

#include "support/body_copies_check.h"
#include "support/proc_planned_ops.h"
#include "support/proc_stand_proof.h"

#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

/* ---- The declarations ---- */

void test_declared()
{
  OpTable table = make_product_table();
  const PlannedOps planned = add_planned_ops(table);
  UT_CHECK(is_text(planned.differences, ""));
  for (const std::string &name : planned.built) {
    printf("%s is built: delete its declaration in proc_planned_ops.h\n", name.c_str());
  }
  /* what is built already isn't compared with a wrong declaration without a word */
  OpDef wrong = *table.op(table.find_op("place.at"));
  PlannedOps other;
  add_planned_op(table, wrong, other);
  UT_CHECK(other.differences.empty() && other.built.size() == 1 && other.missing.empty());
  const auto differs = [&](const std::function<void(OpDef &)> &change) {
    OpDef op = *table.op(table.find_op("place.at"));
    change(op);
    PlannedOps found;
    add_planned_op(table, op, found);
    return !found.differences.empty() && found.built.empty() && found.missing.empty();
  };
  UT_CHECK(differs([](OpDef &op) { op.inputs[0].name = "rows"; }));
  UT_CHECK(differs([](OpDef &op) { op.inputs[0].type = kInt; }));
  UT_CHECK(differs([](OpDef &op) { op.inputs[1].optional = false; }));
  UT_CHECK(differs([](OpDef &op) { op.inputs[2].default_value = Value(); }));
  UT_CHECK(differs([](OpDef &op) { op.outputs[0].name = "rows"; }));
  UT_CHECK(differs([](OpDef &op) { op.params.append(ParamDef{"name", kString, true, Value()}); }));
  UT_CHECK(differs([](OpDef &op) { op.version++; }));
}

/* ---- The graphs with other outputs ---- */

std::string without_lines(const std::string &text, size_t from, const char *start)
{
  std::string out = text.substr(0, from);
  for (size_t at = from; at < text.size();) {
    const size_t end = text.find('\n', at) + 1;
    if (text.compare(at, strlen(start), start) != 0) {
      out.append(text, at, end - at);
    }
    at = end;
  }
  return out;
}

/* A graph with the values of a file and changes in its text. The root comes last in a text, so the lines before the
 * end belong to it. */
struct PartBench : Bench {
  struct Out {
    const char *type, *from;
  };
  struct Change {
    std::string from, to;
  };

  /* @p more_values go before the end, or before the grids. */
  PartBench(const std::string &name, const std::vector<Out> &outs, const std::vector<Change> &changes = {},
            const std::string &more_nodes = "", const std::string &more_values = "")
  {
    table = &table_with_planned_ops();
    options.tier = RunTier::Strict;
    std::string text = read_file(name + ".graph.txt");
    const Hash128 hash = hash_graph_text(text);
    const auto root = [&] { return text.find(" root\n") + 6; };
    if (!outs.empty()) {
      text = without_lines(without_lines(text, root(), "  out "), root(), "  result ");
      std::string first, last;
      for (size_t i = 0; i < outs.size(); i++) {
        const std::string id = std::to_string(i + 1);
        first += "  out " + id + " " + outs[i].type + " \"part " + id + "\"\n";
        last += "  result " + id + " = " + outs[i].from + "\n";
      }
      text.insert(root(), first);
      text.insert(text.rfind("end\n"), more_nodes + last);
    }
    for (const Change &c : changes) {
      text = replaced(text, c.from, c.to);
    }
    use(text);
    std::string numbers = read_file(name + ".values.txt");
    const size_t grids = numbers.find("\ngrid ");
    numbers.insert(grids == std::string::npos ? numbers.rfind("end\n") : grids + 1, more_values);
    Error error;
    if (!read_values(numbers, program, *table, layout, hash, Limits(), values, error)) {
      fprintf(stderr, "%s\n", error.describe().c_str());
      UT_CHECK(false);
      exit(1);
    }
  }

  void heights()
  {
    set(program.defs[program.root].label.c_str(), tile::kGrid, heights_value(stand_heights(), *table));
  }
  const Collection &rows(int output) const
  {
    return static_cast<const Collection &>(*r.outputs[output].object());
  }
  Placements placed(int output) const
  {
    Placements p;
    string why;
    if (!read_placements(rows(output), "items", PlacementRows::Instances, p, why)) {
      fprintf(stderr, "%s\n", why.c_str());
      UT_CHECK(false);
      exit(1);
    }
    return p;
  }
};

shape::PlacedMesh mesh_with_copies(std::span<const PlacedBody> bodies)
{
  shape::PlacedMesh mesh;
  string why;
  shape::CopyRule rule;
  rule.on = true;
  UT_CHECK(shape::build_placed_mesh(bodies, shape::MeshLimits(), mesh, why, rule));
  return mesh;
}
shape::PlacedMesh mesh_with_copies(const PartBench &b, int output)
{
  Vector<PlacedBody, 1> bodies;
  string why;
  UT_CHECK(shape::add_bodies(*b.table, b.r.outputs[output].type(), b.r.outputs[output], "items", bodies, why) ==
           shape::BodyList::Added);
  return mesh_with_copies(std::span(bodies.data(), bodies.size()));
}

/* ---- The texts ---- */

void test_texts()
{
  const struct {
    const char *graph, *values;
    int outputs;
  } files[] = {{"stand", "stand", 5}, {"stand", "stand.large", 5}, {"hedge", "hedge", 2}};
  const OpTable &table = table_with_planned_ops();
  for (const auto &f : files) {
    const std::string graph = read_file(std::string(f.graph) + ".graph.txt");
    Bench b;
    b.table = &table;
    b.use(graph);
    UT_CHECK(view(write_graph(b.program, table, b.layout).text) == graph);
    UT_CHECK(int(b.program.defs[b.program.root].outs.size()) == f.outputs);
    const std::string values = read_file(std::string(f.values) + ".values.txt");
    Error error;
    if (!read_values(values, b.program, table, b.layout, hash_graph_text(graph), Limits(), b.values, error)) {
      fprintf(stderr, "%s: %s\n", f.values, error.describe().c_str());
      UT_CHECK(false);
      continue;
    }
    UT_CHECK(view(write_values(b.program, table, b.layout, b.values, hash_graph_text(graph))) == values);
  }
}

/* Every op that is declared is in one of the graphs, and a run that needs one says so. */
void test_missing()
{
  OpTable table = make_product_table();
  const PlannedOps planned = add_planned_ops(table);
  const std::string both = read_file("stand.graph.txt") + read_file("hedge.graph.txt");
  for (const std::string &name : planned.missing) {
    if (name.compare(0, 5, "type ") != 0) {
      UT_CHECK(both.find(" " + name + "\n") != std::string::npos);
    }
  }
  if (planned.missing.empty()) {
    return;
  }
  UT_CHECK(PartBench("stand", {{"coll", "101 41"}}).fails(ErrorCode::OpFailed, "sample.lattice: isn't built yet"));
  UT_CHECK(PartBench("hedge", {}).fails(ErrorCode::OpFailed, "isn't built yet"));
}

/* ---- What runs without them ---- */

/* The numbers of the texts, in metres. */
struct Plant {
  const char *name;
  double height, crown_base, crown_radius;
};
constexpr Plant kPlants[stand::kKinds] = {
    {"oak 1", 14, 4, 4},      {"oak 2", 16, 5, 3.6},     {"oak 3", 12, 3, 4.4},
    {"pine 1", 18, 5, 3},     {"pine 2", 20, 7, 2.7},    {"pine 3", 15, 3.5, 3.2},
    {"hazel 1", 3.2, 0.3, 1.5}, {"hazel 2", 4, 0.4, 1.4}, {"hazel 3", 2.6, 0.25, 1.6},
};

/* Bark up to the lowest point of the crown and leaves above it, and the size that the outline says. */
void check_plant(const Body &body, double height, double crown_base, double crown_radius)
{
  const topo::ValidationReport report = topo::validate(body.k, topo::ValidateLevel::Global);
  UT_CHECK(report.ok());
  UT_CHECK(body.k.regions.live_count() == 2 && topo::occupancy(body.k, topo::RegionRef(1)) == topo::Occupancy::Solid);
  double top = 0, bottom = 1, widest = 0;
  int bark = 0, leaves = 0;
  for (const auto &[id, face] : faces_of(body.k, body)) {
    double low = 1e9, high = -1e9;
    for (const auto &loop : face.loops) {
      for (const Point3 &p : loop) {
        low = std::min(low, double(p[2]) * shape::kStep);
        high = std::max(high, double(p[2]) * shape::kStep);
        widest = std::max(widest, std::hypot(double(p[0]), double(p[1])) * shape::kStep);
      }
    }
    top = std::max(top, high);
    bottom = std::min(bottom, low);
    const bool trunk = high <= crown_base + shape::kStep;
    UT_CHECK(trunk || low >= crown_base - shape::kStep);
    UT_CHECK(face.material == (trunk ? "bark" : "leaves") && face.name == (trunk ? "trunk" : "crown"));
    (trunk ? bark : leaves)++;
  }
  UT_CHECK(bottom == 0 && std::fabs(top - height) <= shape::kStep && std::fabs(widest - crown_radius) <= shape::kStep);
  UT_CHECK(bark >= 17 && leaves >= 64);
}

/* The group `species`, which has the group `plant` in it. */
void test_prototypes()
{
  PartBench b("stand", {{"coll", "93 41"}});
  b.run_ok();
  const Collection &table = b.rows(0);
  const Cells *names = table.find("name"), *prototypes = table.find("prototype");
  UT_CHECK(table.size() == stand::kKinds && names && prototypes);
  if (table.size() != stand::kKinds || !names || !prototypes) {
    return;
  }
  Vector<PlacedBody, 1> eight, seven;
  for (int i = 0; i < stand::kKinds; i++) {
    UT_CHECK(names->text(i) == kPlants[i].name);
    const ObjectPtr body = prototype_in(*prototypes, i).content().shared_object();
    check_plant(static_cast<const Body &>(*body), kPlants[i].height, kPlants[i].crown_base, kPlants[i].crown_radius);
    for (int n = 0; n < int(shape::kCopyTimes); n++) {
      const PlacedBody stands_there = stands(body, 100 * i + n, turned_at(10 * i, 10 * n, 0, 30 * n));
      eight.append(stands_there);
      if (n > 0) {
        seven.append(stands_there);
      }
    }
  }
  const shape::PlacedMesh copies = mesh_with_copies(std::span(eight.data(), eight.size()));
  UT_CHECK(copies.kinds.size() == size_t(stand::kKinds) && copies.copies.size() == eight.size());
  UT_CHECK(copies.indices.size() == 0 && copies.kinds_with_rooms == 0);
  for (const shape::BodyKind &kind : copies.kinds) {
    UT_CHECK(kind.mesh->indices.size() / 3 >= shape::kCopyTriangles);
    UT_CHECK(kind.mesh->materials.size() == 2 && view(kind.mesh->materials[0]) == "bark" &&
             view(kind.mesh->materials[1]) == "leaves");
  }
  const shape::PlacedMesh whole = mesh_with_copies(std::span(seven.data(), seven.size()));
  UT_CHECK(whole.kinds.size() == 0 && whole.copies.size() == 0 && whole.indices.size() > 0);
}

/* The tile with its road, and the group `placing` with places on a line instead of seedlings, without the turn. */
void test_placing()
{
  const std::string nodes = R"(  node 201 curve.polyline
    before = none
    closed = value
  node 202 curve.stations
    curve = 201 curve
    spacing = value
    anchor = value
  node 203 random.pick
    param name "species"
    items = 202 items
    seed = value
    before = none
  node 204 attr.set
    param name "species"
    items = 202 items
    values = 203 values
)";
  const std::string numbers = R"(list d9/201.points waypoint 2 key x y z
  row "a" -290 -200 0
  row "b" 280 250 0
value d9/201.closed false
value d9/202.spread even
value d9/202.spacing 2
value d9/202.anchor 0
list d9/203.choices choice 3 item weight
  row "oak" 1
  row "pine" 1
  row "hazel" 1
value d9/203.seed 5
)";
  PartBench b("stand", {{"coll", "102 41"}, {"coll", "45 items"}, {"terrain", "16 terrain"}},
              {{"    1 = 101 41\n", "    1 = 204 items\n"},
               {"    x = 108 values\n", "    x = none\n"},
               {"op curve.polyline 1\n", "op curve.polyline 1\nop curve.stations 1\n"}},
              nodes, numbers);
  b.heights();
  b.run_ok();
  UT_CHECK(is_good_ground(static_cast<const Body &>(*b.placed(1).prototype(0).content().object())));

  const Placements plants = b.placed(0);
  const Cells *species = b.rows(0).find("species");
  UT_CHECK(plants.size() > 300 && species);
  /* which name each body has */
  PartBench kinds("stand", {{"coll", "93 41"}});
  kinds.run_ok();
  std::map<Hash128, std::string> name_of;
  for (int i = 0; i < stand::kKinds; i++) {
    name_of[prototype_in(*kinds.rows(0).find("prototype"), i).content().content_hash()] =
        kinds.rows(0).find("name")->text(i);
  }
  UT_CHECK(name_of.size() == size_t(stand::kKinds));
  const Heights ground = stand_heights();
  std::map<std::string, int> count;
  double most = 0;
  for (int i = 0; species && i < plants.size(); i++) {
    const std::string name = name_of[plants.prototype(i).content().content_hash()];
    UT_CHECK(name.compare(0, name.find(' '), species->text(i)) == 0);
    count[name]++;
    const Frame f = plants.frame(i);
    most = std::max(most, std::fabs(f.at[2] - surface_at(ground, kTileSpacing, f.at[0], f.at[1]).height));
  }
  UT_CHECK(count.size() == size_t(stand::kKinds) && most < 1e-6);
  const shape::PlacedMesh mesh = mesh_with_copies(b, 0);
  UT_CHECK(mesh.copies.size() == size_t(plants.size()) && mesh.kinds.size() == size_t(stand::kKinds) &&
           mesh.indices.size() == 0);
}

/* Without sizes and turns. */
void test_hedge()
{
  PartBench b("hedge", {{"coll", "24 items"}, {"coll", "55 items"}},
              {{"    x = 17 values\n", "    x = none\n"},
               {"    items = 14 items\n  node 16", "    items = 12 items\n  node 16"},
               {"    items = 14 items\n    values = 18", "    items = 12 items\n    values = 18"}});
  b.run_ok();
  const Placements shrubs = b.placed(hedge::kPlants), boxes = b.placed(hedge::kBoxes);
  UT_CHECK(shrubs.size() > 40 && boxes.size() == (shrubs.size() + 9) / 10);
  check_plant(static_cast<const Body &>(*shrubs.prototype(0).content().object()), 1.6, 0.2, 0.6);
  /* a box touches its shrub's crown at the height of the nest, and is outside */
  for (int i = 0; i < boxes.size(); i++) {
    const Frame plant = shrubs.frame(10 * i);
    const double middle[3] = {0.1, 0.1, 0.15};
    double at[3];
    boxes.matrix(i).point(middle, at);
    const double x = at[0] - plant.at[0], y = at[1] - plant.at[1], z = at[2] - plant.at[2];
    UT_CHECK(std::fabs(x - 0.7) < 1e-9 && std::fabs(y) < 1e-9 && std::fabs(z - 0.83) < 1e-9);
  }
  const shape::PlacedMesh mesh = mesh_with_copies(b, hedge::kPlants);
  UT_CHECK(mesh.copies.size() == size_t(shrubs.size()) && mesh.kinds.size() == 1);
}

void print_hashes()
{
  for (const char *name : {"stand", "hedge"}) {
    printf("%s %s\n", name, hash_text(hash_graph_text(read_file(std::string(name) + ".graph.txt"))).c_str());
  }
  printf("grid %s\n", hash_text(stand_heights().grid()->hash()).c_str());
}

} // namespace

int main(int argc, char **argv)
{
  if (argc == 2 && !strcmp(argv[1], "--hashes")) {
    print_hashes();
    return ut_test_end();
  }
  test_declared();
  test_texts();
  test_missing();
  test_prototypes();
  test_placing();
  test_hedge();
  return ut_test_end();
}
