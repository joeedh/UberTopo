#pragma once

/* Documents with graphs that a test writes with DefMaker, for tests of what a block shows. */

#include "proc_generated_picks.h"
#include "proc_graph_from_text.h"

#include "../support/proc_placements.h"
#include "../support/proc_poses.h"

#include <functional>

namespace {

/* A document whose graphs are written with DefMaker. The outputs are called "901", "902" and so on. */
struct MakerDoc : World {
  using Make = std::function<void(test::DefMaker &)>;
  dcc::Generators gens;

  MakerDoc() : World(false), gens(lib)
  {
    scene = *cd::newScene(lib, "Scene");
    ctx.setScene(scene);
  }
  explicit MakerDoc(const Make &make) : MakerDoc() { root = graph(make); }

  Graph graph(const Make &make)
  {
    test::PlaceBench plain;
    plain.table = &test::product_table();
    test::DefMaker d(*plain.table, "d1");
    make(d);
    test::use_defs(plain, {&d});
    /* the outputs have the ids 901 and 902, which the document needs for a node */
    std::string text = str(proc::write_graph(plain.program, *plain.table, plain.layout).text);
    for (const char *line : {"\n  out 90", "\n  result 90"}) {
      for (size_t at = text.find(line); at != std::string::npos; at = text.find(line, at + 1)) {
        text[text.find('9', at)] = '7';
      }
    }
    const proc::Hash128 hash = proc::hash_graph_text(text);
    const std::string values = str(proc::write_values(plain.program, *plain.table, plain.layout, plain.values, hash));
    const TextGraphs graphs = graphs_from_text(*this, text);
    set_values(*this, graphs, values, hash, cd::BlockId());
    history.clear();
    return graphs.root();
  }
  /* A block that shows @p output, or all of them. */
  Shown show_output(const Graph &g, const char *output = "")
  {
    const Shown s = show("Shown", g);
    UT_CHECK(!*output || set_output(s, output));
    return s;
  }
};

/* Rows with these keys, 5 m apart. */
inline std::string keyed_rows(test::DefMaker &d, const std::vector<const char *> &keys, double y = 0)
{
  std::vector<test::Place> places;
  for (size_t i = 0; i < keys.size(); i++) {
    places.push_back({keys[i], 5.0 * double(i), y});
  }
  return d.add("place.points", {{"points", test::place_list(places, test::product_table())}});
}

} // namespace
