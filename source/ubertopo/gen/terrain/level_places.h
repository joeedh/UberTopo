#pragma once

/* Tables of level places, as terrain.level gets them: rectangles that stand on the frames of rows, with a column of
 * widths and one of depths. */

#include "ubertopo/gen/terrain/level.h"
#include "ubertopo/proc/nodes/place/placement.h"

namespace ubertopo::terrain {

/** A level place, from a row. In metres. */
struct LevelPlace {
  Rectangle area;
  double height = 0;
};

struct LevelPlaces {
  proc::Placements rows;
  Vector<LevelPlace> all;

  /** `"store"`, or `row 3 (id …)` if the rows have no keys. */
  void append_name(proc::string &out, int place) const;
  /** Of two places that would both do for a message, the one that doesn't depend on the order of the rows. */
  bool comes_first(int a, int b) const
  {
    return rows.id(a) < rows.id(b);
  }
};

/** The texts of the column `key`. Null if there is none, or if it has other values than texts. */
const proc::Cells *keys_of(const proc::Collection &items);

/** Reads the frames of @p input, and the columns of widths and depths that are the next two inputs. The call fails, and
 * the result is false, if a size isn't more than 0, if a frame leans, or if a place is outside @p grid, which may be
 * null. */
bool read_places(proc::OpCall &call, int input, const SampleGrid *grid, LevelPlaces &out);

} // namespace ubertopo::terrain
