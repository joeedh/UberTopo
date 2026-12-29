#pragma once

/** \file
 * `ubertopo.complex.make` and `ubertopo.complex.create`: a complex from flat
 * arrays, with an object (forgedcc's docs/plans/2026-12-22-script-geometry.md
 * §3.7; ops/mesh_arrays.h is the run part).
 *
 * - Every array is Bytes, little-endian: `positions` f64 x 3 a vertex, relative
 *   to `origin`; `loops`, `loopSizes` and `faceLoops` u32. Ids are 16 bytes an
 *   element, the high word big-endian then the low (§3.2).
 * - New ids come from `seed` (the name by default): vertex i is
 *   `derive_generator(root, "v", uint32_t(i))` and face f
 *   `derive_generator(root, "f", uint32_t(f))` under
 *   `derive(GeneratorEmit, "ubertopo.complex.make", seed)`. So a regeneration
 *   from the same seed keeps its keys.
 * - Sizes are checked before anything is built, against the 64 MiB a Bytes
 *   value holds, outputs included.
 * - The block is FakeUser: kept without a user, and a duplicate keeps it.
 * - Faces that cross are accepted, and `make` warns about the first ones. With
 *   `crossing` they are allowed or refused instead (complex_make_crossing.h).
 *   `create` looks only if `findCrossing` is set, as `make` does; the arrays of
 *   `box` and `prism` can't cross.
 *
 * Why two commands: a record redoes its sub-commands first and then the
 * command's own redo. A command that made the block in its exec and the object
 * in a sub-command would redo the object before its block exists. So `create`
 * (Private) makes the block and holds it in a CreatedBlocks; `make` runs
 * `create` and then `newObject` as sub-commands, and its own redo does
 * nothing, so redo makes the block first and undo takes the object first.
 *
 * `ubertopo.complex.box` and `ubertopo.complex.prism` (plan stage 6) are make
 * with ops/primitives.h's arrays: they take make's inputs less the arrays and
 * ids, and run `create` and `newObject` the same way.
 */

#include "ubertopo/dcc/complex_make_crossing.h"
#include "ubertopo/dcc/complex_object.h"
#include "ubertopo/dcc/complex_views.h"
#include "ubertopo/ops/mesh_arrays.h"
#include "ubertopo/ops/primitives.h"
#include "ubertopo/topo/regions.h"

#include "coredcc/command/block_commands.h"
#include "coredcc/props/value.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <string>

