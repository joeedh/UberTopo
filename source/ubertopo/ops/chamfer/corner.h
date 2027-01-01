#pragma once

/** \file
 * The corners of chamfers (plan docs/plans/2026-12-30-chamfers.md, stage 1), as geometry alone: how the faces and the
 * chamfers around one vertex meet. It knows nothing of an editor.
 *
 * The faces and the chamfers around the vertex are a ring of planes. A way to join them says which planes meet in new
 * edges. solve_corner() finds every way whose faces are simple and don't touch each other. Where a chamfer stops at the
 * vertex, the ring alone often can't be joined. Then a way has one more face, a small one that closes the chamfer's end. */

#include <compare>
#include <cstdint>
#include <string>

#include "litestl/util/vector.h"
#include "ubertopo/ident/id.h"

namespace ubertopo::ops {

/** The most planes in a corner that has convex and concave edges. */
inline constexpr uint32_t kMostCornerPlanes = 12;
/** If the best way reaches farther than this many times the largest distance, one with an end face is looked for. */
inline constexpr double kFarReach = 10;
/** A way that reaches farther than this many times the largest distance doesn't count as one. Planes that nearly share a
 * line meet that far away, and where exactly is then only rounding. */
inline constexpr double kMostReach = 1e5;

/** Where the material is, seen from the faces. It decides between two ways whose new edges are equally long. */
enum class CornerMaterial : uint8_t {
  Behind,  /* behind the faces' fronts */
  InFront, /* on the side that the normals point to */
  None,    /* a sheet, or material on both sides: it decides nothing */
};

/**
 * A vertex with one fan of faces, and what is to be chamfered there.
 *
 * Seen from the faces' fronts, the faces and edges go around the vertex counter-clockwise. Edge i is between face
 * i - 1 and face i, so face i lies between edge i and edge i + 1.
 *
 * At the rim of an open sheet, the fan isn't closed. The gap between its two rim edges then has a place in `faces` too,
 * which ChamferCorner::open names, and its id and normal mean nothing. The solver closes the ring with a stand-in plane
 * through both rim edges, so contact lines end on them. If the rim edges are in one line, the plane goes away from the
 * faces beside them.
 */
struct ChamferCorner {
  struct Face {
    ident::PersistentId id;
    /** Points away from the front. Its length doesn't matter. */
    double normal[3] = {0, 0, 0};
  };
  struct Edge {
    ident::PersistentId id;
    /** Away from the vertex. Its length doesn't matter. */
    double direction[3] = {0, 0, 0};
    bool selected = false;
    /** From the edge to the chamfer's two sides, measured on face i - 1 and on face i. Only for selected edges. */
    double distance[2] = {0, 0};
  };
  /** Only for the log and for messages. */
  ident::PersistentId vertex;
  litestl::util::Vector<Face> faces;
  /** As many as there are faces. */
  litestl::util::Vector<Edge> edges;
  CornerMaterial material = CornerMaterial::Behind;
  /** The rounding step of coordinates near the vertex, or 0. New points closer than 16 steps, or than a billionth of
   * the largest distance, become one. */
  double step = 0;
  /** For coordinates on a lattice, its step: new points that round to the same place become one. The vertex has to be
   * on the lattice. 0 without a lattice. */
  double grid = 0;
  /** Two faces are in one plane if the angle between their normals is at most this (in radians). */
  double flat = 1e-9;
  /** For the middle of a straight edge where the chamfers of both parts lie in one plane: the edge across is square to
   * them, at the vertex, whatever edges divide the faces. The other position can be too far along a short part. */
  bool square = false;
  /** The gap in a fan that isn't closed, as an index of `faces`, or -1. Neither of its edges can be selected. Such a corner
   * has no material side, whatever `material` says. */
  int open = -1;
};

/** What a plane belongs to. An end face lies in a plane through the vertex. */
enum class CornerPlaneKind : uint8_t {
  Face,           /* a face, by its own id */
  Chamfer,        /* a chamfer, by its edge's id */
  EndLikeFace,    /* an end face in the plane of a face, with its front on the same side */
  EndAgainstFace, /* the same with its front on the other side */
  EndAlongEdge,   /* an end face across a selected edge, with its front towards the far end of the edge */
  EndAgainstEdge, /* the same with its front on the other side */
  Patch,          /* a face of a patch (corner_style.h). It has no id, only a number */
  Rim,            /* the gap in a fan that isn't closed, by the vertex's id. There is no face */
};

/** One of the planes. Several names can fit an end face; it gets the first kind that fits, with the smallest id. */
struct CornerPlane {
  ident::PersistentId id;
  CornerPlaneKind kind = CornerPlaneKind::Face;
  /** For a face of a patch, its place in CornerWay::patch. */
  uint32_t number = 0;

