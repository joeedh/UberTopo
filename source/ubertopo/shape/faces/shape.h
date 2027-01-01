#pragma once

/* The value type `shape`: faces on the grid, with a table of the faces and one of the spaces that they enclose
 * (docs/plans/2026-12-24-simple-building/shape.md). Ops change shapes, and body.finish makes a body of one.
 *
 * Its parts are counted objects that nobody changes, so a shape with other materials shares its points and loops with
 * the one it came from. shape_maker.h makes shapes and changed copies of them. */

#include "ubertopo/proc/nodes/columns/collection.h"

namespace ubertopo::shape {

using litestl::util::string;
using litestl::util::Vector;

inline constexpr const char *kShapeType = "shape";

/** The size of a coordinate in steps: 8,192 m. */
inline constexpr int64_t kMaxSteps = int64_t(1) << 26;

/** A position in whole steps of kStep. */
struct StepPoint {
  int32_t x = 0, y = 0, z = 0;
  friend bool operator==(const StepPoint &, const StepPoint &) = default;
};

/** The positions of a shape's points. Their ids are apart from them, so a rename keeps this object. */
class Places : public proc::Object {
public:
  explicit Places(Vector<StepPoint, 1> points);
  int size() const
  {
    return int(points_.size());
  }
  const StepPoint &operator[](int point) const
  {
    return points_[point];
  }
  proc::Hash128 hash() const
  {
    return hash_;
  }
  int64_t bytes() const;

private:
  Vector<StepPoint, 1> points_;
  proc::Hash128 hash_;
};
using PlacesPtr = proc::Shared<const Places>;

/** The loops of all faces, as numbers of points. The first loop of a face is the outer one, and the others are holes.
 * Seen from the front, the outer loop runs counter-clockwise and a hole clockwise. */
class Loops : public proc::Object {
public:
  Loops();
  /** Adds a face without loops. */
  void add_face();
  /** Adds a loop to the last face. */
  void add_loop(const int *points, int count);
  /** After the last of them. */
  void finish();

  int faces() const
  {
    return int(faces_.size()) - 1;
  }
  int loops() const
  {
    return int(starts_.size()) - 1;
  }
  int corners() const
  {
    return int(corners_.size());
  }
  /** The first loop of a face; of faces(), the number of all loops. */
  int first_loop(int face) const
  {
    return faces_[face];
  }
  int loops_of(int face) const
  {
    return faces_[face + 1] - faces_[face];
  }
  int size(int loop) const
  {
    return starts_[loop + 1] - starts_[loop];
  }
  /** The numbers of its points: size(loop) of them. */
  const int *points(int loop) const
  {
    return corners_.data() + starts_[loop];
  }
  proc::Hash128 hash() const
  {
    return hash_;
  }
  int64_t bytes() const;

private:
  Vector<int, 1> corners_;
  /* where each loop starts in corners_, and each face in starts_, with the end behind the last */
  Vector<int, 1> starts_, faces_;
  proc::Hash128 hash_;
};
using LoopsPtr = proc::Shared<const Loops>;

/** The agreed columns of the table `faces`. Every shape has all of them, and a graph can add others. */
enum class FaceColumn : uint8_t { Class, Material, Thickness, Corner, Storey, Number, Front, Back, Fills };
/** Those of the table `spaces`. */
enum class SpaceColumn : uint8_t { Class, Storey, Number };
struct AgreedColumn {
  const char *name;
  proc::CellType type;
};
/** By FaceColumn. */
inline constexpr AgreedColumn kFaceColumns[] = {
    {"class", proc::CellType::String},    {"material", proc::CellType::String}, {"thickness", proc::CellType::Float},
    {"corner", proc::CellType::String},   {"storey", proc::CellType::Ref},      {"number", proc::CellType::Int},
    {"front", proc::CellType::Ref},       {"back", proc::CellType::Ref},        {"fills", proc::CellType::Bool}};
/** By SpaceColumn. */
inline constexpr AgreedColumn kSpaceColumns[] = {
    {"class", proc::CellType::String}, {"storey", proc::CellType::Ref}, {"number", proc::CellType::Int}};
inline constexpr int kFaceColumnCount = int(std::size(kFaceColumns));
inline constexpr int kSpaceColumnCount = int(std::size(kSpaceColumns));

/** Not an agreed column, but one with a meaning: a string, the key of the corner of a section whose side made the face.
 * sweep and revolve add it. */
inline constexpr const char *kSideColumn = "side";

/** The value. Points, faces and spaces have an order, which is part of it. */
class Shape : public proc::Object {
public:
  /** check_shape() says whether it is a correct shape. */
  Shape(proc::IdArrayPtr point_ids, PlacesPtr places, LoopsPtr loops, proc::Collection faces, proc::Collection spaces);

