#pragma once

/** \file
 * `ubertopo.complex.chamferCorners`: the shapes that each corner of a chamfer can have, and how far the edges can be
 * chamfered (docs/plans/2026-12-30-chamfers/stage-4.md). It only plans the chamfer (ops/chamfer/chamfer_corners.h).
 *
 * - Read-only: NoUndo. It takes the inputs of ubertopo.complex.chamfer, and one more.
 * - It refuses what that command refuses before it edits, with the same status and text. Distances that are too long are the
 *   exception: then `scale` is below 1 and `tooLongKey` names the edge.
 * - What only the edit can find out isn't known here. This command's description lists it.
 */

#include "ubertopo/dcc/chamfer_inputs.h"
#include "ubertopo/dcc/complex_columns.h"
#include "ubertopo/ops/chamfer/chamfer_corners.h"

#include <bit>
#include <cmath>
#include <cstdint>
#include <set>
#include <string>
#include <vector>

namespace ubertopo::dcc {

inline constexpr const char *kComplexChamferCornersCommand = "ubertopo.complex.chamferCorners";

template <geom::CoordType C> struct ComplexChamferCorners {
  static constexpr const char *kLabel = kComplexChamferCornersCommand;

  coredcc::Status canRun(coredcc::Context &ctx) const
  {
    const coredcc::Result<const ComplexBlock<C> *> b = columns_detail::read_block<C>(kLabel, ctx);
    CDCC_TRY(b.status());
    ChamferInputs<C> in;
    return in.read(kLabel, *ctx.inputs(), **b);
  }

  coredcc::Status exec(coredcc::Context &ctx)
  {
    const coredcc::Result<const ComplexBlock<C> *> block = columns_detail::read_block<C>(kLabel, ctx);
    CDCC_TRY(block.status());
    const ComplexBlock<C> &b = **block;
    ChamferInputs<C> in;
    CDCC_TRY(in.read(kLabel, *ctx.inputs(), b));
    ops::ChamferCorners r;
    if (ops::chamfer_corners<C>(b.editor(), in.input(), r) != topo::EditCode::Ok) {
      return chamfer_detail::refusal(kLabel, r.refused);
    }
    std::set<ident::PersistentId> wanted;
    CDCC_TRY(read_wanted(*ctx.inputs(), r, wanted));
    return write(*ctx.outputs(), b, r, wanted);
  }
  UBERTOPO_COLUMN_READER_SLOTS(ComplexChamferCorners)

private:
  using PropValue = coredcc::PropValue;
  using Field = PropValue::Field;

  /** The vertices of the input vertexKeys. Each has to be a corner. */
  static coredcc::Status read_wanted(const coredcc::PropertyBag &in,
                                     const ops::ChamferCorners &r,
                                     std::set<ident::PersistentId> &out)
  {
    const PropValue *keys = in.get("vertexKeys");
    if (!keys || keys->isUndefined()) {
      return coredcc::Status();
    }
    std::set<ident::PersistentId> corners;
    for (const ops::ChamferCorners::Corner &c : r.corners) {
      corners.insert(c.vertex);
    }
    std::string wrong;
    keys->listEach([&](size_t i, const PropValue &item) {
      const std::string key = item.asString().c_str(), place = "vertexKeys[" + std::to_string(i) + "]";
      ident::PersistentId id;
      if (!parse_id_key(key.c_str(), &id)) {
        wrong = place + " isn't a key: a key is 32 lowercase hex digits";
      }
      else if (!corners.count(id)) {
        wrong = place + ": no edge that is to be chamfered ends at a vertex with the key " + key;
      }
      out.insert(id);
      return wrong.empty();
    });
    return wrong.empty() ? coredcc::Status() :
                           elements_detail::refused(kLabel, coredcc::StatusCode::InvalidArgument, wrong);
  }

  static coredcc::Result<PropValue> option_value(const ops::ChamferCorners::Option &o, const litestl::math::double3 &vertex)
  {
    litestl::util::Vector<Field> out;
    const bool fits = o.misfit == ops::CornerMisfit::None;
    out.append({"style", PropValue::ofEnum(int64_t(o.style))});
    if (o.style == ops::ChamferCornerStyle::Point) {
      coredcc::Result<PropValue> way = PropValue::makeBytes(chamfer_detail::way_bytes(o.way.name));
      CDCC_TRY(way.status());
      out.append({"way", std::move(way).value()});
    }
    out.append({"fits", PropValue::ofBool(fits)});
    out.append({"why", PropValue::ofEnum(int64_t(o.misfit))});
    std::vector<uint8_t> lines;
    lines.reserve(48 * o.way.new_edges.size());
    for (const ops::CornerWay::Edge &e : o.way.new_edges) {
      for (const uint32_t p : {e.a, e.b}) {
        for (int axis = 0; axis < 3; axis++) {
          const uint64_t bits = std::bit_cast<uint64_t>(vertex[axis] + o.way.points[p].at[axis]);
          for (int i = 0; i < 8; i++) {
            lines.push_back(uint8_t(bits >> (8 * i)));
          }
        }
      }
    }
    coredcc::Result<PropValue> segments = PropValue::makeBytes(lines);
    CDCC_TRY(segments.status());
    out.append({"segments", std::move(segments).value()});
    out.append({"endFace", PropValue::ofBool(o.way.end.size() != 0)});
    return PropValue::ofStruct(std::move(out));
  }

  static coredcc::Result<PropValue> corner_value(const ComplexBlock<C> &b, const ops::ChamferCorners::Corner &c)
  {
    const topo::Complex<C> &k = b.complex();
    const litestl::math::double3 at =
        geom::to_double3<C>(k.pos(topo::VertRef(b.editor().find_id(topo::Grp::Verts, c.vertex).row)));
    litestl::util::Vector<PropValue> faces, options;
    for (const ident::PersistentId &f : c.faces) {
      faces.append(PropValue::ofString(id_key(f)));
    }
    for (const ops::ChamferCorners::Option &o : c.options) {
      coredcc::Result<PropValue> v = option_value(o, at);
      CDCC_TRY(v.status());
      options.append(std::move(v).value());
    }
    litestl::util::Vector<Field> out;
    out.append({"key", PropValue::ofString(id_key(c.vertex))});
    out.append({"faceKeys", PropValue::ofList(std::move(faces))});
    out.append({"options", PropValue::ofList(std::move(options))});
    out.append({"choice", PropValue::ofInt(c.chosen)});
    out.append({"fellBack", PropValue::ofBool(c.fell_back)});
    out.append({"why", PropValue::ofEnum(int64_t(c.why))});
    return PropValue::ofStruct(std::move(out));
  }

  /* @p wanted: only these vertices. Empty: all. */
  static coredcc::Status write(coredcc::PropertyBag &out,
                               const ComplexBlock<C> &b,
                               const ops::ChamferCorners &r,
                               const std::set<ident::PersistentId> &wanted)
  {
    litestl::util::Vector<PropValue> corners;
    for (const ops::ChamferCorners::Corner &c : r.corners) {
      if (wanted.empty() || wanted.count(c.vertex)) {
        coredcc::Result<PropValue> v = corner_value(b, c);
        CDCC_TRY(v.status());
        corners.append(std::move(v).value());
      }
    }
    CDCC_TRY(out.set("corners", PropValue::ofList(std::move(corners))));
    if (std::isfinite(r.scale)) {
      CDCC_TRY(out.set("scale", PropValue::ofFloat(r.scale)));
    }
    if (r.too_long != ident::kNoId) {
      CDCC_TRY(out.set("tooLongKey", PropValue::ofString(id_key(r.too_long))));
    }
    return out.set("version", PropValue::ofInt(int64_t(b.complex().version())));
  }
};

/** Registers `ubertopo.complex.chamferCorners`. */
template <geom::CoordType C> coredcc::Status register_complex_chamfer_corners(coredcc::Runtime &rt)
{
  using coredcc::PropAccess;
  using coredcc::PropertyDef;
  using namespace chamfer_detail;
  const auto key = [](const char *name, const char *what) { return PropertyDef::stringProp(name).description(what); };
  const auto yes_no = [](const char *name, const char *what) { return PropertyDef::boolProp(name).description(what); };
  coredcc::CommandDef def(kComplexChamferCornersCommand);
  def.uiName("Chamfer Corners")
      .description("Lists the shapes that each corner of a chamfer can have, for a tool that lets the user choose. Give it the "
                   "inputs of ubertopo.complex.chamfer. To choose a shape, give that command an entry in corners with the "
                   "vertex's key and the option's style and way. Changes nothing. Distances that are too long aren't an error "
                   "here: then scale is 1 or less, and the corners are only as they would be if the edges were longer, so ask "
                   "again with the distances times a little less than scale. Some problems are only found by the chamfer "
                   "itself: faces that cross "
                   "away from the corners, a mesh too far from its origin to tell what is solid, and keys that are taken")
      .flags(coredcc::CommandFlags::NoUndo)
      .input(PropertyDef::pointerProp("block", coredcc::StructId())
                 .access(PropAccess::NotRemembered)
                 .description("The complex"));
  add_chamfer_inputs(def);
  def.input(PropertyDef::listProp("vertexKeys", PropertyDef::stringProp("item"))
                .access(PropAccess::Optional)
                .access(PropAccess::NotRemembered)
                .description("List only the corners at these vertices, ends of the edges. What is possible there still "
                             "depends on all edges. Empty or left out: all corners"));
  const PropertyDef option = PropertyDef::structProp(
      "option",
      {style_items(PropertyDef::enumProp("style"), false).description("The style to give ubertopo.complex.chamfer"),
       PropertyDef::bytesProp("way")
           .access(PropAccess::Optional)
           .description("For POINT: the way to give with it. It stays right for other distances as long as it is possible"),
       yes_no("fits", "Whether it can be chosen. FLAT and SQUARE are also listed if they don't fit"),
       misfit_items(PropertyDef::enumProp("why")).description("Why it doesn't fit"),
       PropertyDef::bytesProp("segments")
           .description("The new edges at the corner, to draw them: 6 little-endian doubles for each, the coordinates of its "
                        "two ends. Empty if it doesn't fit"),
       yes_no("endFace", "A small face closes the end of a chamfer here")});
  def.output(
      PropertyDef::listProp(
          "corners",
          PropertyDef::structProp(
              "corner",
              {key("key", "The vertex"),
               PropertyDef::listProp("faceKeys", PropertyDef::stringProp("item"))
                   .description("The faces around the corner, in their order. They tell corners at the same vertex apart"),
               PropertyDef::listProp("options", option)
                   .description("The shapes it can have: the ways of POINT, the best first, then FLAT, then SQUARE. Only POINT "
                                "if one chamfer ends here, or if the vertex is in the middle of a straight edge"),
               PropertyDef::intProp("choice").description("The option that the chamfer would make now, counted from 0"),
               yes_no("fellBack", "That isn't what was asked for, but POINT with its best way"),
               misfit_items(PropertyDef::enumProp("why"))
                   .description("Why the style didn't fit. NONE together with fellBack: the way that was asked for isn't "
                                "possible")}))
          .description("The ends of the edges. A vertex is listed once for each group of faces there that only touch each other "
                       "at the vertex. A chosen style counts for all groups at the vertex. A chosen way goes to the group whose "
                       "faces it names, and the others then get POINT with their best way"));
  def.output(PropertyDef::floatProp("scale")
                 .access(PropAccess::Optional)
                 .description("The edges are long enough for the distances times anything less than this. Left out if no edge "
                              "gets shorter"))
      .output(PropertyDef::stringProp("tooLongKey")
                  .access(PropAccess::Optional)
                  .description("If scale is below 1: the edge that isn't long enough"))
      .output(PropertyDef::intProp("version").description("The complex's version"));
  return coredcc::addNativeCommand<ComplexChamferCorners<C>>(rt, std::move(def)).status();
}

} // namespace ubertopo::dcc
