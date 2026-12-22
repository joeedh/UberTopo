#pragma once

/** \file
 * `ubertopo.complex.thickness` and `ubertopo.complex.thicknessAt`: the wall
 * thickness of a solid, over its boundary and at one point (plan
 * 2026-12-22-clearance-overlap-thickness, stage 2). They check their inputs
 * and call topo::thickness and topo::thickness_at (topo/query/thickness.h).
 *
 * - Read-only: NoUndo, and every input is NotRemembered, as for
 *   `ubertopo.complex.clearance`, whose input resolution they share
 *   (complex_clearance.h).
 * - The solid: `face` and `side` name the region on that side of the face;
 *   without a face, every region stated Solid. The object's world matrix
 *   places it and must be a similarity (a rotation, a mirror, a uniform scale
 *   and a move); others are refused.
 * - `thickness`: `faces` limits where samples are taken (each must be on the
 *   solid's boundary); the whole solid still limits the balls. `target` is
 *   off when negative; `maxSamples` 0 is 4 `targetSamples`. Diameters are in
 *   the world. `min` and `max` are negative without a wall sample (with
 *   `cornersAsZero`, a corner counts as 0). `sampleList`, with `samples`:
 *   per sample its face row (`face`), its `position` in the world, its
 *   diameter's bracket (`low`, `high`) and whether it is a wall (`wall`): what
 *   forgedcc splats for a colour map.
 * - `thicknessAt`: the world `point` is projected onto the nearest point of
 *   `face`'s triangles (any boundary face without one); on an edge or a
 *   corner it is moved a little inside its triangle (`moved`).
 * - Refused, as sentences: those of clearance's inputs, a matrix that isn't a
 *   similarity, a face to sample that isn't on the solid's boundary, a point
 *   that isn't finite, a cornerAngle outside (0, 180].
 */

#include "ubertopo/dcc/complex_clearance.h"
#include "ubertopo/topo/query/thickness.h"

#include <memory>
#include <string>
#include <vector>

namespace ubertopo::dcc {

inline constexpr const char *kComplexThicknessCommand = "ubertopo.complex.thickness";
inline constexpr const char *kComplexThicknessAtCommand = "ubertopo.complex.thicknessAt";

namespace thickness_detail {

/** The solid named by `object`, `face` and `side`, with its similarity
 * checked. */
inline coredcc::Status solid(coredcc::Context &ctx, const char *who, clearance_detail::Shape &out, bool tree)
{
  clearance_detail::ShapeInputs in;
  in.who = who;
  in.object = "object";
  in.face = "face";
  in.side = "side";
  in.solid = true;
  CDCC_TRY(clearance_detail::resolve_shape(ctx, in, out, tree));
  if (!topo::placement_scale(out.place).similarity) {
    return clearance_detail::error_of(who, coredcc::StatusCode::FailedPrecondition,
                                      "object: its matrix isn't a similarity (a turn, a mirror, a uniform scale and "
                                      "a move), so distances in it aren't the world's");
  }
  return coredcc::Status();
}

/** The rows of the `faces` input, each on @p s's boundary. */
inline coredcc::Status faces(coredcc::Context &ctx, const char *who, const clearance_detail::Shape &s,
                             std::vector<uint32_t> &rows)
{
  const coredcc::PropValue *v = ctx.inputs()->get("faces");
  if (!v || v->isUndefined()) {
    return coredcc::Status();
  }
  for (size_t i = 0; i < v->listSize(); i++) {
    const coredcc::PropValue item = v->listItem(i);
    const coredcc::StableRef *ref = item.tryPointer();
    const std::string name = "faces[" + std::to_string(i) + "]";
    if (!ref || ref->isNull()) {
      return clearance_detail::error_of(who, coredcc::StatusCode::InvalidArgument, name + ": no face given");
    }
    uint32_t row = ident::NONE;
    CDCC_TRY(clearance_detail::face_row(ctx, who, name, "object", s.block, *ref, row));
    if (!s.set.has(row)) {
      return clearance_detail::error_of(who, coredcc::StatusCode::InvalidArgument,
                                        name + ": this face isn't on the solid's boundary");
    }
    rows.push_back(row);
  }
  return coredcc::Status();
}

inline coredcc::PropValue vec(const litestl::math::double3 &v)
{
  return coredcc::PropValue::ofVec3(v[0], v[1], v[2]);
}

/** cornerAngle must be in (0, 180] degrees. */
inline coredcc::Status corner_angle(coredcc::Context &ctx, const char *who)
{
  const double a = ctx.inputs()->get("cornerAngle")->asFloat();
  if (!(a > 0 && a <= 180)) {
    return clearance_detail::error_of(who, coredcc::StatusCode::InvalidArgument,
                                      "cornerAngle: it must be over 0 and at most 180 degrees");
  }
  return coredcc::Status();
}

} // namespace thickness_detail

/** Changes nothing (see the file comment). */
struct ComplexThickness {
  static constexpr const char *kLabel = "ubertopo.complex.thickness";

