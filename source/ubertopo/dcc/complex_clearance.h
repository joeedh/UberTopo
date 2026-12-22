#pragma once

/** \file
 * `ubertopo.complex.clearance`: the minimum distance between two shapes, and
 * where it is (plan 2026-12-22-clearance-overlap-thickness, stage 1). It
 * checks its inputs and calls topo::clearance (topo/query/clearance.h).
 *
 * - Read-only: NoUndo, so it never enters the history, and not an
 *   EditCommand, which could clear a journal. Every input is NotRemembered.
 * - Each input is an object showing a double complex, placed by the object's
 *   world matrix at the scene's time. `ubertopo.complex.newObject` puts the
 *   frame's origin there, so it isn't added again.
 * - `solidA` set: `faceA` and `sideA` name the region on that side of the
 *   face, or without a face every region stated Solid. Unset: `faceA` names
 *   that face alone, or without a face the whole complex.
 * - Refused, as sentences: no object, an object whose data isn't a complex, a
 *   deleted block, a matrix that can't be inverted, a face that is gone or
 *   isn't the object's, dirty regions for a solid ("rebuild them first"), the
 *   outside named as a solid, no region stated Solid, a face without
 *   triangles. Regions aren't rebuilt: a query doesn't edit.
 * - `maxDistance` and `threshold` are off when negative.
 * - Outputs are in the world. Without a witness (`BEYOND` with nothing
 *   near), the faces are null and the points zero.
 */

#include "ubertopo/dcc/complex_occupancy.h"
#include "ubertopo/topo/query/clearance.h"

#include "coredcc/api/resolve.h"
#include "coredcc/scene/capabilities.h"
#include "coredcc/scene/commands.h"
#include "coredcc/scene/object.h"
#include "coredcc/scene/scene.h"
#include "litestl/math/transform.h"

#include <memory>
#include <string>

