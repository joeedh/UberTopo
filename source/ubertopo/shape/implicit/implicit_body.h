#pragma once

/** \file
 * From a model of an implicit surface to a finished body (docs/plans/2026-12-30-implicit-mesher.md, step 9). */

#include <functional>
#include <string_view>

#include "litestl/util/span.h"
#include "ubertopo/implicit/mesh/mesher.h"
#include "ubertopo/shape/body/body.h"

namespace ubertopo::shape {

/** What the faces of a part have in `sem.class` and `mat.name`. */
struct PartNames {
  string name, material;
};

struct ImplicitBodyNames {
  /** All ids of the body are derived from it, and from the place in the grid. So a change in one place of a model keeps
   * the ids elsewhere, as long as its space and its cells stay. */
  ident::PersistentId id;
  /** For the faces that no part owns. */
  PartNames whole;
  /** By the number of the part, as in TriangleMesh::owner. */
  litestl::util::span<const PartNames> parts;
  /** If given, all ids come from it, and `id` isn't used: an op of a graph has to make them with OpCall::make_id(). It
   * is called once for each vertex, triangle and space, on the thread of the caller, with a word for what it is and a
   * key that is different for each of them. */
  std::function<ident::PersistentId(std::string_view, uint64_t)> make_id = {};
};

struct ImplicitBodyFault {
  /** What the user can change. */
  implicit::MeshFault mesh;
  /** Otherwise: why the finished mesh is no body, or what check_body() has found. That is an error in the mesher, or an
   * owner without names. Empty if there is none. */
  string text;
  /** The place for the text, in the model's units. */
  double at[3] = {};
  /** The triangles of the finished mesh that the text is about, if it is known which. */
  Vector<uint32_t> triangles;

  explicit operator bool() const
  {
    return bool(mesh) || text.size() > 0;
  }
};

/** Meshes @p model and makes a body of it: a face for each triangle, a solid space for each solid piece, and an empty
 * one for each closed hollow. @p full_check: also runs check_body(), which takes about as long as everything else.
 * False if there is a fault. @p report is filled as far as the mesher got. */
bool make_implicit_body(const implicit::Model &model, const implicit::MeshOptions &options,
                        const ImplicitBodyNames &names, bool full_check, Body &out, implicit::MeshReport &report,
                        ImplicitBodyFault &fault);

/** The second half. @p mesh and @p pieces: from make_mesh(). @p meters_per_unit is for the fault's place only. */
bool body_of_mesh(const implicit::TriangleMesh &mesh, const implicit::Pieces &pieces, const ImplicitBodyNames &names,
                  bool full_check, double meters_per_unit, Body &out, ImplicitBodyFault &fault);

} // namespace ubertopo::shape
