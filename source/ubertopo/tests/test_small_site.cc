/* The fenced site as a graph (docs/plans/2026-12-28-small-site.md, stage 5): its texts and hashes. The graph is
 * data/proc/small_site.*. test_small_site_checks.cc looks at what stands where. */

#include "support/proc_run_times.h"
#include "support/site_bench.h"

#include <thread>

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
  test_texts();
  return ut_test_end();
}
