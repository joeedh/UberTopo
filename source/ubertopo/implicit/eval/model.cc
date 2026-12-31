#include <algorithm>
#include <cmath>

#include "ubertopo/implicit/eval/graph.h"

namespace ubertopo::implicit {

void Graph::assign_slots(util::Vector<int32_t> &last_use, util::Vector<int32_t> &free_slots)
{
  const int32_t count = int32_t(nodes.size());
  last_use.resize<false>(size_t(count));
  free_slots.clear();
  slot_count = 0;
  for (int32_t i = 0; i < count; i++) {
    last_use[i] = i;
    for (const int32_t a : nodes[i].arg) {
      if (a >= 0) {
        last_use[a] = i;
      }
    }
  }
  for (int32_t i = 0; i < count; i++) {
    GraphNode &node = nodes[i];
    node.slot = -1;
    /* The coordinates and constants have no slot, and the root's values go to the caller. */
    if (node.op > Op::constant && i != count - 1) {
      if (free_slots.size()) {
        node.slot = free_slots.pop_back();
      }
      else {
        node.slot = slot_count++;
      }
      if (last_use[i] == i) {
        free_slots.append(node.slot); /* nothing needs it */
      }
    }
    /* An argument's slot is free only now: a node never writes over its own arguments. */
    for (int j = 0; j < 3; j++) {
      const int32_t a = node.arg[j];
      const bool seen = (j > 0 && a == node.arg[0]) || (j > 1 && a == node.arg[1]);
      if (a >= 0 && !seen && last_use[a] == i && nodes[a].slot >= 0) {
        free_slots.append(nodes[a].slot);
      }
    }
  }
}

FormulaError Model::build(const Formula &formula)
{
  if (const FormulaError error = check(formula)) {
    return error;
  }
  const int32_t count = formula.root + 1;
  graph_.nodes.reserve_exact(size_t(count));
  for (int32_t i = 0; i < count; i++) {
    const Formula::Node &from = formula.nodes[i];
    const double *v = formula.numbers.data() + from.first_number;
    GraphNode node;
    node.op = from.op;
    std::copy(from.arg, from.arg + 3, node.arg);
    if (from.op == Op::constant || from.op == Op::mark) {
      node.value = v[0];
    }
    if (is_shape(from.op)) {
      Shape shape;
      shape.op = from.op;
      for (int32_t j = 0; j < from.number_count; j++) {
        shape.size = larger(shape.size, std::fabs(v[j]));
      }
      if (from.op == Op::cone || from.op == Op::sweep) {
        shape.first_part = int32_t(cones_.size());
        shape.part_count = from.number_count / 4 - 1;
        for (int32_t j = 0; j < shape.part_count; j++) {
          const double *q = v + 4 * j;
          cones_.append(make_cone({q[0], q[1], q[2]}, q[3], {q[4], q[5], q[6]}, q[7]));
        }
      }
      else if (from.op == Op::extrude) {
        shape.number[0] = v[0];
        shape.first_part = int32_t(edges_.size());
        shape.part_count = (from.number_count - 1) / 2;
        for (int32_t j = 0; j < shape.part_count; j++) {
          const double *a = v + 1 + 2 * j, *b = v + 1 + 2 * (j ? j - 1 : shape.part_count - 1);
          edges_.append(make_edge(a[0], a[1], b[0], b[1]));
        }
      }
      else {
        std::copy(v, v + from.number_count, shape.number);
      }

      if (from.op == Op::sweep || from.op == Op::extrude) {
        PartList list;
        list.first = int32_t(graph_.parts.size());
        list.count = shape.part_count;
        for (int32_t j = 0; j < shape.part_count; j++) {
          graph_.parts.append(shape.first_part + j);
        }
        list.inside_first = int32_t(graph_.parts.size());
        for (int32_t j = 0; from.op == Op::extrude && j < shape.part_count; j++) {
          const Edge &e = edges_[shape.first_part + j];
          if (e.ay != e.by) { /* no ray crosses a level edge */
            graph_.parts.append(shape.first_part + j);
          }
        }
        list.inside_count = int32_t(graph_.parts.size()) - list.inside_first;
        node.list = int32_t(graph_.lists.size());
        graph_.lists.append(list);
      }
      node.shape = int32_t(shapes_.size());
      shapes_.append(shape);
    }
    graph_.nodes.append(node);
  }
  util::Vector<int32_t> last_use, free_slots;
  graph_.assign_slots(last_use, free_slots);
  return {};
}

} // namespace ubertopo::implicit
