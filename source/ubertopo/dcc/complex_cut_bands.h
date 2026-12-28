#pragma once

/** \file
 * `ubertopo.complex.cutBands`: cuts a finished mesh into bands by parallel
 * cuts (plan 2026-12-27-mesh-bands), so that it can then be twisted or bent
 * with `ubertopo.complex.setPositions` and `split`. The operator is
 * ops/bands.h; this command only reads and checks the inputs and calls it.
 *
 * Inputs, none of them remembered between runs:
 * - `block`, the complex;
 * - `keys` or `ids`, the faces (complex_elements.h). Without either: every
 *   face. An empty list is refused;
 * - `along`, the direction in which the bands follow each other. Its length
 *   doesn't matter;
 * - `count`, the number of bands, and optionally `from` and `to`, where they
 *   begin and end. Without them: the ends of the faces;
 * - or `at`, the places of the cuts, in any order. Not with `count`;
 * - `expectVersion`, optional: refused unless the complex is at that version.
 *
 * Distances are measured along the direction from the mesh's origin, in the
 * mesh's own coordinates, as a vertex's `co` is: heights for the direction
 * (0, 0, 1). `ubertopo.complex.box` makes a box that starts at its origin, so
 * its places go from 0 to its size.
 *
 * Outputs:
 * - `cuts`, how many cuts met a face, and `reach`, the two ends of the faces
 *   along the direction;
 * - `faceIds`: the pieces, and `sourceIds`: the face each came from, 16 bytes
 *   an id, parallel. Faces that no cut crossed aren't listed;
 * - `vertIds`: the new corners;
 * - `version`, the complex's version after it.
 *
 * All or nothing, and one undo step. When no face has to be divided, as in the
 * same call again, nothing changes: the call succeeds with empty lists, adds no
 * undo step, and what could be redone still can be.
 */

#include "ubertopo/dcc/complex_triangulate.h"
#include "ubertopo/ops/bands.h"

#include <algorithm>
#include <cstdint>
#include <span>
#include <vector>

