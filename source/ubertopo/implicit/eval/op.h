#pragma once

/** \file
 * The operations that a graph of an implicit surface can have. */

#include <cstdint>
#include <string_view>

namespace ubertopo::implicit {

/** All numbers are double. A condition is 1 or 0. */
enum class Op : uint8_t {
  x,
  y,
  z,
  constant,
  add,
  sub,
  mul,
  div,
  min,
  max,
  abs,
  floor,
  norm2, /* length of a vector with 2 coordinates */
  norm3,
  sqrt,
  sin,
  cos,
  exp,
  log,
  pow,          /* a to the power of a positive constant; not a number if a < 0 */
  atan2,        /* (y, x), in [-pi, pi] */
  mod,          /* a modulo a positive constant, in [0, q] */
  less,         /* a < b */
  less_equal,   /* a <= b */
  both,         /* two conditions */
  either,       /* two conditions */
  where,        /* (condition, value if true, value if false) */
  smooth_union, /* (a, b, k): min(a, b) - max(k - |a - b|, 0)^2 / 4k */
  mark,         /* passes its argument on and says which part it belongs to; the part's number is a constant */
  /* Shapes: signed distances of the point given by 3 arguments, negative inside. Their numbers are constants. */
  sphere,    /* r */
  ellipsoid, /* half axes a, b, c */
  box,       /* full sizes x, y, z, then round, chamfer; centered on the origin */
  cylinder,  /* r, height, round, chamfer; its axis is z, centered on the origin */
  cone,      /* x, y, z, r of one end, and of the other; round ends */
  sweep,     /* x, y, z, r of 2 or more points; cones between neighbours */
  extrude,   /* height, then x, y of the outline's vertices; from z = 0 to the height */
};
inline constexpr int kOpCount = int(Op::extrude) + 1;

constexpr bool is_shape(Op op)
{
  return op >= Op::sphere;
}
constexpr bool is_condition(Op op)
{
  return op >= Op::less && op <= Op::either;
}

/** Whether the node has one number: a constant's value, a part's number or an exponent. */
constexpr bool has_one_number(Op op)
{
  return op == Op::constant || op == Op::pow || op == Op::mark;
}

/** How many nodes @p op takes its values from: 0 to 3. */
int argument_count(Op op);

/** The name in the text of a graph: "add", "const", "lt", "and", "smooth_union", ... */
std::string_view op_name(Op op);
/** False if no operation has that name. */
bool op_from_name(std::string_view name, Op &op);

} // namespace ubertopo::implicit
