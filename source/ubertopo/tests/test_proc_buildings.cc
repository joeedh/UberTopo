/* Different buildings from one table (support/buildings_bench.h): the checks F2, F3 and F4 of plan 9
 * (docs/plans/2026-12-28-small-site/proof.md), errors in one row, threads and the size of the cache.
 *
 *   test_proc_buildings                all tests
 *   test_proc_buildings --times        measures 3, 30, 100 and 300 buildings
 *   test_proc_buildings --hash         prints the hash that the text of the values needs, after a change of the graph
 *   test_proc_buildings --dump FOLDER  writes the buildings as JSON, for pictures */

#include "support/buildings_bench.h"
#include "support/proc_run_times.h"
#include "support/proc_scene_dump.h"
#include "support/stand_bench.h"

#include <cstring>
#include <thread>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

/* ---- The files ---- */

void test_texts()
{
  const std::string graph = read_file("buildings.graph.txt"), values = read_file("buildings.values.txt");
  BuildingsBench b;
  UT_CHECK(view(write_graph(b.program, *b.table, b.layout).text) == graph);
  UT_CHECK(view(write_values(b.program, *b.table, b.layout, b.values, hash_graph_text(graph))) == values);

  b.run_ok();
  UT_CHECK(is_text("items " + hash_text(b.r.outputs[0].content_hash()) + "\n",
                   read_file("buildings.expected.txt").c_str()));
  UT_CHECK(b.items().size() == 12 && b.hashes().size() == 12);
  std::set<Hash128> different;
  for (int i = 0; i < b.items().size(); i++) {
    different.insert(b.building(i).hash());
    const topo::ValidationReport report = topo::validate(b.body(i).k, topo::ValidateLevel::Global);
    UT_CHECK(report.ok());
  }
  UT_CHECK(different.size() == 12);
  /* each stands on its lot. The long side of a body lies along its own x axis, so some of them are turned */
  Placements placed;
  string why;
  UT_CHECK(read_placements(b.items(), "items", PlacementRows::Instances, placed, why));
  const char *const names[] = {"width", "depth", "storeys"};
  const Cells &places = *b.items().find("frame");
  int turned = 0;
  for (int i = 0; i < placed.size(); i++) {
    double least[3] = {1e9, 1e9, 1e9}, most[3] = {-1e9, -1e9, -1e9};
    for (const auto &[id, face] : faces_of(b.body(i).k, b.body(i))) {
      for (const auto &loop : face.loops) {
        for (const Point3 &p : loop) {
          const double own[3] = {double(p[0]) * shape::kStep, double(p[1]) * shape::kStep, double(p[2]) * shape::kStep};
          double world[3];
          placed.matrix(i).point(own, world);
          for (int c = 0; c < 3; c++) {
            least[c] = std::min(least[c], world[c]);
            most[c] = std::max(most[c], world[c]);
          }
        }
      }
    }
    for (int c = 0; c < 3; c++) {
      const double number = b.items().find(names[c])->number(i);
      UT_CHECK(std::fabs(most[c] - least[c] - (c < 2 ? number : 3.5 + 3 * (number - 1) + 0.9)) < 0.001);
    }
    UT_CHECK(least[2] == 0);
    turned += std::fabs(places.number(i, 6)) > 0.1; /* z of the quaternion */
  }
  UT_CHECK(turned == 2);
}

/* ---- F2: every building is its own ---- */

std::string look(const Body &body)
{
  std::multiset<std::string> all;
  for (const auto &[id, face] : faces_of(body.k, body)) {
    std::string line = face.name + " " + face.material;
    for (const auto &loop : face.loops) {
      for (const Point3 &p : loop) {
        line += " " + std::to_string(p[0]) + "," + std::to_string(p[1]) + "," + std::to_string(p[2]);
      }
    }
    all.insert(line);
  }
  std::string out;
  for (const std::string &line : all) {
    out += line + "\n";
  }
  return out;
}

