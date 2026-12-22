#pragma once

/** \file
 * `ubertopo.complex.unwrap`: unwraps a complex into a named UV layout (plan
 * 2026-12-20-uv-commands; uv/api.h).
 *
 * - A layout that doesn't exist is made. The scope is every live face.
 * - One undo step: the command owns the transaction that adds a new layout's
 *   columns and those uv::unwrap commits (UnwrapReport::txns).
 * - Faces that end without a place (excluded, or in a chart packing couldn't
 *   place) are left without UVs, so no old or unpacked UVs lie over the
 *   placed charts (UnwrapOptions::clear_unplaced).
 * - canRun refuses what can be known before charting, so that a refusal costs
 *   no redo history. TooLarge is found later, and is taken back.
 * - A block with no active UV set gets the layout as its active one, through
 *   `core.attribute.setActive` as a sub-command, so the same undo takes it
 *   back (plan 2026-12-22-unwrap-active-uv-set). A name already set stays, even
 *   one no layout has. Skipped where the name can't be kept: a host without
 *   coredcc's active attributes, or a block whose names this build can't read.
 */

#include "ubertopo/dcc/edit_command.h"
#include "ubertopo/uv/api.h"
#include "ubertopo/uv/layout.h"

#include "coredcc/lib/attachment.h"
#include "coredcc/scene/active_attributes.h"

#include <cmath>
#include <string>
#include <string_view>

namespace ubertopo::dcc {

inline constexpr const char *kComplexUnwrapCommand = "ubertopo.complex.unwrap";

namespace unwrap_detail {

inline constexpr double kMinAngle = 3.14159265358979323846 / 180;
inline constexpr double kMaxAngle = 3.14159265358979323846 / 2;
inline constexpr double kMaxDensity = 1e6; /* texels per unit */
inline constexpr double kMaxPadding = 256; /* texels */

/** The options the inputs give. The layout's name points into @p in. */
inline uv::UnwrapOptions options(const coredcc::PropertyBag &in)
{
  uv::UnwrapOptions o;
  o.layout = in.get("layout")->asString();
  o.charting.mode = uv::ChartingMode(in.get("charting")->asEnum());
  o.charting.charting.max_angle = in.get("maxAngle")->asFloat();
  o.include_apertures = in.get("includeApertures")->asBool();
  o.pack.mode = uv::PackMode(in.get("pack")->asEnum());
  o.pack.pages = uv::PageKind(in.get("pageLayout")->asEnum());
  o.pack.density = in.get("density")->asFloat();
  o.pack.density_mode = o.pack.density > 0 ? uv::DensityMode::Fixed : uv::DensityMode::Fit;
  o.pack.resolution = uint32_t(in.get("resolution")->asInt());
  o.pack.padding = in.get("padding")->asFloat();
  o.pack.max_pages = uint32_t(in.get("maxPages")->asInt());
  o.clear_unplaced = true;
  return o;
}

/** Whether the unwrap should make its layout block @p h's active UV set: the
 * block has none, and can keep one. */
inline bool should_activate(coredcc::Context &ctx, coredcc::BlockHandle h)
{
  const coredcc::TypeId type = coredcc::TypeId::of(coredcc::kActiveAttributesType);
  if (!ctx.runtime().ext<coredcc::AttachmentTypeRegistry>().find(type)) {
    return false; /* no scene types: no block has active names */
  }
  const coredcc::Library &lib = *ctx.library();
  if (lib.hasAttachment(h, type) && !lib.attachment(h, type)) {
    return false; /* unread names: setActive would refuse them, and they are kept */
  }
  return coredcc::activeAttribute(lib, h, coredcc::GeometryRole::Uv).empty();
}

} // namespace unwrap_detail

struct ComplexUnwrap : EditCommand<double, ComplexUnwrap> {
  using Base = EditCommand<double, ComplexUnwrap>;
  static constexpr const char *kLabel = "ubertopo.complex.unwrap";

  coredcc::Result<coredcc::BlockHandle> target(coredcc::Context &ctx) const
  {
    return block_input(ctx);
  }

