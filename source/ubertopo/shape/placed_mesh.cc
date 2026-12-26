#include "ubertopo/shape/placed_mesh.h"

#include "ubertopo/curves/surface.h"
#include "ubertopo/proc/nodes/assembly.h"
#include "ubertopo/proc/nodes/placement.h"
#include "ubertopo/shape/units.h"
#include "ubertopo/topo/face_mesh.h"
#include "ubertopo/topo/for_each_pulled.h"

#include "litestl/util/map.h"
#include "litestl/util/set.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace ubertopo::shape {

using ident::PersistentId;
using proc::Cells;
using proc::CellType;
using proc::Collection;
using proc::Placements;
using proc::Prototype;

/* ---- The bodies in a value ---- */

static const char *const kMaterialColumn = "material";

static BodyList add_rows(const Collection &items, std::string_view name, Vector<PlacedBody, 1> &out, string &why)
{
  if (!items.find(proc::kPrototypeColumn)) {
    return BodyList::NotDrawable;
  }
  Placements rows;
  if (!read_placements(items, name, proc::PlacementRows::Instances, rows, why)) {
    return BodyList::Wrong;
  }
  const auto has_body = [&](int row) { return std::string_view(rows.prototype(row).type_name().c_str()) == kBodyType; };
  int other = -1, bodies = 0;
  for (int i = 0; i < rows.size(); i++) {
    if (has_body(i)) {
      bodies++;
    }
    else if (other < 0) {
      other = i;
    }
  }
  if (other >= 0 && bodies == 0) {
    return BodyList::NotDrawable;
  }
  if (other >= 0) {
    const std::string text = std::string(name) + ": row " + std::to_string(other) + " has a prototype of the type `" +
                             rows.prototype(other).type_name().c_str() + "`, which can't be drawn beside bodies";
    why = text.c_str();
    return BodyList::Wrong;
  }
  const Cells *material = items.find(kMaterialColumn);
  if (material && material->type() != CellType::String) {
    material = nullptr;
  }
  for (int i = 0; i < rows.size(); i++) {
    PlacedBody b;
    b.body = rows.prototype(i).content().shared_object();
    b.id = rows.id(i);
    b.matrix = rows.matrix(i);
    b.mirrored = rows.is_mirrored(i);
    if (material) {
      b.material = string(std::string(material->text(i)).c_str());
    }
    out.append(std::move(b));
  }
  return BodyList::Added;
}

BodyList add_bodies(const proc::OpTable &table, proc::TypeId type, const proc::Datum &value, std::string_view name,
                    Vector<PlacedBody, 1> &out, string &why)
{
  const bool body = type == table.find_type(kBodyType), rows = type == table.find_type(proc::kCollType);
  if (type == proc::kNoType || (!body && !rows && type != table.find_type(proc::kAssemblyType))) {
    return BodyList::NotDrawable;
  }
  if (value.is_none()) {
    return BodyList::Added;
  }
  if (body) {
    PlacedBody b;
    b.body = value.shared_object();
    out.append(std::move(b));
    return BodyList::Added;
  }
  if (rows) {
    return add_rows(static_cast<const Collection &>(*value.object()), name, out, why);
  }
  const auto &tables = static_cast<const proc::AssemblyTables &>(*value.object());
  BodyList all = tables.size() > 0 ? BodyList::NotDrawable : BodyList::Added;
  for (int i = 0; i < tables.size(); i++) {
    const std::string table_name = std::string(name) + ", table `" + tables.name(i).c_str() + "`";
    const BodyList one = add_rows(tables.items(i), table_name, out, why);
    if (one == BodyList::Wrong) {
      return one;
    }
    all = one == BodyList::Added ? one : all;
  }
  return all;
}

/* ---- The mesh ---- */

