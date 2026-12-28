#pragma once

/* The fenced site (data/proc/small_site.*) as a document, with an object for each of its six outputs. */

#include "proc_counted_conversions.h"
#include "proc_graph_from_text.h"
#include "proc_list_edits.h"
#include "proc_terrain_proof.h"

#include "../support/site_bench.h"

namespace {

using namespace test::small_site;
using test::SitePlan;

const char *const kOutputs[] = {"tile", "site", "lamps", "trees", "shrubs", "masts"};

struct SiteDoc : World {
  std::string graph_text = test::read_file("small_site.graph.txt");
  std::string values_text = test::read_file("small_site.values.txt");
  Graph compound;
  KeptBridge bridge;
  std::vector<Shown> shown;

  SiteDoc() : World(false, load_counting), bridge(*this)
  {
    scene = *cd::newScene(lib, "Scene");
    ctx.setScene(scene);
    const TextGraphs graphs = graphs_from_text(*this, graph_text);
    root = graphs.root();
    compound = graphs.at(kCompound);
    set_values(*this, graphs, values_text, proc::hash_graph_text(graph_text), cd::BlockId(),
               add_heights_block(*this, SitePlan().heights()));
    history.clear();
  }
  /* A block for each output, all in one scene. */
  void show_all()
  {
    for (const char *name : kOutputs) {
      shown.push_back(show(name, root));
      UT_CHECK(set_output(shown.back(), name));
    }
  }
  bool set_gate(double degrees)
  {
    return edit(root, "Gate", [=](cd::GraphEdit &g) {
      return g.setLiteral(cd::NodeId{kCompoundNode}, key(kGateAngle), number(degrees));
    });
  }
  /* A field of a row in a list of the compound. */
  bool set_row(int64_t node, const char *list, int row, const char *field, double value)
  {
    return set_value(*this, compound,
                     "nodes[#" + std::to_string(node) + "].params." + list + "[" + std::to_string(row) + "]." + field,
                     number(value));
  }
};

} // namespace