  coredcc::Status canRun(coredcc::Context &ctx) const
  {
    using coredcc::StatusCode;
    CDCC_TRY(Base::canRun(ctx));
    const topo::Complex<double> &k = complex_block<double>(*ctx.library(), *target(ctx))->complex();
    const uv::UnwrapOptions o = unwrap_detail::options(*ctx.inputs());
    if (o.layout.empty()) {
      return error(StatusCode::InvalidArgument, "layout: no name given");
    }
    if (o.layout.find('\0') != std::string_view::npos) {
      return error(StatusCode::InvalidArgument, "layout: a name can't hold a NUL");
    }
    if (o.pack.mode != uv::PackMode::None) {
      const int64_t pad = int64_t(std::ceil(o.pack.padding_texels()));
      if (int64_t(o.pack.resolution) - 2 * ((pad + 1) / 2) < 1) {
        return error(StatusCode::InvalidArgument, "padding: leaves no room on a page of this resolution");
      }
    }
    if (k.frozen()) {
      return error(StatusCode::FailedPrecondition, "the complex is frozen");
    }
    if (k.faces.live_count() == 0) {
      return error(StatusCode::FailedPrecondition, "the complex has no faces");
    }
    if (!uv::layout_columns_ok(k, o.layout)) {
      return error(StatusCode::FailedPrecondition, "layout: the complex has a column of another kind under its name");
    }
    return coredcc::Status();
  }

  coredcc::Status edit(EditSession<double> &s, coredcc::Context &ctx)
  {
    const uv::UnwrapOptions o = unwrap_detail::options(*ctx.inputs());
    const bool created = !uv::has_layout(s.complex(), o.layout);
    if (created) {
      /* with the unwrap's own columns, so that there is one barrier */
      uv::LayoutColumns which = uv::unwrap_columns(o);
      which.coord = which.seam = which.pin = true;
      uint64_t id = 0;
      if (const topo::EditCode c = uv::ensure_columns(s.editor(), o.layout, which, &id); c != topo::EditCode::Ok) {
        return edit_status(kLabel, c, s.editor().report());
      }
      s.adopt(id);
    }
    uv::UnwrapReport rep;
    const uv::UnwrapCode c = uv::unwrap(s.editor(), o, rep);
    if (c == uv::UnwrapCode::EditRefused) {
      return edit_status(kLabel, rep.edit.code, rep.edit);
    }
    if (c != uv::UnwrapCode::Ok) {
      return error(coredcc::StatusCode::FailedPrecondition, uv::unwrap_code_name(c));
    }
    for (const uint64_t id : rep.txns) {
      s.adopt(id);
    }
    const bool activate = unwrap_detail::should_activate(ctx, *target(ctx));
    if (activate) {
      const coredcc::CommandDef *def =
          ctx.runtime().ext<coredcc::CommandRegistry>().find(coredcc::kSetActiveAttributeCommand);
      if (!def) {
        return error(coredcc::StatusCode::FailedPrecondition, "core.attribute.setActive isn't registered");
      }
      coredcc::PropertyBag in = def->newInputs();
      CDCC_TRY(in.set("block", *ctx.inputs()->get("block")));
      CDCC_TRY(in.set("set", coredcc::PropValue::ofString(o.layout))); /* the role is UV when omitted */
      CDCC_TRY(ctx.executor()->runSub(ctx, *def, std::move(in)).status());
    }
    CDCC_TRY(ctx.outputs()->set("madeActive", coredcc::PropValue::ofBool(activate)));
    return write_outputs(*ctx.outputs(), rep, created);
  }