PlacedMesh::Face PlacedMesh::face(uint32_t number) const
{
  Face out;
  if (number >= faces) {
    return out;
  }
  const Placement *first = placements.data(), *end = first + placements.size();
  const Placement *after = std::upper_bound(first, end, number,
                                            [](uint32_t n, const Placement &p) { return n < p.first_face; });
  /* A placement without faces starts where the next one does, so the last of them has the face. */
  const Placement &p = *(after - 1);
  out.placement = int(after - 1 - first);
  out.row = number - p.first_face;
  out.placement_id = p.id;
  out.face_id = static_cast<const Body &>(*p.body).k.face_id(topo::FaceRef(out.row));
  return out;
}

uint32_t PlacedMesh::number(int placement, uint32_t row) const
{
  if (placement < 0 || size_t(placement) >= placements.size()) {
    return kNoFace;
  }
  const size_t next = size_t(placement) + 1;
  const uint32_t first = placements[placement].first_face;
  const uint32_t end = next < placements.size() ? placements[next].first_face : faces;
  return row < end - first ? first + row : kNoFace;
}

int64_t PlacedMesh::bytes() const
{
  int64_t sum = int64_t(sizeof(*this)) + int64_t((positions.size() + normals.size()) * sizeof(float)) +
                int64_t(indices.size() * sizeof(uint32_t)) + int64_t(parts.size() * sizeof(Part)) +
                int64_t(placements.size() * sizeof(Placement));
  litestl::util::Set<const proc::Object *> seen;
  const proc::TypeFns fns = body_fns();
  for (const Placement &p : placements) {
    sum += int64_t(p.material.size());
    if (seen.add(p.body.get())) {
      sum += fns.bytes(*p.body);
    }
  }
  return sum;
}

namespace {

/* One of the different bodies, split into triangles. */
struct Tessellated {
  /* A surface whose places are known from x and y: ground. Null for other surfaces and for none. */
  struct Prepared {
    litestl::attr::PoolRef ref;
    litestl::util::UniquePtr<curves::SurfaceEval> surface;
  };

  topo::TessCache<geom::Lattice> triangles;
  topo::FaceMesh mesh;
  uint32_t rows = 0;
  uint64_t wires = 0;
  const litestl::attr::Column<uint32_t> *material = nullptr;
  /* the numbers of the names in Body::materials that drawn faces have */
  Vector<uint32_t, 1> used;
  /* One for each surface of the body, as preparing one reads all of its samples. They point into the body. */
  Vector<Prepared, 1> surfaces;

  void build(const Body &body)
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
    for (const topo::FaceMeshPart &p : mesh.parts) {
      const litestl::attr::PoolRef ref = refs[p.face];
      if (ref.none() || !seen.add(uint64_t(ref.pool) << 32 | ref.slot)) {
        continue;
      }
      const curves::SurfaceKindOps *kind = curves::surface_kind_of(body.k.geom, ref);
      if (kind && kind->implicit_pcurves()) {
        surfaces.append(Prepared{ref, curves::surface(body.k.geom, ref)});
      }
    }
  }
  const curves::SurfaceEval *surface(litestl::attr::PoolRef ref) const
  {
    for (const Prepared &p : surfaces) {
      if (p.ref == ref) {
        return p.surface.get();
      }
    }
    return nullptr;
  }
  uint32_t material_of(uint32_t face) const
  {
    return material ? (*material)[face] : 0;
  }
};

std::string_view text_of(const string &s)
{
  return std::string_view(s.c_str(), s.size());
}
/* The name that a face gets, of the body's own name with the number @p own. */
std::string_view name_of(const PlacedBody &b, uint32_t own)
{
  const Vector<string, 1> &names = b.content().materials;
  const std::string_view name = own < names.size() ? text_of(names[own]) : std::string_view();
  return name.empty() ? text_of(b.material) : name;
}

struct Totals {
  uint64_t vertices = 0, indices = 0, faces = 0, parts = 0;
};

bool within(const Totals &sum, uint64_t materials, const MeshLimits &most, string &why)
{
  const struct {
    uint64_t has, limit;
    const char *what;
  } all[] = {{sum.vertices, most.vertices, " vertices"},
             {sum.indices, most.indices, " indices (three for each triangle)"},
             {sum.faces, most.faces, " faces"},
             {materials, most.materials, " materials"}};
  for (const auto &a : all) {
    if (a.has > a.limit) {
      why = ("the mesh is too large: it would have " + std::to_string(a.has) + a.what + ", and at most " +
             std::to_string(a.limit) + " can be drawn")
                .c_str();
      return false;
    }
  }
  return true;
}

