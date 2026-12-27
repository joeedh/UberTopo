#pragma once

/* Triangles of faces, as a host draws them: the arrays that a PlacedMesh (placed_mesh.h) and the mesh of a listed body
 * (body_mesh.h) both have. */

#include "ubertopo/shape/body/body.h"

namespace ubertopo::shape {

struct DrawnFaces {
  /** A face that is drawn. Its vertices and indices end where those of the next part start. */
  struct Part {
    uint32_t first_vertex = 0, first_index = 0;
    /** In a PlacedMesh the number of the face in the picture: Placement::first_face and the face's row in its body. In
     * a BodyMesh only the row. */
    uint32_t face = 0;
    /** A place in `materials`. */
    uint32_t material = 0;
    /** Of length 1. Of the whole face, also if it is curved. */
    float normal[3] = {0, 0, 0};
  };

  /** Three for each vertex, and three for each triangle. The normals have length 1. */
  Vector<float> positions, normals;
  Vector<uint32_t> indices;
  /** By vertex. */
  Vector<Part> parts;

  uint32_t vertex_count() const
  {
    return uint32_t(positions.size() / 3);
  }
  uint32_t vertex_end(size_t part) const
  {
    return part + 1 < parts.size() ? parts[part + 1].first_vertex : vertex_count();
  }
  uint32_t index_end(size_t part) const
  {
    return part + 1 < parts.size() ? parts[part + 1].first_index : uint32_t(indices.size());
  }
  /** The part of the face with this number, or null if it isn't drawn here. O(log of the parts). */
  const Part *part_of(uint32_t face) const;
  /** In square metres: the sum of the triangles of @p part, which is one of `parts`. */
  double area(const Part &part) const;
  /** The memory of the arrays. */
  int64_t array_bytes() const
  {
    return int64_t((positions.size() + normals.size()) * sizeof(float)) + int64_t(indices.size() * sizeof(uint32_t)) +
           int64_t(parts.size() * sizeof(Part));
  }
};

} // namespace ubertopo::shape
