#pragma once

/* The value type `body`: a finished complex on the grid, frozen, and the names that its faces use
 * (docs/plans/2026-12-24-simple-building/shape.md). body.finish makes it of a shape, and the host reads it. */

#include "ubertopo/proc/nodes/columns/collection.h"
#include "ubertopo/curves/curve.h"
#include "ubertopo/topo/complex.h"
#include "ubertopo/topo/occupancy.h"

namespace ubertopo::shape {

using litestl::util::string;
using litestl::util::Vector;

inline constexpr const char *kBodyType = "body";
/** An enum: `quick` or `full`. The full check also proves that no faces cross, which takes long with curved ones. */
inline constexpr const char *kBodyCheckType = "body_check";

/* Columns of the faces. The first two are numbers of the names in Body::classes and Body::materials. */
using FaceClassName = topo::AttrDef<"sem.class", litestl::attr::Column<uint32_t>>;
using FaceMaterialName = topo::AttrDef<"mat.name", litestl::attr::Column<uint32_t>>;
/** In metres. 0 means that nobody stated it. */
using FaceThickness = topo::AttrDef<"mat.thickness", litestl::attr::Column<double>>;
/** What a later op can draw random numbers from. */
using FaceDrawKey = topo::AttrDef<"proc.draw", litestl::attr::Column<ident::PersistentId>>;

/* Columns of the edges, only in a body that has wires. An edge of a face has 0 in them. */
/** In metres. The edge is the middle line of the wire. */
using WireRadius = topo::AttrDef<"wire.radius", litestl::attr::Column<double>>;
/** A number of a name in Body::materials. */
using WireMaterialName = topo::AttrDef<"mat.name", litestl::attr::Column<uint32_t>>;
using WireDrawKey = topo::AttrDef<"proc.draw", litestl::attr::Column<ident::PersistentId>>;

/** The value. Its ids are those of its vertices, faces and wires, and those of the spaces, which its regions are named
 * by and which the sides of faces have as hints. Those of the other edges, loops and regions follow from them. */
class Body : public proc::Object {
public:
  topo::Complex<geom::Lattice> k;
  /** Sorted by their bytes, each once, and only those that a face or a wire has. One without has the empty name. */
  Vector<string, 1> classes, materials;
};

/** What a body is made from. The same parts give the same bytes, in whichever order they come. */
struct BodyParts {
  struct Vertex {
    ident::PersistentId id;
    geom::Point<geom::Lattice> at;
  };
  struct Face {
    ident::PersistentId id;
    /** The spaces in front and behind. The null id is the outside. */
    ident::PersistentId side[2];
    uint32_t loops = 0; /* how many of loop_sizes are this face's */
    uint32_t name = 0, material = 0;
    double thickness = 0;
    ident::PersistentId draw_key;
    /** An entry of `geometry`: a road3, a slope3 or a heightfield. Without one, the face is as flat as its corners. */
    litestl::attr::PoolRef surface;
    /** The front of the face is on the back of the surface. Roads and ground have their front above. */
    bool reversed = false;
  };
  /** What an edge of a face has besides its two ends: a curve, a tolerance, or both. */
  struct Edge {
    /** Places in `vertices`. */
    uint32_t from = 0, to = 0;
    /** An entry of `geometry`: a curve in space. Without one, the edge is straight. */
    litestl::attr::PoolRef curve;
    /** The parameters of the curve at `from` and at `to`. */
    double t0 = 0, t1 = 0;
    /** In steps: how far the edge may be from the surfaces of its faces, beside rounding. */
    double tolerance = 0;
  };
  /** An edge that hangs between two vertices as a catenary and belongs to no face. */
  struct Wire {
    ident::PersistentId id;
    /** Places in `vertices`. */
    uint32_t from = 0, to = 0;
    /** The number a of the curve, in steps (curves/catenary.h). The number and the two end points fully define the
     * curve. */
    double catenary = 0;
    /** In metres. */
    double radius = 0;
    uint32_t material = 0;
    ident::PersistentId draw_key;
  };
  Vector<Vertex> vertices;
  Vector<Face> faces;
  Vector<Wire, 1> wires;
  Vector<uint32_t> corners, loop_sizes;
  /** Only the edges that have something to say, each once and in either direction. */
  Vector<Edge, 1> edges;
  /** Empty, or one for each of `corners`: the line on the face's surface that belongs to the edge which starts there.
   * It is an entry of `geometry`, a segment2 in the direction of the loop for a straight edge, or a graph2 for a curve.
   * The null ref if the face has no surface, or a heightfield. */
  Vector<litestl::attr::PoolRef, 1> lines;
  /** The surfaces, curves and lines. curves::register_pools() has to prepare it before the first one goes in. */
  litestl::attr::PoolStore geometry;
  /** In steps: how close the straight pieces are that stand in for a curve, and the largest tolerance that an edge may
   * have. 0 leaves what every complex has, which is meant for metres and too small for a body with curves. */
  double skeleton_tolerance = 0, edge_tolerance = 0;
  /** What is in each space. */
  Vector<std::pair<ident::PersistentId, topo::Occupancy>> inside;
  Vector<string, 1> classes, materials;
  /** What a graph has added. The complex has such a column under the name user.NAME. */
  struct Column {
    string name;
    /** One for each of `faces`: of the type bool, int or float. */
    proc::CellsPtr cells;
  };
  Vector<Column, 1> columns;
};

/** What stops parts from being a body. The numbers of faces are places in BodyParts::faces. */
struct BodyFault {
  enum class Kind : uint8_t {
    None,
    /** The builder refuses a face, or its surface doesn't fit it, and `text` says why. `others` more are refused. */
    Face,
    /** Some of `faces`, which meet at an edge, lie on each other. */
    Overlap,
    /** The regions can't be found, as faces touch or cross. `faces` are two of those, if they were found. */
    Touching,
    /** The side `sides[0]` of the face states `spaces[0]`, but there is the outside. */
    Open,
    /** The side `sides[0]` of the face states the outside, but `spaces[0]` is there. If that is null, it is a closed
     * room that no face states a space for. */
    NoSpace,
    /** The two spaces are one room. The sides `sides` of `faces` state them. */
    OneRoom,
    /** The space `spaces[0]` is two rooms, one at each of `faces`. */
    TwoRooms,
    /** Anything else, with a `text`. */
    Other,
  };
  Kind kind = Kind::None;
  Vector<uint32_t> faces;
  int sides[2] = {0, 0};
  ident::PersistentId spaces[2];
  string text;
  uint32_t others = 0;
};

/** Makes the complex and freezes it. @p bent gets the number of faces whose corners aren't exactly in one plane.
 * False, with a fault, if the builder or the regions refuse it, or if the sides of the faces don't fit the rooms that
 * the faces enclose. Whether the edges of curved faces lie on their surfaces is only checked by check_body()
 * (body_curves.h). Wires and curved faces can't be in one body. */
bool build_body(BodyParts parts, Body &out, uint32_t &bent, BodyFault &fault);

/** The parts that give the body again. False if it lacks a column that every body has, or if an edge without faces
 * isn't a catenary. */
bool parts_of(const Body &body, BodyParts &out);

/** The ids of vertices, faces and wires are the value's elements, and those of its spaces are mentions. */
proc::TypeFns body_fns();

} // namespace ubertopo::shape