void test_each_its_own()
{
  std::vector<Lot> all = {{"north"}, {"south"}, {"west"}};
  BuildingsBench b;
  b.set_lots(all);
  b.run_ok();
  const std::map<std::string, Hash128> first = b.hashes();
  std::set<std::string> looks;
  for (int i = 0; i < 3; i++) {
    looks.insert(look(b.body(i)));
  }
  UT_CHECK(looks.size() == 3); /* equal sizes, and other windows */

  /* in another order each keeps its own, and no body is made again */
  std::rotate(all.begin(), all.begin() + 1, all.end());
  b.set_lots(all);
  b.run_ok();
  UT_CHECK(b.items().find("key")->text(0) == "south" && b.hashes() == first);
  UT_CHECK(b.bodies_made() == 0 && b.runs("row.number") == 0 && b.runs("row.seed") == 0);

  b.set_seed(8);
  b.run_ok();
  for (const auto &[key, hash] : b.hashes()) {
    UT_CHECK(!(hash == first.at(key)));
  }
}

/* The table without keys, so that the rows are equal but for their draw keys. */
void test_without_keys()
{
  std::string text = read_file("buildings.graph.txt");
  const size_t root = text.find("def d3 root");
  std::string nodes = text.substr(root);
  for (const char *node : {"12", "13", "14", "15"}) {
    nodes = replaced(nodes, std::string("  node ") + node + " column.by_text\n    keys = 11 values\n    before = none\n",
                     std::string("  node ") + node +
                         " random.value\n    param name \"n\"\n    items = 10 items\n    seed = value\n    from = value\n"
                         "    to = value\n");
  }
  text = text.substr(0, root) + nodes;
  text = replaced(text, "op row.number 1\n", "op random.value 1\nop row.number 1\n");
  text = replaced(text, "op column.by_text 1\n", "");
  BuildingsBench with_values, b(product_table(), text);
  const Hash128 graph = hash_graph_text(read_file("buildings.graph.txt"));
  std::string values = view(write_values(with_values.program, *b.table, with_values.layout, with_values.values, graph)).data();
  for (const char *node : {"12", "13", "14", "15"}) {
    const size_t at = values.find(std::string("list d3/") + node + ".numbers");
    size_t end = at;
    for (int line = 0; line < 13; line++) {
      end = values.find('\n', end) + 1;
    }
    const std::string size = std::string(node) == "14" ? "2" : std::string(node) == "15" ? "2.5" : "10";
    values.replace(at, end - at, std::string("value d3/") + node + ".seed 0\nvalue d3/" + node + ".from " + size +
                                     "\nvalue d3/" + node + ".to " + size + "\n");
  }
  Error error;
  values = replaced(values, hash_text(graph), hash_text(hash_graph_text(text)));
  if (!read_values(values, b.program, *b.table, b.layout, hash_graph_text(text), Limits(), b.values, error)) {
    fprintf(stderr, "%s\n", error.describe().c_str());
    UT_CHECK(false);
    return;
  }
  const TypeId type = b.table->find_type(kPlacePointType);
  ListBuilder points(b.table->type(type)->list);
  for (int i = 0; i < 3; i++) {
    Value v[4] = {Value(), number(20 * i), number(0), number(0)};
    v[0].type = kString;
    points.append(v);
  }
  b.set("d3", lots::kPoints, list_value(type, points.finish()));
  b.run_ok();
  UT_CHECK(b.items().size() == 3);
  std::set<PersistentId> keys;
  std::set<std::string> looks;
  for (int i = 0; i < 3; i++) {
    keys.insert((*b.items().draw_keys())[i]);
    looks.insert(look(b.body(i)));
  }
  UT_CHECK(keys.size() == 3 && looks.size() == 3);
}

/* ---- F3: the same as with a group node for each building ---- */

/* The graph without the row: d2 gets the numbers of a row and the seed as inputs, and the root has a node for each
 * building. */