namespace ubertopo::dcc {

inline constexpr const char *kComplexClearanceCommand = "ubertopo.complex.clearance";

namespace clearance_detail {

inline constexpr const char *kWho = "ubertopo.complex.clearance";

inline coredcc::Status error(coredcc::StatusCode code, const std::string &what)
{
  return coredcc::Status::error(code, (std::string(kWho) + ": " + what).c_str());
}

/** One input, resolved: its block, placement, surface set and tree. */
struct Shape {
  coredcc::BlockHandle h;
  const ComplexBlock<double> *block = nullptr;
  topo::Placement place;
  topo::SurfaceSet<double> set;
  topo::FaceBvh<double> bvh; /* a copy that shares the editor's buffers; exec only */
  uint32_t face = ident::NONE; /* the face named, if any */
};

inline coredcc::Status error_of(const char *who, coredcc::StatusCode code, const std::string &what)
{
  return coredcc::Status::error(code, (std::string(who) + ": " + what).c_str());
}

/** The row of the face @p ref names, which must be of @p block's complex;
 * @p name is the input, for the sentences. */
inline coredcc::Status face_row(coredcc::Context &ctx, const char *who, const std::string &name, const std::string &object,
                                const ComplexBlock<double> *block, const coredcc::StableRef &ref, uint32_t &row)
{
  using coredcc::StatusCode;
  const auto error = [&](StatusCode code, const std::string &what) { return error_of(who, code, what); };
  const coredcc::Result<coredcc::ResolvedPath> rp = coredcc::resolve(ctx, ref);
  if (!rp.ok()) {
    return error(rp.status().code(), name + ": " + rp.status().message());
  }
  if (rp->kind != coredcc::ResolvedPath::Kind::Struct || rp->ptr.type != coredcc::StructId::of(kFaceStruct)) {
    return error(StatusCode::TypeMismatch, name + ": this isn't a face of a complex");
  }
  const ElementItem<double> &it = *static_cast<const ElementItem<double> *>(rp->ptr.data);
  if (it.block != block) {
    return error(StatusCode::InvalidArgument, name + ": this face isn't of " + object + "'s complex");
  }
  const topo::IdLookup l = block->editor().find_id(topo::Grp::Faces, it.id);
  if (l.count != 1) {
    return error(StatusCode::NotFound, name + ": no one face has this id");
  }
  row = l.row;
  return coredcc::Status();
}

/** The names of one shape's inputs, and whether it is a solid. */
struct ShapeInputs {
  const char *who = kWho;
  std::string object, face, side;
  bool solid = false;
};

/** The shape @p in names; its tree too if @p tree. */
inline coredcc::Status resolve_shape(coredcc::Context &ctx, const ShapeInputs &in, Shape &out, bool tree)
{
  using coredcc::StatusCode;
  const auto error = [&](StatusCode code, const std::string &what) { return error_of(in.who, code, what); };
  const std::string &object = in.object, &face = in.face;
  coredcc::Library &lib = *ctx.library();
  const coredcc::Result<coredcc::BlockHandle> ob = coredcc::detail::blockOf(ctx, object.c_str());
  if (!ob.ok()) {
    return error(ob.status().code(), object + ": " + ob.status().message());
  }
  if (!*ob) {
    return error(StatusCode::InvalidArgument, object + ": no object given");
  }
  const coredcc::Transformable t = lib.query<coredcc::Transformable>(*ob);
  if (!t) {
    return error(StatusCode::TypeMismatch, object + ": this isn't an object");
  }
  coredcc::ObjectInfo info;
  coredcc::ChannelBlock channels;
  t.read(info, channels);
  out.h = lib.find(info.data);
  const coredcc::Datablock *d = out.h ? lib.get(out.h) : nullptr;
  if (!d || d->type() != complex_type<double>()) {
    return error(StatusCode::FailedPrecondition, object + ": its data isn't a complex");
  }
  out.block = complex_block<double>(lib, out.h);
  if (!out.block) {
    return error(StatusCode::FailedPrecondition, object + ": its complex block isn't live");
  }
  /* the world matrix (column-major) as rows of a 3x4 placement */
  const coredcc::Scene *scene = ctx.scene() ? coredcc::Scene::of(lib, ctx.scene()) : nullptr;
  const coredcc::Result<coredcc::TransformState> st = coredcc::computeState(lib, *ob, scene ? scene->time() : 0.0);
  if (!st.ok()) {
    return error(st.status().code(), object + ": " + st.status().message());
  }
  litestl::math::mat4d inv;
  if (!litestl::math::tryInverse(st->world, inv)) {
    return error(StatusCode::FailedPrecondition, object + ": its matrix can't be inverted");
  }
  const double *w = st->world;
  for (int r = 0; r < 3; r++) {
    for (int c = 0; c < 4; c++) {
      out.place.m[r][c] = w[4 * c + r];
    }
  }
  /* the face, if any */
  const topo::Complex<double> &k = out.block->complex();
  const coredcc::PropValue *fv = ctx.inputs()->get(face);
  const coredcc::StableRef *ref = fv && !fv->isUndefined() ? fv->tryPointer() : nullptr;
  uint32_t row = ident::NONE;
  if (ref && !ref->isNull()) {
    CDCC_TRY(face_row(ctx, in.who, face, object, out.block, *ref, row));
  }
  out.face = row;
  const uint32_t side = ctx.inputs()->get(in.side)->asEnum() == 0 ? 0 : 1;
  const bool solid = in.solid;
  const topo::TessCache<double> &tess = out.block->tess();
  if (solid) {
    if (k.regions_dirty) {
      return error(StatusCode::FailedPrecondition, object + ": its regions are dirty; rebuild them first");
    }
    topo::Solid<double> s;
    if (row != ident::NONE) {
      const topo::RegionRef r = k.region(topo::FaceRef(row), side);
      if (r.i == 0) {
        return error(StatusCode::InvalidArgument, face + ": that side of the face is the outside, which isn't solid");
      }
      s = topo::solid_of_region<double>(k, tess, r);
    }
    else {
      s = topo::solid_of_occupancy<double>(k, tess);
      if (s.status == topo::ShapeStatus::NoSolid) {
        return error(StatusCode::FailedPrecondition, object + ": no region of its complex is stated Solid");
      }
    }
    out.set = topo::surface_of_solid(s);
  }
  else if (row != ident::NONE) {
    const uint32_t one[1] = {2 * row + side};
    out.set = topo::surface_of_faces<double>(k, tess, std::span<const uint32_t>(one, 1));
  }
  else {
    out.set = topo::surface_of_complex<double>(k, tess);
  }
  switch (out.set.status) {
    case topo::ShapeStatus::Ok: break;
    case topo::ShapeStatus::Incomplete:
      return error(StatusCode::FailedPrecondition, object + ": a face of the shape has no triangles");
    case topo::ShapeStatus::Empty: return error(StatusCode::FailedPrecondition, object + ": the shape has no faces");
    default:
      return error(StatusCode::FailedPrecondition,
                   object + ": the shape can't be measured (" + topo::shape_status_name(out.set.status) + ")");
  }
  if (tree) {
    out.bvh = out.block->face_bvh();
  }
  return coredcc::Status();
}

/** Input set @p x ("A" or "B") of the clearance command. */
inline coredcc::Status resolve(coredcc::Context &ctx, const char *x, Shape &out, bool tree)
{
  ShapeInputs in;
  in.object = std::string("object") + x;
  in.face = std::string("face") + x;
  in.side = std::string("side") + x;
  in.solid = ctx.inputs()->get(std::string("solid") + x)->asBool();
  return resolve_shape(ctx, in, out, tree);
}

/** A reference to face @p f of @p s's block, the form `faceAt` writes. */
inline coredcc::PropValue face_ref(const coredcc::Library &lib, const Shape &s, topo::FaceRef f)
{
  coredcc::StableRef ref;
  ref.owner = coredcc::OwnerKey::ofBlock(lib.get(s.h)->id());
  ref.key.append(coredcc::KeySegment::member("faces"));
  ref.key.append(coredcc::KeySegment::stringKey(id_key(s.block->complex().face_id(f))));
  ref.type = coredcc::StructId::of(kFaceStruct);
  return coredcc::PropValue::ofPointer(ref);
}

} // namespace clearance_detail

/** Changes nothing (see the file comment). */
struct ComplexClearance {
  static constexpr const char *kLabel = "ubertopo.complex.clearance";

