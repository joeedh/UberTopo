#pragma once

/* Triangles of faces, as a host draws them: the arrays that a PlacedMesh (placed_mesh.h) and the mesh of a listed body
 * (body_mesh.h) both have. */

#include "ubertopo/shape/body/body.h"
#include "ubertopo/topo/occupancy.h"

namespace ubertopo::shape {

/**
 * Which faces of a body are drawn the other way round (docs/plans/2026-12-30-solid-bottoms.md).
 *
 * A host draws only the front of a face. The front of an extruded block's lowest floor is up, so if the block is solid,
 * it is inside it, and nobody would see a bottom. Such a face is *turned*: its triangles and its drawn normals face away
 * from the solid. The face itself stays as it is, with its front and its regions.
 *
 * - A face is turned if the space in front of it is stated solid, and that behind it is the outside or stated empty.
 * - So the lowest floor of a building with rooms isn't turned: it is seen from its room.
 */
class TurnedFaces {
public:
  /** No face of no body. */
  TurnedFaces() = default;
  /** @p body has to live as long as this. */
  explicit TurnedFaces(const Body &body)
      : k_(topo::occupancy_column(body.k) && !body.k.regions_dirty ? &body.k : nullptr)
  {
  }
  /** @p row is a live face's. */
  bool operator()(uint32_t row) const
  {
    const auto space = [&](uint32_t side) { return k_->region(topo::FaceRef(row), side); };
    /* the outside is in front of most faces, and needs no look at the column */
    return k_ && space(topo::FRONT).i != 0 && topo::occupancy(*k_, space(topo::FRONT)) == topo::Occupancy::Solid &&
           topo::occupancy(*k_, space(topo::BACK)) == topo::Occupancy::Empty;
  }

private:
  /** Null if nothing says which spaces are solid. */
  const topo::Complex<geom::Lattice> *k_ = nullptr;
};

struct DrawnFaces {
  /** A face that is drawn. Its vertices and indices end where those of the next part start. */
  struct Part {
    uint32_t first_vertex = 0, first_index = 0;
    /** In a PlacedMesh the number of the face in the picture: Placement::first_face and the face's row in its body. In
     * a BodyMesh only the row. */
    uint32_t face = 0;
    /** A place in `materials`. */
    uint32_t material = 0;
    /** Of length 1. The normal covers the whole face, curved faces included.
     * The normal follows the drawn orientation, so a turned face (TurnedFaces) gets the reverse of its own normal. */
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
