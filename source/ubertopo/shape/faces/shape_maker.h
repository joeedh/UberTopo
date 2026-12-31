#pragma once

/* Makes shapes: new ones, and changed copies of others. A copy shares every part that didn't change with the shape it
 * comes from, and keeps the columns that a graph has added. */

#include "ubertopo/shape/faces/shape.h"

#include "litestl/util/map.h"
#include "litestl/util/set.h"

namespace ubertopo::shape {

/** The agreed columns of a face, as FaceColumn has them. */
struct FaceValues {
  proc::string name; /* the column `class` */
  proc::string material;
  double thickness = 0;
  /** The key of the outline's corner where a wall starts. */
  proc::string corner;
  proc::PersistentId storey;
  int64_t number = 0;
  /** The spaces in front and behind. The null id is the outside. */
  proc::PersistentId side[2];
  bool fills = false;
};

/** Those of a space. */
struct SpaceValues {
  proc::string name = "storey"; /* the column `class` */
  proc::PersistentId storey = {}; /* so that `{.name = "x"}` gives no warning */
  int64_t number = 0;
};

/** The loops of one face, the outer one first, as numbers of points. */
using FaceLoops = Vector<Vector<int>>;

/** The loops of a face without holes. */
inline FaceLoops one_loop(Vector<int> points)
{
  FaceLoops out;
  out.append(std::move(points));
  return out;
}

/** A cell of a column that is put together, or null for the empty value. */
struct CellSource {
  const proc::Cells *cells = nullptr;
  int row = 0;
};
/** Makes a column of @p type from the cells that @p source(row) names, all of that type. The empty value is the empty
 * text, 0, false, no ref, or the frame that moves nothing. Null, with a reason, if a row needs the empty value and the
 * type is a prototype, which has none. */
template <typename Source>
proc::CellsPtr gather_cells(proc::CellType type, int rows, const Source &source, proc::string &why);
/** One cell of it. False if there is no empty value. */
bool add_cell(proc::CellsBuilder &out, proc::CellType type, CellSource from);

class ShapeMaker {
public:
  /** Starts with nothing. */
  ShapeMaker() = default;
  /** Starts with everything in @p from, which has to stay until finish() is done. Its points and faces keep their
   * numbers in the functions below, and in the result too, unless a point isn't used any more. */
  explicit ShapeMaker(const Shape &from);

  /** The point at that place, which is a new one with the id @p id only if none is there yet. */
  int point(proc::PersistentId id, StepPoint at);
  StepPoint place(int point) const
  {
    return points_[point];
  }

  /** Adds a face and returns its number. The columns that a graph has added get the empty value there. */
  int add_face(proc::PersistentId id, proc::Hash128 draw_key, FaceValues values, FaceLoops loops);
  FaceValues values(int face) const;
  void set_values(int face, FaceValues values);
  FaceLoops loops(int face) const;
  void set_loops(int face, FaceLoops loops);
  int faces() const
  {
    return first_new_ + int(new_faces_.size());
  }

  void add_space(proc::PersistentId id, proc::Hash128 draw_key, SpaceValues values);
  /** Faces that name it have to get something else, or finish() fails. */
  void remove_space(proc::PersistentId id);

  /** Leaves out the points that no face uses. Null, with a reason, if the shape isn't correct (check_shape()) or a new
   * face needs an empty prototype. The maker can't be used after it. */
  proc::ObjectPtr finish(proc::string &why);

private:
  struct NewRow {
    proc::PersistentId id;
    proc::Hash128 draw_key;
  };
  const FaceValues *own_values(int face) const;
  const FaceLoops *own_loops(int face) const;
  bool has_new_points() const;
  void finish_points(proc::IdArrayPtr &ids, PlacesPtr &places, Vector<int, 1> &numbers);
  LoopsPtr finish_loops(const Vector<int, 1> &numbers) const;
  bool finish_faces(proc::Collection &out, proc::string &why) const;
  proc::Collection finish_spaces() const;

  const Shape *from_ = nullptr;
  Vector<proc::PersistentId, 1> point_ids_;
  Vector<StepPoint, 1> points_;
  /* by place; it is filled when point() is called first */
  litestl::util::Map<proc::Hash128, int> point_at_;
  /* the faces of from_ come first */
  int first_new_ = 0;
  Vector<NewRow, 1> new_faces_, new_spaces_;
  Vector<FaceValues, 1> new_values_, changed_values_;
  Vector<FaceLoops, 1> new_loops_, changed_loops_;
  /* by face of from_: where its values and loops are in the two lists of changes */
  litestl::util::Map<int, int> values_at_, loops_at_;
  Vector<SpaceValues, 1> new_space_values_;
  litestl::util::Set<proc::PersistentId> removed_spaces_;
};

template <typename Source>
proc::CellsPtr gather_cells(proc::CellType type, int rows, const Source &source, proc::string &why)
{
  proc::CellsBuilder out(type, rows);
  for (int row = 0; row < rows; row++) {
    if (!add_cell(out, type, source(row))) {
      why = "a prototype has no empty value";
      return proc::CellsPtr();
    }
  }
  return out.finish(why);
}

} // namespace ubertopo::shape
