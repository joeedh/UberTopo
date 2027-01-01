#include "ubertopo/shape/implicit/implicit_partial.h"

#include "ubertopo/shape/draw/partial_faces.h"
#include "ubertopo/shape/implicit/implicit_report.h"
#include "ubertopo/shape/units.h"

#include <algorithm>

namespace ubertopo::shape {

using namespace proc;
using Kind = implicit::MeshFault::Kind;

static bool keeps_mesh(Kind kind)
{
  return kind == Kind::cant_be_repaired || kind == Kind::solid_in_solid || kind == Kind::hollow_in_hollow ||
         kind == Kind::hollow_in_nothing;
}

bool has_partial(const implicit::MeshFault &fault)
{
  return keeps_mesh(fault.kind) || fault.kind == Kind::too_many_triangles || fault.kind == Kind::not_a_number;
}

/* `"fault"` */
static void append_fault_material(string &out)
{
  append_quoted(out, kFaultMaterial);
}

/* All but the sentence. */
static void fill(const implicit::TriangleMesh &mesh, Vector<uint8_t> faulty,
                 litestl::util::span<const PartNames> parts, PartialMesh &out)
{
  out.vertices.reserve_exact(mesh.vertices.size());
  for (const implicit::GridPoint &v : mesh.vertices) {
    out.vertices.append({{double(v[0].raw) * kStep, double(v[1].raw) * kStep, double(v[2].raw) * kStep}});
  }
  out.corners = mesh.corners;
  out.faulty = std::move(faulty);
  for (const PartNames &p : parts) {
    out.parts.append({p.name, p.material});
  }
  out.parts.append({}); /* for triangles that no part owns */
  const int32_t whole = int32_t(parts.size());
  out.part.reserve_exact(mesh.triangle_count());
  for (const int32_t owner : mesh.owner) {
    out.part.append(owner < 0 || owner > whole ? whole : owner);
  }
}

constexpr const char *kPlace = " It stands where this node makes it, without what later nodes do.";

bool show_mesh_fault(const implicit::Model &model, implicit::MeshOptions options, implicit::MeshFault fault,
                     implicit::TriangleMesh mesh, Vector<uint8_t> faulty, litestl::util::span<const PartNames> parts,
                     const char *unit, PartialMesh &out)
{
  /* The first try with larger cells can still have too many, and can meet a place without a number. */
  constexpr int kMostTries = 4;
  bool coarser = false;
  options.find_small = false;
  for (int i = 0; i < kMostTries && fault && !keeps_mesh(fault.kind); i++) {
    if (fault.kind == Kind::too_many_triangles) {
      options.cell = fault.cell;
      coarser = true;
    }
    else if (fault.kind == Kind::not_a_number && !options.missing_is_outside) {
      options.missing_is_outside = true;
    }
    else {
      return false;
    }
    implicit::Pieces pieces;
    implicit::MeshReport report;
    fault = {};
    make_mesh(model, options, mesh, pieces, report, fault, &faulty);
  }
  if (mesh.triangle_count() == 0) {
    return false;
  }

  string &s = out.shows;
  s = "what is shown is only a partial result.";
  if (coarser) {
    append(s, " It has a detail of ");
    append_short(s, 3 * options.cell);
    append(s, " ");
    append(s, unit);
    append(s, ", so smaller things are missing.");
  }
  if (options.missing_is_outside) {
    append(s, " Places where the program gives no number count as empty, and the surface beside them has the material ");
    append_fault_material(s);
    append(s, ".");
  }
  switch (fault.kind) {
  case Kind::cant_be_repaired:
    append(s, " Triangles that cross each other, and those around them, have the material ");
    append_fault_material(s);
    append(s, ".");
    break;
  case Kind::solid_in_solid:
  case Kind::hollow_in_hollow:
    append(s, " The ");
    append(s, fault.kind == Kind::solid_in_solid ? "solid" : "hollow");
    append(s, " that lies inside another one has the material ");
    append_fault_material(s);
    append(s, ". Only a cut through the object shows it.");
    break;
  case Kind::hollow_in_nothing:
    append(s, " The hollow that lies outside of all solids has the material ");
    append_fault_material(s);
    append(s, ".");
    break;
  default:
    break;
  }
  append(s, kPlace);
  fill(mesh, std::move(faulty), parts, out);
  return true;
}

void show_refused_mesh(const implicit::TriangleMesh &mesh, const ImplicitBodyFault &fault,
                       litestl::util::span<const PartNames> parts, PartialMesh &out)
{
  Vector<uint8_t> faulty;
  faulty.resize(mesh.triangle_count());
  std::fill(faulty.begin(), faulty.end(), uint8_t(0));
  for (const uint32_t t : fault.triangles) {
    if (t < faulty.size()) {
      faulty[t] = 1;
    }
  }
  string &s = out.shows;
  s = "what is shown is only a partial result.";
  if (fault.triangles.size() > 0) {
    append(s, " The triangles that the error is about have the material ");
    append_fault_material(s);
    append(s, ".");
  }
  append(s, kPlace);
  fill(mesh, std::move(faulty), parts, out);
}

} // namespace ubertopo::shape
