#include "ubertopo/shape/implicit/implicit_body.h"

#include "ubertopo/proc/text/text.h"
#include "ubertopo/shape/body/body_curves.h"
#include "ubertopo/shape/units.h"

#include <algorithm>

namespace ubertopo::shape {

using namespace proc;
using ident::PersistentId;
using implicit::Pieces;
using implicit::TriangleMesh;

/* The id of a vertex, a triangle or a space. @p key is one of those in TriangleMesh. */
static PersistentId id_of(const ImplicitBodyNames &names, std::string_view what, uint64_t key)
{
  return names.make_id ? names.make_id(what, key) : ident::derive_generator(names.id, what, key);
}

/* One of the two texts of each part, for BodyParts: @p list gets those that are used, sorted and each once, and
 * @p number the place of each part's. The last part is the whole. */
static void number_texts(const Vector<const PartNames *> &parts, const Vector<uint8_t> &used,
                         string PartNames::*which, Vector<string, 1> &list, Vector<uint32_t> &number)
{
  Vector<std::string_view> sorted;
  for (int i = 0; i < int(parts.size()); i++) {
    if (used[i]) {
      sorted.append(view(parts[i]->*which));
    }
  }
  std::sort(sorted.begin(), sorted.end());
  const auto end = std::unique(sorted.begin(), sorted.end());
  for (auto it = sorted.begin(); it != end; ++it) {
    list.append(make_string(*it));
  }
  for (int i = 0; i < int(parts.size()); i++) {
    number.append(uint32_t(std::lower_bound(sorted.begin(), end, view(parts[i]->*which)) - sorted.begin()));
  }
}

/* The space inside each piece. */
static Vector<PersistentId> spaces_of(const TriangleMesh &mesh, const Pieces &pieces, const ImplicitBodyNames &names)
{
  Vector<uint64_t> smallest;
  for (int i = 0; i < int(pieces.list.size()); i++) {
    smallest.append(~uint64_t(0));
  }
  for (int i = 0; i < int(mesh.corners.size()); i++) {
    uint64_t &key = smallest[int(pieces.of_triangle[i / 3])];
    key = std::min(key, mesh.vertex_keys[int(mesh.corners[i])]);
  }
  Vector<PersistentId> spaces;
  for (const uint64_t key : smallest) {
    spaces.append(id_of(names, "space", key));
  }
  return spaces;
}

/* @p face_ids gets those of the triangles. */
static BodyParts parts_of(const TriangleMesh &mesh, const Pieces &pieces, const ImplicitBodyNames &names,
                          Vector<PersistentId> &face_ids)
{
  BodyParts out;
  const int triangles = int(mesh.triangle_count()), whole = int(names.parts.size());
  const auto part_of = [&](int triangle) { return mesh.owner[triangle] < 0 ? whole : int(mesh.owner[triangle]); };

  Vector<const PartNames *> parts;
  for (const PartNames &p : names.parts) {
    parts.append(&p);
  }
  parts.append(&names.whole);
  Vector<uint8_t> used;
  used.resize(parts.size());
  std::fill(used.begin(), used.end(), uint8_t(0));
  for (int t = 0; t < triangles; t++) {
    used[part_of(t)] = 1;
  }
  Vector<uint32_t> name, material;
  number_texts(parts, used, &PartNames::name, out.classes, name);
  number_texts(parts, used, &PartNames::material, out.materials, material);

  const Vector<PersistentId> spaces = spaces_of(mesh, pieces, names);
  for (int i = 0; i < int(spaces.size()); i++) {
    out.inside.append({spaces[i], pieces.list[i].solid ? topo::Occupancy::Solid : topo::Occupancy::Empty});
  }
  out.vertices.reserve_exact(mesh.vertices.size());
  for (int v = 0; v < int(mesh.vertices.size()); v++) {
    out.vertices.append({id_of(names, "vertex", mesh.vertex_keys[v]), mesh.vertices[v]});
  }
  out.faces.reserve_exact(size_t(triangles));
  face_ids.reserve_exact(size_t(triangles));
  out.loop_sizes.reserve_exact(size_t(triangles));
  for (int t = 0; t < triangles; t++) {
    const int piece = int(pieces.of_triangle[t]), around = pieces.list[piece].inside;
    const PersistentId inner = spaces[piece], outer = around < 0 ? ident::kNoId : spaces[around];
    BodyParts::Face face;
    face.id = id_of(names, "triangle", mesh.face_keys[t]);
    /* Fronts face away from the solid, so those of a hollow face its middle. */
    face.side[0] = pieces.list[piece].solid ? outer : inner;
    face.side[1] = pieces.list[piece].solid ? inner : outer;
    face.loops = 1;
    face.name = name[part_of(t)];
    face.material = material[part_of(t)];
    face.draw_key = ident::derive(ident::tag::ProcDraw, "triangle", mesh.face_keys[t]);
    out.faces.append(face);
    face_ids.append(face.id);
    out.loop_sizes.append(3);
  }
  out.corners = mesh.corners;
  return out;
}

bool body_of_mesh(const TriangleMesh &mesh, const Pieces &pieces, const ImplicitBodyNames &names, bool full_check,
                  double meters_per_unit, Body &out, ImplicitBodyFault &fault)
{
  fault = {};
  const auto fail = [&](int triangle, const string &text) {
    fault.text = text;
    for (int a = 0; a < 3 && triangle >= 0; a++) {
      fault.at[a] = double(mesh.vertices[int(mesh.corners[3 * triangle])][a].raw) * kStep / meters_per_unit;
    }
    return false;
  };
  const int triangles = int(mesh.triangle_count());
  Vector<PersistentId> face_ids;
  for (int t = 0; t < triangles; t++) {
    if (mesh.owner[t] >= int32_t(names.parts.size())) {
      fault.triangles.append(uint32_t(t));
      return fail(t, "a part of the model has no name and no material");
    }
  }
  uint32_t bent = 0; /* always 0: triangles are flat */
  BodyFault refused;
  if (!build_body(parts_of(mesh, pieces, names, face_ids), out, bent, refused)) {
    for (const uint32_t face : refused.faces) {
      fault.triangles.append(face);
    }
    return fail(refused.faces.size() ? int(refused.faces[0]) : -1,
                refused.text.size() ? refused.text : string("the spaces of the body don't fit its faces"));
  }
  BodyIssue issue;
  if (full_check && !check_body(out, issue)) {
    int triangle = -1;
    for (int t = 0; t < triangles && triangle < 0 && issue.faces.size(); t++) {
      triangle = face_ids[t] == issue.faces[0] ? t : -1;
    }
    return fail(triangle, issue.text);
  }
  return true;
}

bool make_implicit_body(const implicit::Model &model, const implicit::MeshOptions &options,
                        const ImplicitBodyNames &names, bool full_check, Body &out, implicit::MeshReport &report,
                        ImplicitBodyFault &fault)
{
  TriangleMesh mesh;
  Pieces pieces;
  fault = {};
  return make_mesh(model, options, mesh, pieces, report, fault.mesh) &&
         body_of_mesh(mesh, pieces, names, full_check, options.meters_per_unit, out, fault);
}

} // namespace ubertopo::shape
