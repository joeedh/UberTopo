#pragma once

/** \file
 * Commands on a complex's named UV layouts (plan 2026-12-21-uv-layout-commands):
 *
 * - `ubertopo.complex.listLayouts`: their names, and the active one;
 * - `ubertopo.complex.deleteLayout`;
 * - `ubertopo.complex.renameLayout`.
 *
 * A delete or rename is one undo step over every column of the layout. If the
 * layout is the block's active UV set, the active name follows, through
 * `core.attribute.setActive` as a sub-command, so the same undo takes it back.
 * Everything that can be refused is refused in canRun, which costs no redo
 * history.
 */

#include "ubertopo/dcc/edit_command.h"
#include "ubertopo/uv/layout.h"

#include "coredcc/scene/active_attributes.h"

#include <string>
#include <string_view>
#include <vector>

namespace ubertopo::dcc {

inline constexpr const char *kComplexListLayoutsCommand = "ubertopo.complex.listLayouts";
inline constexpr const char *kComplexDeleteLayoutCommand = "ubertopo.complex.deleteLayout";
inline constexpr const char *kComplexRenameLayoutCommand = "ubertopo.complex.renameLayout";

namespace layouts_detail {

inline coredcc::Status error(const char *who, coredcc::StatusCode code, const char *what)
{
  return coredcc::Status::error(code, (std::string(who) + ": " + what).c_str());
}

/** A name given as input @p input. */
inline coredcc::Status check_name(const char *who, const char *input, std::string_view name)
{
  if (name.empty()) {
    return error(who, coredcc::StatusCode::InvalidArgument, (std::string(input) + ": no name given").c_str());
  }
  if (name.find('\0') != std::string_view::npos) {
    return error(who, coredcc::StatusCode::InvalidArgument, (std::string(input) + ": a name can't hold a NUL").c_str());
  }
  return coredcc::Status();
}

/** `layout` names a layout of @p b, which can be written, and takes @p edits. */
inline coredcc::Status check_layout(const char *who,
                                    const ComplexBlock<double> &b,
                                    std::string_view layout,
                                    const std::vector<topo::ColumnEdit> &edits)
{
  using coredcc::StatusCode;
  if (!uv::has_layout(b.complex(), layout)) {
    return error(who, StatusCode::NotFound, "layout: the complex has no layout of that name");
  }
  if (b.complex().frozen()) {
    return error(who, StatusCode::FailedPrecondition, "the complex is frozen");
  }
  const char *why = nullptr;
  if (b.editor().check_columns(edits, &why) != topo::EditCode::Ok) {
    return error(who, StatusCode::FailedPrecondition, why);
  }
  return coredcc::Status();
}

inline bool is_active(const coredcc::Library &lib, coredcc::BlockHandle h, std::string_view layout)
{
  return coredcc::activeAttribute(lib, h, coredcc::GeometryRole::Uv) == layout;
}

/** Makes the edits; then, if @p layout was the block's active UV set, @p now is. */
inline coredcc::Status run(EditSession<double> &s,
                           coredcc::Context &ctx,
                           coredcc::BlockHandle h,
                           std::string_view layout,
                           const std::vector<topo::ColumnEdit> &edits,
                           std::string_view now)
{
  const bool active = is_active(*ctx.library(), h, layout);
  CDCC_TRY(s.edit_columns(edits));
  if (active) {
    const coredcc::CommandDef *def =
        ctx.runtime().ext<coredcc::CommandRegistry>().find(coredcc::kSetActiveAttributeCommand);
    if (!def) {
      return error(s.who(), coredcc::StatusCode::FailedPrecondition, "core.attribute.setActive isn't registered");
    }
    coredcc::PropertyBag in = def->newInputs();
    CDCC_TRY(in.set("block", *ctx.inputs()->get("block")));
    CDCC_TRY(in.set("set", coredcc::PropValue::ofString(now))); /* the role is UV when omitted */
    CDCC_TRY(ctx.executor()->runSub(ctx, *def, std::move(in)).status());
  }
  return ctx.outputs()->set("wasActive", coredcc::PropValue::ofBool(active));
}

} // namespace layouts_detail

/** Changes nothing. Not an EditCommand, which could clear a journal. */
struct ComplexListLayouts {
  static constexpr const char *kLabel = "ubertopo.complex.listLayouts";