namespace ubertopo::dcc {

inline constexpr const char *kComplexCreateCommand = "ubertopo.complex.create";
inline constexpr const char *kComplexMakeCommand = "ubertopo.complex.make";
inline constexpr const char *kComplexBoxCommand = "ubertopo.complex.box";
inline constexpr const char *kComplexPrismCommand = "ubertopo.complex.prism";

namespace make_detail {

static_assert(std::endian::native == std::endian::little, "make reads its arrays as little-endian");

using litestl::util::Vector;

inline coredcc::Status refused(std::string_view what)
{
  std::string m = "ubertopo.complex.make: ";
  m += what;
  return coredcc::Status::error(coredcc::StatusCode::InvalidArgument, m.c_str());
}

/** A Bytes input as @p T values, or a refusal naming it. Undefined gives none. */
template <class T> coredcc::Status read_array(const coredcc::PropertyBag &in, const char *name, Vector<T> &out)
{
  out.clear();
  const coredcc::PropValue *v = in.get(name);
  if (v == nullptr || v->isUndefined()) {
    return coredcc::Status();
  }
  const std::span<const uint8_t> b = v->asBytes();
  if (b.size() % sizeof(T) != 0) {
    return refused(std::string(name) + " has " + std::to_string(b.size()) + " bytes, not a multiple of " +
                   std::to_string(sizeof(T)));
  }
  out.resize(b.size() / sizeof(T));
  if (!b.empty()) {
    std::memcpy(out.data(), b.data(), b.size());
  }
  return coredcc::Status();
}

inline uint64_t get_u64_be(const uint8_t *d)
{
  uint64_t v = 0;
  for (int i = 0; i < 8; i++) {
    v = (v << 8) | d[i];
  }
  return v;
}

/** A Bytes input of ids, 16 bytes each (§3.2). */
inline coredcc::Status read_ids(const coredcc::PropertyBag &in, const char *name, Vector<ident::PersistentId> &out)
{
  out.clear();
  const coredcc::PropValue *v = in.get(name);
  if (v == nullptr || v->isUndefined()) {
    return coredcc::Status();
  }
  const std::span<const uint8_t> b = v->asBytes();
  if (b.size() % 16 != 0) {
    return refused(std::string(name) + " has " + std::to_string(b.size()) + " bytes, not a multiple of 16");
  }
  out.reserve_exact(b.size() / 16);
  for (size_t i = 0; i < b.size(); i += 16) {
    ident::PersistentId id;
    id.hi = get_u64_be(b.data() + i);
    id.lo = get_u64_be(b.data() + i + 8);
    out.append(id);
  }
  return coredcc::Status();
}

inline std::span<const ident::PersistentId> sp(const Vector<ident::PersistentId> &v)
{
  return {v.data(), v.size()};
}

inline coredcc::Result<coredcc::PropValue> ids_value(std::span<const ident::PersistentId> ids)
{
  Vector<uint8_t> b;
  b.resize(ids.size() * 16);
  for (size_t i = 0; i < ids.size(); i++) {
    views_detail::put_id(b.data() + 16 * i, ids[i]);
  }
  return coredcc::PropValue::makeBytes(std::span<const uint8_t>(b.data(), b.size()));
}

/** check_arrays()'s refusal, in words. */
inline coredcc::Status arrays_refusal(const ops::ArraysIssue &i)
{
  using ops::ArraysCode;
  const std::string n = std::to_string(i.index);
  switch (i.code) {
    case ArraysCode::Ok:
      return coredcc::Status();
    case ArraysCode::NoVertices:
      return refused("there are no vertices");
    case ArraysCode::NoFaces:
      return refused("there are no faces");
    case ArraysCode::PositionCount:
      return refused("positions has " + std::to_string(i.count) + " values, not 3 a vertex");
    case ArraysCode::NonFinite:
      return refused("vertex " + n + "'s position isn't finite");
    case ArraysCode::TooLarge:
      return refused("vertex " + n + "'s position is too large: a coordinate is at most 2^200, about 1.6e60");
    case ArraysCode::LoopSizes:
      return refused("loopSizes add up to " + std::to_string(i.count) + " corners, but loops has " +
                     std::to_string(i.expected));
    case ArraysCode::FaceLoops:
      return refused("faceLoops add up to " + std::to_string(i.count) + " loops, but loopSizes has " +
                     std::to_string(i.expected));
    case ArraysCode::IndexOutOfRange:
      return refused("corner " + n + " names vertex " + std::to_string(i.count) + ", but there are " +
                     std::to_string(i.expected));
    case ArraysCode::VertIdCount:
      return refused("vertIds has " + std::to_string(i.count) + " ids for " + std::to_string(i.expected) +
                     " vertices");
    case ArraysCode::FaceIdCount:
      return refused("faceIds has " + std::to_string(i.count) + " ids for " + std::to_string(i.expected) + " faces");
    case ArraysCode::ZeroVertId:
      return refused("vertex " + n + "'s id is zero");
    case ArraysCode::ZeroFaceId:
      return refused("face " + n + "'s id is zero");
  }
  return refused(ops::arrays_code_name(i.code));
}

/** The Builder's first error, naming the input face or vertex its code keys. */
inline coredcc::Status build_refusal(const topo::BuildReport &r)
{
  for (const topo::BuildIssue &i : r.issues) {
    if (!topo::build_code_is_error(i.code)) {
      continue;
    }
    std::string m = topo::build_code_name(i.code);
    const bool vertex = i.code == topo::BuildCode::VertexPositionMismatch ||
                        i.code == topo::BuildCode::VertexContainerMismatch;
    if (i.key != topo::NONE && topo::build_code_keys_face(i.code)) {
      m = "face " + std::to_string(i.key) + ": " + m;
    }
    else if (i.key != topo::NONE && vertex) {
      m = "vertex " + std::to_string(i.key) + ": " + m;
    }
    if (r.errors > 1) {
      m += " (and " + std::to_string(r.errors - 1) + " more)";
    }
    return refused(m);
  }
  return refused("the complex didn't build");
}

/** Whether the ids `create` returns fit an output of @p cap bytes. */
inline coredcc::Status check_output_size(size_t verts, size_t faces, bool return_ids,
                                         size_t cap = coredcc::kBytesMaxSize)
{
  const size_t most = std::max(verts, faces);
  if (return_ids && most > cap / 16) {
    return refused(std::to_string(most) + " ids are more than the " + std::to_string(cap) +
                   " bytes an output holds; pass returnIds false and read them from a view");
  }
  return coredcc::Status();
}

/** The inputs `create` and `make` share. */
/** Every input of create and make is NotRemembered: a script's run fills an input it doesn't give from the
 * last run's (LastUsedStore), so one make's ids or faceLoops would be another's. */
inline coredcc::PropertyDef not_kept(coredcc::PropertyDef d)
{
  return d.access(coredcc::PropAccess::NotRemembered);
}

inline void add_array_inputs(coredcc::CommandDef &def)
{
  using coredcc::PropAccess;
  using coredcc::PropertyDef;
  using coredcc::PropValue;
  def.input(not_kept(PropertyDef::bytesProp("positions")))
      .input(not_kept(PropertyDef::bytesProp("loops")))
      .input(not_kept(PropertyDef::bytesProp("loopSizes")))
      .input(not_kept(PropertyDef::bytesProp("faceLoops").access(PropAccess::Optional)))
      .input(not_kept(PropertyDef::bytesProp("vertIds").access(PropAccess::Optional)))
      .input(not_kept(PropertyDef::bytesProp("faceIds").access(PropAccess::Optional)))
      .input(not_kept(PropertyDef::vecProp("origin", 3).defaultValue(PropValue::ofVec3(0.0, 0.0, 0.0))))
      .input(not_kept(PropertyDef::stringProp("name").defaultValue(PropValue::ofString("Complex"))))
      .input(not_kept(PropertyDef::stringProp("seed").access(PropAccess::Optional)))
      .input(not_kept(PropertyDef::boolProp("projectable").defaultValue(PropValue::ofBool(false))))
      .input(not_kept(PropertyDef::boolProp("weld").defaultValue(PropValue::ofBool(false))))
      .input(not_kept(PropertyDef::boolProp("returnIds").defaultValue(PropValue::ofBool(true))))
      .input(not_kept(PropertyDef::boolProp("crossing").defaultValue(PropValue::ofBool(false)))
                 .description("Allows the faces that bound no solid to cross each other, such as leaves or cloth, as "
                              "ubertopo.complex.setCrossing does. Refused if every face bounds a solid, or if a face "
                              "crosses a solid. Without it the mesh is made all the same, and warnings names "
                              "the first few faces that cross; ubertopo.complex.validate finds all"));
}

inline void add_made_outputs(coredcc::CommandDef &def)
{
  using coredcc::PropAccess;
  using coredcc::PropertyDef;
  /* the ids are Undefined with returnIds false */
  def.output(PropertyDef::pointerProp("complex", coredcc::StructId()))
      .output(PropertyDef::bytesProp("vertIds").access(PropAccess::Optional))
      .output(PropertyDef::bytesProp("faceIds").access(PropAccess::Optional))
      .output(PropertyDef::listProp("warnings", PropertyDef::stringProp("warning")));
}

/* ---- ubertopo.complex.create ---- */

template <geom::CoordType C> struct ComplexCreate {
  coredcc::LibraryRef lib;
  coredcc::CreatedBlocks created;

  coredcc::Status canRun(coredcc::Context &ctx) const
  {
    return ctx.library() ? coredcc::Status() : refused("there is no library");
  }

  coredcc::Status exec(coredcc::Context &ctx)
  {
    const coredcc::PropertyBag &in = *ctx.inputs();
    ops::MeshArrays a;
    Vector<ident::PersistentId> vert_ids, face_ids;
    CDCC_TRY(read_array(in, "positions", a.positions));
    CDCC_TRY(read_array(in, "loops", a.loops));
    CDCC_TRY(read_array(in, "loopSizes", a.loop_sizes));
    CDCC_TRY(read_array(in, "faceLoops", a.face_loops));
    CDCC_TRY(read_ids(in, "vertIds", vert_ids));
    CDCC_TRY(read_ids(in, "faceIds", face_ids));
    if (!in.get("faceLoops")->isUndefined() && a.face_loops.isEmpty()) {
      return refused("faceLoops is empty; leave it out for one loop a face");
    }
    CDCC_TRY(arrays_refusal(ops::check_arrays(a, sp(vert_ids), sp(face_ids))));
    const bool return_ids = in.get("returnIds")->asBool();
    CDCC_TRY(check_output_size(a.vertex_count(), a.face_count(), return_ids));

    const litestl::util::string &name = in.get("name")->asString();
    const coredcc::PropValue *seed_in = in.get("seed");
    const std::string seed = !seed_in->isUndefined() ? seed_in->asString().c_str() : name.c_str();
    const ident::PersistentId root =
        ident::derive(ident::tag::GeneratorEmit, std::string_view("ubertopo.complex.make"), std::string_view(seed));
    if (vert_ids.isEmpty()) {
      ops::derive_ids(root, "v", a.vertex_count(), vert_ids);
    }
    if (face_ids.isEmpty()) {
      ops::derive_ids(root, "f", a.face_count(), face_ids);
    }

    topo::BuildPolicy policy;
    policy.allow_projectable_faces = in.get("projectable")->asBool();
    policy.weld_equal_positions = in.get("weld")->asBool();
    topo::Complex<C> k;
    topo::BuildReport br;
    if (!ops::build_from_arrays<C>(a, sp(vert_ids), sp(face_ids), policy, k, br) || !br.ok()) {
      return build_refusal(br);
    }
    const coredcc::PropValue &origin = *in.get("origin");
    k.frame.origin = litestl::math::double3(origin.component(0), origin.component(1), origin.component(2));
    topo::RegionReport rr;
    if (!topo::build_regions(k, rr)) {
      for (const topo::RegionIssue &i : rr.issues) {
        if (topo::region_code_is_error(i.code)) {
          return refused(std::string("the regions didn't build: ") + topo::region_code_name(i.code));
        }
      }
      return refused("the regions didn't build");
    }
    if (in.get("crossing")->asBool()) {
      if (const std::string why = allow_crossing<C>(k, sp(face_ids)); !why.empty()) {
        return refused(why);
      }
    }
    std::vector<std::string> crossing;
    if (in.get("findCrossing")->asBool() && !in.get("crossing")->asBool()) {
      std::vector<uint32_t> tied;
      for (const topo::BuildIssue &i : br.issues) {
        if (i.code == topo::BuildCode::RadialTie) {
          tied.push_back(i.key);
        }
      }
      warn_of_crossing<C>(k, tied, crossing);
    }
    /* The column `faces[k].weight` reads; it must exist before the block is made. */
    k.faces.group().template ensure<litestl::attr::Column<float>>(kFaceWeightColumn, 0.0f);

    Vector<coredcc::PropValue> warnings;
    for (const topo::BuildIssue &i : br.issues) {
      std::string w = topo::build_code_name(i.code);
      if (i.code == topo::BuildCode::RadialTie && i.id != ident::kNoId) {
        w += " at edge " + id_key(i.id);
      }
      warnings.append(coredcc::PropValue::ofString(w));
    }
    for (const topo::RegionIssue &i : rr.issues) {
      warnings.append(coredcc::PropValue::ofString(topo::region_code_name(i.code)));
    }
    for (const std::string &w : crossing) {
      warnings.append(coredcc::PropValue::ofString(w));
    }
    Vector<ident::PersistentId> out_verts;
    if (return_ids) {
      ops::welded_ids(a, sp(vert_ids), policy.weld_equal_positions, out_verts);
    }

    coredcc::Library &l = *ctx.library();
    lib = l.ref();
    coredcc::Result<coredcc::BlockHandle> h = create_complex_block<C>(l, name.c_str(), std::move(k));
    if (!h.ok()) {
      return h.status();
    }
    l.setFlag(*h, coredcc::BlockFlags::FakeUser, true);
    created.add(l, *h);

    coredcc::PropertyBag &out = *ctx.outputs();
    CDCC_TRY(out.set("complex", coredcc::detail::pointerTo(l, *h)));
    if (return_ids) {
      coredcc::Result<coredcc::PropValue> v = ids_value(sp(out_verts));
      coredcc::Result<coredcc::PropValue> f = ids_value(sp(face_ids));
      CDCC_TRY(v.status());
      CDCC_TRY(f.status());
      CDCC_TRY(out.set("vertIds", std::move(v).value()));
      CDCC_TRY(out.set("faceIds", std::move(f).value()));
    }
    return out.set("warnings", coredcc::PropValue::ofList(std::move(warnings)));
  }
  void undo(coredcc::Context &ctx)
  {
    created.undo(*ctx.library());
  }
  coredcc::Status redo(coredcc::Context &ctx)
  {
    return created.redo(*ctx.library());
  }
  uint64_t byteSize() const
  {
    return sizeof(*this) + created.byteSize();
  }
  void discard()
  {
    if (coredcc::Library *l = lib.get()) {
      created.discard(*l);
    }
  }

  static coredcc::lbt::Struct<ComplexCreate> *defineBindings()
  {
    auto *st = new coredcc::lbt::Struct<ComplexCreate>("ubertopo::dcc::ComplexCreate", sizeof(ComplexCreate));
    BIND_STRUCT_METHOD(st, canRun, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, exec, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, undo, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, redo, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, byteSize, MARGS());
    BIND_STRUCT_METHOD(st, discard, MARGS());
    return st;
  }
};

/* ---- ubertopo.complex.make ---- */

/** The array inputs `make` passes on to `create`. */
inline constexpr const char *kCreateInputs[] = {"positions", "loops",       "loopSizes", "faceLoops", "vertIds",
                                                "faceIds",   "origin",      "name",      "seed",      "projectable",
                                                "weld",      "returnIds",   "crossing"};

/** Runs `create` with @p in's array inputs, then `newObject` when `object` is set. */
inline coredcc::Status make_with_object(coredcc::Context &ctx, coredcc::PropertyBag create_in)
{
  const coredcc::PropertyBag &in = *ctx.inputs();
  coredcc::CommandRegistry &reg = ctx.runtime().ext<coredcc::CommandRegistry>();
  const coredcc::CommandDef *create = reg.find(kComplexCreateCommand);
  const coredcc::CommandDef *object = reg.find(kComplexNewObjectCommand);
  if (create == nullptr || object == nullptr) {
    return coredcc::Status::error(coredcc::StatusCode::FailedPrecondition,
                                  "ubertopo.complex.make: create or newObject isn't registered");
  }
  coredcc::Result<coredcc::PropertyBag> made = ctx.executor()->runSub(ctx, *create, std::move(create_in));
  CDCC_TRY(made.status());
  coredcc::PropertyBag &out = *ctx.outputs();
  for (const char *name : {"complex", "vertIds", "faceIds", "warnings"}) {
    if (const coredcc::PropValue *v = made->get(name); v && !v->isUndefined()) {
      CDCC_TRY(out.set(name, *v));
    }
  }
  if (!in.get("object")->asBool()) {
    return coredcc::Status();
  }
  coredcc::PropertyBag sub = object->newInputs();
  CDCC_TRY(sub.set("data", *made->get("complex")));
  CDCC_TRY(sub.set("name", *in.get("name")));
  for (const char *name : {"parent", "select", "location"}) {
    CDCC_TRY(sub.set(name, *in.get(name)));
  }
  coredcc::Result<coredcc::PropertyBag> o = ctx.executor()->runSub(ctx, *object, std::move(sub));
  CDCC_TRY(o.status());
  return out.set("object", *o->get("object"));
}

struct ComplexMake {
  coredcc::Status canRun(coredcc::Context &ctx) const
  {
    return ctx.library() && ctx.scene() ? coredcc::Status() : refused("there is no scene to add a complex to");
  }
  coredcc::Status exec(coredcc::Context &ctx)
  {
    const coredcc::CommandDef *create = ctx.runtime().ext<coredcc::CommandRegistry>().find(kComplexCreateCommand);
    if (create == nullptr) {
      return refused("ubertopo.complex.create isn't registered");
    }
    coredcc::PropertyBag sub = create->newInputs();
    for (const char *name : kCreateInputs) {
      CDCC_TRY(sub.set(name, *ctx.inputs()->get(name)));
    }
    CDCC_TRY(sub.set("findCrossing", coredcc::PropValue::ofBool(true)));
    return make_with_object(ctx, std::move(sub));
  }
  /* The sub-commands undo and redo themselves; a redo slot keeps the record from running exec again. */
  void undo(coredcc::Context &)
  {
  }
  coredcc::Status redo(coredcc::Context &)
  {
    return coredcc::Status();
  }
  uint64_t byteSize() const
  {
    return sizeof(*this);
  }
  void discard()
  {
  }

