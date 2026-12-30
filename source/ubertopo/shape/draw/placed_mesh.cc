#include "ubertopo/shape/draw/placed_mesh.h"

#include "ubertopo/proc/nodes/place/assembly.h"
#include "ubertopo/proc/nodes/place/placement.h"
#include "ubertopo/shape/draw/body_kinds.h"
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
static const char *const kKeyColumn = "key";

/* Null if there is no such column, or if it isn't text. */
static const Cells *find_text(const Collection &items, const char *name)
{
  const Cells *cells = items.find(name);
  return cells && cells->type() == CellType::String ? cells : nullptr;
}

/* @p name is for messages. */
static BodyList add_rows(const Collection &items, std::string_view name, std::string_view table_name,
                         Vector<PlacedBody, 1> &out, string &why)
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
  const Cells *material = find_text(items, kMaterialColumn), *key = find_text(items, kKeyColumn);
  const string table(std::string(table_name).c_str());
  for (int i = 0; i < rows.size(); i++) {
    PlacedBody b;
    b.body = rows.prototype(i).content().shared_object();
    b.id = rows.id(i);
    b.matrix = rows.matrix(i);
    b.mirrored = rows.is_mirrored(i);
    b.scale = rows.scale(i);
    b.table = table;
    if (material) {
      b.material = string(std::string(material->text(i)).c_str());
    }
    if (key) {
      b.row_key = string(std::string(key->text(i)).c_str());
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
    b.table = string(std::string(name).c_str());
    out.append(std::move(b));
    return BodyList::Added;
  }
  if (rows) {
    return add_rows(static_cast<const Collection &>(*value.object()), name, name, out, why);
  }
  const auto &tables = static_cast<const proc::AssemblyTables &>(*value.object());
  BodyList all = tables.size() > 0 ? BodyList::NotDrawable : BodyList::Added;
  for (int i = 0; i < tables.size(); i++) {
    const std::string_view table_name = text_of(tables.name(i));
    const std::string called = std::string(name) + ", table `" + std::string(table_name) + "`";
    const BodyList one = add_rows(tables.items(i), called, table_name, out, why);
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

const BodyCopy *PlacedMesh::copy_at(uint32_t placement) const
{
  const BodyCopy *first = copies.data(), *end = first + copies.size();
  const BodyCopy *copy =
      std::lower_bound(first, end, placement, [](const BodyCopy &c, uint32_t n) { return c.placement < n; });
  return copy != end && copy->placement == placement ? copy : nullptr;
}

/* A box around a placed body. Its sides are never inside the body's vertices as they are computed, without a tolerance:
 * each vertex is the same sum of the same products, and rounding keeps the order of numbers. */
static PartBox around(const proc::FrameMatrix &m, const spatial::Box &own)
{
  PartBox out;
  out.any = true;
  for (int row = 0; row < 3; row++) {
    double least[3], most[3], at[3];
    for (int c = 0; c < 3; c++) {
      const bool up = m.m[row][c] >= 0;
      least[c] = up ? own.lo[c] : own.hi[c];
      most[c] = up ? own.hi[c] : own.lo[c];
    }
    m.point(least, at);
    out.lo[row] = std::min(at[row], double(float(at[row])));
    m.point(most, at);
    out.hi[row] = std::max(at[row], double(float(at[row])));
  }
  return out;
}

void PlacedMesh::whole_box(double lo_out[3], double hi_out[3]) const
{
  PartBox box;
  box.any = vertex_count() > 0;
  std::copy(lo, lo + 3, box.lo);
  std::copy(hi, hi + 3, box.hi);
  const auto add = [&](const BodyCopy &copy) {
    const Vector<float> &own = kinds[copy.kind].mesh->positions;
    const float *p = own.data(), *end = p + own.size();
    for (; p != end; p += 3) {
      const double from[3] = {p[0], p[1], p[2]};
      double at[3];
      placements[copy.placement].matrix.point(from, at);
      box.add(at);
    }
  };
  /* The copies that reach the farthest come first. Then nearly all others are inside, and are seen to be by their
   * boxes. */
  Vector<PartBox> boxes;
  boxes.reserve_exact(copies.size());
  size_t farthest[6] = {0, 0, 0, 0, 0, 0};
  for (size_t i = 0; i < copies.size(); i++) {
    boxes.append(around(placements[copies[i].placement].matrix, kinds[copies[i].kind].mesh->box));
    for (int c = 0; c < 3; c++) {
      farthest[c] = boxes[i].lo[c] < boxes[farthest[c]].lo[c] ? i : farthest[c];
      farthest[3 + c] = boxes[i].hi[c] > boxes[farthest[3 + c]].hi[c] ? i : farthest[3 + c];
    }
  }
  for (int side = 0; copies.size() > 0 && side < 6; side++) {
    add(copies[farthest[side]]);
  }
  for (size_t i = 0; i < copies.size(); i++) {
    bool inside = true;
    for (int c = 0; c < 3; c++) {
      inside = inside && boxes[i].lo[c] >= box.lo[c] && boxes[i].hi[c] <= box.hi[c];
    }
    if (!inside) {
      add(copies[i]);
    }
  }
  for (int c = 0; c < 3; c++) {
    lo_out[c] = box.any ? box.lo[c] : 0;
    hi_out[c] = box.any ? box.hi[c] : 0;
  }
}

int64_t PlacedMesh::bytes() const
{
  int64_t sum = int64_t(sizeof(*this)) + array_bytes() + int64_t(placements.size() * sizeof(Placement)) +
                int64_t(copies.size() * sizeof(BodyCopy));
  litestl::util::Set<const BodyMesh *> meshes;
  for (const BodyKind &kind : kinds) {
    sum += int64_t(sizeof(BodyKind) + kind.material.size());
    if (meshes.add(kind.mesh.get())) {
      sum += kind.mesh->bytes();
    }
  }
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

/* The name that a face gets, of the body's own name with the number @p own. */
std::string_view name_of(const PlacedBody &b, uint32_t own)
{
  const std::string_view name = own_name(b.content(), own);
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

} // namespace

bool build_placed_mesh(std::span<const PlacedBody> bodies, const MeshLimits &limits, PlacedMesh &out, string &why,
                       const CopyRule &rule, KeptTriangles *kept)
{
  out = PlacedMesh();
  /* By pointer, as the results of one run share their bodies. */
  litestl::util::Map<const proc::Object *, int> number;
  Vector<std::shared_ptr<const TessellatedBody>, 1> different;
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
      std::shared_ptr<const TessellatedBody> triangles = kept ? kept->take(b.body.get()) : nullptr;
      if (!triangles) {
        auto made = std::make_shared<TessellatedBody>();
        made->build(b.content());
        triangles = std::move(made);
      }
      different.append(std::move(triangles));
    }
    which.append(at);
    drawn.append(&b);
    out.wires += different[at]->wires;
  }
  if (rule.on && rule.most > out.wires) {
    find_kinds({drawn.data(), drawn.size()}, {which.data(), which.size()}, {different.data(), different.size()}, limits,
               rule.most - out.wires, out);
  }
  /* the copies are in the order of the bodies, so one step for each body finds them */
  const auto is_copy = [&](size_t i, size_t &next) {
    const bool is = next < out.copies.size() && out.copies[next].placement == i;
    next += is ? 1 : 0;
    return is;
  };
  for (size_t i = 0, next = 0; i < drawn.size(); i++) {
    const PlacedBody &b = *drawn[i];
    const TessellatedBody &t = *different[which[i]];
    sum.faces += t.rows;
    if (is_copy(i, next)) {
      continue;
    }
    sum.vertices += t.mesh.vertices;
    sum.indices += t.mesh.indices;
    sum.parts += t.mesh.parts.size();
    out.skipped += t.mesh.skipped;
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
  for (size_t i = 0, next = 0; i < drawn.size(); i++) {
    const PlacedBody &b = *drawn[i];
    const TessellatedBody &t = *different[which[i]];
    out.placements.append(PlacedMesh::Placement{b.body, b.id, out.faces, b.matrix, b.scale, b.material});
    first_part.append(uint32_t(out.parts.size()));
    if (is_copy(i, next)) {
      out.faces += t.rows;
      continue;
    }
    material.clear();
    material.resize(std::max<size_t>(b.content().materials.size(), 1));
    for (const uint32_t own : t.used) {
      material[own] = uint32_t(std::lower_bound(names.begin(), names.end(), name_of(b, own)) - names.begin());
    }
    for (const topo::FaceMeshPart &p : t.mesh.parts) {
      PlacedMesh::Part part;
      part.first_vertex = first_vertex + p.first_vertex;
      part.first_index = first_index + p.first_index;
      part.face = out.faces + p.face;
      part.material = material[t.material_of(p.face)];
      turn_normal(b.matrix, drawn_normal(t, p), part.normal);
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
      const TessellatedBody &t = *different[which[i]];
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
  for (size_t i = 0, next = 0; kept && i < drawn.size(); i++) {
    if (!is_copy(i, next)) {
      kept->add(drawn[i]->body, different[which[i]]);
    }
  }
  return true;
}

} // namespace ubertopo::shape