  static coredcc::Result<const ComplexBlock<double> *> block(coredcc::Context &ctx, coredcc::BlockHandle &h)
  {
    using coredcc::StatusCode;
    if (!ctx.library()) {
      return layouts_detail::error(kLabel, StatusCode::FailedPrecondition, "no library");
    }
    const coredcc::Result<coredcc::BlockHandle> r = EditCommand<double, ComplexListLayouts>::block_input(ctx);
    if (!r.ok()) {
      return r.status();
    }
    h = *r;
    const coredcc::Datablock *d = ctx.library()->get(h);
    if (!d || d->type() != complex_type<double>()) {
      return layouts_detail::error(kLabel, StatusCode::TypeMismatch, "the target isn't a complex block");
    }
    const ComplexBlock<double> *b = complex_block<double>(*ctx.library(), h);
    if (!b) {
      return layouts_detail::error(kLabel, StatusCode::FailedPrecondition, "the complex block isn't live");
    }
    return b;
  }
  coredcc::Status canRun(coredcc::Context &ctx) const
  {
    coredcc::BlockHandle h;
    return block(ctx, h).status();
  }
  coredcc::Status exec(coredcc::Context &ctx)
  {
    using coredcc::PropValue;
    coredcc::BlockHandle h;
    const coredcc::Result<const ComplexBlock<double> *> b = block(ctx, h);
    if (!b.ok()) {
      return b.status();
    }
    litestl::util::Vector<PropValue> names;
    int64_t unnameable = 0;
    std::string active;
    for (const litestl::util::string &n : uv::layouts((*b)->complex())) {
      const std::string_view name(n);
      if (name.find('\0') != std::string_view::npos) {
        unnameable++; /* a coredcc string can't hold it */
        continue;
      }
      names.append(PropValue::ofString(name));
      if (layouts_detail::is_active(*ctx.library(), h, name)) {
        active = name;
      }
    }
    CDCC_TRY(ctx.outputs()->set("layouts", PropValue::ofList(std::move(names))));
    CDCC_TRY(ctx.outputs()->set("active", PropValue::ofString(active)));
    return ctx.outputs()->set("unnameable", PropValue::ofInt(unnameable));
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

  static coredcc::lbt::Struct<ComplexListLayouts> *defineBindings()
  {
    auto *st = new coredcc::lbt::Struct<ComplexListLayouts>("ubertopo::dcc::ComplexListLayouts",
                                                            sizeof(ComplexListLayouts));
    BIND_STRUCT_METHOD(st, canRun, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, exec, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, undo, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, byteSize, MARGS());
    BIND_STRUCT_METHOD(st, discard, MARGS());
    return st;
  }
};

struct ComplexDeleteLayout : EditCommand<double, ComplexDeleteLayout> {
  using Base = EditCommand<double, ComplexDeleteLayout>;
  static constexpr const char *kLabel = "ubertopo.complex.deleteLayout";

  coredcc::Result<coredcc::BlockHandle> target(coredcc::Context &ctx) const
  {
    return block_input(ctx);
  }
  coredcc::Status canRun(coredcc::Context &ctx) const
  {
    CDCC_TRY(Base::canRun(ctx));
    const std::string_view layout = ctx.inputs()->get("layout")->asString();
    CDCC_TRY(layouts_detail::check_name(kLabel, "layout", layout));
    const ComplexBlock<double> &b = *complex_block<double>(*ctx.library(), *target(ctx));
    return layouts_detail::check_layout(kLabel, b, layout, uv::remove_edits(b.complex(), layout));
  }
  coredcc::Status edit(EditSession<double> &s, coredcc::Context &ctx)
  {
    const std::string_view layout = ctx.inputs()->get("layout")->asString();
    return layouts_detail::run(s, ctx, *target(ctx), layout, uv::remove_edits(s.complex(), layout), "");
  }

  static coredcc::lbt::Struct<ComplexDeleteLayout> *defineBindings()
  {
    auto *st = new coredcc::lbt::Struct<ComplexDeleteLayout>("ubertopo::dcc::ComplexDeleteLayout",
                                                             sizeof(ComplexDeleteLayout));
    UBERTOPO_BIND_EDIT_COMMAND(st);
    return st;
  }
};

struct ComplexRenameLayout : EditCommand<double, ComplexRenameLayout> {
  using Base = EditCommand<double, ComplexRenameLayout>;
  static constexpr const char *kLabel = "ubertopo.complex.renameLayout";