void test_same_as_plain_groups()
{
  const std::vector<Lot> all = {{"office", 0, 0, 16, 10, 4, 2.5}, {"store", 30, 0, 20, 12, 1, 4}, {"annex", 60, 0, 8, 10, 2, 2}};
  /* the mapped graph also gives the seeds, so that the plain one can have them as typed numbers */
  std::string text = read_file("buildings.graph.txt");
  text = replaced(text, "  out 42 frame \"frame\"\n", "  out 42 frame \"frame\"\n  out 43 int \"seed\"\n");
  text = replaced(text, "  result 42 = 121 34\n", "  result 42 = 121 34\n  result 43 = 105 seed\n");
  text = replaced(text, "def d3 root\n  out 1 coll \"items\"\n", "def d3 root\n  out 1 coll \"items\"\n  out 2 column \"seeds\"\n");
  text = replaced(text, "  result 1 = 30 items\n", "  result 1 = 30 items\n  result 2 = 28 43\n");
  BuildingsBench file, mapped(product_table(), text);
  file.set_lots(all);
  file.run_ok();
  copy_values(file, mapped);
  mapped.run_ok();
  UT_CHECK(mapped.hashes() == file.hashes());
  const Cells &seeds = *static_cast<const ColumnValues &>(*mapped.r.outputs[1].object()).shared_cells();

  std::string plain = read_file("buildings.graph.txt");
  const size_t d2 = plain.find("def d2 group"), corners = plain.find("  node 111 ", d2), root = plain.find("def d3 root");
  std::string group = plain.substr(corners, root - corners);
  const char *const links[][2] = {{"101 value", "in 1"}, {"102 value", "in 5"}, {"103 value", "in 6"},
                                  {"104 value", "in 7"}, {"105 seed", "in 2"}};
  for (const auto &l : links) {
    for (size_t at; (at = group.find(std::string(" = ") + l[0] + "\n")) != std::string::npos;) {
      group.replace(at + 3, strlen(l[0]), l[1]);
    }
  }
  plain = plain.substr(0, d2) +
          "def d2 group\n  in 1 float \"width\"\n  in 2 int \"seed\"\n  in 3 string \"wall_material\"\n  in 5 float "
          "\"depth\"\n  in 6 float \"storeys\"\n  in 7 float \"spacing\"\n  out 41 proto \"prototype\"\n  out 42 frame \"frame\"\n" +
          group + "def d3 root\n  out 1 proto \"0\"\n  out 2 proto \"1\"\n  out 3 proto \"2\"\n";
  for (const char *node : {"101", "102", "103"}) {
    plain += std::string("  node ") + node + " group d2\n    1 = value\n    2 = value\n    3 = value\n    5 = value\n    6 = "
                                             "value\n    7 = value\n";
  }
  plain += "  result 1 = 101 41\n  result 2 = 102 41\n  result 3 = 103 41\nend\n";
  std::string used = "ubertopo-proc 1\n";
  for (size_t at = plain.find("op "); plain.compare(at, 3, "op ") == 0; at = plain.find('\n', at) + 1) {
    const std::string line = plain.substr(at, plain.find('\n', at) + 1 - at), op = line.substr(3, line.find(' ', 3) - 3);
    used += plain.find("\n  node") != std::string::npos && plain.find(" " + op + "\n") != std::string::npos ? line : "";
  }
  plain = used + plain.substr(plain.find("def d1"));
  BuildingsBench separate(product_table(), plain);
  separate.values.defs[size_t(separate.layout.order[0])] = file.values.defs[size_t(file.layout.order[0])];
  separate.values.defs[size_t(separate.layout.order[1])] = file.values.defs[size_t(file.layout.order[1])];
  Value wall;
  wall.type = kString;
  wall.s = "brick";
  for (int i = 0; i < 3; i++) {
    const Lot &lot = all[size_t(i)];
    const std::pair<int64_t, Value> inputs[] = {{1, number(lot.width)},   {2, whole(seeds.whole(i))}, {3, wall},
                                                {5, number(lot.depth)},   {6, number(lot.storeys)},
                                                {7, number(lot.spacing)}};
    for (const auto &[key, value] : inputs) {
      separate.set("d3", 101 + i, value, ValueSlot::Kind::Input, key);
    }
  }
  separate.run_ok();
  for (int i = 0; i < 3; i++) {
    const Prototype &a = as_prototype(*separate.r.outputs[i].object()), &b = mapped.building(i);
    const Body &x = static_cast<const Body &>(*a.content().object()), &y = mapped.body(i);
    /* also the ids: they come from the nodes inside the groups, and not from the row or the group's own node */
    UT_CHECK(a.content().content_hash() == b.content().content_hash() && a.hash() == b.hash());
    const BodyFaces p = faces_of(x.k, x), q = faces_of(y.k, y);
    UT_CHECK(p.size() == q.size() && p.size() > 20);
    for (const auto &[id, face] : p) {
      UT_CHECK(q.count(id) && q.at(id).same(face));
    }
  }
}

