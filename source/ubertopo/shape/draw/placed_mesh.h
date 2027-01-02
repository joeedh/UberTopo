#pragma once

/* What a host draws of a run's results: the bodies that they hold, where each stands, and one mesh of all of them
 * (docs/plans/2026-12-24-generated-output.md, section 5). The host's own form of a mesh isn't known here.
 *
 * - The mesh is in metres. A body has whole steps of 2^-13 m. Its placement moves it, and the result is a float. 1 km
 *   from the origin that is right to about 0.06 mm, and at 10 km to about 1 mm.
 * - Every face has its own vertices, each with a normal. In a flat face all have the same one, which comes from the
 *   exact coordinates. On a curved surface each vertex takes the normal of the surface, which hides the seam between
 *   two blocks of ground or two pieces of road (surface_normals.h).
 * - A mirrored placement turns the triangles round, so that their front stays outside.
 * - Some faces have a solid in front and air behind (such as the bottom of an extruded solid block). The mesh draws
 *   these faces reversed (TurnedFaces). So a solid is seen from every side.
 * - A body is split into triangles once, whatever sizes it has. In a flat face that makes no difference. On a curved one
 *   the distance between a triangle and the surface grows with the size, as every other length does.
 * - Wires have no faces, so they are only counted here. wire_list.h makes thin tubes of them.
 *
 * A host can ask for bodies that are repeated as copies of a mesh of their own (body_mesh.h). They have placements and
 * numbers of faces here too, but no triangles. body_copies.h makes the list of them.
 *
 * What finds a face of it under the mouse is in body_search.h, and what finds one by its ids in placed_faces.h. */

#include "ubertopo/proc/nodes/place/frame.h"
#include "ubertopo/proc/value/datum.h"
#include "ubertopo/shape/body/body.h"
#include "ubertopo/shape/draw/body_mesh.h"
#include "ubertopo/shape/draw/kept_triangles.h"

#include <span>

namespace ubertopo::shape {

/** Goes into the key of a mesh, beside what it was made of. It has to change when the same bodies give another mesh. */
inline constexpr uint32_t kPlacedMeshVersion = 5;

/** A body, and where it stands. */
struct PlacedBody {
  /** A Body. Not null. */
  proc::ObjectPtr body;
  /** Of its placement. The null id if the body is a result itself, and isn't placed. */
  ident::PersistentId id;
  /** From metres to metres, with the size in it. If the placement is mirrored, the determinant is negative. */
  proc::FrameMatrix matrix = {{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}}};
  bool mirrored = false;
  /** How many times as large as `body` it stands there. The matrix has it already. It is here too because the columns
   * of a turned matrix are only about as long as this, and because areas and thicknesses need it. */
  double scale = 1;
  /** Counts for faces that have no material of their own. Can be empty. */
  string material;
  /** Names the output that shows it, in its graph. It only goes into BodyCopy::key. */
  int64_t output = 0;
  /** The key of its row, or empty. The mesh does not store the key, so a host that needs the key must keep its own
   * copy. */
  string row_key;
  /** The table that it is in: the name in an assembly, or else the `name` that add_bodies() got. A mesh doesn't have
   * this either. */
  string table;

  const Body &content() const
  {
    return static_cast<const Body &>(*body);
  }
};

enum class BodyList : uint8_t {
  /** The value has nothing that can be drawn, whatever its content: a number, or rows without prototypes. */
  NotDrawable,
  /** Its bodies were added. There can be none. */
  Added,
  /** It should have bodies, but something is wrong with it. */
  Wrong,
};

/** Adds the bodies in @p value to @p out: a body itself, those of a table of instances, or those of an assembly.
 * @p type is the type of the output that gave the value, which can be `none`. @p name is what a message calls it, and
 * the PlacedBody::table of what isn't in an assembly.
 *
 * The column `material` of a table is PlacedBody::material, and `key` is PlacedBody::row_key. One that isn't text means
 * something else and is ignored. */
BodyList add_bodies(const proc::OpTable &table, proc::TypeId type, const proc::Datum &value, std::string_view name,
                    Vector<PlacedBody, 1> &out, string &why);

