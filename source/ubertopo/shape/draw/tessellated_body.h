#pragma once

/* For placed_mesh.cc, body_kinds.cc and kept_triangles.cc: a body that is split into triangles, and how one of its
 * faces gets into the arrays of a mesh. */

#include "ubertopo/shape/draw/placed_mesh.h"
#include "ubertopo/shape/draw/surface_normals.h"
#include "ubertopo/topo/face_mesh.h"

namespace ubertopo::shape {

/** Everything in it follows from the body alone. Where the body stands, its size, whether it is mirrored and the
 * placement's material come in with write_part() and the names. So it is right for every placement of the body. After
 * build() nobody changes it, and any number of threads can read it. */
struct TessellatedBody {
  topo::TessCache<geom::Lattice> triangles;
  topo::FaceMesh mesh;
  uint32_t rows = 0;
  uint64_t wires = 0;
  const litestl::attr::Column<uint32_t> *material = nullptr;
  /** The numbers of the names in Body::materials that drawn faces have, ascending. */
  Vector<uint32_t, 1> used;
  PreparedSurfaces surfaces;
  /** Its faces that are drawn the other way round. */
  TurnedFaces turned;

  /** Called once. @p body has to live as long as this. */
  void build(const Body &body);
  /** The memory it keeps, without the prepared surfaces. */
  int64_t bytes() const;
  uint32_t material_of(uint32_t face) const
  {
    return material ? (*material)[face] : 0;
  }
  /** The place in `used` of the material of a drawn face. */
  uint32_t used_of(uint32_t face) const;
};

inline std::string_view text_of(const string &s)
{
  return std::string_view(s.c_str(), s.size());
}
/** The name in Body::materials with the number @p own. */
inline std::string_view own_name(const Body &body, uint32_t own)
{
  return own < body.materials.size() ? text_of(body.materials[own]) : std::string_view();
}

/** The opposite direction, without a -0. */
inline litestl::math::double3 opposite(const litestl::math::double3 &n)
{
  return litestl::math::double3(0.0 - n[0], 0.0 - n[1], 0.0 - n[2]);
}
/** The normal of the whole face @p p as it is drawn, in the body's own space. */
inline litestl::math::double3 drawn_normal(const TessellatedBody &t, const topo::FaceMeshPart &p)
{
  return t.turned(p.face) ? opposite(p.normal) : p.normal;
}

/** A placement matrix turns, moves, mirrors, and scales by the same number in all directions. So it takes normals like
 * directions. The result has the length 1. */
void turn_normal(const proc::FrameMatrix &m, const litestl::math::double3 &n, float out[3]);

/** What a face adds to the box of the mesh: its points, both exact and as they are stored. */
struct PartBox {
  double lo[3], hi[3];
  bool any = false, finite = true;

  void add(const double at[3]);
};
/** Writes the vertices and indices of the face @p p of @p b into the places that @p part has for them in @p out. A face
 * that is drawn the other way round gets turned here. @p part has its drawn normal already.
 * @p bent is only working memory. */
void write_part(const PlacedBody &b, const TessellatedBody &t, const topo::FaceMeshPart &p,
                const DrawnFaces::Part &part, Vector<litestl::math::double3> &bent, DrawnFaces &out, PartBox &box);

} // namespace ubertopo::shape
