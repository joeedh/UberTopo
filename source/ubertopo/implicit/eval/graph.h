#pragma once

/** \file
 * Declares the evaluable form of a model's graph. This form covers both the whole graph and the shorter graphs that are
 * valid inside a box. */

#include <cstdint>

#include "litestl/util/vector.h"
#include "ubertopo/implicit/eval/box.h"
#include "ubertopo/implicit/eval/formula.h"
#include "ubertopo/implicit/eval/shapes.h"

namespace ubertopo::implicit {

struct GraphNode {
  Op op = Op::constant;
  int32_t arg[3] = {-1, -1, -1};
  int32_t shape = -1; /* index in the model's shapes */
  int32_t list = -1;  /* index in the graph's lists, for a sweep or an extrude */
  int32_t slot = -1;  /* where its values go while a batch is evaluated; nodes share slots */
  double value = 0;   /* of a constant, a part's number, or an exponent */
};

/** The cones of a sweep, or the edges of an extrude, that can matter in the graph's box. */
struct PartList {
  int32_t first = 0, count = 0;               /* in the graph's parts: cones, or edges that can be nearest */
  int32_t inside_first = 0, inside_count = 0; /* edges that decide what is inside */
  /* The list holds only for points with these coordinates. The intervals that a smaller box gives aren't always inside
   * those of the larger one, so they are cut off here. */
  Interval where[3];
};

/** Its last node is the root. Clearing and filling it again doesn't allocate, once it has been as large. */
struct Graph {
  util::Vector<GraphNode> nodes;
  util::Vector<int32_t> parts; /* indices in the model's cones or edges */
  util::Vector<PartList> lists;
  int32_t slot_count = 0;
  Box box = Box::everything(); /* it holds only here */

  Graph() = default;
  Graph(const Graph &) = delete;
  Graph &operator=(const Graph &) = delete;

  /** Gives nodes that are needed at the same time different slots. @p last_use and @p free_slots are only memory. */
  void assign_slots(util::Vector<int32_t> &last_use, util::Vector<int32_t> &free_slots);
};

/** A checked formula, ready to be evaluated. It doesn't change after build(), so threads can share it. */
class Model {
public:
  Model() = default;
  Model(const Model &) = delete;
  Model &operator=(const Model &) = delete;

  /** Call it once. If the check fails, the model stays empty. */
  FormulaError build(const Formula &formula);

  /** Node i is node i of the formula. Those after the root are left out. */
  const Graph &graph() const
  {
    return graph_;
  }
  const util::Vector<Shape> &shapes() const
  {
    return shapes_;
  }
  const util::Vector<Cone> &cones() const
  {
    return cones_;
  }
  const util::Vector<Edge> &edges() const
  {
    return edges_;
  }

private:
  Graph graph_;
  util::Vector<Shape> shapes_;
  util::Vector<Cone> cones_;
  util::Vector<Edge> edges_;
};

} // namespace ubertopo::implicit
