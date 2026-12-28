#pragma once

/* The graphs of plan 8 (docs/plans/2026-12-27-vegetation-stand/proof.md) as documents, made from their texts. */

#include "proc_generated_rig.h"
#include "proc_graph_from_text.h"
#include "proc_terrain_proof.h"

#include "../support/stand_bench.h"

namespace {

using test::Heights;

/* A graph with one of its files of values. */
struct Files {
  const char *graph, *values;
  /* null for a graph without ground */
  const Heights *ground;
};
inline Files small_stand()
{
  static const Heights h = test::stand_heights();
  return {"stand", "stand", &h};
}
inline Files large_stand()
{
  static const Heights h = test::large_heights();
  return {"stand", "stand.large", &h};
}
constexpr Files kHedge = {"hedge", "hedge", nullptr};

struct TextWorld : World {
  std::string graph_text, values_text;

  explicit TextWorld(const Files &files)
      : World(false), graph_text(test::read_file(std::string(files.graph) + ".graph.txt")),
        values_text(test::read_file(std::string(files.values) + ".values.txt"))
  {
    scene = *cd::newScene(lib, "Scene");
    ctx.setScene(scene);
    const TextGraphs graphs = graphs_from_text(*this, graph_text);
    root = graphs.root();
    set_values(*this, graphs, values_text, proc::hash_graph_text(graph_text), cd::BlockId(),
               files.ground ? add_heights_block(*this, *files.ground) : cd::PropValue());
    history.clear();
  }
};

inline bool set_noise(World &w, double limit)
{
  return w.edit(w.root, "Noise", [=](cd::GraphEdit &g) {
    return g.setLiteral(cd::NodeId{test::stand::kMasks}, key(6), number(limit));
  });
}

} // namespace
