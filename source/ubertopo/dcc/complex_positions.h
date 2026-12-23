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
 *   a script that read a view can be sure that nothing moved since.
 *
 * Output: `version`, the complex's version after the move.
 *
 * One undo step. A face the move bends is refused with NonPlanarFace, naming it,
 * unless the complex was made projectable, when it becomes a projected face.
 * Rounding bends the faces of a rotation by positions: rotate the object.
 */

#include "ubertopo/dcc/complex_elements.h"
#include "ubertopo/dcc/edit_command.h"

#include <bit>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

namespace ubertopo::dcc {

inline constexpr const char *kComplexSetPositionsCommand = "ubertopo.complex.setPositions";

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
    s.on_commit();
    CDCC_TRY(s.txn("set positions", [&](topo::Editor<C> &ed) {
      return ed.set_positions(std::span<const topo::VertRef>(vs.data(), vs.size()),
                              std::span<const Point>(ps.data(), ps.size()));
    }));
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
    const coredcc::PropValue *ev = in.get("expectVersion");
    if (ev && !ev->isUndefined() && uint64_t(ev->asInt()) != b.complex().version()) {
      return this->error(StatusCode::FailedPrecondition,
                         ("the complex moved on: version " + std::to_string(b.complex().version()) + ", expected " +
                          std::to_string(ev->asInt()))
                             .c_str());
    }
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
                   "own frame, as co. A face the move bends is refused unless the complex was made projectable.")
      .input(PropertyDef::pointerProp("block", coredcc::StructId()).access(PropAccess::NotRemembered));
  add_element_inputs(def);
  def.input(PropertyDef::bytesProp("positions").access(PropAccess::NotRemembered))
      .input(PropertyDef::intProp("expectVersion").access(PropAccess::Optional).access(PropAccess::NotRemembered))
      .output(PropertyDef::intProp("version"));
  return coredcc::addNativeCommand<ComplexSetPositions<C>>(rt, std::move(def)).status();
}

} // namespace ubertopo::dcc
