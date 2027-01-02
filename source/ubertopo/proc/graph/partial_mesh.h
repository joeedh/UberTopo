#pragma once

/** \file
 * What an op had made when it failed, as triangles to look at (PD-059, docs/procedural-decisions/from-pd-050.md). No
 * other node gets it, and the cache never has it. */

#include "ubertopo/proc/text/text.h"

#include "litestl/util/vector.h"

#include <cstdint>

namespace ubertopo::proc {

struct PartialMesh {
  /** The names of a part of the model and of its material. Both can be empty. */
  struct Part {
    string name, material;
  };
  /** Metres. They have to be finite. */
  struct Point {
    double at[3];
  };
  Vector<Point> vertices;
  /** Three for each triangle, counterclockwise seen from outside. */
  Vector<uint32_t> corners;
  /** For each triangle its place in `parts`. */
  Vector<int32_t> part;
  /** For each triangle 1 if it belongs to what is wrong, otherwise 0. */
  Vector<uint8_t> faulty;
  Vector<Part> parts;
  /** One sentence for the user: what the triangles show, and how that differs from what was asked for. */
  string shows;
  /** Of everything above. The run sets it. */
  Hash128 hash;

  size_t triangle_count() const
  {
    return corners.size() / 3;
  }
  /** Whether it has triangles, every list has the right length, every number is in its range and every coordinate is
   * finite. */
  bool sound() const;
  Hash128 content_hash() const;
  /** An estimate of the memory. */
  int64_t bytes() const;
};

} // namespace ubertopo::proc
