#pragma once

/** \file
 * `ubertopo.complex.newObject`: a scene object for a complex block, placed at
 * the complex's frame origin (plan 2026-12-01-complex-spatial, OQ-S3).
 *
 * - A complex's positions are tile-local: the frame's `origin` is where the
 *   tile's (0,0,0) is in the site. Spatial reports tile-local bounds, so the
 *   object's transform must carry the origin. This command puts it there; a
 *   host that makes the object with `core.object.new` itself must do the same.
 * - It runs `core.object.new` as a sub-command, with `location` = the origin
 *   in the world, and returns its `object`. Undo and redo are the
 *   sub-command's.
 * - `location`, when given, is where the object goes instead, in the world
 *   (core.object.new's `location`). So several objects can show one complex
 *   in several places.
 * - When coredcc gives objects a `dataMatrix` (an offset of the data that
 *   children don't have; reserved in coredcc's object.h), the origin belongs
 *   there instead, so children of the object aren't moved by it.
 */

#include "ubertopo/dcc/complex_block.h"

#include "coredcc/command/executor.h"
#include "coredcc/scene/builtins.h"
#include "coredcc/scene/commands.h"

namespace ubertopo::dcc {

inline constexpr const char *kComplexNewObjectCommand = "ubertopo.complex.newObject";

/** Where a complex's tile-local (0,0,0) is in the site. */
template <geom::CoordType C> litestl::math::double3 frame_origin(const topo::Complex<C> &k)
{
  return k.frame.origin;
}

namespace object_detail {

template <geom::CoordType C> struct ComplexNewObject {
  coredcc::Status canRun(coredcc::Context &ctx) const
  {
    return complex_of(ctx).status();
  }

  static coredcc::Result<const ComplexBlock<C> *> complex_of(coredcc::Context &ctx)
  {
    coredcc::Result<coredcc::BlockHandle> h = coredcc::detail::blockOf(ctx, "data");
    if (!h.ok()) {
      return h.status();
    }
    const coredcc::Datablock *d = *h ? ctx.library()->get(*h) : nullptr;
    if (!d || d->type() != complex_type<C>() || !d->clientData()) {
      return coredcc::Status::error(coredcc::StatusCode::FailedPrecondition,
                                    "ubertopo.complex.newObject: `data` must be a Live complex block");
    }
    return static_cast<const ComplexBlock<C> *>(d->clientData());
  }

  coredcc::Status exec(coredcc::Context &ctx)
  {
    coredcc::Result<const ComplexBlock<C> *> b = complex_of(ctx);
    if (!b.ok()) {
      return b.status();
    }
    const coredcc::CommandDef *def = ctx.runtime().ext<coredcc::CommandRegistry>().find(coredcc::kNewObjectCommand);
    if (!def) {
      return coredcc::Status::error(coredcc::StatusCode::FailedPrecondition,
                                    "ubertopo.complex.newObject: core.object.new isn't registered");
    }
    const coredcc::PropertyBag &in = *ctx.inputs();
    coredcc::PropertyBag sub = def->newInputs();
    if (const coredcc::PropValue *at = in.get("location"); at && !at->isUndefined()) {
      CDCC_TRY(sub.set("location", *at));
    }
    else {
      const litestl::math::double3 o = frame_origin((*b)->complex());
      CDCC_TRY(sub.set("location", coredcc::PropValue::ofVec3(o[0], o[1], o[2])));
    }
    for (const char *name : {"type", "name", "parent", "data", "select"}) {
      CDCC_TRY(sub.set(name, *in.get(name)));
    }
    coredcc::Result<coredcc::PropertyBag> out = ctx.executor()->runSub(ctx, *def, std::move(sub));
    if (!out.ok()) {
      return out.status();
    }
    return ctx.outputs()->set("object", *out->get("object"));
  }
  /* The sub-command's undo and redo are the whole of it. */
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

  static coredcc::lbt::Struct<ComplexNewObject> *defineBindings()
  {
    auto *st = new coredcc::lbt::Struct<ComplexNewObject>("ubertopo::dcc::ComplexNewObject", sizeof(ComplexNewObject));
    BIND_STRUCT_METHOD(st, canRun, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, exec, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, undo, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, redo, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, byteSize, MARGS());
    BIND_STRUCT_METHOD(st, discard, MARGS());
    return st;
  }
};

} // namespace object_detail

/** Registers `ubertopo.complex.newObject` for the complex of @p C. Inputs
 * are core.object.new's, less `rotation` and `scale`: `data` (the complex
 * block), `type`, `name`, `parent`, `select`, and `location` (optional; the
 * frame's origin by default). Output `object`. */
template <geom::CoordType C> coredcc::Status register_complex_object(coredcc::Runtime &rt)
{
  using coredcc::PropertyDef;
  coredcc::CommandDef def(kComplexNewObjectCommand);
  def.uiName("Add Complex Object")
      .input(PropertyDef::stringProp("type").defaultValue(coredcc::PropValue::ofString(coredcc::kTrsTransform)))
      .input(PropertyDef::stringProp("name").defaultValue(coredcc::PropValue::ofString("Complex")))
      .input(PropertyDef::pointerProp("parent", coredcc::StructId()).access(coredcc::PropAccess::Optional))
      .input(PropertyDef::pointerProp("data", coredcc::StructId()))
      .input(PropertyDef::boolProp("select").defaultValue(coredcc::PropValue::ofBool(false)))
      .input(PropertyDef::vecProp("location", 3)
                 .access(coredcc::PropAccess::Optional)
                 .access(coredcc::PropAccess::NotRemembered)) /* a later run without one is at the origin */
      .output(PropertyDef::pointerProp("object", coredcc::StructId()));
  return coredcc::addNativeCommand<object_detail::ComplexNewObject<C>>(rt, std::move(def)).status();
}

} // namespace ubertopo::dcc