namespace ubertopo::dcc {

inline constexpr const char *kComplexCutBandsCommand = "ubertopo.complex.cutBands";

template <geom::CoordType C> struct ComplexCutBands : EditCommand<C, ComplexCutBands<C>> {
  using Base = EditCommand<C, ComplexCutBands<C>>;
  static constexpr const char *kLabel = kComplexCutBandsCommand;

  coredcc::Result<coredcc::BlockHandle> target(coredcc::Context &ctx) const
  {
    return Base::block_input(ctx);
  }

  /** The inputs' own refusals, so that they cost no exec; the operator's are its own. */
  coredcc::Status canRun(coredcc::Context &ctx) const
  {
    CDCC_TRY(Base::canRun(ctx));
    std::vector<topo::FaceRef> faces;
    ops::BandCuts cuts;
    return read(ctx, faces, cuts);
  }

  coredcc::Status edit(EditSession<C> &s, coredcc::Context &ctx)
  {
    using coredcc::PropValue;
    std::vector<topo::FaceRef> faces;
    ops::BandCuts cuts;
    CDCC_TRY(read(ctx, faces, cuts));
    ops::CutBandsResult r;
    const coredcc::Status st = ops_detail::run_split(s, kLabel, "cut bands", r.pieces, [&](topo::Editor<C> &ed) {
      return ops::cut_bands<C>(ed, std::span<const topo::FaceRef>(faces.data(), faces.size()), cuts, r);
    });
    if (!st.ok() && !r.message.empty()) {
      return this->error(coredcc::StatusCode::InvalidArgument, r.message.c_str());
    }
    if (!st.ok() && s.editor().report().code == topo::EditCode::RegionsFailed) {
      return this->error(coredcc::StatusCode::FailedPrecondition,
                         "after the cuts it can't be told which side of the mesh is solid. The mesh is too far from "
                         "its origin for its size: move its vertices closer to the origin first");
    }
    CDCC_TRY(st);
    ctx.setChangedNothing(s.changed_nothing());
    coredcc::PropertyBag &out = *ctx.outputs();
    CDCC_TRY(ops_detail::set_split_outputs(out, r.pieces));
    coredcc::Result<PropValue> verts =
        ops_detail::ids_value(std::span<const ident::PersistentId>(r.vert_ids.data(), r.vert_ids.size()));
    CDCC_TRY(verts.status());
    CDCC_TRY(out.set("vertIds", std::move(verts).value()));
    CDCC_TRY(out.set("cuts", PropValue::ofInt(r.cuts)));
    CDCC_TRY(out.set("reach", PropValue::ofVec2(r.reach[0], r.reach[1])));
    return out.set("version", PropValue::ofInt(int64_t(s.complex().version())));
  }

  static coredcc::lbt::Struct<ComplexCutBands> *defineBindings()
  {
    auto *st = new coredcc::lbt::Struct<ComplexCutBands>("ubertopo::dcc::ComplexCutBands", sizeof(ComplexCutBands));
    UBERTOPO_BIND_EDIT_COMMAND(st);
    return st;
  }

private:
  coredcc::Status read(coredcc::Context &ctx, std::vector<topo::FaceRef> &faces, ops::BandCuts &cuts) const
  {
    using coredcc::PropValue;
    using coredcc::StatusCode;
    const coredcc::PropertyBag &in = *ctx.inputs();
    const ComplexBlock<C> &b = *complex_block<C>(*ctx.library(), *target(ctx));
    CDCC_TRY(check_version(kLabel, in, b.complex().version()));
    const auto given = [&](const char *name) {
      const PropValue *v = in.get(name);
      return v && !v->isUndefined() ? v : nullptr;
    };
    for (int i = 0; i < 3; i++) {
      cuts.along[i] = in.get("along")->component(i);
    }
    if (const PropValue *v = given("count")) {
      if (v->asInt() < 1) {
        return this->error(StatusCode::InvalidArgument, "`count` must be at least 1");
      }
      cuts.count = uint32_t(std::min<int64_t>(v->asInt(), UINT32_MAX));
    }
    if (const PropValue *v = given("from")) {
      cuts.from = v->asFloat();
    }
    if (const PropValue *v = given("to")) {
      cuts.to = v->asFloat();
    }
    if (const PropValue *v = given("at")) {
      if (v->listSize() == 0) {
        return this->error(StatusCode::InvalidArgument, "`at` is an empty list");
      }
      v->listEach([&](size_t, const PropValue &p) {
        cuts.at.push_back(p.asFloat());
        return true;
      });
    }
    if (!given("keys") && !given("ids")) {
      b.complex().faces.for_each_live([&](uint32_t f) { faces.push_back(topo::FaceRef(f)); });
      return coredcc::Status();
    }
    const coredcc::Result<std::vector<uint32_t>> rows = read_elements(kLabel, in, b, topo::Grp::Faces);
    CDCC_TRY(rows.status());
    if (rows->empty()) {
      return this->error(StatusCode::InvalidArgument, "no faces given: leave out keys and ids to cut every face");
    }
    for (const uint32_t f : *rows) {
      faces.push_back(topo::FaceRef(f));
    }
    return coredcc::Status();
  }
};

/** Registers `ubertopo.complex.cutBands`. */
template <geom::CoordType C> coredcc::Status register_complex_cut_bands(coredcc::Runtime &rt)
{
  using coredcc::PropAccess;
  using coredcc::PropertyDef;
  const auto optional = [](PropertyDef p, const char *what) {
    return p.access(PropAccess::Optional).access(PropAccess::NotRemembered).description(what);
  };
  coredcc::CommandDef def(kComplexCutBandsCommand);
  def.uiName("Cut Bands")
      .description("Cuts a finished mesh into bands by parallel cuts, so that it can then be twisted or bent: a shape "
                   "only bends where it has corners. Its shape doesn't change. Every edge that a cut crosses gets a "
                   "corner there, and every face is divided. Give along, the direction in which the bands follow each "
                   "other, and either count, the number of bands, or at, the places of the cuts. Without keys or ids "
                   "it cuts every face. Then move the vertices with ubertopo.complex.setPositions and split.")
      .input(PropertyDef::pointerProp("block", coredcc::StructId()).access(PropAccess::NotRemembered));
  add_element_inputs(def);
  def.input(PropertyDef::vecProp("along", 3)
                .access(PropAccess::NotRemembered)
                .description("The direction in which the bands follow each other; the cuts are square to it"));
  def.input(optional(PropertyDef::intProp("count"), "The number of bands of equal width"));
  def.input(optional(PropertyDef::floatProp("from"),
                     "Where the bands begin, measured along the direction from the mesh's origin; without it, at the "
                     "faces' lower end"));
  def.input(optional(PropertyDef::floatProp("to"), "Where the bands end; without it, at the faces' upper end"));
  def.input(optional(PropertyDef::listProp("at", PropertyDef::floatProp("item")),
                     "Instead of count: the places of the cuts, measured along the direction from the mesh's origin"));
  add_version_input(def);
  def.output(PropertyDef::intProp("cuts").description("How many cuts met a face, also where it had corners already"))
      .output(PropertyDef::vecProp("reach", 2).description("The two ends of the faces along the direction"))
      .output(PropertyDef::bytesProp("faceIds").description("The pieces, in the order of sourceIds"))
      .output(PropertyDef::bytesProp("sourceIds").description("The face that each piece came from"))
      .output(PropertyDef::bytesProp("vertIds").description("The new corners"))
      .output(PropertyDef::intProp("version"));
  return coredcc::addNativeCommand<ComplexCutBands<C>>(rt, std::move(def)).status();
}

} // namespace ubertopo::dcc