  bool is_chamfer() const
  {
    return kind == CornerPlaneKind::Chamfer;
  }
  bool is_end() const
  {
    return kind > CornerPlaneKind::Chamfer && kind < CornerPlaneKind::Patch;
  }
  bool is_patch() const
  {
    return kind == CornerPlaneKind::Patch;
  }
  friend bool operator==(const CornerPlane &, const CornerPlane &) = default;
  friend bool operator<(const CornerPlane &a, const CornerPlane &b)
  {
    return a.id == b.id ? (a.kind == b.kind ? a.number < b.number : a.kind < b.kind) : a.id < b.id;
  }
};

/** Two planes that meet in a new edge. The smaller one is first. */
struct CornerPlanePair {
  CornerPlane a, b;

  friend bool operator==(const CornerPlanePair &, const CornerPlanePair &) = default;
  friend bool operator<(const CornerPlanePair &p, const CornerPlanePair &q)
  {
    return p.a == q.a ? p.b < q.b : p.a < q.a;
  }
};

/** Names a way so that it is found again when distances have changed: the pairs of planes that meet in new edges, in
 * order. Neighbouring faces in one plane count as one, under their smallest id. A pair of faces, or of chamfers, that
 * lie in one plane without being neighbours means that they are joined. A way with an end face has pairs with its plane.
 * The name can be empty: then all planes meet in one point, or in none. */
using CornerWayName = litestl::util::Vector<CornerPlanePair>;

/** One way to join the planes, or the corner with a patch that solve_corner_style() makes. */
struct CornerWay {
  struct Point {
    /** Relative to the vertex, in the units of the distances. */
    double at[3] = {0, 0, 0};
    /** All faces and chamfers that have this point as a corner, in order. No two points have the same ones, unless there
     * is a patch. */
    litestl::util::Vector<CornerPlane> planes;
    /** Only solve_corner_style() fills this list of the old edges and contact lines that end here, in order. The two
     * planes on either side of an edge or line name it, and each edge or line ends at one point only. Every point has
     * at least one. If an edge between two faces in one plane ends on a contact line, that line still counts as ending
     * where it did before. */
    litestl::util::Vector<CornerPlanePair> rays;
  };
  /** A face of the patch. */
  struct PatchFace {
    /** Counter-clockwise seen from its front, which is on the same side as those of the faces around it. */
    litestl::util::Vector<uint32_t> outline;
    double normal[3] = {0, 0, 0};
  };
  /** A new edge from point `a` to point `b`. Seen from the front of `left`, that face is on its left. */
  struct Edge {
    uint32_t a = 0, b = 0;
    CornerPlane left, right;
  };
  litestl::util::Vector<Point> points;
  /**
   * What replaces the vertex in the outline of each face, as indices of points. An outline comes in along edge i + 1,
   * goes through these points and leaves along edge i. So the first is the new end of edge i + 1, or of the contact
   * line beside it if that edge is selected, and the last is the same for edge i. There is always at least one.
   * For the gap at a rim they are the new rim: it goes from the last point to the first.
   */
  litestl::util::Vector<litestl::util::Vector<uint32_t>> faces;
  /** The same for the chamfer of each edge: it comes in along the contact line on face i and leaves along the one on
   * face i - 1. Empty for an edge that isn't selected. */
  litestl::util::Vector<litestl::util::Vector<uint32_t>> chamfers;
  /** The outline of the end face, counter-clockwise seen from its front. Empty if there is none. */
  litestl::util::Vector<uint32_t> end;
  /** The end face's plane, which goes through the vertex, and its normal. Only if there is one. */
  CornerPlane end_plane;
  double end_normal[3] = {0, 0, 0};
  /** Only from solve_corner_style(): the faces of the patch. One of them if the patch is flat, else triangles. Edges
   * between neighbouring faces in one plane can end on a side of the patch, and then a triangle has a fourth corner there. */
  litestl::util::Vector<PatchFace> patch;
  /** All edges between two of the points. */
  litestl::util::Vector<Edge> new_edges;
  /** This, the length and the volume are for choosing between ways. solve_corner_style() leaves them empty. */
  CornerWayName name;
  /** The total length of the new edges. Edges that only divide neighbouring faces in one plane don't count, and neither
   * do the parts that they cut off from contact lines. */
  double length = 0;
  /** The volume of the material, offset by a constant. All ways of one corner share the constant. 0 for None. */
  double volume = 0;
  /** The largest distance of a point from the vertex. Edges between neighbouring faces in one plane don't count. */
  double reach = 0;
  /** How many faces and chamfers were joined to another one in the same plane that isn't their neighbour. They have
   * been divided again. */
  uint32_t joined = 0;
};

enum class CornerCode : uint8_t {
  Ok,
  /** The input makes no sense; the message says what is wrong. */
  BadInput,
  NothingSelected,
  /** A selected edge between two faces in one plane. */
  FlatEdge,
  /** Two neighbouring faces lie on each other, or the two faces at the ends of a rim that isn't straight do. */
  FoldedFaces,
  /** The vertex is in the middle of a straight edge, and the chamfers of its two parts cross. Each is wider than the other
   * one on one of the two sides. solve_corner_style() refuses every vertex in the middle of a straight edge. */
  EdgesInLine,
  /** One face is there twice. */
  FaceTwice,
  /** The faces cross or touch each other before anything is chamfered. */
  FacesCross,
  /** No way is valid. Logged. */
  NoWay,
  /** More than kMostCornerPlanes with convex and concave edges. Logged. */
  TooManyPlanes,
};

const char *corner_code_name(CornerCode code);

struct CornerSolution {
  CornerCode code = CornerCode::Ok;
  /** The face or the edge that a refusal is about, or no id. */
  ident::PersistentId id;
  /** For a refusal, one sentence. */
  std::string message;
  /** All valid ways, the best first:
   * 1. the shortest new edges;
   * 2. among those within a millionth of the shortest, the most material;
   * 3. then the smallest name.
   * If the best of them reaches farther than kFarReach, those with an end face that reach less come before them all.
   * A chosen way that isn't one of these but is valid is added at the end. */
  litestl::util::Vector<CornerWay> ways;
  /** The way to use. `chosen` indexes the first way, unless the caller asked for another one. */
  uint32_t chosen = 0;
  /** The requested way isn't valid at this corner, so `chosen` fell back to the first way. */
  bool fell_back = false;

