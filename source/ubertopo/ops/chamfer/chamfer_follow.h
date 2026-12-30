#pragma once

/** \file
 * Which face each chamfer and end face follows: it gets that face's front, flags, side hints and dynamic columns. Also what
 * they have in the material column. Used only by chamfer_plan.cc. */

#include <map>
#include <vector>

#include "ubertopo/ops/chamfer/chamfer_plan.h"

namespace ubertopo::ops::chamfer_detail {

template <geom::CoordType C> class Follow {
public:
  Follow(const topo::Complex<C> &k, const ChamferInput &input) : k_(k), in_(input)
  {
  }

  /** Finds the material column and checks all settings of the input. @p corners has the rows of the vertices where chamfers
   * end. */
  topo::EditCode check(const std::map<uint32_t, uint32_t> &corners, ChamferResult &out);

  /** The material column's index among the columns of faces, or NONE. */
  uint32_t column() const
  {
    return column_;
  }

  /** Sets PlanChamfer::follow and value. */
  void set(PlanChamfer &c, const std::vector<PlanFace> &faces) const;

  /** Sets PlanEnd::chamfer, side, like and value. @p beside has the chamfers next to the end face, as indices of
   * Plan::chamfers. If it is empty, all chamfers at the corner count. */
  void set(PlanEnd &e, const Plan<C> &p, std::vector<uint32_t> beside) const;

private:
  const topo::Complex<C> &k_;
  const ChamferInput &in_;
  uint32_t column_ = topo::NONE;
  std::map<uint32_t, const ChamferMaterial *> at_corner_; /* by vertex row */

  /* What a chamfer that follows its side @p side has in the material column. Without a column, the face's row. */
  std::vector<uint8_t> value_of(const PlanChamfer &c, uint32_t side, const std::vector<PlanFace> &faces) const;
};

extern template class Follow<double>;
extern template class Follow<float>;
extern template class Follow<geom::Lattice>;

} // namespace ubertopo::ops::chamfer_detail
