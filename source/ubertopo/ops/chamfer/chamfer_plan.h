#pragma once

/** \file
 * What a chamfer operation will do, worked out before anything changes. Used only inside ops/chamfer/: chamfer_read.cc,
 * chamfer_line.cc, chamfer_solve.cc and chamfer_plan.cc make the plan, chamfer_follow.cc says which faces the new ones follow,
 * chamfer_values.cc finds the values of what is new, and chamfer.cc makes the edit. chamfer_corners.cc lists what the corners
 * can be, without an edit. */

#include <algorithm>
#include <cmath>
#include <map>
#include <optional>
#include <vector>

#include "ubertopo/ops/chamfer/chamfer.h"

namespace ubertopo::ops::chamfer_detail {

using ident::PersistentId;
using litestl::math::double3;
using topo::CoedgeRef;
using topo::EdgeRef;
using topo::FaceRef;
using topo::LoopRef;
using topo::NONE;
using topo::VertRef;

inline double dot(const double3 &a, const double3 &b)
{
  return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}
inline double3 cross(const double3 &a, const double3 &b)
{
  return double3(a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]);
}
inline double3 scaled(const double3 &a, double s)
{
  return double3(a[0] * s, a[1] * s, a[2] * s);
}
inline double3 sub(const double3 &a, const double3 &b)
{
  return double3(a[0] - b[0], a[1] - b[1], a[2] - b[2]);
}
inline double length(const double3 &a)
{
  return std::sqrt(dot(a, a));
}
/** Zero stays zero. */
inline double3 unit(const double3 &a)
{
  const double l = length(a);
  return l > 0 ? scaled(a, 1 / l) : a;
}

/** A vertex in a new outline: one that stays, or a new one by its index in Plan::verts. */
struct PlanVert {
  bool made = false;
  uint32_t i = NONE;

  friend bool operator==(const PlanVert &, const PlanVert &) = default;
};

template <geom::CoordType C> struct NewVert {
  geom::Point<C> pos;
  PersistentId id;
  uint32_t corner = NONE;
  /** It isn't new, but the corner's old vertex, which stays. */
  bool is_old = false;
};

/** A corner of a new outline, and the corner of the old face that it stands for. */
struct PlanCorner {
  PlanVert vert;
  CoedgeRef from;
};

/** A face that is made again. */
struct PlanFace {
  FaceRef face;
  PersistentId id;
  uint8_t flags = 0;
  PersistentId hint[2];
  topo::U32x2 regions;
  double3 normal;
  /** How sure the normal's direction is, as an angle. 0 if the face is exactly flat. */
  double unsure = 0;
  /** How far rounding its corners can have turned it, as an angle, also if it is exactly flat. */
  double rounding = 0;
  double area = 0; /* before the chamfers */
  /** For each axis, whether all its corners have the same coordinate. */
  bool level[3] = {false, false, false};
  std::vector<LoopRef> loops;
  std::vector<uint32_t> loop_sizes;
  std::vector<PlanCorner> outline; /* the loops back to back */
};

/** A chamfered edge, and the face that takes its place. */
struct PlanChamfer {
  uint32_t input = 0; /* the index in ChamferInput::edges */
  EdgeRef edge;
  PersistentId edge_id, face_id;
  VertRef ends[2]; /* the end with the smaller id is first */
  double3 dir;     /* from the first end to the second, of length 1 */
  double length = 0;
  /** The faces of side A and side B, as indices of Plan::faces. */
  uint32_t face[2] = {NONE, NONE};
  /** For side A and side B: the area of all faces on that side of the straight line that the edge is a part of, before the
   * chamfers, and the smallest of their ids. If no other edge goes on in the line, that is the one face beside the edge. */
  double side_area[2] = {0, 0};
  PersistentId side_id[2];
  double distance[2] = {0, 0};
  /** From the edge to the contact line on each side. */
  double3 off[2];
  /** Of the chamfer's plane, of length 1. */
  double3 normal;
  /** For each axis, whether both ends of the edge have the same coordinate. */
  bool level[3] = {false, false, false};
  /** Which side the chamfer follows (0 or 1), and its own value in the material column, if it has one. */
  uint32_t follow = 0;
  std::span<const uint8_t> value;
  std::vector<PlanVert> outline; /* seen from the front of the followed face */
};

/** An edge that ends at a corner, but isn't chamfered. It is made again with its id. */
struct PlanEdge {
  EdgeRef edge;
  PersistentId id;
  VertRef ends[2]; /* as in the complex */
  PlanVert now[2];
  double tol = 0;
};

