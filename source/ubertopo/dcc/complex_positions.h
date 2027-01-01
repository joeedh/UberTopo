#pragma once

/** \file
 * `ubertopo.complex.setPositions`: moves many vertices of a complex at once
 * (forgedcc's script geometry plan §3.5), through Editor::set_positions. Every
 * position is written before any face is checked, so a face's corners can move
 * together, which they can't one `co` at a time.
 *
 * Inputs, none of them remembered between runs:
 * - `block`, the complex; `keys` or `ids`, the vertices (complex_elements.h);
 * - `positions`: Bytes, f64 little-endian, 3 a vertex, in the complex's own
 *   frame, as a vertex's `co` is;
 * - `expectVersion`, optional: refused unless the complex is at that version, so
 *   a script that read a view can be sure that nothing moved since;
 * - `split`, optional: splits the faces that the move would bend into triangles,
 *   and no others, before the move (ops/triangulate.h). `split` is off by
 *   default, so that a refusal tells a caller that it moved the wrong corner.
 *
 * Outputs: `version`, the complex's version after the move; `faceIds` and
 * `sourceIds`, the triangles that `split` made and the face each came from
 * (complex_triangulate.h), empty when nothing was split.
 *
 * One undo step; none when every vertex is where it is asked to be, to the last
 * bit, and `split` has nothing to split. The complex then keeps its version.
 * Without `split`, a face the move bends is refused with NonPlanarFace, naming
 * it, unless the complex was made projectable, when it becomes a projected face.
 * Rounding doesn't bend a face (topo/flat_enough.h), so a shape can be turned by
 * its corners. A vertex's `co` follows the same rule.
 */

#include "ubertopo/dcc/complex_elements.h"
#include "ubertopo/dcc/complex_triangulate.h"
#include "ubertopo/dcc/edit_command.h"
#include "ubertopo/topo/edit/same_values.h"

#include <bit>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