/* ---- F4: a change of one row leaves the others alone ---- */

void test_changes()
{
  std::vector<Lot> all = many_lots(30);
  BuildingsBench b;
  b.set_lots(all);
  b.run_ok();
  const std::map<std::string, Hash128> first = b.hashes();
  const auto changed_keys = [&] {
    std::set<std::string> out;
    for (const auto &[key, hash] : b.hashes()) {
      if (!first.count(key) || !(first.at(key) == hash)) {
        out.insert(key);
      }
    }
    return out;
  };

  /* moved: the numbers of its row are read again, and are the same */
  all[4].x += 3;
  b.set_lots(all);
  b.run_ok();
  UT_CHECK(changed_keys().empty() && b.bodies_made() == 0 && b.runs("row.number") == 4 && b.runs("row.seed") <= 1);

  /* wider */
  all[7].width = 20;
  b.set_lots(all);
  b.run_ok();
  UT_CHECK(changed_keys() == std::set<std::string>({"b7"}) && b.runs("body.finish") == 1 && b.runs("extrude") == 1);
  const int64_t ops = b.r.stats.op_runs;
  UT_CHECK(ops < 90);

  /* one more, and one less from the middle */
  all[7].width = 11.5;
  all.push_back({"new", 0, 90, 12, 9, 3, 3});
  b.set_lots(all);
  b.run_ok();
  UT_CHECK(changed_keys() == std::set<std::string>({"new"}) && b.runs("body.finish") == 1);
  all.erase(all.begin() + 10);
  b.set_lots(all);
  b.run_ok();
  UT_CHECK(changed_keys() == std::set<std::string>({"new"}) && b.bodies_made() == 0 && !b.hashes().count("b10"));

  /* what is the same for all rows changes all of them */
  b.set_wall_material("plaster");
  b.run_ok();
  UT_CHECK(changed_keys().size() == 30 && b.runs("body.finish") == 30 && b.runs("extrude") == 0);
}

/* ---- Errors ---- */

void test_errors()
{
  std::vector<Lot> all = many_lots(3);
  all[1].key = "store";
  all[1].width = 0;
  BuildingsBench b;
  b.set_lots(all);
  UT_CHECK(b.fails(ErrorCode::OpFailed, "d1/101 (instance 28/121/101, for row 1 (key \"store\")): profile.make: "));
  printf("%s\n", b.r.error.describe().c_str());

  /* without buildings the graph runs, and then it has some again */
  b.set_lots({});
  b.run_ok();
  UT_CHECK(b.items().size() == 0 && b.items().find("prototype")->type() == CellType::Prototype);
  b.set_lots(many_lots(2));
  b.run_ok();
  UT_CHECK(b.hashes().size() == 2);

  /* an op after the group fails, with buildings and without: a table with other rows gets the column */
  std::string text = read_file("buildings.graph.txt");
  text = replaced(text, "    items = 29 items\n    values = 28 41\n", "    items = 31 items\n    values = 28 41\n");
  text = replaced(text, "  result 1 = 30 items\n", "  node 31 place.points\n    before = none\n  result 1 = 30 items\n");
  BuildingsBench other(product_table(), text);
  const TypeId type = other.table->find_type(kPlacePointType);
  for (const std::vector<Lot> &rows : {std::vector<Lot>(), many_lots(2)}) {
    b.set_lots(rows);
    copy_values(b, other);
    ListBuilder points(other.table->type(type)->list);
    Value v[4] = {Value(), number(0), number(0), number(0)};
    v[0].type = kString;
    v[0].s = "alone";
    points.append(v);
    other.values.defs[size_t(other.program.root)].resize(b.values.defs[size_t(b.program.root)].size() + 1);
    other.set("d3", 31, list_value(type, points.finish()));
    UT_CHECK(other.fails(ErrorCode::OpFailed, "input values is from d3/28 (instance 28)"));
  }
}

