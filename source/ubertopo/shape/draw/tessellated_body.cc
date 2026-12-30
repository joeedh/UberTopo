#include "ubertopo/shape/draw/tessellated_body.h"

#include "ubertopo/shape/units.h"

#include "litestl/util/set.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::shape {

void TessellatedBody::build(const Body &body)
{
  triangles.build(body.k);
  topo::face_mesh(triangles, mesh);
  rows = uint32_t(body.k.faces.capacity());
  if (topo::attr::find<WireRadius>(body.k.edges.group())) {
    body.k.edges.for_each_live([&](uint32_t e) { wires += body.k.edge_coedge(topo::EdgeRef(e)).is_none() ? 1 : 0; });
  }
  material = topo::attr::find<FaceMaterialName>(body.k.faces.group());
  for (const topo::FaceMeshPart &p : mesh.parts) {
    used.append(material_of(p.face));
  }
  std::sort(used.begin(), used.end());
  used.resize(size_t(std::unique(used.begin(), used.end()) - used.begin()));
  const auto &refs = body.k.faces.get<".f.surface">();
  litestl::util::Set<uint64_t> seen;
  Vector<litestl::attr::PoolRef, 4> different;
  for (const topo::FaceMeshPart &p : mesh.parts) {
    const litestl::attr::PoolRef ref = refs[p.face];
    if (!ref.none() && seen.add(uint64_t(ref.pool) << 32 | ref.slot)) {
      different.append(ref);
    }
  }
  surfaces.prepare(body, {different.data(), different.size()});
  turned = TurnedFaces(body);
}

int64_t TessellatedBody::bytes() const
{
  int64_t sum = int64_t(sizeof(*this) + mesh.parts.size() * sizeof(topo::FaceMeshPart));
  sum += int64_t(used.size() * sizeof(uint32_t));
  for (uint32_t p = 0; p < triangles.page_count(); p++) {
    sum += triangles.page_bytes(p);
  }
  for (uint32_t p = 0; p < triangles.slot_page_count(); p++) {
    sum += int64_t(triangles.slot_page_slots(p) * sizeof(topo::TessSlot));
  }
  return sum;
}

uint32_t TessellatedBody::used_of(uint32_t face) const
{
  return uint32_t(std::lower_bound(used.begin(), used.end(), material_of(face)) - used.begin());
}

void turn_normal(const proc::FrameMatrix &m, const litestl::math::double3 &n, float out[3])
{
  double v[3], length = 0;
  for (int r = 0; r < 3; r++) {
    v[r] = m.m[r][0] * n[0] + m.m[r][1] * n[1] + m.m[r][2] * n[2];
    length += v[r] * v[r];
  }
  length = std::sqrt(length);
  for (int r = 0; r < 3; r++) {
    out[r] = float(v[r] / length);
  }
}

void PartBox::add(const double at[3])
{
  for (int c = 0; c < 3; c++) {
    const float rounded = float(at[c]);
    finite = finite && std::isfinite(rounded);
    lo[c] = !any ? std::min(at[c], double(rounded)) : std::min({lo[c], at[c], double(rounded)});
    hi[c] = !any ? std::max(at[c], double(rounded)) : std::max({hi[c], at[c], double(rounded)});
  }
  any = true;
}

void write_part(const PlacedBody &b, const TessellatedBody &t, const topo::FaceMeshPart &p,
                const DrawnFaces::Part &part, Vector<litestl::math::double3> &bent, DrawnFaces &out, PartBox &box)
{
  const topo::TessFace<geom::Lattice> face = t.triangles.face(p.face);
  const bool curved = face.status == topo::TessFaceStatus::Surfaced;
  const bool turned = t.turned(p.face);
  if (curved) {
    t.surfaces.normals(b.content(), topo::FaceRef(p.face), face, p.normal, bent);
    for (litestl::math::double3 &n : bent) {
      n = turned ? opposite(n) : n;
    }
  }
  float *normals = out.normals.data() + 3 * size_t(part.first_vertex);
  float *positions = out.positions.data() + 3 * size_t(part.first_vertex);
  uint32_t *indices = out.indices.data() + part.first_index;
  for (size_t i = 0; i < face.pts.size(); i++) {
    float normal[3] = {part.normal[0], part.normal[1], part.normal[2]};
    if (curved) {
      turn_normal(b.matrix, bent[i], normal);
    }
    const litestl::math::double3 steps = geom::to_double3<geom::Lattice>(face.pts[i]);
    const double own[3] = {steps[0] * kStep, steps[1] * kStep, steps[2] * kStep};
    double at[3];
    b.matrix.point(own, at);
    for (int c = 0; c < 3; c++) {
      *normals++ = normal[c];
      *positions++ = float(at[c]);
    }
    box.add(at);
  }
  const bool other_way = b.mirrored != turned; /* a mirrored placement turns all of them */
  for (const geom::Triangle &tri : face.tris) {
    *indices++ = part.first_vertex + uint32_t(tri[0]);
    *indices++ = part.first_vertex + uint32_t(tri[other_way ? 2 : 1]);
    *indices++ = part.first_vertex + uint32_t(tri[other_way ? 1 : 2]);
  }
}

} // namespace ubertopo::shape
