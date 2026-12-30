/* The fenced site as a graph (docs/plans/2026-12-28-small-site.md, stage 5): its texts and hashes. The graph is
 * data/proc/small_site.*. test_small_site_checks.cc looks at what stands where. */

#include "support/outline_list.h"
#include "support/proc_run_times.h"
#include "support/site_bench.h"

#include <map>
#include <set>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

/* What small_site.expected.txt has: the hash of each output. */
std::string hashes_of(const Bench &b)
{
  const char *const names[] = {"tile", "site", "lamps", "trees", "shrubs", "masts"};
  std::string out;
  for (int i = 0; i < 6; i++) {
    out += std::string(names[i]) + " " + hash_text(b.r.outputs[i].content_hash()) + "\n";
  }
  return out;
}

void test_texts()
{
  const std::string graph = read_file("small_site.graph.txt"), values = read_file("small_site.values.txt");
  SiteBench b(false);
  UT_CHECK(view(write_graph(b.program, *b.table, b.layout).text) == graph);
  UT_CHECK(view(write_values(b.program, *b.table, b.layout, b.values, hash_graph_text(graph))) == values);
  b.run_ok();
  UT_CHECK(is_text(hashes_of(b), read_file("small_site.expected.txt").c_str()));
  /* a SitePlan starts with the same tables */
  b.use_plan(SitePlan());
  UT_CHECK(view(write_values(b.program, *b.table, b.layout, b.values, hash_graph_text(graph))) == values);
}

/* ---- What a change makes again ---- */

/* The bodies of the buildings, by the key of their place. */
std::map<std::string, std::string> buildings_of(const SiteBench &b)
{
  std::map<std::string, std::string> out;
  const AssemblyTables &parts = b.assembly(small_site::kParts);
  for (int t = 0; t < parts.size(); t++) {
    if (view(parts.name(t)) != "buildings") {
      continue;
    }
    const Collection &rows = parts.items(t);
    const Cells &keys = *b.rows(small_site::kBuildings).find("key");
    Placements all;
    string why;
    UT_CHECK(read_placements(rows, "items", PlacementRows::Instances, all, why));
    UT_CHECK(rows.size() == b.rows(small_site::kBuildings).size());
    for (int row = 0; row < rows.size(); row++) {
      out[std::string(keys.text(row))] = hash_text(all.prototype(row).content().content_hash());
    }
  }
  return out;
}

void test_changes()
{
  SitePlan p;
  SiteBench b;
  b.use_plan(p);
  b.run_ok();
  std::map<std::string, std::string> before = buildings_of(b);
  UT_CHECK(before.size() == 3);
  /* Expects that the buildings @p keys are other bodies than before, or new, and that so many bodies were finished. */
  const auto change = [&](const char *what, const std::set<std::string> &keys, int64_t bodies) {
    b.use_plan(p);
    b.run_ok();
    std::set<std::string> changed;
    const std::map<std::string, std::string> now = buildings_of(b);
    for (const auto &[key, hash] : now) {
      if (!before.count(key) || before.at(key) != hash) {
        changed.insert(key);
      }
    }
    UT_CHECK(changed == keys && b.runs("body.finish") == bodies && b.runs("extrude") == int64_t(keys.size()));
    printf("  %-16s %3d ops run, %d bodies finished\n", what, int(b.r.stats.op_runs), int(b.runs("body.finish")));
    before = now;
  };
  p.gate_angle = 10;
  change("the gate", {}, 0);
  UT_CHECK(b.r.stats.op_runs <= 6 && b.runs("place.joint") == 1);
  p.masts[1].pan = 100;
  p.masts[1].tilt = 40;
  change("a camera", {}, 0);
  UT_CHECK(b.r.stats.op_runs <= 10 && b.runs("assembly.place") == 1);
  p.masts[1].x = 38;
  change("a mast moved", {}, 0);
  p.lamps.push_back({"l7", 35, 5, 90});
  change("one more lamp", {}, 0);
  UT_CHECK(b.runs("terrain.body") == 0);
  p.places[0].x += 1;
  change("the office moved", {}, 0);
  /* the fence follows the ground, which is another one beside a wider store */
  p.places[1].width = 21;
  change("the store wider", {"store"}, 2);
  p.places.push_back({"shed", -14, 6, 30, 6, 5, 1, 2});
  change("a shed", {"shed"}, 1);
  p.places.erase(p.places.begin());
  change("no office", {}, 0);
  change("nothing", {}, 0);
  UT_CHECK(b.r.stats.op_runs == 0);
}