  static coredcc::lbt::Struct<ComplexUnwrap> *defineBindings()
  {
    auto *st = new coredcc::lbt::Struct<ComplexUnwrap>("ubertopo::dcc::ComplexUnwrap", sizeof(ComplexUnwrap));
    UBERTOPO_BIND_EDIT_COMMAND(st);
    return st;
  }

private:
  static coredcc::Status write_outputs(coredcc::PropertyBag &out, const uv::UnwrapReport &rep, bool created)
  {
    using coredcc::PropValue;
    const int64_t excluded = int64_t(rep.excluded.size());
    CDCC_TRY(out.set("created", PropValue::ofBool(created)));
    CDCC_TRY(out.set("charts", PropValue::ofInt(rep.charts)));
    CDCC_TRY(out.set("faces", PropValue::ofInt(int64_t(rep.faces_written) - excluded)));
    CDCC_TRY(out.set("excluded", PropValue::ofInt(excluded)));
    CDCC_TRY(out.set("failed", PropValue::ofInt(rep.seam.failed)));
    CDCC_TRY(out.set("unplaced", PropValue::ofInt(int64_t(rep.pack.overflow) + rep.pack.zero_area)));
    CDCC_TRY(out.set("shrunk", PropValue::ofInt(rep.pack.shrunk)));
    CDCC_TRY(out.set("pageCount", PropValue::ofInt(int64_t(rep.pack.page.size()))));
    return out.set("texelDensity", PropValue::ofFloat(rep.pack.placed ? rep.pack.density : 0.0));
  }
};

/** Registers `ubertopo.complex.unwrap`, and coredcc's `core.attribute.setActive`,
 * which a host need not have registered. */
inline coredcc::Status register_complex_unwrap(coredcc::Runtime &rt)
{
  using coredcc::PropAccess;
  using coredcc::PropertyDef;
  using coredcc::PropValue;
  namespace ud = unwrap_detail;
  const uv::PackOptions pack;
  auto in = [](PropertyDef d) { return d.access(PropAccess::NotRemembered); };
  CDCC_TRY(coredcc::registerActiveAttributeCommands(rt));
  return coredcc::addNativeCommand<ComplexUnwrap>(
             rt,
             coredcc::CommandDef(kComplexUnwrapCommand)
                 .uiName("Unwrap UVs")
                 .description("Unwraps every face of a complex into a named UV layout, made if it is missing. AUTO "
                              "charting replaces the layout's seams; SEAMS keeps to them, and SEAMS_THEN_AUTO splits "
                              "their charts further. With density 0 the charts are scaled to fit maxPages pages (0: "
                              "one). Several PLAIN or LIGHTMAP pages all lie in 0 to 1. Faces that get no place are "
                              "left without UVs. A block with no active UV set gets this layout as its active one")
                 .input(in(PropertyDef::pointerProp("block", coredcc::StructId())))
                 .input(in(PropertyDef::stringProp("layout")))
                 .input(in(PropertyDef::enumProp("charting")
                               .item("SEAMS", int64_t(uv::ChartingMode::Seams))
                               .item("AUTO", int64_t(uv::ChartingMode::Auto))
                               .item("SEAMS_THEN_AUTO", int64_t(uv::ChartingMode::SeamsThenAuto))
                               .defaultValue(PropValue::ofEnum(int64_t(uv::ChartingMode::Auto)))))
                 .input(in(PropertyDef::floatProp("maxAngle")
                               .description("How far a face may turn from its chart's normal, in radians")
                               .range(ud::kMinAngle, ud::kMaxAngle)
                               .defaultValue(PropValue::ofFloat(uv::defaults::kChartMaxAngle))))
                 .input(in(PropertyDef::boolProp("includeApertures").defaultValue(PropValue::ofBool(false))))
                 .input(in(PropertyDef::enumProp("pack")
                               .item("NONE", int64_t(uv::PackMode::None))
                               .item("TEXTURE", int64_t(uv::PackMode::Texture))
                               .item("LIGHTMAP", int64_t(uv::PackMode::Lightmap))
                               .defaultValue(PropValue::ofEnum(int64_t(pack.mode)))))
                 .input(in(PropertyDef::enumProp("pageLayout")
                               .description("LIGHTMAP packing always uses PLAIN")
                               .item("UDIM", int64_t(uv::PageKind::Udim))
                               .item("PLAIN", int64_t(uv::PageKind::Plain))
                               .defaultValue(PropValue::ofEnum(int64_t(pack.pages)))))
                 .input(in(PropertyDef::floatProp("density")
                               .description("Texels per unit; 0 fits the charts to maxPages")
                               .range(0, ud::kMaxDensity)
                               .defaultValue(PropValue::ofFloat(0))))
                 .input(in(PropertyDef::intProp("resolution")
                               .description("Texels along a page's side")
                               .range(1, uv::kPackMaxResolution)
                               .defaultValue(PropValue::ofInt(pack.resolution))))
                 .input(in(PropertyDef::floatProp("padding")
                               .description("Texels between charts; negative takes the pack mode's default")
                               .range(-1, ud::kMaxPadding)
                               .defaultValue(PropValue::ofFloat(-1))))
                 .input(in(PropertyDef::intProp("maxPages")
                               .description("0: one page with density 0, else no limit")
                               .range(0, uv::kPackMaxPages)
                               .defaultValue(PropValue::ofInt(0))))
                 .output(PropertyDef::boolProp("created").description("Whether the layout was made"))
                 .output(PropertyDef::boolProp("madeActive").description("Whether the layout became the active UV set"))
                 .output(PropertyDef::intProp("charts"))
                 .output(PropertyDef::intProp("faces").description("Faces in a chart"))
                 .output(PropertyDef::intProp("excluded").description("Faces in no chart"))
                 .output(PropertyDef::intProp("failed").description("Pieces no method gave an acceptable layout"))
                 .output(PropertyDef::intProp("unplaced").description("Charts packing couldn't place"))
                 .output(PropertyDef::intProp("shrunk").description("Charts too large for a page at the density"))
                 .output(PropertyDef::intProp("pageCount"))
                 .output(PropertyDef::floatProp("texelDensity").description("Texels per unit; 0 if nothing was placed")))
      .status();
}

} // namespace ubertopo::dcc