/* A placement matrix only turns, moves and mirrors, so it takes normals like directions. */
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

/* The normals of a curved face's corners. On ground they are those of its surface, so that two blocks have the same ones
 * where they meet. On other surfaces they are the means of the triangles' normals, as a corner's place on such a surface
 * isn't known here. */
void bent_normals(const curves::SurfaceEval *surface, const topo::TessFace<geom::Lattice> &face,
                  const litestl::math::double3 &normal, Vector<litestl::math::double3> &out)
{
  using litestl::math::double3;
  if (!surface) {
    topo::corner_normals(face, normal, out);
    return;
  }
  const double up = normal[2] < 0 ? -1 : 1;
  out.clear();
  for (const auto &corner : face.pts) {
    const double3 at = geom::to_double3<geom::Lattice>(corner);
    curves::Vec<3> s[3]; /* the point, and how it moves along x and along y */
    surface->eval(at[0], at[1], 1, s);
    const double3 n(-up * s[1][2], -up * s[2][2], up);
    double3 unit;
    out.append(topo::unit_normal(n, unit) ? unit : normal);
  }
}

/* What a face adds to the box of the mesh. */
struct PartBox {
  double lo[3], hi[3];
  bool any = false, finite = true;
};

/* Writes the vertices and indices of the face @p p of @p b into the places that @p part has for them. */
void write_part(const PlacedBody &b, const Tessellated &t, const topo::FaceMeshPart &p, const PlacedMesh::Part &part,
                Vector<litestl::math::double3> &bent, PlacedMesh &out, PartBox &box)
{
  const topo::TessFace<geom::Lattice> face = t.triangles.face(p.face);
  const bool curved = face.status == topo::TessFaceStatus::Surfaced;
  if (curved) {
    bent_normals(t.surface(b.content().k.faces.get<".f.surface">()[p.face]), face, p.normal, bent);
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
      const float rounded = float(at[c]);
      box.finite = box.finite && std::isfinite(rounded);
      *normals++ = normal[c];
      *positions++ = rounded;
      box.lo[c] = !box.any ? std::min(at[c], double(rounded)) : std::min({box.lo[c], at[c], double(rounded)});
      box.hi[c] = !box.any ? std::max(at[c], double(rounded)) : std::max({box.hi[c], at[c], double(rounded)});
    }
    box.any = true;
  }
  for (const geom::Triangle &tri : face.tris) {
    *indices++ = part.first_vertex + uint32_t(tri[0]);
    *indices++ = part.first_vertex + uint32_t(tri[b.mirrored ? 2 : 1]);
    *indices++ = part.first_vertex + uint32_t(tri[b.mirrored ? 1 : 2]);
  }
}

} // namespace

