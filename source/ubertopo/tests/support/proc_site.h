#pragma once

/* The proof graphs of proc_barriers_proof.h, read from their texts and run without coredcc. */

#include "proc_barriers_proof.h"
#include "shape_paths.h"

namespace ubertopo::test {

/** One of the graphs with the values of its file. */
struct Site : Bench {
  using Kind = ValueSlot::Kind;
  std::string name, root;

  explicit Site(const std::string &graph, const OpTable &ops = product_table()) : name(graph)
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
  /** Another value for an input of a node in the root. */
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
  /** 0 is flat ground. */
  Site &rise(double v)
  {
    return give(kRiseInput, number(v), kHillsNode);
  }
  const Collection &rows(int output) const
  {
    return static_cast<const Collection &>(*r.outputs[output].object());
  }
};

} // namespace ubertopo::test
