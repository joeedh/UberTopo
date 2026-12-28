#pragma once

/** \file
 * `ubertopo.complex.setOccupancy`: says whether a space of a complex is solid,
 * empty or unknown (plan 2026-12-20-occupancy-command; topo/occupancy.h).
 *
 * - The space is the region on one side of a face. Front is the side the face's
 *   normal points to: for a face seen from inside a room, the room.
 * - One undo step, also when the column is added or the regions are rebuilt.
 * - When the space has the value already and the regions are up to date, nothing
 *   changes: the call succeeds, adds no undo step, and what could be redone
 *   still can be. If the regions were out of date, their rebuild is a step.
 * - Whatever can be refused is refused before the first commit. A commit drops
 *   the journal's redo side, and taking it back doesn't restore that.
 * - side_occupancy() is what the face's read-only `occupancyFront` and
 *   `occupancyBack` give.
 */

#include "ubertopo/dcc/edit_command.h"
#include "ubertopo/topo/edit/edit_occupancy.h"
#include "ubertopo/topo/regions.h"

#include "coredcc/api/resolve.h"

#include <string>
#include <utility>

namespace ubertopo::dcc {

inline constexpr const char *kComplexSetOccupancyCommand = "ubertopo.complex.setOccupancy";

/** An Enum property with the values of topo::Occupancy. */
inline coredcc::PropertyDef occupancy_prop(const char *name)
{
  static_assert(int(topo::Occupancy::Unknown) == 0 && int(topo::Occupancy::Solid) == 1 &&
                int(topo::Occupancy::Empty) == 2);
  return coredcc::PropertyDef::enumProp(name)
      .item("UNKNOWN", int64_t(topo::Occupancy::Unknown))
      .item("SOLID", int64_t(topo::Occupancy::Solid))
      .item("EMPTY", int64_t(topo::Occupancy::Empty));
}

/** What is on side @p side (0 front, 1 back) of face row @p face. Unknown while
 * the regions are dirty, also for the outside: `.f.region` is out of date then. */
template <geom::CoordType C> topo::Occupancy side_occupancy(const topo::Complex<C> &k, uint32_t face, uint32_t side)
{
  return k.regions_dirty ? topo::Occupancy::Unknown : topo::occupancy(k, k.region(topo::FaceRef(face), side));
}

namespace occupancy_detail {

/** A Status with the command's name in front, as EditCommand::error. */
inline coredcc::Status error(const char *who, coredcc::StatusCode code, const char *msg)
{
  return coredcc::Status::error(code, (std::string(who) + ": " + msg).c_str());
}

/** Refuses a column of the name that isn't the one occupancy.h declares. */
inline coredcc::Status check_column(const char *who, const topo::Complex<double> &k)
{
  using Def = topo::RegionOccupancy;
  const litestl::attr::ColumnBase *any = k.regions.group().find_any(Def::name);
  if (!any) {
    return coredcc::Status();
  }
  const auto *c = topo::occupancy_column(k);
  uint8_t def = 0;
  if (c) {
    c->default_bytes(&def);
  }
  if (c && c->flags() == Def::flags && def == Def::default_value()) {
    return coredcc::Status();
  }
  return error(who, coredcc::StatusCode::FailedPrecondition,
               "the complex has a region column 'medium.occupancy' of another kind");
}

/** Why build_regions refused, as a sentence: @p rr is its report. */
inline std::string regions_why(const topo::RegionReport &rr)
{
  std::string why = "the complex's regions are out of date and can't be rebuilt";
  for (const topo::RegionIssue &i : rr.issues) {
    if (topo::region_code_is_error(i.code)) {
      why += std::string(" (") + topo::region_code_name(i.code) + ")";
      break;
    }
  }
  return why;
}

inline coredcc::Status regions_error(const char *who, const topo::RegionReport &rr)
{
  return error(who, coredcc::StatusCode::FailedPrecondition, regions_why(rr).c_str());
}

/** Steps the two commands share once the side is known and every refusal is
 * behind them: rebuild dirty regions, stop if the value is there, add the
 * column, set the value. */
inline coredcc::Status apply_occupancy(EditSession<double> &s, topo::FaceRef f, uint32_t side, topo::Occupancy value)
{
  const topo::Complex<double> &k = s.complex();
  if (k.regions_dirty) {
    CDCC_TRY(s.rebuild_regions());
  }
  const topo::RegionRef r = k.region(f, side);
  if (topo::occupancy(k, r) == value) {
    return coredcc::Status();
  }
  CDCC_TRY(s.ensure_column<topo::RegionOccupancy>(topo::Grp::Regions));
  return s.txn("set occupancy", [&](topo::Editor<double> &ed) {
    const std::pair<topo::RegionRef, topo::Occupancy> v[] = {{r, value}};
    return topo::set_occupancy<double>(ed, v);
  });
}

} // namespace occupancy_detail

struct ComplexSetOccupancy : EditCommand<double, ComplexSetOccupancy> {
  using Base = EditCommand<double, ComplexSetOccupancy>;
  static constexpr const char *kLabel = "ubertopo.complex.setOccupancy";