bool build_placed_mesh(std::span<const PlacedBody> bodies, const MeshLimits &limits, PlacedMesh &out, string &why)
{
  out = PlacedMesh();
  /* By pointer, as the results of one run share their bodies. */
  litestl::util::Map<const proc::Object *, int> number;
  Vector<Tessellated, 1> different;
  Vector<int, 1> which; /* for each of the drawn ones: its place in `different` */
  Vector<const PlacedBody *, 1> drawn;
  Vector<std::string_view, 1> names;
  litestl::util::Set<PersistentId> seen;
  Totals sum;
  for (const PlacedBody &b : bodies) {
    ident::Hasher128 h(ident::tag::ProcKey);
    h.h128(b.id);
    h.u64(uint64_t(uintptr_t(b.body.get())));
    for (const auto &row : b.matrix.m) {
      for (const double v : row) {
        h.f64_canonical(v);
      }
    }
    if (!seen.add(h.finish())) {
      continue;
    }
    int at = int(different.size());
    if (const int *found = number.lookup_ptr(b.body.get())) {
      at = *found;
    }
    else {
      number.add(b.body.get(), at);
      different.append(Tessellated());
      different.last().build(b.content());
    }
    const Tessellated &t = different[at];
    which.append(at);
    drawn.append(&b);
    sum.vertices += t.mesh.vertices;
    sum.indices += t.mesh.indices;
    sum.faces += t.rows;
    sum.parts += t.mesh.parts.size();
    out.skipped += t.mesh.skipped;
    out.wires += t.wires;
    for (const uint32_t own : t.used) {
      names.append(name_of(b, own));
    }
  }
  std::sort(names.begin(), names.end());
  names.resize(size_t(std::unique(names.begin(), names.end()) - names.begin()));
  if (!within(sum, names.size(), limits, why)) {
    out = PlacedMesh();
    return false;
  }
  for (const std::string_view name : names) {
    out.materials.append(string(std::string(name).c_str()));
  }

  out.positions.resize(size_t(sum.vertices) * 3);
  out.normals.resize(size_t(sum.vertices) * 3);
  out.indices.resize(size_t(sum.indices));
  out.parts.reserve_exact(size_t(sum.parts));
  /* first the places of all parts, then their contents in parallel */
  Vector<uint32_t, 1> material; /* by Body::materials */
  Vector<uint32_t> first_part;  /* by drawn body, and one more */
  uint32_t first_vertex = 0, first_index = 0;
  for (size_t i = 0; i < drawn.size(); i++) {
    const PlacedBody &b = *drawn[i];
    const Tessellated &t = different[which[i]];
    material.clear();
    material.resize(std::max<size_t>(b.content().materials.size(), 1));
    for (const uint32_t own : t.used) {
      material[own] = uint32_t(std::lower_bound(names.begin(), names.end(), name_of(b, own)) - names.begin());
    }
    out.placements.append(PlacedMesh::Placement{b.body, b.id, out.faces, b.matrix, b.material});
    first_part.append(uint32_t(out.parts.size()));
    for (const topo::FaceMeshPart &p : t.mesh.parts) {
      PlacedMesh::Part part;
      part.first_vertex = first_vertex + p.first_vertex;
      part.first_index = first_index + p.first_index;
      part.face = out.faces + p.face;
      part.material = material[t.material_of(p.face)];
      turn_normal(b.matrix, p.normal, part.normal);
      out.parts.append(part);
    }
    out.faces += t.rows;
    first_vertex += uint32_t(t.mesh.vertices);
    first_index += uint32_t(t.mesh.indices);
  }
  first_part.append(uint32_t(out.parts.size()));
  constexpr int kChunk = 64; /* parts */
  Vector<PartBox> boxes;
  boxes.resize(out.parts.size());
  topo::for_each_pulled((int(out.parts.size()) + kChunk - 1) / kChunk, [&](int chunk) {
    Vector<litestl::math::double3> bent; /* by corner of a face */
    const uint32_t begin = uint32_t(chunk) * kChunk, end = std::min(begin + kChunk, uint32_t(out.parts.size()));
    size_t i = size_t(std::upper_bound(first_part.begin(), first_part.end(), begin) - first_part.begin()) - 1;
    for (uint32_t n = begin; n < end; n++) {
      while (n >= first_part[i + 1]) {
        i++;
      }
      const Tessellated &t = different[which[i]];
      write_part(*drawn[i], t, t.mesh.parts[n - first_part[i]], out.parts[n], bent, out, boxes[n]);
    }
  });
  bool any = false;
  for (const PartBox &box : boxes) {
    if (!box.finite) {
      out = PlacedMesh();
      why = "a point of the mesh is too far away: its coordinate doesn't fit into a float";
      return false;
    }
    for (int c = 0; box.any && c < 3; c++) {
      out.lo[c] = any ? std::min(out.lo[c], box.lo[c]) : box.lo[c];
      out.hi[c] = any ? std::max(out.hi[c], box.hi[c]) : box.hi[c];
    }
    any = any || box.any;
  }
  return true;
}

} // namespace ubertopo::shape