  coredcc::Result<coredcc::BlockHandle> target(coredcc::Context &ctx) const
  {
    return block_input(ctx);
  }
  coredcc::Status canRun(coredcc::Context &ctx) const
  {
    using coredcc::StatusCode;
    CDCC_TRY(Base::canRun(ctx));
    const std::string_view layout = ctx.inputs()->get("layout")->asString();
    const std::string_view name = ctx.inputs()->get("name")->asString();
    CDCC_TRY(layouts_detail::check_name(kLabel, "layout", layout));
    CDCC_TRY(layouts_detail::check_name(kLabel, "name", name));
    const ComplexBlock<double> &b = *complex_block<double>(*ctx.library(), *target(ctx));
    if (name == layout && uv::has_layout(b.complex(), layout)) {
      return error(StatusCode::InvalidArgument, "name: the layout has that name already");
    }
    /* any column under the name would become part of the renamed layout */
    if (!uv::remove_edits(b.complex(), name).empty() && name != layout) {
      return error(StatusCode::FailedPrecondition, "name: the complex has a layout, or columns, of that name");
    }
    return layouts_detail::check_layout(kLabel, b, layout, uv::rename_edits(b.complex(), layout, name));
  }
  coredcc::Status edit(EditSession<double> &s, coredcc::Context &ctx)
  {
    const std::string_view layout = ctx.inputs()->get("layout")->asString();
    const std::string_view name = ctx.inputs()->get("name")->asString();
    return layouts_detail::run(s, ctx, *target(ctx), layout, uv::rename_edits(s.complex(), layout, name), name);
  }

  static coredcc::lbt::Struct<ComplexRenameLayout> *defineBindings()
  {
    auto *st = new coredcc::lbt::Struct<ComplexRenameLayout>("ubertopo::dcc::ComplexRenameLayout",
                                                             sizeof(ComplexRenameLayout));
    UBERTOPO_BIND_EDIT_COMMAND(st);
    return st;
  }
};

/** Registers the three, and coredcc's `core.attribute.setActive`, which a host
 * need not have registered. */
inline coredcc::Status register_complex_layouts(coredcc::Runtime &rt)
{
  using coredcc::PropAccess;
  using coredcc::PropertyDef;
  CDCC_TRY(coredcc::registerActiveAttributeCommands(rt));
  const auto block = [] {
    return PropertyDef::pointerProp("block", coredcc::StructId()).access(PropAccess::NotRemembered);
  };
  const auto name = [](const char *n) { return PropertyDef::stringProp(n).access(PropAccess::NotRemembered); };
  CDCC_TRY(coredcc::addNativeCommand<ComplexListLayouts>(
               rt,
               coredcc::CommandDef(kComplexListLayoutsCommand)
                   .uiName("List UV Layouts")
                   .description("Gives the names of a complex's UV layouts, in byte order. Changes nothing")
                   .flags(coredcc::CommandFlags::NoUndo)
                   .input(block())
                   .output(PropertyDef::listProp("layouts", PropertyDef::stringProp("name")))
                   .output(PropertyDef::stringProp("active").description(
                       "The block's active UV set, if a layout has that name; else empty"))
                   .output(PropertyDef::intProp("unnameable")
                               .description("Layouts left out because their names hold a NUL")))
               .status());
  CDCC_TRY(coredcc::addNativeCommand<ComplexDeleteLayout>(
               rt,
               coredcc::CommandDef(kComplexDeleteLayoutCommand)
                   .uiName("Delete UV Layout")
                   .description("Removes a complex's UV layout, with its seams and pins. If it is the active UV "
                                "set, the block is left with none")
                   .input(block())
                   .input(name("layout"))
                   .output(PropertyDef::boolProp("wasActive")))
               .status());
  return coredcc::addNativeCommand<ComplexRenameLayout>(
             rt,
             coredcc::CommandDef(kComplexRenameLayoutCommand)
                 .uiName("Rename UV Layout")
                 .description("Renames a complex's UV layout. If it is the active UV set, it stays so under its new "
                              "name")
                 .input(block())
                 .input(name("layout"))
                 .input(name("name").description("The new name"))
                 .output(PropertyDef::boolProp("wasActive")))
      .status();
}

} // namespace ubertopo::dcc