  coredcc::Status canRun(coredcc::Context &ctx) const
  {
    if (!ctx.library()) {
      return clearance_detail::error_of(kLabel, coredcc::StatusCode::FailedPrecondition, "no library");
    }
    CDCC_TRY(thickness_detail::corner_angle(ctx, kLabel));
    auto s = std::make_unique<clearance_detail::Shape>();
    CDCC_TRY(thickness_detail::solid(ctx, kLabel, *s, false));
    std::vector<uint32_t> rows;
    return thickness_detail::faces(ctx, kLabel, *s, rows);
  }
  coredcc::Status exec(coredcc::Context &ctx)
  {
    using coredcc::PropValue;
    namespace td = thickness_detail;
    CDCC_TRY(td::corner_angle(ctx, kLabel));
    auto s = std::make_unique<clearance_detail::Shape>();
    CDCC_TRY(td::solid(ctx, kLabel, *s, true));
    std::vector<uint32_t> rows;
    CDCC_TRY(td::faces(ctx, kLabel, *s, rows));
    const coredcc::PropertyBag &in = *ctx.inputs();
    topo::ThicknessOptions opt;
    opt.method = in.get("method")->asEnum() == 1 ? topo::ThicknessMethod::Ray : topo::ThicknessMethod::Ball;
    const double target = in.get("target")->asFloat();
    if (target >= 0) {
      opt.target = target;
    }
    opt.target_samples = uint32_t(std::clamp<int64_t>(in.get("targetSamples")->asInt(), 1, 10000000));
    opt.max_samples = uint32_t(std::clamp<int64_t>(in.get("maxSamples")->asInt(), 0, 100000000));
    opt.corners_as_zero = in.get("cornersAsZero")->asBool();
    opt.corner_angle = in.get("cornerAngle")->asFloat();
    opt.keep_samples = in.get("samples")->asBool();
    opt.faces = std::span<const uint32_t>(rows.data(), rows.size());
    const topo::Thickness r = topo::thickness<double>(s->set, s->place, opt, &s->bvh);
    if (r.status != topo::ThicknessStatus::Ok) {
      return clearance_detail::error_of(kLabel, coredcc::StatusCode::Internal,
                                        std::string("the solid was refused (") + topo::thickness_status_name(r.status) +
                                            ")");
    }
    coredcc::PropertyBag &out = *ctx.outputs();
    const coredcc::Library &lib = *ctx.library();
    CDCC_TRY(out.set("min", PropValue::ofFloat(r.has_min ? r.min.low : -1)));
    CDCC_TRY(out.set("minHigh", PropValue::ofFloat(r.has_min ? r.min.high : -1)));
    CDCC_TRY(out.set("minPoint", td::vec(r.has_min ? r.min.point : litestl::math::double3(0, 0, 0))));
    CDCC_TRY(out.set("minOpposite",
                     td::vec(r.has_min && r.min.has_opposite ? r.min.opposite : litestl::math::double3(0, 0, 0))));
    if (r.has_min) {
      CDCC_TRY(out.set("minFace", clearance_detail::face_ref(lib, *s, r.min.face())));
    }
    CDCC_TRY(out.set("max", PropValue::ofFloat(r.has_max ? r.max.low : -1)));
    CDCC_TRY(out.set("maxHigh", PropValue::ofFloat(r.has_max ? r.max.high : -1)));
    CDCC_TRY(out.set("maxPoint", td::vec(r.has_max ? r.max.point : litestl::math::double3(0, 0, 0))));
    CDCC_TRY(out.set("ballCentre", td::vec(r.has_ball ? r.ball_centre : litestl::math::double3(0, 0, 0))));
    CDCC_TRY(out.set("ballDiameter", PropValue::ofFloat(r.has_ball ? r.ball_diameter : 0)));
    litestl::util::Vector<PropValue> thin;
    for (const uint32_t f : r.thin_faces) {
      thin.append(clearance_detail::face_ref(lib, *s, topo::FaceRef(f)));
    }
    CDCC_TRY(out.set("thinFaces", PropValue::ofList(std::move(thin))));
    litestl::util::Vector<PropValue> list;
    for (const topo::ThicknessSample &x : r.samples) {
      litestl::util::Vector<PropValue::Field> f;
      f.append({"face", PropValue::ofInt(int64_t(x.side / 2))});
      f.append({"position", td::vec(x.point)});
      f.append({"low", PropValue::ofFloat(x.low)});
      f.append({"high", PropValue::ofFloat(x.high)});
      f.append({"wall", PropValue::ofBool(x.wall)});
      list.append(PropValue::ofStruct(std::move(f)));
    }
    CDCC_TRY(out.set("sampleList", PropValue::ofList(std::move(list))));
    CDCC_TRY(out.set("sampleCount", PropValue::ofInt(r.sample_count)));
    CDCC_TRY(out.set("unconverged", PropValue::ofInt(r.unconverged)));
    CDCC_TRY(out.set("spacing", PropValue::ofFloat(r.spacing)));
    return out.set("gapKnown", PropValue::ofBool(r.gap_known));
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

  static coredcc::lbt::Struct<ComplexThickness> *defineBindings()
  {
    auto *st =
        new coredcc::lbt::Struct<ComplexThickness>("ubertopo::dcc::ComplexThickness", sizeof(ComplexThickness));
    BIND_STRUCT_METHOD(st, canRun, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, exec, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, undo, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, byteSize, MARGS());
    BIND_STRUCT_METHOD(st, discard, MARGS());
    return st;
  }
};

/** Changes nothing (see the file comment). */
struct ComplexThicknessAt {
  static constexpr const char *kLabel = "ubertopo.complex.thicknessAt";