/* ---- The same whoever runs it ---- */

/* The hashes of three runs: all, one row changed, and as before. With a table and a cache of its own, because no two
 * threads may share them. */
std::string three_runs(int64_t cache_limit)
{
  const OpTable table = make_product_table();
  BuildingsBench b(table);
  b.cache.set_limit(cache_limit);
  std::string out;
  std::vector<Lot> all = many_lots(8);
  for (const double width : {8.0, 9.25, 8.0}) {
    all[0].width = width;
    b.set_lots(all);
    if (!b.attempt()) {
      return b.r.error.describe().c_str();
    }
    out += hash_text(b.r.outputs[0].content_hash()) + "\n";
  }
  return out;
}

void test_threads_and_caches()
{
  const std::string want = three_runs(Cache::kDefaultLimit);
  UT_CHECK(want.size() == 99 && want.substr(0, 33) == want.substr(66) && want.substr(0, 33) != want.substr(33, 33));
  for (const int64_t limit : {int64_t(0), int64_t(100'000), int64_t(1) << 20}) {
    UT_CHECK(three_runs(limit) == want);
  }
  for (const int count : {4, 8}) {
    std::vector<std::string> got(static_cast<size_t>(count));
    std::vector<std::thread> threads;
    for (std::string &mine : got) {
      threads.emplace_back([&mine] { mine = three_runs(Cache::kDefaultLimit); });
    }
    for (std::thread &t : threads) {
      t.join();
    }
    for (const std::string &mine : got) {
      UT_CHECK(mine == want);
    }
  }
}

/* ---- Times ---- */

void print_times()
{
  for (const int count : {3, 30, 100, 300}) {
    printf("%d buildings\n", count);
    const std::vector<Lot> all = many_lots(count + 1);
    const std::vector<Lot> before(all.begin(), all.end() - 1);
    BuildingsBench b(timed_table());
    b.set_lots(before);
    const int rounds = count > 100 ? 5 : 9;
    print_run("first", b, rounds, [&](int) {
      b.cache.clear();
      b.set_lots(before);
    });
    const double bytes = double(b.cache.bytes());
    print_run("nothing changed", b, rounds, [](int) {});
    print_run("one more row", b, rounds, [&](int i) {
      b.set_lots(before);
      b.run_ok();
      std::vector<Lot> more = all;
      more.back().width += 0.01 * i;
      b.set_lots(more);
    });
    print_run("one row wider", b, rounds, [&](int i) {
      std::vector<Lot> wider = before;
      wider[1].width += 0.01 * (i + 1);
      b.set_lots(wider);
    });
    print_run("one row moved", b, rounds, [&](int i) {
      std::vector<Lot> moved = before;
      moved[1].x += 0.01 * (i + 1);
      b.set_lots(moved);
    });
    b.set_lots(before);
    print_run("other wall material", b, rounds, [&](int i) { b.set_wall_material(("m" + std::to_string(i)).c_str()); });
    printf("  the cache has %.1f MB after the first run, %.2f MB for each building\n", bytes / 1048576,
           bytes / 1048576 / count);
  }
}

} // namespace

int main(int argc, char **argv)
{
  if (argc == 2 && !strcmp(argv[1], "--times")) {
    print_times();
    return ut_test_end();
  }
  if (argc == 2 && !strcmp(argv[1], "--hash")) {
    /* of the graph's text, and what buildings.expected.txt has */
    BuildingsBench b;
    b.run_ok();
    printf("%s\nitems %s\n", hash_text(hash_graph_text(read_file("buildings.graph.txt"))).c_str(),
           hash_text(b.r.outputs[0].content_hash()).c_str());
    return ut_test_end();
  }
  if (argc == 3 && !strcmp(argv[1], "--dump")) {
    BuildingsBench b;
    b.run_ok();
    SceneJson scene;
    scene.add(b.items());
    UT_CHECK(scene.write(std::string(argv[2]) + "/buildings.json"));
    return ut_test_end();
  }
  test_texts();
  test_each_its_own();
  test_without_keys();
  test_same_as_plain_groups();
  test_changes();
  test_errors();
  test_threads_and_caches();
  return ut_test_end();
}
