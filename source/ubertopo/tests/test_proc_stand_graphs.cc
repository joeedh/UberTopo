/* The proof graphs of plan 8 as text, data/proc/stand.* and hedge.* (docs/plans/2026-12-27-vegetation-stand/proof.md),
 * before all of their ops are built. The missing ones are declared in proc_planned_ops.h.
 *
 *   test_proc_stand_graphs           all tests
 *   test_proc_stand_graphs --times   measures what is built of the stand, for the tiles of 600 m and 2 km
 *   test_proc_stand_graphs --hashes  prints the hashes that the texts of the values need, after a change of a graph */

#include "support/body_copies_check.h"
#include "support/proc_op_times.h"
#include "support/proc_planned_ops.h"
#include "support/proc_stand_proof.h"
#include "support/scatter_bench.h"

#include "ubertopo/proc/nodes/scatter/spacing.h"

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

  /* @p more_values go before the end, or before the grids. The values are those of @p values_name, or of @p name. */
  PartBench(const std::string &name, const std::vector<Out> &outs, const std::vector<Change> &changes = {},
            const std::string &more_nodes = "", const std::string &more_values = "",
            const std::string &values_name = "")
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
    std::string numbers = read_file((values_name.empty() ? name : values_name) + ".values.txt");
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
  UT_CHECK(PartBench("stand", {{"coll", "102 41"}}).fails(ErrorCode::OpFailed, "isn't built yet"));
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

/* Three of the masks aren't built, so only the noise takes plants away. */
const PartBench::Change kOnlyNoise = {"    items = in 1\n    flags = 113 flags\n",
                                      "    items = in 1\n    flags = 102 flags\n"};

/* How many plants of the species that have the radii 4, 3 and 1.5 m, and the ground that the circles cover. */
struct Species {
  int count[3] = {};
  double covered = 0;
};
std::vector<Circle> circles_of(const Collection &plants, Species &all)
{
  const Cells *species = plants.find("species"), *scales = plants.find("scale"), *frames = plants.find("frame");
  std::vector<Circle> out;
  UT_CHECK(species && scales && frames);
  for (int i = 0; species && scales && frames && i < plants.size(); i++) {
    const std::string_view name = species->text(i);
    const int kind = name == "oak" ? 0 : name == "pine" ? 1 : 2;
    const double kRadii[3] = {4, 3, 1.5}, radius = kRadii[kind] * scales->number(i);
    all.count[kind]++;
    all.covered += 3.14159265358979 * radius * radius;
    out.push_back({frames->number(i, 0), frames->number(i, 1), radius});
  }
  return out;
}

