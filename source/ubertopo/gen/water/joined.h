#pragma once

/* Which waters are one, because a river flows into a lake (docs/plans/2026-12-30-water/stage-3-rivers.md).
 *
 * The surface of a lake is level, and the ops use WaterSource::level for a lake. The surface of a river falls, and
 * Water::surface() gives that surface. Water::surface() also gives the surface of a lake that a river flows into, so
 * that no step separates the river from the lake. */

#include "ubertopo/gen/water/water.h"

namespace ubertopo::water {

struct JoinedWaters {
  /** By source, from 0: waters with the same number can touch. Lakes with one level share a number, and so do a river
   * and the lake that the river flows into. */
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
