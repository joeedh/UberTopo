#pragma once

/* Evaluates a CSG tree (plan 2026-11-25-exact-booleans §5). */

#include "ubertopo/csg/output.h"
#include "ubertopo/csg/tree.h"

namespace ubertopo::csg {

/** Part of every cache key: results can change when it does. */
inline constexpr uint32_t kEngineVersion = 4; /* 4: regions state whether they are solid (topo/occupancy.h) */

struct BoolOptions {
  /** From the tree's frame to the output's, in quanta of the operands. */
  RigidPlacement placement;
  /** Frame of the output; its quantum must be the operands'. */
  geom::TileFrame frame;
  /** If the result can't be rounded: how many finer quanta (by 2 each) are
   * tried. The output then has that quantum. */
  int max_quantum_shift = 0;
  /** If that doesn't do either: how often the rounded faces are arranged again
   * (repair.h), at the finest of these quanta. What is smaller than a quantum
   * may vanish then; the report tells. 0: not at all. */
  int max_repair_rounds = 16;
  /** How attributes are propagated (attributes.h; default: copied, and corners
   * on an edge interpolated). */
  const topo::PropagationRules *rules = nullptr;
  bool validate_operands = true;
  bool validate_result = true;
};

struct BoolReport {
  CsgCode code = CsgCode::Ok;
  PersistentId node; /* of a failure, if it is a node's */
  int quantum_shift = 0;
  ArrangementStats arrangement;
  uint32_t points = 0, facets = 0;
  OutputReport output;
  litestl::util::Vector<PersistentId> labels;      /* names, by label */
  litestl::util::Vector<LabelSource> label_source; /* by label: the first region with it */
  litestl::util::Vector<PersistentId> leaf_ids;    /* by leaf */
};

/** The tree's solid as a complex with regions. Each bounded region states
 * whether it is solid (topo/occupancy.h): Solid, or Empty for air and enclosed
 * gaps, or Unknown if it is solid only because the leaf doesn't say that a
 * region its operand states Empty is air (occupancy_rules, tree.h). @p out is
 * written only if the result is Ok. */
CsgCode evaluate(const CsgTree &t, const OperandStore &store, const BoolOptions &options,
                 topo::Complex<geom::Lattice> &out, BoolReport &report);

/** Of the result: the tree, the options that matter, the engine's version. */
PersistentId evaluation_key(const CsgTree &t, const BoolOptions &options);

} // namespace ubertopo::csg
