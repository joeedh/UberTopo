#include "ubertopo/dcc/proc/generated_faces.h"

#include "ubertopo/dcc/complex_block.h"
#include "ubertopo/shape/draw/placed_faces.h"
#include "ubertopo/topo/occupancy.h"

namespace ubertopo::dcc {

namespace cd = coredcc;
using ident::PersistentId;
using shape::PlacedFaces;
using shape::PlacedMesh;

/* ---- The key ---- */

std::string generated_face_key(PersistentId placement, PersistentId face)
{
  return id_key(placement) + "/" + id_key(face);
}

static bool parse_key(std::string_view s, PersistentId &placement, PersistentId &face)
{
  return s.size() == 65 && s[32] == '/' && parse_id_key(s.substr(0, 32), &placement) &&
         parse_id_key(s.substr(33), &face);
}

/* ---- Copies ---- */

/* The body that is the copy at @p place. Null for a wire, and if there is none. */
static const shape::BodyCopy *body_copy(const Generated &block, int64_t place)
{
  const GeneratedCopies *copies = block.shown ? block.shown->copies.get() : nullptr;
  if (!copies || place < int64_t(copies->wire_count()) || place >= int64_t(copies->count())) {
    return nullptr;
  }
  /* The list can be older than the mesh, but it has the same copies in the same order (BodyCopyList::content). */
  return &block.shown->mesh->copies[size_t(place) - copies->wire_count()];
}

GeneratedCopy generated_copy(const Generated &block, int32_t place)
{
  GeneratedCopy out;
  if (const shape::BodyCopy *copy = body_copy(block, place)) {
    out.kind = GeneratedCopy::Kind::Body;
    out.placement = int32_t(copy->placement);
  }
  else if (place >= 0 && block.shown && block.shown->copies && size_t(place) < block.shown->copies->wire_count()) {
    out.kind = GeneratedCopy::Kind::Wire;
  }
  return out;
}

uint32_t generated_copy_face(const Generated &block, double version, int32_t place, int32_t element)
{
  const shape::BodyCopy *copy = block.version() == version ? body_copy(block, place) : nullptr;
  return copy && element >= 0 ? block.shown->mesh->number(int(copy->placement), uint32_t(element)) :
                                PlacedMesh::kNoFace;
}

uint32_t generated_hit_face(const Generated &block, const cd::PickHit &hit)
{
  if (!block.shown || !block.shown->mesh || hit.domain != cd::ElementDomain::Face) {
    return PlacedMesh::kNoFace;
  }
  return hit.instance >= 0 ? generated_copy_face(block, block.version(), hit.instance, hit.element) :
                             picture_face(*block.shown->mesh, hit);
}

PickedFace generated_picked_face(const Generated &block, uint32_t number)
{
  if (!block.shown || !block.shown->mesh || number >= block.shown->mesh->faces) {
    return PickedFace();
  }
  const PlacedMesh &mesh = *block.shown->mesh;
  const PlacedMesh::Face face = mesh.face(number);
  const shape::BodyCopy *copy = mesh.copy_at(uint32_t(face.placement));
  if (!copy) {
    return picked_face(mesh, number);
  }
  const size_t place = block.shown->copies->wire_count() + size_t(copy - mesh.copies.data());
  return PickedFace{int32_t(place), int32_t(face.row)};
}

/* ---- The collection ---- */

/* Null if the block shows nothing. */
static const GeneratedPicking *shown_by(const Generated &block)
{
  return block.shown ? block.shown->picking.get() : nullptr;
}

static const Generated &block_of(const cd::PointerRef &self)
{
  return *static_cast<const Generated *>(self.data);
}

/* An item names its face by the ids, and looks it up again whenever it is read. So a path that was resolved before a
 * run reads the same face after it. */
static cd::PointerRef item(const Generated &block, PersistentId placement, PersistentId face, uint32_t nth)
{
  GeneratedFace &it = block.face_items[{placement, face, nth}];
  it = GeneratedFace{&block, placement, face, nth};
  return cd::PointerRef{&it, cd::StructId::of(kGeneratedFaceType), {}};
}

static cd::CollectionAccessor faces_accessor()
{
  cd::CollectionAccessor a;
  a.itemStruct = cd::StructId::of(kGeneratedFaceType);
  a.length = [](const cd::PointerRef &self, cd::Context &) {
    const GeneratedPicking *shown = shown_by(block_of(self));
    return shown ? int64_t(shown->mesh().faces) : 0;
  };
  a.at = [](const cd::PointerRef &self, cd::Context &, int64_t index) {
    const GeneratedPicking *shown = shown_by(block_of(self));
    if (!shown || index < 0 || index >= int64_t(shown->mesh().faces)) {
      return cd::PointerRef();
    }
    const PlacedMesh::Face face = shown->mesh().face(uint32_t(index));
    return item(block_of(self), face.placement_id, face.face_id, shown->faces().nth(uint32_t(index)));
  };
  /* find and not lookup, so that each way to fail has a Status of its own. An ok null is "not found". */
  a.find = [](const cd::PointerRef &self, cd::Context &, const cd::KeySegment &key) -> cd::Result<cd::PointerRef> {
    PersistentId placement, face;
    if (key.kind != cd::KeySegment::Kind::StringKey || !parse_key(key.text.c_str(), placement, face)) {
      return cd::Status::error(cd::StatusCode::InvalidArgument,
                               "the key of a generated face is PLACEMENT/FACE: two persistent ids, each as exactly 32 "
                               "lowercase hex digits");
    }
    const GeneratedPicking *shown = shown_by(block_of(self));
    const uint32_t count = shown ? shown->faces().find(placement, face).count : 0;
    if (count == 0) {
      return cd::PointerRef();
    }
    if (count > 1) {
      return cd::Status::error(cd::StatusCode::FailedPrecondition,
                               ("ambiguous key " + generated_face_key(placement, face) + ": " + std::to_string(count) +
                                " faces have it, because the block shows its placement more than once")
                                   .c_str());
    }
    return item(block_of(self), placement, face, 0);
  };
  a.keyOf = [](const cd::PointerRef &, cd::Context &, const cd::PointerRef &it) {
    const GeneratedFace &face = *static_cast<const GeneratedFace *>(it.data);
    return cd::KeySegment::stringKey(generated_face_key(face.placement, face.face));
  };
  return a;
}

/* ---- The properties of a face ---- */

/* A member that only reads, and is unset if the block no longer shows the face. @p get takes the item and the facts. */
template <typename Get> static void add_fact(cd::ApiStruct &s, cd::PropertyDef def, const char *text, Get get)
{
  cd::ValueAccessor a;
  a.get = [get](const cd::PointerRef &self, cd::Context &) {
    const GeneratedFace &it = *static_cast<const GeneratedFace *>(self.data);
    const GeneratedPicking *shown = shown_by(*it.block);
    const PlacedFaces::Found found =
        shown ? shown->faces().find(it.placement, it.face, it.nth) : PlacedFaces::Found();
    if (found.number == PlacedMesh::kNoFace) {
      return cd::PropValue();
    }
    return get(it, shape::face_facts(shown->mesh(), found.number));
  };
  s.add(std::move(def).access(cd::PropAccess::ReadOnly).access(cd::PropAccess::Optional).description(text),
        std::move(a));
}

static cd::ApiStruct face_struct()
{
  using Facts = shape::FaceFacts;
  using Item = GeneratedFace;
  cd::ApiStruct s(kGeneratedFaceType);
  s.uiName("Generated face").description("A face of what a procedural graph makes. The graph decides what it is.");
  add_fact(s, cd::PropertyDef::stringProp("key"),
           "PLACEMENT/FACE, which finds the face in `faces` after another run too.",
           [](const Item &it, const Facts &) {
             return cd::PropValue::ofString(generated_face_key(it.placement, it.face));
           });
  add_fact(s, cd::PropertyDef::stringProp("placement"),
           "The persistent id of its placement, 32 hex digits. All 0 if its body isn't placed.",
           [](const Item &it, const Facts &) { return cd::PropValue::ofString(id_key(it.placement)); });
  add_fact(s, cd::PropertyDef::stringProp("rowKey"),
           "The key of the table row that made its part, such as store. Empty if there is none.",
           [](const Item &it, const Facts &) {
             const GeneratedRowKeys *keys = it.block->shown->row_keys.get();
             return cd::PropValue::ofString(keys ? keys->row_key(it.placement) : std::string_view());
           });
  add_fact(s, cd::PropertyDef::stringProp("copyRowKey"),
           "The key of the table row on which the copy with its part stands, such as l1 for a lamp. Empty if the part "
           "isn't copied, or if the row has no key.",
           [](const Item &it, const Facts &) {
             const GeneratedRowKeys *keys = it.block->shown->row_keys.get();
             return cd::PropValue::ofString(keys ? keys->copy_row_key(it.placement) : std::string_view());
           });
  add_fact(s, cd::PropertyDef::stringProp("class"), "What it is, such as wall or window. Empty if nobody stated it.",
           [](const Item &, const Facts &f) { return cd::PropValue::ofString(f.name); });
  add_fact(s, cd::PropertyDef::stringProp("material"),
           "The name of its material, or of its placement's if it has none of its own. Empty if both have none.",
           [](const Item &, const Facts &f) { return cd::PropValue::ofString(f.material); });
  add_fact(s, cd::PropertyDef::floatProp("area"), "In square metres of the block's space, without its holes.",
           [](const Item &, const Facts &f) { return cd::PropValue::ofFloat(f.area); });
  add_fact(s, cd::PropertyDef::floatProp("thickness"),
           "In metres, as the graph states it. The face itself is a sheet without one. 0 if nobody stated it.",
           [](const Item &, const Facts &f) { return cd::PropValue::ofFloat(f.thickness); });
  add_fact(s, cd::PropertyDef::vecProp("normal", 3), "The direction of its front, of length 1, in the block's space.",
           [](const Item &, const Facts &f) { return cd::PropValue::ofVec3(f.normal[0], f.normal[1], f.normal[2]); });
  return s;
}

cd::Status add_generated_faces(cd::Runtime &rt, cd::ApiStruct &block)
{
  block.addCollection(cd::PropertyDef::collectionProp("faces", cd::StructId::of(kGeneratedFaceType))
                          .access(cd::PropAccess::ReadOnly)
                          .description("The faces that are shown, by `PLACEMENT/FACE` or by number in the picture."),
                      faces_accessor());
  return rt.ext<cd::ApiRegistry>().add(face_struct()).status();
}

/* ---- References ---- */

static cd::StableRef ref_of(const cd::Library &lib, cd::BlockHandle h, const GeneratedPicking &shown, uint32_t number)
{
  const PlacedMesh::Face face = shown.mesh().face(number);
  if (face.placement < 0 || shown.faces().find(face.placement_id, face.face_id).count != 1) {
    return cd::StableRef();
  }
  cd::StableRef ref;
  ref.owner = cd::OwnerKey::ofBlock(lib.get(h)->id());
  ref.key.append(cd::KeySegment::member("faces"));
  ref.key.append(cd::KeySegment::stringKey(generated_face_key(face.placement_id, face.face_id)));
  ref.type = cd::StructId::of(kGeneratedFaceType);
  return ref;
}

/* Null if the block shows something else than the version, or nothing. */
static const GeneratedPicking *shown_then(const cd::Library &lib, cd::BlockHandle h, double version)
{
  const Generated *block = generated_of(lib, h);
  return block && block->version() == version ? shown_by(*block) : nullptr;
}

cd::StableRef generated_face_ref(const cd::Library &lib, cd::BlockHandle h, double version, float number)
{
  const GeneratedPicking *shown = shown_then(lib, h, version);
  if (!shown || !(number >= 0.0f && number <= float(cd::kGeometryMaxFace)) || float(uint32_t(number)) != number) {
    return cd::StableRef();
  }
  return ref_of(lib, h, *shown, uint32_t(number));
}

cd::StableRef generated_hit_ref(const cd::Library &lib, cd::BlockHandle h, double version, const cd::PickHit &hit)
{
  const GeneratedPicking *shown = shown_then(lib, h, version);
  return shown ? ref_of(lib, h, *shown, generated_hit_face(*generated_of(lib, h), hit)) : cd::StableRef();
}

/* ---- The spaces for a cut ---- */

RenderSpaces generated_spaces(const Generated &block)
{
  using State = RenderSpaces::State;
  RenderSpaces out;
  const GeneratedPicking *shown = shown_by(block);
  if (!shown) {
    return out;
  }
  const PlacedMesh &mesh = shown->mesh();
  bool stated = false;
  for (const PlacedMesh::Placement &p : mesh.placements) {
    const auto &k = static_cast<const shape::Body &>(*p.body).k;
    stated = stated || topo::occupancy_column(k);
    /* A body that is made or read always has them. If one comes without, no list is better than a wrong one. */
    if (k.regions_dirty) {
      out.state = State::Lost;
      return out;
    }
  }
  if (!stated) {
    return out;
  }
  out.state = State::Known;
  out.sides.reserve_exact(2 * size_t(mesh.faces));
  out.occupancy.append(topo::Occupancy::Empty);
  for (const PlacedMesh::Placement &p : mesh.placements) {
    const auto &k = static_cast<const shape::Body &>(*p.body).k;
    const uint32_t before = uint32_t(out.occupancy.size()) - 1;
    for (uint32_t r = 1; r < uint32_t(k.regions.capacity()); r++) {
      out.occupancy.append(topo::occupancy(k, topo::RegionRef(r)));
    }
    /* A mirrored placement turns the triangles round, so its fronts stay fronts. A turned face is drawn with its back
     * in front. */
    const shape::TurnedFaces turned(static_cast<const shape::Body &>(*p.body));
    for (uint32_t f = 0; f < uint32_t(k.faces.capacity()); f++) {
      const uint32_t behind = turned(f) ? topo::FRONT : topo::BACK;
      for (const uint32_t side : {behind, 1 - behind}) {
        const uint32_t r = k.region(topo::FaceRef(f), side).i;
        out.sides.append(r == 0 ? 0 : before + r);
      }
    }
  }
  return out;
}

} // namespace ubertopo::dcc