  coredcc::Status canRun(coredcc::Context &ctx) const
  {
    if (!ctx.library()) {
      return clearance_detail::error_of(kLabel, coredcc::StatusCode::FailedPrecondition, "no library");
    }
    auto s = std::make_unique<clearance_detail::Shape>();
    CDCC_TRY(thickness_detail::solid(ctx, kLabel, *s, false));
    CDCC_TRY(on_boundary(*s));
    return point(ctx, s->place).status();
  }
  coredcc::Status exec(coredcc::Context &ctx)
  {
    using coredcc::PropValue;
    namespace td = thickness_detail;
    auto s = std::make_unique<clearance_detail::Shape>();
    CDCC_TRY(td::solid(ctx, kLabel, *s, true));
    CDCC_TRY(on_boundary(*s));
    const coredcc::Result<litestl::math::double3> p = point(ctx, s->place);
    CDCC_TRY(p.status());
    const topo::ThicknessAt r = topo::thickness_at<double>(s->set, s->place, *p, s->face, {}, &s->bvh);
    if (r.status != topo::ThicknessStatus::Ok) {
      return clearance_detail::error_of(kLabel, coredcc::StatusCode::Internal,
                                        std::string("the point was refused (") + topo::thickness_status_name(r.status) +
                                            ")");
    }
    coredcc::PropertyBag &out = *ctx.outputs();
    const topo::ThicknessSample &x = r.sample;
    CDCC_TRY(out.set("diameterLow", PropValue::ofFloat(x.low)));
    CDCC_TRY(out.set("diameterHigh", PropValue::ofFloat(x.high)));
    CDCC_TRY(out.set("point", td::vec(x.point)));
    CDCC_TRY(out.set("centre", td::vec(r.centre)));
    CDCC_TRY(out.set("opposite", td::vec(x.has_opposite ? x.opposite : litestl::math::double3(0, 0, 0))));
    if (x.has_opposite) {
      CDCC_TRY(out.set("oppositeFace",
                       clearance_detail::face_ref(*ctx.library(), *s, topo::FaceRef(x.opposite_side / 2))));
    }
    CDCC_TRY(out.set("class", PropValue::ofEnum(x.wall ? 0 : 1)));
    CDCC_TRY(out.set("converged", PropValue::ofBool(x.converged)));
    return out.set("moved", PropValue::ofBool(r.moved));
  }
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

