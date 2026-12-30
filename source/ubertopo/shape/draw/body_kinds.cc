#include "ubertopo/shape/draw/body_kinds.h"

#include "ubertopo/topo/occupancy.h"

#include "litestl/util/map.h"

#include <algorithm>

namespace ubertopo::shape {

using ident::PersistentId;
using litestl::math::double3;
using litestl::util::Map;

namespace {

/* Whether a body can be a copy, as far as it alone can tell. */
enum class Fit : uint8_t {
  No,
  /* It could, but one of its spaces is stated empty. */
  Room,
  Yes,
};

Fit fit_of(const Body &body, const TessellatedBody &t, const MeshLimits &limits)
{
  if (t.mesh.indices < 3 * uint64_t(kCopyTriangles) || t.mesh.indices > limits.indices ||
      t.mesh.vertices > limits.vertices || body.k.regions_dirty) {
    return Fit::No;
  }
  int spaces = 0;
  bool room = false;
  body.k.regions.for_each_live([&](uint32_t r) {
    spaces += r != 0 ? 1 : 0;
    room = room || (r != 0 && topo::occupancy(body.k, topo::RegionRef(r)) == topo::Occupancy::Empty);
  });
  return room ? Fit::Room : spaces == 1 ? Fit::Yes : Fit::No;
}

/* The key of the body's mesh, from the exact numbers. False if one of them doesn't fit into a float without being
 * rounded, which is so from 2 km: the mesh would be less exact than one that has the placement in it.
 * The size of a placement doesn't count, as this mesh is the same for all. A copy is off by the rounding of its matrix
 * to floats, at most 6 mm for each 100 km that the body reaches. That is as much as the points of a PlacedMesh are. */
bool mesh_key(const PlacedBody &b, const TessellatedBody &t, Vector<double3> &bent, PersistentId &out)
{
  constexpr int64_t kExact = int64_t(1) << 24;
  static_assert(sizeof(geom::Point<geom::Lattice>) == 3 * sizeof(int64_t) && sizeof(geom::Triangle) == 12);
  ident::Hasher128 h(ident::tag::ProcValue);
  h.str("body mesh").u32(kBodyMeshVersion).u64(t.used.size()).u64(t.mesh.parts.size()).u32(t.mesh.skipped);
  for (const uint32_t own : t.used) {
    h.str(own_name(b.content(), own));
  }
  for (const topo::FaceMeshPart &p : t.mesh.parts) {
    const topo::TessFace<geom::Lattice> face = t.triangles.face(p.face);
    for (int c = 0; c < 3; c++) {
      if (face.box_min[c].raw < -kExact || face.box_max[c].raw > kExact) {
        return false;
      }
    }
    const bool curved = face.status == topo::TessFaceStatus::Surfaced;
    h.u32(p.face).u32(t.used_of(p.face)).boolean(curved).boolean(t.turned(p.face));
    h.u64(face.pts.size()).raw_bytes(face.pts.data(), face.pts.size_bytes());
    h.u64(face.tris.size()).raw_bytes(face.tris.data(), face.tris.size_bytes());
    bent.clear();
    if (curved) {
      t.surfaces.normals(b.content(), topo::FaceRef(p.face), face, p.normal, bent);
    }
    bent.append(p.normal);
    for (const double3 &n : bent) {
      h.f64_canonical(n[0]).f64_canonical(n[1]).f64_canonical(n[2]);
    }
  }
  out = h.finish();
  return true;
}

std::shared_ptr<const BodyMesh> make_mesh(const PlacedBody &placed, const TessellatedBody &t, const PersistentId &key)
{
  PlacedBody b; /* where the body itself is */
  b.body = placed.body;
  auto m = std::make_shared<BodyMesh>();
  m->key = key;
  m->skipped = t.mesh.skipped;
  for (const uint32_t own : t.used) {
    m->materials.append(string(std::string(own_name(b.content(), own)).c_str()));
  }
  m->positions.resize(size_t(t.mesh.vertices) * 3);
  m->normals.resize(size_t(t.mesh.vertices) * 3);
  m->indices.resize(size_t(t.mesh.indices));
  m->parts.reserve_exact(t.mesh.parts.size());
  Vector<double3> bent;
  for (const topo::FaceMeshPart &p : t.mesh.parts) {
    DrawnFaces::Part part;
    part.first_vertex = p.first_vertex;
    part.first_index = p.first_index;
    part.face = p.face;
    part.material = t.used_of(p.face);
    turn_normal(b.matrix, drawn_normal(t, p), part.normal);
    PartBox box;
    write_part(b, t, p, part, bent, *m, box);
    m->box.add(box.lo);
    m->box.add(box.hi);
    m->parts.append(part);
  }
  return m;
}

struct Kind {
  /* a place in `different` */
  int body = 0;
  const string *material = nullptr;
  bool room = false;
  uint32_t times = 0;
  /* a place in PlacedMesh::kinds */
  int listed = -1;
};

} // namespace

int64_t BodyMesh::bytes() const
{
  int64_t sum = int64_t(sizeof(*this)) + array_bytes();
  for (const string &name : materials) {
    sum += int64_t(sizeof(string) + name.size());
  }
  return sum;
}

void find_kinds(std::span<const PlacedBody *const> drawn, std::span<const int> which,
                std::span<const std::shared_ptr<const TessellatedBody>> different, const MeshLimits &limits,
                uint64_t most, PlacedMesh &out)
{
  /* by different body: what stands for its counts, and then the key of its mesh */
  Vector<Fit> fit;
  Vector<PersistentId> key;
  Vector<int> first; /* where it is drawn first */
  fit.resize(different.size());
  key.resize(different.size());
  first.resize(different.size());
  Map<PersistentId, uint32_t> times;
  bool any = false;
  for (size_t i = drawn.size(); i-- > 0;) {
    first[which[i]] = int(i);
  }
  for (size_t d = 0; d < different.size(); d++) {
    const TessellatedBody &t = *different[d];
    fit[d] = fit_of(drawn[first[d]]->content(), t, limits);
    if (fit[d] != Fit::No) {
      any = true;
      key[d] = ident::derive(ident::tag::ProcValue, t.mesh.vertices, t.mesh.indices, t.rows, fit[d] == Fit::Room);
      times.add_overwrite(key[d], 0);
    }
  }
  if (!any) {
    return;
  }
  for (const int d : which) {
    if (fit[d] != Fit::No) {
      ++*times.lookup_ptr(key[d]);
    }
  }
  Vector<double3> bent;
  for (size_t d = 0; d < different.size(); d++) {
    if (fit[d] != Fit::No && (*times.lookup_ptr(key[d]) < kCopyTimes ||
                              !mesh_key(*drawn[first[d]], *different[d], bent, key[d]))) {
      fit[d] = Fit::No;
    }
  }

  Vector<Kind, 1> kinds;
  Vector<int> kind_of; /* by drawn body */
  Map<PersistentId, int> number;
  kind_of.reserve_exact(drawn.size());
  int last = -1; /* neighbours are often of one kind */
  for (size_t i = 0; i < drawn.size(); i++) {
    const int d = which[i];
    if (fit[d] == Fit::No) {
      kind_of.append(-1);
      continue;
    }
    if (last < 0 || kinds[last].body != d || text_of(*kinds[last].material) != text_of(drawn[i]->material)) {
      const bool room = fit[d] == Fit::Room;
      const PersistentId id =
          ident::derive(ident::tag::ProcValue, "body kind", key[d], room, text_of(drawn[i]->material));
      if (const int *found = number.lookup_ptr(id)) {
        last = *found;
      }
      else {
        last = int(kinds.size());
        number.add(id, last);
        kinds.append(Kind{d, &drawn[i]->material, room});
      }
    }
    kinds[last].times++;
    kind_of.append(last);
  }

  uint64_t count = 0;
  Map<PersistentId, std::shared_ptr<const BodyMesh>> meshes;
  for (Kind &k : kinds) {
    if (k.times < kCopyTimes) {
      continue;
    }
    if (k.room) {
      out.kinds_with_rooms++;
      continue;
    }
    if (count + k.times > most) {
      continue;
    }
    count += k.times;
    k.listed = int(out.kinds.size());
    const std::shared_ptr<const BodyMesh> *made = meshes.lookup_ptr(key[k.body]);
    BodyKind kind;
    kind.mesh = made ? *made : make_mesh(*drawn[first[k.body]], *different[k.body], key[k.body]);
    kind.material = *k.material;
    if (!made) {
      meshes.add(key[k.body], kind.mesh);
    }
    out.kinds.append(std::move(kind));
  }
  out.copies.reserve_exact(size_t(count));
  Map<PersistentId, uint32_t> before;
  for (size_t i = 0; count > 0 && i < drawn.size(); i++) {
    const int listed = kind_of[i] < 0 ? -1 : kinds[kind_of[i]].listed;
    if (listed < 0) {
      continue;
    }
    const PersistentId both = ident::derive(ident::tag::ProcValue, "body", drawn[i]->output, drawn[i]->id);
    uint32_t nth = 0;
    if (uint32_t *found = before.lookup_ptr(both)) {
      nth = ++*found;
    }
    else {
      before.add(both, 0);
    }
    const PersistentId key = ident::derive(ident::tag::ProcValue, "body copy", both, nth);
    out.copies.append(BodyCopy{uint32_t(i), uint32_t(listed), key});
  }
}

} // namespace ubertopo::shape
