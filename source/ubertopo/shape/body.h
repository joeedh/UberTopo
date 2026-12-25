#pragma once

/* The value type `body`: a finished complex on the grid, frozen, and the names that its faces use
 * (docs/plans/2026-12-24-simple-building/shape.md). body.finish makes it of a shape, and the host reads it. */

#include "ubertopo/proc/nodes/collection.h"
#include "ubertopo/topo/complex.h"
#include "ubertopo/topo/occupancy.h"

namespace ubertopo::shape {

using litestl::util::string;
using litestl::util::Vector;

inline constexpr const char *kBodyType = "body";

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
  };
  /** An edge that hangs between two vertices as a catenary and belongs to no face. */
  struct Wire {
    ident::PersistentId id;
    /** Places in `vertices`. */
    uint32_t from = 0, to = 0;
    /** The number a of the curve, in steps (curves/catenary.h). With the two ends it says everything about it. */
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
    /** The builder refuses a face, and `text` says why. `others` more faces are refused. */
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

/** Makes the complex and freezes it. @p bent gets the number of faces that aren't exactly flat. False, with a fault,
 * if the builder or the regions refuse it, or if the sides of the faces don't fit the rooms that the faces enclose. */
bool build_body(BodyParts parts, Body &out, uint32_t &bent, BodyFault &fault);

/** The parts that give the body again. False if it lacks a column that every body has, or if an edge without faces
 * isn't a catenary. */
bool parts_of(const Body &body, BodyParts &out);

/** The ids of vertices, faces and wires are the value's elements, and those of its spaces are mentions. */
proc::TypeFns body_fns();

} // namespace ubertopo::shape