/* The tile with its road, and the groups `seedlings`, `masks` and `placing`. */
void test_placing()
{
  PartBench b("stand", {{"coll", "103 41"}, {"coll", "45 items"}, {"terrain", "16 terrain"}, {"coll", "101 41"}},
              {kOnlyNoise});
  b.heights();
  b.run_ok();
  UT_CHECK(is_good_ground(static_cast<const Body &>(*b.placed(1).prototype(0).content().object())));

  const Placements plants = b.placed(0);
  const Cells *species = b.rows(0).find("species");
  const Cells *scales = b.rows(0).find("scale");
  /* of 40,000 seedlings */
  Species all;
  const std::vector<Circle> circles = circles_of(b.rows(3), all);
  UT_CHECK(circles.size() > 4800 && circles.size() < 5800 && species && scales);
  UT_CHECK(plants.size() > 0.6 * circles.size() && plants.size() < 0.95 * circles.size());
  for (size_t i = 0; i < circles.size(); i++) {
    for (size_t k = 0; k < i; k++) {
      UT_CHECK(!too_close(circles[i], circles[k]));
    }
  }
  /* large plants win: section 3 of the plan */
  const double kShares[3] = {0.47, 0.16, 0.37};
  for (int kind = 0; kind < 3; kind++) {
    UT_CHECK(std::fabs(double(all.count[kind]) / double(circles.size()) - kShares[kind]) < 0.03);
  }
  /* turns that have nothing to do with sizes and species */
  std::vector<double> sizes, turns, oaks;
  for (int i = 0; species && i < plants.size(); i++) {
    const Frame f = plants.frame(i);
    UT_CHECK(plants.scale(i) >= 0.7 && plants.scale(i) < 1.3 && f.turn[1] == 0 && f.turn[2] == 0);
    sizes.push_back(plants.scale(i));
    turns.push_back(std::atan2(f.turn[3], f.turn[0]));
    oaks.push_back(species->text(i) == "oak");
  }
  UT_CHECK(std::fabs(correlation(sizes, turns)) < 0.06 && std::fabs(correlation(turns, oaks)) < 0.06);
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

  /* another shape of the oaks runs only what needs a prototype */
  const Collection before = b.rows(0);
  const char *const kEarlier[] = {"sample.lattice", "random.pick", "random.value", "column.by_text", "prune.spacing"};
  const char *const kOfPlaces[] = {"ground.height", "place.offset", "random.turn", "place.turn", "column.join_text"};
  b.set("d9", stand::kOak, whole(12), ValueSlot::Kind::Input, 8);
  b.run_ok();
  for (const char *op : kEarlier) {
    UT_CHECK(b.runs(op) == 0);
  }
  for (const char *op : kOfPlaces) {
    UT_CHECK(b.runs(op) == 0);
  }
  UT_CHECK(b.runs("field.noise") == 0 && b.runs("filter") == 0);
  UT_CHECK(b.runs("revolve") == 3 && b.runs("column.lookup") == 1 && b.runs("place.at") == 1);
  UT_CHECK(b.rows(0).ids()->hash() == before.ids()->hash());

  /* a lower limit of the noise runs the masks' last steps and the placing. All plants that were there stay as they
   * are */
  b.set("d9", stand::kMasks, number(-0.3), ValueSlot::Kind::Input, 6);
  b.run_ok();
  UT_CHECK(b.runs("field.noise") == 0 && b.runs("prune.spacing") == 0 && b.runs("revolve") == 0);
  UT_CHECK(b.runs("filter") == 1 && b.runs("place.at") == 1);
  for (const char *op : kOfPlaces) {
    UT_CHECK(b.runs(op) == 1);
  }
  const Collection &after = b.rows(0);
  Vector<int, 1> kept;
  for (const PersistentId &id : before.ids()->all()) {
    const int row = int(after.ids()->all().index_of(id));
    UT_CHECK(row >= 0);
    kept.append(std::max(row, 0));
  }
  UT_CHECK(after.size() > before.size());
  const Collection same = after.some_rows(kept);
  for (const char *name : {"frame", "scale", "species"}) {
    UT_CHECK(same.find(name)->hash() == before.find(name)->hash());
  }
}

void test_hedge()
{
  PartBench b("hedge", {});
  b.run_ok();
  const Placements shrubs = b.placed(hedge::kPlants), boxes = b.placed(hedge::kBoxes);
  UT_CHECK(shrubs.size() > 40 && boxes.size() == (shrubs.size() + 9) / 10);
  check_plant(static_cast<const Body &>(*shrubs.prototype(0).content().object()), 1.6, 0.2, 0.6);
  /* a box touches its shrub's crown at the nest, which moves with the shrub's size and turn, and is outside. The box
   * itself has its own size */
  std::set<double> sizes;
  for (int i = 0; i < shrubs.size(); i++) {
    UT_CHECK(shrubs.scale(i) >= 0.8 && shrubs.scale(i) < 1.2);
    sizes.insert(shrubs.scale(i));
  }
  UT_CHECK(int(sizes.size()) == shrubs.size());
  for (int i = 0; i < boxes.size(); i++) {
    const double size = shrubs.scale(10 * i), middle[3] = {0.1, 0.1, 0.15};
    const double want[3] = {0.6 * size + 0.1, 0, 0.83 * size};
    double at[3], nest[3];
    boxes.matrix(i).point(middle, at);
    matrix_of(shrubs.frame(10 * i)).point(want, nest);
    UT_CHECK(boxes.scale(i) == 1 && is_near(at, nest, 1e-9));
  }
  const shape::PlacedMesh mesh = mesh_with_copies(b, hedge::kPlants);
  UT_CHECK(mesh.copies.size() == size_t(shrubs.size()) && mesh.kinds.size() == 1);
}

/* ---- Times ---- */

/* What the functions of the ops took in one run, and what the cache got from each op until the next one was called: its
 * results, and their copies with other ids if they entered or left a group. */
struct OpCosts {
  std::map<std::string, double> ms, bytes;
  const Cache *cache = nullptr;
  std::string last;
  int64_t before = 0;

  void end_last()
  {
    bytes[last] += double(cache->bytes() - before);
    before = cache->bytes();
  }
  void start(const Cache &of)
  {
    *this = OpCosts();
    cache = &of;
    before = of.bytes();
  }
};
OpCosts costs;
std::map<std::string, OpFn> op_fns;

void timed_op(OpCall &call)
{
  costs.end_last();
  costs.last = call.op().name.c_str();
  const auto start = OpTimer::Clock::now();
  op_fns[costs.last](call);
  costs.ms[costs.last] += OpTimer::ms_since(start);
}