/** What the host's form of a mesh can hold. */
struct MeshLimits {
  uint64_t vertices = UINT32_MAX;
  uint64_t indices = UINT32_MAX;
  /** Also those that aren't drawn, because they have numbers too. */
  uint64_t faces = UINT32_MAX;
  uint64_t materials = UINT32_MAX;
};

/** The mesh. After build_placed_mesh() nobody changes it, so any number of holders can share it. */
struct PlacedMesh : DrawnFaces {
  /** By face number: all faces of the first placement, then all of the second, and so on. */
  struct Placement {
    proc::ObjectPtr body;
    ident::PersistentId id;
    uint32_t first_face = 0;
    /** From the body's own metres to those of the mesh, with the size in it. */
    proc::FrameMatrix matrix;
    /** PlacedBody::scale. */
    double scale = 1;
    /** PlacedBody::material. */
    string material;
  };
  /** A face number's meaning. */
  struct Face {
    /** A place in `placements`, or -1 if no face has the number. */
    int placement = -1;
    uint32_t row = 0;
    /** What names the face, also after another run: the ids of its placement and of the face in the body. */
    ident::PersistentId placement_id, face_id;
  };

  /** Of all bodies, also of those that are copies. */
  Vector<Placement, 1> placements;
  /** The names that faces in the arrays have, sorted by their bytes, each once. An empty name marks faces with no
   * stated name. */
  Vector<string, 1> materials;
  uint32_t faces = 0;
  /** Faces without triangles or without a normal. They have numbers. Those of copies aren't counted. */
  uint32_t skipped = 0;
  /** In all placements together. */
  uint64_t wires = 0;
  /** All zero if there are no vertices. Every vertex lies inside, both as it is stored and before it was rounded. */
  double lo[3] = {0, 0, 0}, hi[3] = {0, 0, 0};

  /** The bodies that aren't in the arrays, because the host draws them as copies. In the order of `placements`, and
   * empty unless it asked for them (CopyRule). */
  Vector<BodyCopy> copies;
  Vector<BodyKind, 1> kinds;
  /** Kinds that would be copies, if none of their spaces were stated to be empty. 0 unless the host asked. */
  uint32_t kinds_with_rooms = 0;

  /** It shows what an op had made when it failed (partial_faces.h): triangles that belong to no body and no face. */
  bool partial() const
  {
    return placements.size() == 0 && vertex_count() > 0;
  }
  /** The copy that stands at @p placement, or null if its body is in the arrays. O(log of the copies). */
  const BodyCopy *copy_at(uint32_t placement) const;
  /** What face() doesn't know, and what number() gives for a face that isn't there. */
  static constexpr uint32_t kNoFace = UINT32_MAX;
  /** What the face with this number is. O(log of the placements). */
  Face face(uint32_t number) const;
  /** The way back: the number of the face in row @p row of the body that stands at @p placement. kNoFace if there is
   * no such row or placement. A face that isn't drawn has a number too. */
  uint32_t number(int placement, uint32_t row) const;
  /** What lo and hi would be if no body were a copy, to the last bit. It looks at the
   * vertices of the copies that reach the farthest. */
  void whole_box(double lo_out[3], double hi_out[3]) const;
  /** An estimate of the memory it keeps, its bodies and its kinds included. */
  int64_t bytes() const;
};

/** Makes the mesh of all of @p bodies, whose order gives the numbers of the faces. A body that is there twice, with the
 * same id in the same place, is drawn once: two results of a graph can hold the same instance. Each different body is
 * split into triangles once.
 *
 * The bodies that @p rule asks for become copies. All other numbers and arrays are the same with and without it.
 *
 * With @p kept, a body that is in there isn't split again, and the large ones of this mesh go in. The mesh is the same
 * to the last bit with and without it. If there is no mesh, nothing goes in.
 *
 * False, with a reason, if the mesh would be over a limit, or if a point is too far away for a float. */
bool build_placed_mesh(std::span<const PlacedBody> bodies, const MeshLimits &limits, PlacedMesh &out, string &why,
                       const CopyRule &rule = CopyRule(), KeptTriangles *kept = nullptr);

} // namespace ubertopo::shape
