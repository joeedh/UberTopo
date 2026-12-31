/* Leaves out of a graph what can't matter in a box. */

#include <algorithm>
#include <cstdio>
#include <cstdlib>

#include "ubertopo/implicit/eval/evaluator.h"
#include "ubertopo/implicit/eval/rounding.h"

namespace ubertopo::implicit {

/** Which of its arguments (0 to 2) the node is equal to everywhere in the box, to the bit, or -1. An interval that could
 * hold an infinite value or not-a-number decides nothing, since its ends are infinite. */
int32_t Evaluator::deciding_argument(const GraphNode &node) const
{
  const auto arg = [&](int j) -> const Interval & { return intervals_[node.arg[j]]; };
  switch (node.op) {
    case Op::mark:
      return 0;
    case Op::min:
      return arg(0).hi < arg(1).lo ? 0 : arg(1).hi < arg(0).lo ? 1 : -1;
    case Op::max:
      return arg(0).lo > arg(1).hi ? 0 : arg(1).lo > arg(0).hi ? 1 : -1;
    case Op::where:
      return arg(0).lo > 0.5 ? 1 : arg(0).hi < 0.5 ? 2 : -1;
    case Op::smooth_union: {
      /* The rounded difference of two values is at least that of the ends, so the blend is exactly 0. */
      const double most = larger(arg(2).hi, kLeastBlend);
      return arg(1).lo - arg(0).hi >= most ? 0 : arg(0).lo - arg(1).hi >= most ? 1 : -1;
    }
    default:
      return -1;
  }
}

void Evaluator::shorten(Graph &child)
{
  if (!bounded_ || &child == bounded_) {
    fprintf(stderr, "implicit::Evaluator::shorten: no bound() before it, or the graph itself as the result\n");
    abort();
  }
  const Graph &graph = *bounded_;
  const int32_t count = int32_t(graph.nodes.size());
  needed_.resize<false>(size_t(count));
  replaced_by_.resize<false>(size_t(count));
  new_index_.resize<false>(size_t(count));
  std::fill(needed_.data(), needed_.data() + count, uint8_t(0));

  needed_[count - 1] = 1;
  for (int32_t i = count - 1; i >= 0; i--) {
    if (!needed_[i]) {
      continue;
    }
    const GraphNode &node = graph.nodes[i];
    const int32_t j = deciding_argument(node);
    replaced_by_[i] = j < 0 ? -1 : node.arg[j];
    if (j >= 0) {
      needed_[node.arg[j]] = 1;
      continue;
    }
    for (const int32_t a : node.arg) {
      if (a >= 0) {
        needed_[a] = 1;
      }
    }
  }

  child.nodes.clear();
  child.parts.clear();
  child.lists.clear();
  child.box = box_;
  for (int32_t i = 0; i < count; i++) {
    if (!needed_[i]) {
      continue;
    }
    if (replaced_by_[i] >= 0) {
      new_index_[i] = new_index_[replaced_by_[i]];
      continue;
    }
    GraphNode node = graph.nodes[i];
    for (int32_t &a : node.arg) {
      if (a >= 0) {
        a = new_index_[a];
      }
    }
    if (node.list >= 0) {
      const PartList &from = graph.lists[node.list];
      const ListBound &bound = list_bounds_[node.list];
      PartList list;
      std::copy(bound.where, bound.where + 3, list.where);
      const bool all = bound.most_distance == std::numeric_limits<double>::infinity();
      list.first = int32_t(child.parts.size());
      for (int32_t part = from.first; part < from.first + from.count; part++) {
        if (all || part_distances_[part] <= bound.most_distance) {
          child.parts.append(graph.parts[part]);
        }
      }
      list.count = int32_t(child.parts.size()) - list.first;
      list.inside_first = int32_t(child.parts.size());
      for (int32_t part = from.inside_first; part < from.inside_first + from.inside_count; part++) {
        const Edge &e = model_.edges()[graph.parts[part]];
        /* A ray at height y crosses only an edge with one end at or below y and the other above it. */
        if (all || (smaller(e.ay, e.by) <= bound.where[1].hi && larger(e.ay, e.by) > bound.where[1].lo)) {
          child.parts.append(graph.parts[part]);
        }
      }
      list.inside_count = int32_t(child.parts.size()) - list.inside_first;
      node.list = int32_t(child.lists.size());
      child.lists.append(list);
    }
    new_index_[i] = int32_t(child.nodes.size());
    child.nodes.append(node);
  }
  /* Only what the root needs was copied, so its last node is the root, or what replaced it. */
  child.assign_slots(last_use_, free_slots_);
}

} // namespace ubertopo::implicit