/* The outlines of all buildings are in one list, and a changed corner makes only its own building again. */
void test_outlines()
{
  SitePlan p;
  SiteBench b;
  std::vector<OutlineEntry> corners = {{"office", "a", 0, 0}, {"office", "b", 16, 0}, {"office", "c", 16, 5.5},
                                       {"office", "d", 6, 5.5}, {"office", "e", 6, 10}, {"office", "f", 0, 10}};
  const auto give = [&] {
    b.set(small_site::kBuilding, small_site::kOutlines, outline_entries(corners, *b.table));
    b.run_ok();
  };
  give();
  std::map<std::string, std::string> before = buildings_of(b);
  const auto change = [&](const char *key, int64_t roofs) {
    give();
    std::map<std::string, std::string> now = buildings_of(b);
    UT_CHECK(now.at(key) != before.at(key) && b.runs("body.finish") == 1 && b.runs("extrude") == 1 &&
             b.runs("roof.pitched") == roofs && b.runs("terrain.body") == 0);
    std::swap(now, before);
    now[key] = before.at(key);
    UT_CHECK(now == before);
  };
  corners[2].y = corners[3].y = 5;
  change("office", 1);
  for (const OutlineEntry &e : std::vector<OutlineEntry>{{"store", "a", 0, 0}, {"store", "b", 20, 0}, {"store", "c", 20, 12},
                                                         {"store", "d", 10, 12}, {"store", "e", 10, 8}, {"store", "f", 0, 8}})
  {
    corners.push_back(e);
  }
  change("store", 0);
  /* the table says which building has a pitched roof */
  p.places[1].pitch = 0.5;
  b.use_plan(p);
  change("store", 1);
  corners[0].x = 20;
  b.set(small_site::kBuilding, small_site::kOutlines, outline_entries(corners, *b.table));
  UT_CHECK(b.fails(ErrorCode::OpFailed, "profile.pick: the outline \"office\": "));
}

/* ---- Times ---- */

void print_times()
{
  const SitePlan first;
  SiteBench b(false, timed_table());
  const auto after = [&](const char *what, int rounds, auto &&change) {
    b.use_plan(first);
    b.run_ok();
    print_run(what, b, rounds, [&](int i) {
      SitePlan p;
      change(p, i + 1);
      b.use_plan(p);
    });
  };
  print_run("first", b, 9, [&](int) {
    b.cache.clear();
    b.use_plan(first);
  });
  printf("  all values: %.1f MB\n", double(b.cache.bytes()) / 1048576);
  after("nothing changed", 9, [](SitePlan &, int) {});
  after("the gate opened", 9, [](SitePlan &p, int i) { p.gate_angle -= i; });
  after("a mast moved", 9, [](SitePlan &p, int i) { p.masts[0].x += 0.1 * i; });
  after("a camera turned", 9, [](SitePlan &p, int i) { p.masts[0].pan += i; });
  after("a lamp moved", 9, [](SitePlan &p, int i) { p.lamps[2].y += 0.1 * i; });
  after("the store moved", 9, [](SitePlan &p, int i) { p.places[1].x += 0.1 * i; });
  after("the store wider", 9, [](SitePlan &p, int i) { p.places[1].width += 0.1 * i; });
  after("the road moved", 9, [](SitePlan &p, int i) { p.move_road(-0.1 * i); });
  after("300 lamps", 5, [](SitePlan &p, int i) {
    for (int k = 0; k < 294; k++) {
      p.lamps.push_back({"m" + std::to_string(k), -20.0 + 2 * (k % 30), 0.01 * i + 3 * (k / 30), 0});
    }
  });
  after("300 masts", 5, [](SitePlan &p, int i) {
    for (int k = 0; k < 296; k++) {
      p.masts.push_back({"m" + std::to_string(k), -20.0 + 2 * (k % 30), 0.01 * i + 3 * (k / 30), 10, 10});
    }
  });
}

} // namespace

int main(int argc, char **argv)
{
  if (argc == 3 && !strcmp(argv[1], "--write")) {
    /* the texts as the library writes them, and the hashes */
    SiteBench b(false);
    b.use_plan(SitePlan());
    const GraphText graph = write_graph(b.program, *b.table, b.layout);
    b.run_ok();
    const std::pair<const char *, std::string> files[] = {
        {"graph", graph.text.c_str()},
        {"values", write_values(b.program, *b.table, b.layout, b.values, graph.hash).c_str()},
        {"expected", hashes_of(b)}};
    for (const auto &[name, text] : files) {
      FILE *f = fopen((std::string(argv[2]) + "/small_site." + name + ".txt").c_str(), "wb");
      UT_CHECK(f && fwrite(text.data(), 1, text.size(), f) == text.size());
      fclose(f);
    }
    return ut_test_end();
  }
  if (argc == 2 && !strcmp(argv[1], "--hash")) {
    printf("%s %s\n", hash_text(hash_graph_text(read_file("small_site.graph.txt"))).c_str(),
           hash_text(grid_hash(heights_value(SitePlan().heights()))).c_str());
    return ut_test_end();
  }
  if (argc == 2 && !strcmp(argv[1], "--times")) {
    print_times();
    return ut_test_end();
  }
  test_texts();
  test_changes();
  test_outlines();
  return ut_test_end();
}