  static coredcc::lbt::Struct<ComplexMake> *defineBindings()
  {
    auto *st = new coredcc::lbt::Struct<ComplexMake>("ubertopo::dcc::ComplexMake", sizeof(ComplexMake));
    BIND_STRUCT_METHOD(st, canRun, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, exec, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, undo, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, redo, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, byteSize, MARGS());
    BIND_STRUCT_METHOD(st, discard, MARGS());
    return st;
  }
};

/* ---- ubertopo.complex.box and prism: create with an operator's arrays ---- */

/** The inputs `box` and `prism` pass on to `create` (make's, less the arrays and ids). */
inline constexpr const char *kShapeInputs[] = {"origin", "name", "seed", "projectable", "weld", "returnIds"};

/** InvalidArgument, from the command @p who. */
inline coredcc::Status shape_refused(const char *who, const std::string &what)
{
  return coredcc::Status::error(coredcc::StatusCode::InvalidArgument, (std::string(who) + ": " + what).c_str());
}

/** A solid of ops/primitives.h: its arrays from the command's own inputs, or a
 * refusal. Shape::kCommand, Shape::kBinding, Shape::arrays(in, out). */
template <class Shape> struct ComplexShape {
  coredcc::Status canRun(coredcc::Context &ctx) const
  {
    if (!ctx.library() || !ctx.scene()) {
      return shape_refused(Shape::kCommand, "there is no scene to add a complex to");
    }
    ops::MeshArrays a;
    return Shape::arrays(*ctx.inputs(), a);
  }
  coredcc::Status exec(coredcc::Context &ctx)
  {
    const coredcc::CommandDef *create = ctx.runtime().ext<coredcc::CommandRegistry>().find(kComplexCreateCommand);
    if (create == nullptr) {
      return shape_refused(Shape::kCommand, "ubertopo.complex.create isn't registered");
    }
    ops::MeshArrays a;
    CDCC_TRY(Shape::arrays(*ctx.inputs(), a));
    coredcc::PropertyBag sub = create->newInputs();
    CDCC_TRY(sub.set("positions", bytes_of(a.positions)));
    CDCC_TRY(sub.set("loops", bytes_of(a.loops)));
    CDCC_TRY(sub.set("loopSizes", bytes_of(a.loop_sizes)));
    for (const char *name : kShapeInputs) {
      CDCC_TRY(sub.set(name, *ctx.inputs()->get(name)));
    }
    return make_with_object(ctx, std::move(sub));
  }
  /* as make's: the sub-commands undo and redo themselves */
  void undo(coredcc::Context &)
  {
  }
  coredcc::Status redo(coredcc::Context &)
  {
    return coredcc::Status();
  }
  uint64_t byteSize() const
  {
    return sizeof(*this);
  }
  void discard()
  {
  }

  static coredcc::lbt::Struct<ComplexShape> *defineBindings()
  {
    auto *st = new coredcc::lbt::Struct<ComplexShape>(Shape::kBinding, sizeof(ComplexShape));
    BIND_STRUCT_METHOD(st, canRun, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, exec, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, undo, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, redo, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, byteSize, MARGS());
    BIND_STRUCT_METHOD(st, discard, MARGS());
    return st;
  }

private:
  template <class T> static coredcc::PropValue bytes_of(const Vector<T> &v)
  {
    return coredcc::PropValue::ofBytes(
        std::span<const uint8_t>(reinterpret_cast<const uint8_t *>(v.data()), v.size() * sizeof(T)));
  }
};

inline bool positive(double v)
{
  return std::isfinite(v) && v > 0;
}

struct BoxShape {
  static constexpr const char *kCommand = kComplexBoxCommand;
  static constexpr const char *kBinding = "ubertopo::dcc::ComplexBox";
  static coredcc::Status arrays(const coredcc::PropertyBag &in, ops::MeshArrays &out)
  {
    const coredcc::PropValue &s = *in.get("size");
    const double x = s.component(0), y = s.component(1), z = s.component(2);
    if (!positive(x) || !positive(y) || !positive(z)) {
      return shape_refused(kCommand, "each side of size is a finite length above 0");
    }
    out = ops::box_arrays(x, y, z);
    return coredcc::Status();
  }
};

/** prism's sides: 3 at least; at most what one positions Bytes holds (24 bytes a corner, two corners a side). */
inline constexpr int64_t kPrismMaxSides = int64_t(coredcc::kBytesMaxSize / 48);

struct PrismShape {
  static constexpr const char *kCommand = kComplexPrismCommand;
  static constexpr const char *kBinding = "ubertopo::dcc::ComplexPrism";
  static coredcc::Status arrays(const coredcc::PropertyBag &in, ops::MeshArrays &out)
  {
    const int64_t sides = in.get("sides")->asInt();
    const double radius = in.get("radius")->asFloat(), height = in.get("height")->asFloat();
    if (sides < 3 || sides > kPrismMaxSides) {
      return shape_refused(kCommand, "sides is " + std::to_string(sides) + "; it is 3 to " + std::to_string(kPrismMaxSides));
    }
    if (!positive(radius) || !positive(height)) {
      return shape_refused(kCommand, "radius and height are finite lengths above 0");
    }
    out = ops::prism_arrays(int(sides), radius, height);
    return coredcc::Status();
  }
};

/** `make`'s object inputs, as newObject's. */
inline void add_object_inputs(coredcc::CommandDef &def)
{
  using coredcc::PropAccess;
  using coredcc::PropertyDef;
  using coredcc::PropValue;
  def.input(not_kept(PropertyDef::boolProp("object").defaultValue(PropValue::ofBool(true))))
      .input(PropertyDef::pointerProp("parent", coredcc::StructId()).access(PropAccess::Optional))
      .input(not_kept(PropertyDef::boolProp("select").defaultValue(PropValue::ofBool(false))))
      .input(not_kept(PropertyDef::vecProp("location", 3).access(PropAccess::Optional)))
      .output(PropertyDef::pointerProp("object", coredcc::StructId()).access(PropAccess::Optional));
}

} // namespace make_detail

/**
 * Registers `ubertopo.complex.create` (Private: a complex block from arrays,
 * no object) and `ubertopo.complex.make` (`create`, then `newObject`). Inputs
 * and outputs are §3.7's table; `newObject` must be registered first.
 */
template <geom::CoordType C> coredcc::Status register_complex_make(coredcc::Runtime &rt)
{
  coredcc::CommandDef create(kComplexCreateCommand);
  create.uiName("Create Complex")
      .description("Makes a complex block from flat arrays, without an object. ubertopo.complex.make runs it.")
      .flags(coredcc::CommandFlags::Private);
  make_detail::add_array_inputs(create);
  coredcc::PropertyDef find = coredcc::PropertyDef::boolProp("findCrossing");
  find.defaultValue(coredcc::PropValue::ofBool(false));
  create.input(make_detail::not_kept(std::move(find))
                   .description("Warns about the first few faces that cross, unless crossing is set"));
  make_detail::add_made_outputs(create);
  CDCC_TRY(coredcc::addNativeCommand<make_detail::ComplexCreate<C>>(rt, std::move(create)).status());

  coredcc::CommandDef make(kComplexMakeCommand);
  make.uiName("Make Complex")
      .description("Makes a complex from flat arrays (positions, loops, loopSizes, faceLoops) and, unless object is "
                   "false, an object for it. New ids come from seed, which is the name by default.");
  make_detail::add_array_inputs(make);
  make_detail::add_object_inputs(make);
  make_detail::add_made_outputs(make);
  CDCC_TRY(coredcc::addNativeCommand<make_detail::ComplexMake>(rt, std::move(make)).status());

  using coredcc::PropAccess;
  using coredcc::PropertyDef;
  using coredcc::PropValue;
  using make_detail::not_kept;
  const auto shape_inputs = [](coredcc::CommandDef &def, const char *name) {
    def.input(not_kept(PropertyDef::vecProp("origin", 3).defaultValue(PropValue::ofVec3(0.0, 0.0, 0.0))))
        .input(not_kept(PropertyDef::stringProp("name").defaultValue(PropValue::ofString(name))))
        .input(not_kept(PropertyDef::stringProp("seed").access(PropAccess::Optional)))
        .input(not_kept(PropertyDef::boolProp("projectable").defaultValue(PropValue::ofBool(false))))
        .input(not_kept(PropertyDef::boolProp("weld").defaultValue(PropValue::ofBool(false))))
        .input(not_kept(PropertyDef::boolProp("returnIds").defaultValue(PropValue::ofBool(true))));
    make_detail::add_object_inputs(def);
    make_detail::add_made_outputs(def);
  };
  coredcc::CommandDef box(kComplexBoxCommand);
  box.uiName("Box")
      .description("Makes a box from origin to origin + size, as make does (6 quads, corner i at x = i & 1, "
                   "y = i >> 1 & 1, z = i >> 2 & 1 of size), and an object for it unless object is false.")
      .input(not_kept(PropertyDef::vecProp("size", 3).defaultValue(PropValue::ofVec3(1.0, 1.0, 1.0))));
  shape_inputs(box, "Box");
  CDCC_TRY(coredcc::addNativeCommand<make_detail::ComplexShape<make_detail::BoxShape>>(rt, std::move(box)).status());
  coredcc::CommandDef prism(kComplexPrismCommand);
  prism.uiName("Prism")
      .description("Makes an upright prism of sides around the origin's z axis, its corners on a circle of radius, "
                   "from the origin up to height, as make does: a cylinder for many sides. Every face is exactly "
                   "planar.")
      .input(not_kept(PropertyDef::intProp("sides").defaultValue(PropValue::ofInt(8))))
      .input(not_kept(PropertyDef::floatProp("radius").defaultValue(PropValue::ofFloat(1.0))))
      .input(not_kept(PropertyDef::floatProp("height").defaultValue(PropValue::ofFloat(1.0))));
  shape_inputs(prism, "Prism");
  return coredcc::addNativeCommand<make_detail::ComplexShape<make_detail::PrismShape>>(rt, std::move(prism)).status();
}

} // namespace ubertopo::dcc