  const proc::IdArrayPtr &point_ids() const
  {
    return point_ids_;
  }
  const PlacesPtr &places() const
  {
    return places_;
  }
  const LoopsPtr &loops() const
  {
    return loops_;
  }
  /** A row for each face, in the order of loops(). */
  const proc::Collection &faces() const
  {
    return faces_;
  }
  const proc::Collection &spaces() const
  {
    return spaces_;
  }

  /** Null if the table lacks the column or has another type there, which check_shape() refuses. */
  const proc::Cells *face_cells(FaceColumn c) const
  {
    return face_cells_[int(c)];
  }
  const proc::Cells *space_cells(SpaceColumn c) const
  {
    return space_cells_[int(c)];
  }
  std::string_view face_class(int face) const
  {
    return face_cells(FaceColumn::Class)->text(face);
  }
  std::string_view material(int face) const
  {
    return face_cells(FaceColumn::Material)->text(face);
  }
  double thickness(int face) const
  {
    return face_cells(FaceColumn::Thickness)->number(face);
  }
  std::string_view corner(int face) const
  {
    return face_cells(FaceColumn::Corner)->text(face);
  }
  int64_t number(int face) const
  {
    return face_cells(FaceColumn::Number)->whole(face);
  }
  /** The space in front of a face (0) or behind it (1). The null id is the outside. */
  proc::PersistentId side(int face, int side) const
  {
    return (*face_cells(side == 0 ? FaceColumn::Front : FaceColumn::Back)->refs())[face];
  }

  int64_t bytes() const;

private:
  proc::IdArrayPtr point_ids_;
  PlacesPtr places_;
  LoopsPtr loops_;
  proc::Collection faces_, spaces_;
  /* the agreed columns of both tables */
  const proc::Cells *face_cells_[kFaceColumnCount], *space_cells_[kSpaceColumnCount];
};

/** A copy with one more column of its faces, or with other values in one that it has. It isn't for agreed columns. */
Shape with_column(const Shape &s, std::string_view name, proc::CellsPtr cells);

/** Every op that makes a shape must guarantee these invariants. Both tables have their agreed columns. Every point is
 * used, and no two points coincide. Each face has a loop, and each loop has three points. Each face side names a space
 * of the shape or no space. Whether faces are flat, meet or enclose anything is for body.finish to find. */
bool check_shape(const Shape &s, proc::string &why);

/** For a message: `the face "wall" at the corner "a" of storey 2 (row 7)`, or
 * `the face "pole" of the side "foot" (row 3)`. */
void append_face(proc::string &out, const Shape &s, int face);
/** The same for a space, `the space of storey 2` or `the space "attic" of storey 2`. */
void append_space(proc::string &out, const Shape &s, int space);

/** The ids of points, faces and spaces are the value's elements, and those in columns of refs are mentions. */
proc::TypeFns shape_fns();

/** Adds the types `shape` and `body`, the enums `occupancy`, `body_check` and `roof_kind`, the ops extrude,
 * shape.faces, shape.set_faces, shape.empty, face.openings, roof.pitched and body.finish, and proto.make.body,
 * switch.shape and switch.body. The table needs the ops on profiles and on prototypes first (add_profile_ops(),
 * add_prototype_ops()). */
bool add_shape_ops(proc::OpTable &table, proc::string &why);

} // namespace ubertopo::shape