namespace ubertopo::dcc {

inline constexpr const char *kComplexSetPositionsCommand = "ubertopo.complex.setPositions";

/** What helps when a move is refused because it bends a face (EditSession::on_bend). */
inline constexpr const char *kUnbendPositions =
    "Split it first with ubertopo.complex.triangulate, or set split so that this call does it";
inline constexpr const char *kUnbendCo = "Split it first with ubertopo.complex.triangulate, or move its corners together "
                                         "with ubertopo.complex.setPositions so that it stays flat";

template <geom::CoordType C> struct ComplexSetPositions : EditCommand<C, ComplexSetPositions<C>> {
  using Base = EditCommand<C, ComplexSetPositions<C>>;
  using Point = typename topo::Editor<C>::Point;
  static constexpr const char *kLabel = "ubertopo.complex.setPositions";
  static_assert(std::endian::native == std::endian::little, "setPositions reads its positions as little-endian");

  coredcc::Result<coredcc::BlockHandle> target(coredcc::Context &ctx) const
  {
    return Base::block_input(ctx);
  }

  /** Every refusal but the move's own, so that they cost no exec. */
  coredcc::Status canRun(coredcc::Context &ctx) const
  {
    CDCC_TRY(Base::canRun(ctx));
    std::vector<topo::VertRef> vs;
    std::vector<Point> ps;
    return read(ctx, vs, ps);
  }

  coredcc::Status edit(EditSession<C> &s, coredcc::Context &ctx)
  {
    std::vector<topo::VertRef> vs;
    std::vector<Point> ps;
    CDCC_TRY(read(ctx, vs, ps));
    const std::span<const topo::VertRef> verts(vs.data(), vs.size());
    const std::span<const Point> to(ps.data(), ps.size());
    const coredcc::PropValue *split = ctx.inputs()->get("split");
    ops::TriangulateResult r;
    if (split && !split->isUndefined() && split->asBool()) {
      CDCC_TRY(ops_detail::run_split(s, kLabel, "set positions", r, [&](topo::Editor<C> &ed) {
        return ops::set_positions_split<C>(ed, verts, to, r);
      }));
    }
    else {
      s.on_commit();
      s.on_bend(kUnbendPositions);
      CDCC_TRY(s.txn("set positions", [&](topo::Editor<C> &ed) {
        return topo::same_positions(ed.complex(), verts, to) ? topo::EditCode::Ok : ed.set_positions(verts, to);
      }));
    }
    ctx.setChangedNothing(s.changed_nothing());
    CDCC_TRY(ops_detail::set_split_outputs(*ctx.outputs(), r));
    return ctx.outputs()->set("version", coredcc::PropValue::ofInt(int64_t(s.complex().version())));
  }

  static coredcc::lbt::Struct<ComplexSetPositions> *defineBindings()
  {
    auto *st = new coredcc::lbt::Struct<ComplexSetPositions>("ubertopo::dcc::ComplexSetPositions",
                                                             sizeof(ComplexSetPositions));
    UBERTOPO_BIND_EDIT_COMMAND(st);
    return st;
  }

private:
  /** The vertices and their new positions, or the refusal. */
  coredcc::Status read(coredcc::Context &ctx, std::vector<topo::VertRef> &vs, std::vector<Point> &ps) const
  {
    using coredcc::StatusCode;
    const coredcc::PropertyBag &in = *ctx.inputs();
    const ComplexBlock<C> &b = *complex_block<C>(*ctx.library(), *target(ctx));
    CDCC_TRY(check_version(kLabel, in, b.complex().version()));
    const coredcc::Result<std::vector<uint32_t>> rows = read_elements(kLabel, in, b, topo::Grp::Verts);
    if (!rows.ok()) {
      return rows.status();
    }
    if (rows->empty()) {
      return this->error(StatusCode::InvalidArgument, "no vertices given");
    }
    const std::span<const uint8_t> bytes = in.get("positions")->asBytes();
    if (bytes.size() != rows->size() * 24) {
      return this->error(StatusCode::InvalidArgument,
                         ("positions has " + std::to_string(bytes.size()) + " bytes, not 24 for each of " +
                          std::to_string(rows->size()) + " vertices")
                             .c_str());
    }
    vs.reserve(rows->size());
    ps.reserve(rows->size());
    for (size_t i = 0; i < rows->size(); i++) {
      double d[3];
      std::memcpy(d, bytes.data() + 24 * i, 24);
      if (!std::isfinite(d[0]) || !std::isfinite(d[1]) || !std::isfinite(d[2])) {
        return this->error(StatusCode::InvalidArgument,
                           ("vertex " + std::to_string(i) + "'s position isn't finite").c_str());
      }
      Point p;
      for (int c = 0; c < 3; c++) {
        p[c] = d[c];
      }
      if (Point q = p; !geom::to_input<C>(q)) {
        return this->error(StatusCode::InvalidArgument, ("vertex " + std::to_string(i) +
                                                         "'s position is too large: a coordinate is at most 2^200, about 1.6e60")
                                                            .c_str());
      }
      vs.push_back(topo::VertRef((*rows)[i]));
      ps.push_back(p);
    }
    return coredcc::Status();
  }
};

/** Registers `ubertopo.complex.setPositions`. */
template <geom::CoordType C> coredcc::Status register_complex_positions(coredcc::Runtime &rt)
{
  using coredcc::PropAccess;
  using coredcc::PropertyDef;
  coredcc::CommandDef def(kComplexSetPositionsCommand);
  def.uiName("Set Positions")
      .description("Moves many vertices of a complex at once: every position is written before any face is "
                   "checked, so a face's corners move together. positions holds 3 f64 a vertex, in the complex's "
                   "own frame, as co. Turning a shape this way is fine. A move that bends a face is refused, "
                   "unless the complex was made projectable. With split, the faces that the move would bend are "
                   "split into triangles first, and only those. When every vertex is there already, it adds no "
                   "undo step.")
      .input(PropertyDef::pointerProp("block", coredcc::StructId()).access(PropAccess::NotRemembered));
  add_element_inputs(def);
  def.input(PropertyDef::bytesProp("positions").access(PropAccess::NotRemembered));
  add_version_input(def);
  def.input(PropertyDef::boolProp("split")
                .access(PropAccess::Optional)
                .access(PropAccess::NotRemembered)
                .description("Split the faces that the move would bend into triangles; off by default"));
  ops_detail::add_split_outputs(def);
  def.output(PropertyDef::intProp("version"));
  return coredcc::addNativeCommand<ComplexSetPositions<C>>(rt, std::move(def)).status();
}

} // namespace ubertopo::dcc
