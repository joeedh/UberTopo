#pragma once

/** \file
 * The faces of the block `ubertopo.Generated`, for whoever has to name one in a document or ask what it is
 * (docs/plans/2026-12-24-generated-output.md, section 6; docs/design/procedural-generated-block.md, "Faces").
 *
 * - The block's collection `faces` finds a face by its key, `PLACEMENT/FACE`: the persistent ids of the placement and
 *   of the face in its body, each written as the key of a complex's element is. A body that is a result itself isn't
 *   placed. Its placement's id is the null id, 32 zeros.
 * - `faces[N]` is the face with the number N in the picture. Faces that aren't drawn have numbers, so they are there.
 * - A reference by the key is right as long as the graph makes the face. If a run doesn't, it is not found, and after
 *   an undo it is found again. The document holds only the text of the reference, so saving and loading keep it.
 * - A key that several faces have is ambiguous (shape::PlacedFaces says when that happens). Finding it fails with
 *   FailedPrecondition, as for a complex. `faces[N]` still gives each of them.
 *
 * Everything here runs on the document's thread, and changes nothing that the document can see. */

#include "ubertopo/dcc/proc/generated_block.h"
#include "ubertopo/dcc/render_spaces.h"

#include "coredcc/api/struct.h"

#include <string>

namespace ubertopo::dcc {

/** The struct of the items of `faces`. */
inline constexpr const char *kGeneratedFaceType = "ubertopo.GeneratedFace";

/** What a place in the block's list of copies is. */
struct GeneratedCopy {
  enum class Kind : uint8_t {
    /** The block shows no copy there. */
    None,
    Wire,
    /** A body that is drawn as a copy, because the host asked for that (Generators::set_list_bodies). */
    Body,
  };
  Kind kind = Kind::None;
  /** Of a body: its place in PlacedMesh::placements. -1 for a wire. */
  int32_t placement = -1;
};
/** @p place is PickHit::instance, or what a region gave for ElementDomain::Instance, for what the block shows now. */
GeneratedCopy generated_copy(const Generated &block, int32_t place);

/** The number in the picture of the face @p element (PickHit::element, or the attribute Face of a prototype) of the
 * copy at @p place. It is the number that the face has if bodies aren't listed as copies.
 *
 * PlacedMesh::kNoFace for a wire, if there is no such copy or face, and if the block shows another version than
 * @p version (what RenderGeometry gave). */
uint32_t generated_copy_face(const Generated &block, double version, int32_t place, int32_t element);
/** The number in the picture of the face that @p hit names, in the mesh or of a copy, for what the block shows now.
 * PlacedMesh::kNoFace for a hit on anything else. */
uint32_t generated_hit_face(const Generated &block, const coredcc::PickHit &hit);
/** The way back: how a hit names the face with the number @p number. */
PickedFace generated_picked_face(const Generated &block, uint32_t number);

/** `PLACEMENT/FACE`. */
std::string generated_face_key(ident::PersistentId placement, ident::PersistentId face);

/** The face that @p number means in the mesh of version @p version (what RenderGeometry gave): a reference to
 * `faces["<key>"]`. The same signature as render_face_ref() has for a complex.
 *
 * Null if @p h isn't a live block of the type, if it shows another version, if no face has the number, or if the key is
 * ambiguous. A Stale block still shows the version that it had. */
coredcc::StableRef generated_face_ref(const coredcc::Library &lib, coredcc::BlockHandle h, double version,
                                      float number);

/** The same for a hit on an object whose data is @p h, on the mesh or on a copy of a body. @p version is the block's
 * when the hit was found. Null also for a hit on the object's bounds, on a wire, or on anything but a face. A hit and
 * the number of the same face give the same reference. */
coredcc::StableRef generated_hit_ref(const coredcc::Library &lib, coredcc::BlockHandle h, double version,
                                     const coredcc::PickHit &hit);

/**
 * What render_spaces() says of a complex, for what the block shows.
 *
 * - Behind and in front are meant as the face is drawn. So the solid is behind the bottom of a solid block, though the
 *   face's own front is inside (shape::TurnedFaces).
 * - The sides are by the number of a face in the picture. Each placement has regions of its own. Only the outside,
 *   region 0, is one for all: an insulator that stands in the open and the pole beside it bound the same air.
 * - NotStated if no body says which of its spaces are solid or empty, such as a fence of sheets, and if nothing is
 *   shown. If some do, the spaces of the others are Unknown.
 * - Nothing is searched for: every body of a run has its regions. This only numbers them. O(faces) for each call, so
 *   keep the result as long as the version stays.
 */
RenderSpaces generated_spaces(const Generated &block);

/** Adds the collection `faces` to the struct of the block, and registers that of its items. register_generated() calls
 * it. */
coredcc::Status add_generated_faces(coredcc::Runtime &rt, coredcc::ApiStruct &block);

} // namespace ubertopo::dcc