  static coredcc::lbt::Struct<ComplexThicknessAt> *defineBindings()
  {
    auto *st = new coredcc::lbt::Struct<ComplexThicknessAt>("ubertopo::dcc::ComplexThicknessAt",
                                                            sizeof(ComplexThicknessAt));
    BIND_STRUCT_METHOD(st, canRun, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, exec, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, undo, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, byteSize, MARGS());
    BIND_STRUCT_METHOD(st, discard, MARGS());
    return st;
  }

private:
  /* the face named has the solid on one side only */
  static coredcc::Status on_boundary(const clearance_detail::Shape &s)
  {
    if (s.face != ident::NONE && !s.set.has(s.face)) {
      return clearance_detail::error_of(kLabel, coredcc::StatusCode::InvalidArgument,
                                        "face: the solid is on both sides of it, so it isn't on its boundary");
    }
    return coredcc::Status();
  }
  static coredcc::Result<litestl::math::double3> point(coredcc::Context &ctx, const topo::Placement &)
  {
    const coredcc::PropValue *v = ctx.inputs()->get("point");
    const litestl::math::double3 p(v->component(0), v->component(1), v->component(2));
    if (!(std::isfinite(p[0]) && std::isfinite(p[1]) && std::isfinite(p[2]))) {
      return clearance_detail::error_of(kLabel, coredcc::StatusCode::InvalidArgument, "point: it isn't finite");
    }
    return p;
  }
};

/** Registers both commands. */
inline coredcc::Status register_complex_thickness(coredcc::Runtime &rt)
{
  using coredcc::PropAccess;
  using coredcc::PropertyDef;
  using coredcc::PropValue;
  const auto solid_inputs = [](coredcc::CommandDef &def) {
    def.input(PropertyDef::pointerProp("object", coredcc::StructId()).access(PropAccess::NotRemembered))
        .input(PropertyDef::pointerProp("face", coredcc::StructId::of(kFaceStruct))
                   .description("With side, names the solid: the region on that side; else every region stated Solid")
                   .access(PropAccess::NotRemembered)
                   .access(PropAccess::Optional))
        .input(PropertyDef::enumProp("side")
                   .item("FRONT", 0)
                   .item("BACK", 1)
                   .defaultValue(PropValue::ofEnum(0))
                   .access(PropAccess::NotRemembered));
  };
  coredcc::CommandDef def(kComplexThicknessCommand);
  def.uiName("Wall Thickness")
      .description("Measures the wall thickness of a solid by the largest ball that touches each sample point: the "
                   "minimum and maximum, the largest ball, thin faces and, if asked, every sample. Changes nothing")
      .flags(coredcc::CommandFlags::NoUndo);
  solid_inputs(def);
  def.input(PropertyDef::listProp("faces", PropertyDef::pointerProp("face", coredcc::StructId::of(kFaceStruct))
                                                   .access(PropAccess::Optional))
                .defaultValue(PropValue::ofList({}))
                .description("Faces to sample, each on the solid's boundary; empty: all of them")
                .access(PropAccess::NotRemembered))
      .input(PropertyDef::enumProp("method")
                 .item("BALL", 0)
                 .item("RAY", 1)
                 .defaultValue(PropValue::ofEnum(0))
                 .access(PropAccess::NotRemembered))
      .input(PropertyDef::floatProp("target")
                 .defaultValue(PropValue::ofFloat(-1))
                 .description("A target thickness: thinFaces, and refinement where a sample straddles it; off when "
                              "negative")
                 .access(PropAccess::NotRemembered))
      .input(PropertyDef::intProp("targetSamples").defaultValue(PropValue::ofInt(10000)).access(PropAccess::NotRemembered))
      .input(PropertyDef::intProp("maxSamples")
                 .defaultValue(PropValue::ofInt(0))
                 .description("Refinement stops before passing this; 0: four times targetSamples")
                 .access(PropAccess::NotRemembered))
      .input(PropertyDef::boolProp("cornersAsZero").defaultValue(PropValue::ofBool(false)).access(PropAccess::NotRemembered))
      .input(PropertyDef::floatProp("cornerAngle")
                 .defaultValue(PropValue::ofFloat(120))
                 .description("Degrees: a sample whose ball's contact is at a wider angle is a wall, else a corner")
                 .access(PropAccess::NotRemembered))
      .input(PropertyDef::boolProp("samples").defaultValue(PropValue::ofBool(false)).access(PropAccess::NotRemembered))
      .output(PropertyDef::floatProp("min"))
      .output(PropertyDef::floatProp("minHigh"))
      .output(PropertyDef::vecProp("minPoint", 3))
      .output(PropertyDef::vecProp("minOpposite", 3))
      .output(PropertyDef::pointerProp("minFace", coredcc::StructId::of(kFaceStruct)).access(PropAccess::Optional))
      .output(PropertyDef::floatProp("max"))
      .output(PropertyDef::floatProp("maxHigh"))
      .output(PropertyDef::vecProp("maxPoint", 3))
      .output(PropertyDef::vecProp("ballCentre", 3))
      .output(PropertyDef::floatProp("ballDiameter"))
      .output(PropertyDef::listProp(
          "thinFaces", PropertyDef::pointerProp("face", coredcc::StructId::of(kFaceStruct)).access(PropAccess::Optional)))
      .output(PropertyDef::listProp(
          "sampleList", PropertyDef::structProp("sample", {PropertyDef::intProp("face"), PropertyDef::vecProp("position", 3),
                                                           PropertyDef::floatProp("low"), PropertyDef::floatProp("high"),
                                                           PropertyDef::boolProp("wall")})))
      .output(PropertyDef::intProp("sampleCount"))
      .output(PropertyDef::intProp("unconverged"))
      .output(PropertyDef::floatProp("spacing"))
      .output(PropertyDef::boolProp("gapKnown"));
  CDCC_TRY(coredcc::addNativeCommand<ComplexThickness>(rt, std::move(def)).status());

  coredcc::CommandDef at(kComplexThicknessAtCommand);
  at.uiName("Wall Thickness at a Point")
      .description("Measures the wall thickness of a solid at the boundary point nearest a world point, by the "
                   "largest ball that touches it. Changes nothing")
      .flags(coredcc::CommandFlags::NoUndo);
  solid_inputs(at);
  at.input(PropertyDef::vecProp("point", 3).access(PropAccess::NotRemembered))
      .output(PropertyDef::floatProp("diameterLow"))
      .output(PropertyDef::floatProp("diameterHigh"))
      .output(PropertyDef::vecProp("point", 3))
      .output(PropertyDef::vecProp("centre", 3))
      .output(PropertyDef::vecProp("opposite", 3))
      .output(PropertyDef::pointerProp("oppositeFace", coredcc::StructId::of(kFaceStruct)).access(PropAccess::Optional))
      .output(PropertyDef::enumProp("class").item("WALL", 0).item("CORNER", 1))
      .output(PropertyDef::boolProp("converged"))
      .output(PropertyDef::boolProp("moved"));
  return coredcc::addNativeCommand<ComplexThicknessAt>(rt, std::move(at)).status();
}

} // namespace ubertopo::dcc