  coredcc::Status canRun(coredcc::Context &ctx) const
  {
    if (!ctx.library()) {
      return clearance_detail::error(coredcc::StatusCode::FailedPrecondition, "no library");
    }
    auto a = std::make_unique<clearance_detail::Shape>(), b = std::make_unique<clearance_detail::Shape>();
    CDCC_TRY(clearance_detail::resolve(ctx, "A", *a, false));
    return clearance_detail::resolve(ctx, "B", *b, false);
  }
  coredcc::Status exec(coredcc::Context &ctx)
  {
    using coredcc::PropValue;
    namespace cd = clearance_detail;
    auto a = std::make_unique<cd::Shape>(), b = std::make_unique<cd::Shape>();
    CDCC_TRY(cd::resolve(ctx, "A", *a, true));
    CDCC_TRY(cd::resolve(ctx, "B", *b, true));
    topo::ClearanceOptions opt;
    const double md = ctx.inputs()->get("maxDistance")->asFloat(), t = ctx.inputs()->get("threshold")->asFloat();
    if (md >= 0) {
      opt.max_distance = md;
    }
    if (t >= 0) {
      opt.threshold = t;
    }
    const topo::Clearance c = topo::clearance<double, double>(a->set, a->place, b->set, b->place, opt, &a->bvh, &b->bvh);
    if (c.status == topo::ClearanceStatus::Refused) {
      return cd::error(coredcc::StatusCode::Internal, "an input was refused");
    }
    coredcc::PropertyBag &out = *ctx.outputs();
    CDCC_TRY(out.set("status", PropValue::ofEnum(int64_t(c.status))));
    CDCC_TRY(out.set("distance", PropValue::ofFloat(c.distance)));
    CDCC_TRY(out.set("distanceLow", PropValue::ofFloat(c.low)));
    CDCC_TRY(out.set("distanceHigh", PropValue::ofFloat(c.high)));
    const litestl::math::double3 pa = c.witness ? c.point_a : litestl::math::double3(0, 0, 0),
                                 pb = c.witness ? c.point_b : litestl::math::double3(0, 0, 0);
    CDCC_TRY(out.set("pointA", PropValue::ofVec3(pa[0], pa[1], pa[2])));
    CDCC_TRY(out.set("pointB", PropValue::ofVec3(pb[0], pb[1], pb[2])));
    if (c.witness) {
      CDCC_TRY(out.set("faceA", cd::face_ref(*ctx.library(), *a, c.face_a)));
      CDCC_TRY(out.set("faceB", cd::face_ref(*ctx.library(), *b, c.face_b)));
    }
    return out.set("gapKnown", PropValue::ofBool(c.gap_known));
  }
  /* coredcc wants these of every command; NoUndo keeps this one out of the history */
  void undo(coredcc::Context &)
  {
  }
  uint64_t byteSize() const
  {
    return sizeof(*this);
  }
  void discard()
  {
  }