const OpTable &timed_table()
{
  static const OpTable table = [] {
    OpTable t = table_with_planned_ops();
    for (int i = 0; i < t.op_count(); i++) {
      OpDef &op = const_cast<OpDef &>(*t.op(i)); /* the table is ours */
      op_fns[op.name.c_str()] = op.fn;
      op.fn = op.fn ? timed_op : nullptr;
    }
    return t;
  }();
  return table;
}

void print_plants(const char *what, const Collection &plants, double side)
{
  Species all;
  circles_of(plants, all);
  const double n = std::max(plants.size(), 1);
  printf("  %-28s %7d, %5.0f for each hectare, oak pine hazel %4.1f %4.1f %4.1f %%, circles cover %4.1f %%\n", what,
         plants.size(), n / (side * side / 10000), 100 * all.count[0] / n, 100 * all.count[1] / n,
         100 * all.count[2] / n, 100 * all.covered / (side * side));
}

/* Medians of several runs, each after @p change. */
void print_runs(PartBench &b, const char *what, const std::function<void(int)> &change)
{
  constexpr int kRuns = 7;
  std::vector<double> all;
  std::map<std::string, std::vector<double>> each;
  for (int i = 0; i < kRuns; i++) {
    change(i);
    costs.start(b.cache);
    const auto start = OpTimer::Clock::now();
    b.run_ok();
    all.push_back(OpTimer::ms_since(start));
    costs.end_last();
    costs.bytes[costs.last] += double(b.r.stats.thrown_out.bytes);
    for (const auto &[name, ms] : costs.ms) {
      each[name].push_back(ms);
    }
  }
  const double run = OpTimer::median(all);
  std::vector<std::pair<double, std::string>> ops;
  double sum = 0;
  for (const auto &[name, times] : each) {
    ops.push_back({OpTimer::median(times), name});
    sum += ops.back().first;
  }
  std::sort(ops.rbegin(), ops.rend());
  printf("  %s: %.0f ms, of which %.0f outside the ops. New values %.1f MB, the cache %.1f MB\n", what, run, run - sum,
         double(b.r.stats.result_bytes + b.r.stats.renamed_bytes) / (1 << 20), double(b.cache.bytes()) / (1 << 20));
  for (const auto &[ms, name] : ops) {
    const double mb = costs.bytes[name] / (1 << 20);
    if (ms >= 0.01 * run || mb >= 1) {
      printf("    %-18s %7.1f ms %7.1f MB\n", name.c_str(), ms, mb);
    }
  }
}

void print_times()
{
  const struct {
    const char *values, *what;
    double side;
  } tiles[] = {{"stand", "600 m", 600}, {"stand.large", "2 km", 2000}};
  for (const auto &tile : tiles) {
    printf("%s\n", tile.what);
    const auto heights = [&](PartBench &b) {
      b.set(b.program.defs[b.program.root].label.c_str(), tile::kGrid,
            heights_value(tile.side > 600 ? large_heights() : stand_heights(), *b.table));
    };
    PartBench seedlings("stand", {{"coll", "101 41"}}, {{"  result 41 = 108 match\n", "  result 41 = 106 items\n"}}, "",
                        "", tile.values);
    seedlings.run_ok();
    print_plants("seedlings", seedlings.rows(0), tile.side);
    PartBench b("stand", {{"coll", "103 41"}, {"coll", "101 41"}, {"terrain", "16 terrain"}}, {kOnlyNoise}, "", "",
                tile.values);
    b.table = &timed_table();
    costs.start(b.cache);
    heights(b);
    b.run_ok();
    print_plants("after the spacing", b.rows(1), tile.side);
    for (const double above : {-1.0, -0.4, -0.3, -0.2, -0.1, 0.0, 0.1}) {
      b.set("d9", stand::kMasks, number(above), ValueSlot::Kind::Input, 6);
      b.run_ok();
      print_plants(("noise above " + std::to_string(above).substr(0, 4)).c_str(), b.rows(0), tile.side);
    }
    b.set("d9", stand::kMasks, number(-0.2), ValueSlot::Kind::Input, 6);
    print_runs(b, "first run", [&](int) { b.cache.clear(); });
    print_runs(b, "another limit of the noise", [&](int i) {
      b.set("d9", stand::kMasks, number(-0.2 + 0.001 * (i + 1)), ValueSlot::Kind::Input, 6);
    });
    print_runs(b, "another shape of the oaks",
               [&](int i) { b.set("d9", stand::kOak, whole(17 + i), ValueSlot::Kind::Input, 8); });
  }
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
  if (argc == 2 && !strcmp(argv[1], "--times")) {
    print_times();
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
