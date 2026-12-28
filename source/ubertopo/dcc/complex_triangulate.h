#pragma once

/** \file
 * `ubertopo.complex.triangulate`: splits faces into triangles, which can't
 * bend (plan 2026-12-27-bent-faces, stage 2), so that their corners can then be
 * moved anywhere. The operator is ops/triangulate.h; this command only reads
 * and checks the inputs and calls it. `ubertopo.complex.setPositions` with
 * `split` splits and moves in one call (complex_positions.h).
 *
 * Inputs, none of them remembered between runs:
 * - `block`, the complex;
 * - `keys` or `ids`, the faces (complex_elements.h). Without either: every
 *   face. An empty list is refused;
 * - `expectVersion`, optional: refused unless the complex is at that version.
 *
 * Outputs:
 * - `faceIds`: the new triangles, and `sourceIds`: the face each came from,
 *   16 bytes an id, parallel. Triangles in the input are left alone and aren't
 *   listed, so both are empty when there was nothing to split;
 * - `version`, the complex's version after it.
 *
 * All or nothing, and one undo step. When all the faces are triangles, nothing
 * changes: the call succeeds, adds no undo step, and what could be redone still
 * can be. A refusal names the face that can't be split.
 */

#include "ubertopo/dcc/complex_ops.h"
#include "ubertopo/ops/triangulate.h"

#include <span>
#include <vector>

namespace ubertopo::dcc {

inline constexpr const char *kComplexTriangulateCommand = "ubertopo.complex.triangulate";

namespace ops_detail {

/** Runs @p fn, which splits faces into @p r, as one transaction, then rebuilds
 * the regions if it split any. The Status of a refusal names a face by the key
 * it had before the split. */
template <geom::CoordType C, typename F>
coredcc::Status run_split(EditSession<C> &s, const char *who, std::string_view label, const ops::TriangulateResult &r,
                          F &&fn)
{
  s.on_commit();
  const coredcc::Status st = s.txn(label, fn);
  if (!st.ok()) {
    topo::EditReport rep = s.editor().report();
    if (!r.issue.ok() || rep.code != topo::EditCode::Invalid) {
      return issue_status(who, r.issue, st);
    }
    ops::name_sources(rep, r); /* the validation's, at the session's commit */
    return edit_status_at(who, rep.code, rep, s.complex());
  }
  if (r.face_ids.size() && s.complex().regions_dirty) {
    CDCC_TRY(s.rebuild_regions());
  }
  return coredcc::Status();
}

/** Sets the outputs `faceIds` and `sourceIds`. */
inline coredcc::Status set_split_outputs(coredcc::PropertyBag &out, const ops::TriangulateResult &r)
{
  using Ids = std::span<const ident::PersistentId>;
  coredcc::Result<coredcc::PropValue> faces = ids_value(Ids(r.face_ids.data(), r.face_ids.size()));
  CDCC_TRY(faces.status());
  CDCC_TRY(out.set("faceIds", std::move(faces).value()));
  coredcc::Result<coredcc::PropValue> sources = ids_value(Ids(r.source_ids.data(), r.source_ids.size()));
  CDCC_TRY(sources.status());
  return out.set("sourceIds", std::move(sources).value());
}

/** Declares them. */
inline void add_split_outputs(coredcc::CommandDef &def)
{
  using coredcc::PropertyDef;
  def.output(PropertyDef::bytesProp("faceIds").description("The new triangles, in the order of sourceIds"))
      .output(PropertyDef::bytesProp("sourceIds").description("The face that each new triangle came from"));
}

} // namespace ops_detail

template <geom::CoordType C> struct ComplexTriangulate : EditCommand<C, ComplexTriangulate<C>> {
  using Base = EditCommand<C, ComplexTriangulate<C>>;
  static constexpr const char *kLabel = kComplexTriangulateCommand;

  coredcc::Result<coredcc::BlockHandle> target(coredcc::Context &ctx) const
  {
    return Base::block_input(ctx);
  }

  /** The inputs' own refusals, so that they cost no exec; the operator's are its own. */
  coredcc::Status canRun(coredcc::Context &ctx) const
  {
    CDCC_TRY(Base::canRun(ctx));
    std::vector<topo::FaceRef> faces;
    return read(ctx, faces);
  }

  coredcc::Status edit(EditSession<C> &s, coredcc::Context &ctx)
  {
    std::vector<topo::FaceRef> faces;
    CDCC_TRY(read(ctx, faces));
    ops::TriangulateResult r;
    CDCC_TRY(ops_detail::run_split(s, kLabel, "triangulate", r, [&](topo::Editor<C> &ed) {
      return ops::triangulate<C>(ed, std::span<const topo::FaceRef>(faces.data(), faces.size()), r);
    }));
    ctx.setChangedNothing(s.changed_nothing());
    CDCC_TRY(ops_detail::set_split_outputs(*ctx.outputs(), r));
    return ctx.outputs()->set("version", coredcc::PropValue::ofInt(int64_t(s.complex().version())));
  }

  static coredcc::lbt::Struct<ComplexTriangulate> *defineBindings()
  {
    auto *st =
        new coredcc::lbt::Struct<ComplexTriangulate>("ubertopo::dcc::ComplexTriangulate", sizeof(ComplexTriangulate));
    UBERTOPO_BIND_EDIT_COMMAND(st);
    return st;
  }

private:
  coredcc::Status read(coredcc::Context &ctx, std::vector<topo::FaceRef> &faces) const
  {
    const coredcc::PropertyBag &in = *ctx.inputs();
    const ComplexBlock<C> &b = *complex_block<C>(*ctx.library(), *target(ctx));
    CDCC_TRY(check_version(kLabel, in, b.complex().version()));
    const coredcc::PropValue *keys = in.get("keys"), *ids = in.get("ids");
    if ((!keys || keys->isUndefined()) && (!ids || ids->isUndefined())) {
      b.complex().faces.for_each_live([&](uint32_t f) { faces.push_back(topo::FaceRef(f)); });
      return coredcc::Status();
    }
    const coredcc::Result<std::vector<uint32_t>> rows = read_elements(kLabel, in, b, topo::Grp::Faces);
    CDCC_TRY(rows.status());
    if (rows->empty()) {
      return this->error(coredcc::StatusCode::InvalidArgument,
                         "no faces given: leave out keys and ids to split every face");
    }
    for (const uint32_t f : *rows) {
      faces.push_back(topo::FaceRef(f));
    }
    return coredcc::Status();
  }
};

/** Registers `ubertopo.complex.triangulate`. */
template <geom::CoordType C> coredcc::Status register_complex_triangulate(coredcc::Runtime &rt)
{
  using coredcc::PropAccess;
  using coredcc::PropertyDef;
  coredcc::CommandDef def(kComplexTriangulateCommand);
  def.uiName("Triangulate")
      .description("Splits faces into triangles, so that their corners can then be moved anywhere: a triangle can't "
                   "bend. Without keys or ids it splits every face. Triangles are left alone. Vertices and edges keep "
                   "their keys, and materials and UVs are kept. A split face's key is gone: sourceIds leads from it to "
                   "faceIds. The two sides of a plate are split the same way.")
      .input(PropertyDef::pointerProp("block", coredcc::StructId()).access(PropAccess::NotRemembered));
  add_element_inputs(def);
  add_version_input(def);
  ops_detail::add_split_outputs(def);
  def.output(PropertyDef::intProp("version"));
  return coredcc::addNativeCommand<ComplexTriangulate<C>>(rt, std::move(def)).status();
}

} // namespace ubertopo::dcc