  bool ok() const
  {
    return code == CornerCode::Ok;
  }
};

/**
 * Finds the ways to join the faces and chamfers at a vertex.
 *
 * - The result doesn't depend on where the ring starts, not even in the last bit.
 * - Planes that aren't neighbours but lie in one plane are joined only if there is no way without it, and then as few
 *   as possible.
 * - Ways with an end face are looked for only if there is no other way, joining included, or if the best one reaches
 *   farther than kFarReach times the largest distance. Then they are used if they reach less.
 * - Corners whose edges are all convex or all concave have one way without an end face, and any number of faces is fast.
 * - In the middle of a straight edge there is one way at most (see below).
 * - NoWay and TooManyPlanes are written to the log (corner_log.h).
 * - It can be called from several threads.
 *
 * In the middle of a straight edge:
 * - If both parts have the same distances, their chamfers lie in one plane, and an edge runs across between them. On each
 *   side, it ends where the edge between two faces that is nearest to the vertex there meets the contact line. If one side
 *   has no such edge, the edge across has the same position on both. If neither has one, it runs square across at the
 *   vertex. An edge between two faces doesn't count if it meets the contact line farther from the middle than the largest
 *   distance. With ChamferCorner::square none of them counts.
 * - If the distances differ, or only one part is selected, an end face at the vertex closes the step.
 * - An edge between two faces that misses a corner of the step by no more than rounding ends there.
 *
 * @param chosen the name of the way to use, or null for the best one.
 */
CornerSolution solve_corner(const ChamferCorner &corner, const CornerWayName *chosen = nullptr);

/** What meets at a vertex in the middle of a straight edge. */
struct StraightEdge {
  /** The faces on the two sides, as indices of ChamferCorner::faces. The faces of a side lie in one plane. They are in
   * counter-clockwise order, and the side with the smallest face id comes first. The gap at a rim can be one of them. Then
   * one part of the edge can be a rim edge. */
  litestl::util::Vector<uint32_t> faces[2];
  /** The two parts of the edge, as indices of ChamferCorner::edges. Going counter-clockwise, side i starts at part i and
   * ends at the other one. */
  uint32_t edges[2] = {0, 0};
};

/**
 * True if the vertex is in the middle of a straight edge, by the same rules as in solve_corner(). False for a corner that
 * solve_corner() would refuse because of its faces or edges. No edge has to be selected. Edges can be out of the planes of
 * their faces by ChamferCorner::flat (in radians), which can be more than solve_corner() takes.
 *
 * @param distance What counts as one plane depends on the largest distance, because close points become one. If no edge is
 *   selected, this is used instead. With 0, only ChamferCorner::flat decides.
 */
bool in_straight_edge(const ChamferCorner &corner, StraightEdge &out, double distance = 0);

} // namespace ubertopo::ops
