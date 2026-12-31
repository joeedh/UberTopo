#pragma once

/** \file
 * Values, intervals and shorter graphs. */

#include <cstdint>

#include "litestl/util/span.h"
#include "litestl/util/vector.h"
#include "ubertopo/implicit/eval/graph.h"

namespace ubertopo::implicit {

/** The memory that one thread needs to work with a model. It is reused, so nothing is allocated for each point or cube.
 *
 * To divide space: bound() a cube with the graph of the cube around it. If the interval has no zero, skip the cube.
 * Otherwise shorten() gives the graph for its parts and points. */
class Evaluator {
public:
  static constexpr int kBatch = 512;

  /** The model must outlive it. */
  explicit Evaluator(const Model &model);
  Evaluator(const Evaluator &) = delete;
  Evaluator &operator=(const Evaluator &) = delete;

  /** The root's values at @p count points in the graph's box. More than kBatch points are done in several batches. The
   * bits depend neither on the batch nor on which of the shorter graphs is used. */
  void values(const Graph &graph, const double *x, const double *y, const double *z, int count, double *out);

  /** The values of all nodes: node i's begin at out[i * count]. Up to kBatch points it allocates nothing. */
  void all_values(const Graph &graph, const double *x, const double *y, const double *z, int count, double *out);

  /** The root's interval in @p box, which must be in the graph's box. The program ends if it isn't, since the graph
   * doesn't hold there. */
  Interval bound(const Graph &graph, const Box &box);

  /** The intervals of all nodes from the last bound(). */
  util::span<const Interval> intervals() const
  {
    return {intervals_.data(), intervals_.size()};
  }

  /** Fills @p child with the graph of the last bound(), without what can't matter in that box. It gives the same bits
   * there. That graph must be unchanged since, and not be @p child.
   *
   * Marks are left out too. Only the whole graph tells who owns a point (owner.h). */
  void shorten(Graph &child);

private:
  /** What bound() finds out about a sweep or an extrude, for shorten(). */
  struct ListBound {
    double most_distance; /* parts further than this from the middle of the box are never nearest */
    Interval where[3];
  };

  /** The root's values go to @p out, or if @p all isn't null, those of all nodes go there. */
  void batch(const Graph &graph, const double *x, const double *y, const double *z, int count, double *out, double *all);
  Interval node_interval(const Graph &graph, const GraphNode &node, const Box &box);
  Interval shape_interval(const Graph &graph, const GraphNode &node);
  int32_t deciding_argument(const GraphNode &node) const;

  const Model &model_;
  util::Vector<double> slot_memory_;
  double *slots_ = nullptr; /* in slot_memory_, aligned to a cache line */
  int32_t slot_capacity_ = 0;
  util::Vector<const double *> pointers_; /* values of each node; null for a constant */

  const Graph *bounded_ = nullptr;
  Box box_;
  util::Vector<Interval> intervals_;
  util::Vector<ListBound> list_bounds_;
  util::Vector<double> part_distances_; /* as graph.parts */

  util::Vector<uint8_t> needed_;
  util::Vector<int32_t> replaced_by_, new_index_, last_use_, free_slots_;
};

} // namespace ubertopo::implicit
