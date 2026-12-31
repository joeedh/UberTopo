#pragma once

/* Which waters are one, because a river flows into a lake (docs/plans/2026-12-30-water/stage-3-rivers.md).
 *
 * The surface of a lake is level, and the ops use WaterSource::level for it. The surface of a river falls. It is
 * Water::surface(), and so is that of a lake that a river flows into, so that the two have no step between them. */

#include "ubertopo/gen/water/water.h"

namespace ubertopo::water {

struct JoinedWaters {
  /** By source, from 0: waters with the same number can touch. Lakes with one level have the same one, and so do a river
   * and the lake that it flows into. */
  Vector<int> water;
  /** By source, from 0: whether the height of the water is WaterSource::level. Else it is Water::surface(). */
  Vector<uint8_t> is_level;
  /** Each river and lake that touch, as marks, in ascending order. */
  struct Contact {
    int river = 0, lake = 0;
    bool operator==(const Contact &) const = default;
  };
  Vector<Contact> contacts;
  /** Whether there is a river. Without one, all waters are level. */
  bool has_rivers = false;
};

/** A river and a lake are joined if a node of the one is among the eight neighbours of a node of the other. */
JoinedWaters joined_waters(const Vector<WaterSource> &sources, const Vector<uint16_t> &marks, int fine_columns);

} // namespace ubertopo::water