/** One fan with a chamfered edge at a vertex. A vertex can have several of them, and fans without a chamfered edge too. */
struct PlanCornerRing {
  VertRef vert;
  PersistentId id;
  /** There are other fans at the vertex. */
  bool several = false;
  /** The old vertex stays, because a fan without a chamfered edge uses it, or a fan has a point in the same place. All
   * fans at the vertex have the same value of `stays`. */
  bool stays = false;
  /* the ring as ChamferCorner has it */
  std::vector<uint32_t> faces; /* indices of Plan::faces, or NONE for the gap at a rim */
  std::vector<bool> turned;    /* seen from the ring's front, the face's back is in front */
  std::vector<EdgeRef> edges;
  std::vector<int> chamfer; /* the index in Plan::chamfers of each edge, or -1 */
  int open = -1;            /* ChamferCorner::open */
  /** Set if the vertex is in the middle of a straight edge. Then the style is always Point. */
  std::optional<StraightEdge> straight;
  /** ChamferCorner::square */
  bool square = false;
  /** The style isn't given, but Automatic. */
  bool automatic = false;
  /** The style that is used, never Automatic, and why the one that was wanted doesn't fit. */
  ChamferCornerStyle style = ChamferCornerStyle::Point;
  CornerMisfit why = CornerMisfit::None;
  /** For a style with a patch, its corner is the only way in here. */
  CornerSolution solution;
  uint32_t first_vert = 0; /* index in Plan::verts of the way's point 0; the other points follow */

  const CornerWay &way() const
  {
    return solution.ways[solution.chosen];
  }
};

/** The rings at one vertex, which are next to each other in Plan::corners. */
struct RingsAt {
  uint32_t first = 0, count = 0;
};

/** The small face that closes the end of a chamfer, or one face of a patch. */
struct PlanEnd {
  uint32_t corner = 0;
  bool patch = false;
  PersistentId id;
  /** The chamfer whose corner values it continues, an index of Plan::chamfers, and the side of that chamfer (0 or 1)
   * whose face it follows. */
  uint32_t chamfer = 0, side = 0;
  uint32_t like = 0; /* that face, an index of Plan::faces */
  /** Its own value in the material column, if it has one. */
  std::span<const uint8_t> value;
  std::vector<PlanVert> outline;
};

/** An edge that wasn't there. */
struct PlanNewEdge {
  PlanVert ends[2];
  /** The old edge whose values it gets, if any. */
  EdgeRef like;
  /** What a refusal names instead of it: the chamfered edge for a contact line, otherwise the old vertex. */
  ident::ElemKind old_kind;
  PersistentId old_id;
};

template <geom::CoordType C> struct Plan {
  /* All sorted by id, so that the order of the input doesn't matter. Corners are sorted by the vertex's id, and then by the
   * smallest face id of the fan. */
  std::vector<PlanFace> faces;
  std::vector<PlanChamfer> chamfers;
  std::vector<PlanEdge> edges;
  std::vector<PlanCornerRing> corners;
  std::vector<PlanEnd> ends;
  std::vector<NewVert<C>> verts;
  std::vector<PlanNewEdge> new_edges;
  /** The material column's index among the columns of faces, or NONE. */
  uint32_t material = NONE;
};

/** Where a vertex of an outline is. */
template <geom::CoordType C> double3 place_of(const topo::Complex<C> &k, const Plan<C> &p, PlanVert v)
{
  return geom::to_double3<C>(v.made ? p.verts[v.i].pos : k.pos(VertRef(v.i)));
}

/** Points to where the outline is counter-clockwise. Its length is twice the area. */
template <geom::CoordType C>
double3 normal_of(const topo::Complex<C> &k, const Plan<C> &p, const std::vector<PlanVert> &outline)
{
  double3 out(0, 0, 0);
  const double3 first = place_of(k, p, outline[0]);
  for (size_t i = 1; i + 1 < outline.size(); i++) {
    const double3 n = cross(sub(place_of(k, p, outline[i]), first), sub(place_of(k, p, outline[i + 1]), first));
    out = double3(out[0] + n[0], out[1] + n[1], out[2] + n[2]);
  }
  return out;
}

/** Sets out's refusal and returns the code. */
topo::EditCode refuse(ChamferResult &out,
                      ChamferRefusal r,
                      topo::EditCode code,
                      ident::ElemKind kind,
                      PersistentId id,
                      const char *text);

/** Checks the input and the body, solves the corners, and checks the lengths.
 *
 * On a lattice, new points of a corner that are closer than @p merge steps become one. @p first is the plan without that,
 * and the corners then have the same styles as there. If one of them doesn't fit any more, the plan is refused.
 *
 * @param flat makes Automatic use Flat at all corners. */
template <geom::CoordType C>
topo::EditCode make_plan(const topo::Editor<C> &ed,
                         const ChamferInput &input,
                         Plan<C> &plan,
                         ChamferResult &out,
                         bool flat = false,
                         double merge = 0,
                         const Plan<C> *first = nullptr);

} // namespace ubertopo::ops::chamfer_detail