  static coredcc::lbt::Struct<ComplexClearance> *defineBindings()
  {
    auto *st =
        new coredcc::lbt::Struct<ComplexClearance>("ubertopo::dcc::ComplexClearance", sizeof(ComplexClearance));
    BIND_STRUCT_METHOD(st, canRun, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, exec, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, undo, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, byteSize, MARGS());
    BIND_STRUCT_METHOD(st, discard, MARGS());
    return st;
  }
};

/** Registers `ubertopo.complex.clearance`. */
inline coredcc::Status register_complex_clearance(coredcc::Runtime &rt)
{
  using coredcc::PropAccess;
  using coredcc::PropertyDef;
  using coredcc::PropValue;
  coredcc::CommandDef def(kComplexClearanceCommand);
  def.uiName("Clearance")
      .description("The minimum distance between two shapes, each shown by an object: a face, a whole complex or a "
                   "solid. Gives the distance as an interval, the nearest points in the world and their faces. "
                   "Changes nothing")
      .flags(coredcc::CommandFlags::NoUndo);
  for (const char *x : {"A", "B"}) {
    const std::string s(x);
    def.input(PropertyDef::pointerProp("object" + s, coredcc::StructId()).access(PropAccess::NotRemembered))
        .input(PropertyDef::pointerProp("face" + s, coredcc::StructId::of(kFaceStruct))
                   .access(PropAccess::NotRemembered)
                   .access(PropAccess::Optional))
        .input(PropertyDef::enumProp("side" + s)
                   .item("FRONT", 0)
                   .item("BACK", 1)
                   .defaultValue(PropValue::ofEnum(0))
                   .access(PropAccess::NotRemembered))
        .input(PropertyDef::boolProp("solid" + s).defaultValue(PropValue::ofBool(false)).access(PropAccess::NotRemembered));
  }
  def.input(PropertyDef::floatProp("maxDistance")
                .defaultValue(PropValue::ofFloat(-1))
                .description("Stop looking beyond this distance (BEYOND); off when negative")
                .access(PropAccess::NotRemembered))
      .input(PropertyDef::floatProp("threshold")
                 .defaultValue(PropValue::ofFloat(-1))
                 .description("Answer only whether the shapes are closer than this (UNDER, NOT_UNDER, STRADDLES); "
                              "off when negative")
                 .access(PropAccess::NotRemembered))
      .output(PropertyDef::enumProp("status")
                  .item("APART", int64_t(topo::ClearanceStatus::Apart))
                  .item("MEETING", int64_t(topo::ClearanceStatus::Meeting))
                  .item("CONTACT", int64_t(topo::ClearanceStatus::Contact))
                  .item("INSIDE", int64_t(topo::ClearanceStatus::Inside))
                  .item("BEYOND", int64_t(topo::ClearanceStatus::Beyond))
                  .item("UNDER", int64_t(topo::ClearanceStatus::Under))
                  .item("NOT_UNDER", int64_t(topo::ClearanceStatus::NotUnder))
                  .item("STRADDLES", int64_t(topo::ClearanceStatus::Straddles)))
      .output(PropertyDef::floatProp("distance"))
      .output(PropertyDef::floatProp("distanceLow"))
      .output(PropertyDef::floatProp("distanceHigh"))
      .output(PropertyDef::vecProp("pointA", 3))
      .output(PropertyDef::vecProp("pointB", 3))
      .output(PropertyDef::pointerProp("faceA", coredcc::StructId::of(kFaceStruct)).access(PropAccess::Optional))
      .output(PropertyDef::pointerProp("faceB", coredcc::StructId::of(kFaceStruct)).access(PropAccess::Optional))
      .output(PropertyDef::boolProp("gapKnown"));
  return coredcc::addNativeCommand<ComplexClearance>(rt, std::move(def)).status();
}

} // namespace ubertopo::dcc