  /** The block the face belongs to. */
  coredcc::Result<coredcc::BlockHandle> target(coredcc::Context &ctx) const
  {
    const coredcc::StableRef *ref = face_input(ctx);
    const bool in_block = ref && ref->owner.kind == coredcc::OwnerKey::Kind::Block;
    const coredcc::BlockHandle h = in_block ? ctx.library()->find(ref->owner.block) : coredcc::BlockHandle();
    if (!h) {
      return error(coredcc::StatusCode::NotFound, "face: no such complex block");
    }
    return h;
  }

  /** Also that `face` is a face, and that the column can hold the value. Not
   * that the side isn't the outside: that can take a rebuild. The executor asks
   * this before every exec, so edit() doesn't check the column again. */
  coredcc::Status canRun(coredcc::Context &ctx) const
  {
    CDCC_TRY(Base::canRun(ctx)); /* so the target is a live complex */
    CDCC_TRY(face_row(ctx).status());
    return occupancy_detail::check_column(kLabel, complex_block<double>(*ctx.library(), *target(ctx))->complex());
  }

  coredcc::Status edit(EditSession<double> &s, coredcc::Context &ctx)
  {
    const topo::Complex<double> &k = s.complex();
    const coredcc::Result<uint32_t> row = face_row(ctx);
    if (!row.ok()) {
      return row.status();
    }
    const uint32_t side = ctx.inputs()->get("side")->asEnum() == 0 ? 0 : 1;
    const topo::Occupancy value = topo::Occupancy(ctx.inputs()->get("value")->asEnum());
    const topo::FaceRef f(*row);

    if (!k.regions_dirty) {
      CDCC_TRY(check_region(k.region(f, side), side));
    }
    else {
      topo::Complex<double> scratch(k);
      topo::RegionReport rr;
      if (!topo::build_regions(scratch, rr)) {
        return occupancy_detail::regions_error(kLabel, rr);
      }
      CDCC_TRY(check_region(scratch.region(f, side), side));
    }
    CDCC_TRY(occupancy_detail::apply_occupancy(s, f, side, value));
    ctx.setChangedNothing(s.changed_nothing());
    return coredcc::Status();
  }

  static coredcc::lbt::Struct<ComplexSetOccupancy> *defineBindings()
  {
    auto *st = new coredcc::lbt::Struct<ComplexSetOccupancy>("ubertopo::dcc::ComplexSetOccupancy",
                                                             sizeof(ComplexSetOccupancy));
    UBERTOPO_BIND_EDIT_COMMAND(st);
    return st;
  }

private:
  static const coredcc::StableRef *face_input(coredcc::Context &ctx)
  {
    const coredcc::PropValue *v = ctx.inputs() ? ctx.inputs()->get("face") : nullptr;
    return v ? v->tryPointer() : nullptr;
  }

  /** The row of the face the input names. The input's type doesn't ensure that
   * it is a face: a reference given as text isn't resolved when it is read, and
   * one without a type is let through. */
  coredcc::Result<uint32_t> face_row(coredcc::Context &ctx) const
  {
    const coredcc::StableRef *ref = face_input(ctx);
    if (!ref || ref->isNull()) {
      return error(coredcc::StatusCode::InvalidArgument, "face: no face given");
    }
    const coredcc::Result<coredcc::ResolvedPath> rp = coredcc::resolve(ctx, *ref);
    if (!rp.ok()) {
      return error(rp.status().code(), (std::string("face: ") + rp.status().message()).c_str());
    }
    if (rp->kind != coredcc::ResolvedPath::Kind::Struct || rp->ptr.type != coredcc::StructId::of(kFaceStruct)) {
      return error(coredcc::StatusCode::TypeMismatch, "face: this isn't a face of a complex");
    }
    const ElementItem<double> &it = *static_cast<const ElementItem<double> *>(rp->ptr.data);
    const topo::IdLookup l = it.block->editor().find_id(topo::Grp::Faces, it.id);
    if (l.count != 1) {
      return error(coredcc::StatusCode::NotFound, "face: no one face has this id");
    }
    return l.row;
  }

  coredcc::Status check_region(topo::RegionRef r, uint32_t side) const
  {
    if (r.i != 0) {
      return coredcc::Status();
    }
    return error(coredcc::StatusCode::InvalidArgument,
                 side == 0 ? "the space in front of this face is the outside, which is always empty" :
                             "the space behind this face is the outside, which is always empty");
  }
};

/** Registers `ubertopo.complex.setOccupancy`. */
inline coredcc::Status register_complex_occupancy(coredcc::Runtime &rt)
{
  using coredcc::PropAccess;
  return coredcc::addNativeCommand<ComplexSetOccupancy>(
             rt,
             coredcc::CommandDef(kComplexSetOccupancyCommand)
                 .uiName("Set Solid or Empty")
                 .description("Says whether the space on one side of a face is solid, empty or unknown")
                 .input(coredcc::PropertyDef::pointerProp("face", coredcc::StructId::of(kFaceStruct))
                            .access(PropAccess::NotRemembered))
                 .input(coredcc::PropertyDef::enumProp("side")
                            .item("FRONT", 0)
                            .item("BACK", 1)
                            .defaultValue(coredcc::PropValue::ofEnum(0))
                            .access(PropAccess::NotRemembered))
                 .input(occupancy_prop("value").access(PropAccess::NotRemembered)))
      .status();
}

} // namespace ubertopo::dcc
