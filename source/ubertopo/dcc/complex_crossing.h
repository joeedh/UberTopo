#pragma once

/** \file
 * `ubertopo.complex.setCrossing`: allows sheets to cross each other, or takes
 * that away again (plan 2026-12-28-crossing-sheets, stage 3; topo/may_cross.h).
 * It sets the mark face_flags::MayCross on faces.
 *
 * Inputs, none of them remembered between runs:
 * - `block`, the complex;
 * - `keys` or `ids`, the faces (complex_elements.h). Without either: every face
 *   that bounds no solid, or, to take the mark away, every face that has it. An
 *   empty list is refused;
 * - `allowed`, by default true. False takes the mark away;
 * - `expectVersion`, optional: refused unless the complex is at that version.
 *
 * Outputs: `changed`, how many faces changed, and `version`.
 *
 * Refused:
 * - marking a face that bounds a solid, where the mark would do nothing. The
 *   message names it. Its mark can be taken away, though: the solid may have
 *   been closed after it was set;
 * - marking without naming faces, if every face bounds a solid;
 * - taking the mark from a face that crosses another. The message names both.
 *
 * Marking isn't refused where a marked face crosses one that has no mark, which
 * a mesh from `make` can have. validate lists that.
 *
 * Regions that are out of date are built first, since they say which faces bound
 * a solid. Both steps are one undo step. If nothing changes, the call succeeds
 * and adds none, and what could be redone still can be. Whatever can be refused
 * is refused before the first commit, for the same reason as in setOccupancy
 * (complex_occupancy.h).
 */

#include "ubertopo/dcc/complex_elements.h"
#include "ubertopo/dcc/complex_occupancy.h"
#include "ubertopo/dcc/edit_command.h"
#include "ubertopo/topo/may_cross.h"
#include "ubertopo/topo/regions.h"

#include <algorithm>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace ubertopo::dcc {

inline constexpr const char *kComplexSetCrossingCommand = "ubertopo.complex.setCrossing";

template <geom::CoordType C> struct ComplexSetCrossing : EditCommand<C, ComplexSetCrossing<C>> {
  using Base = EditCommand<C, ComplexSetCrossing<C>>;
  static constexpr const char *kLabel = kComplexSetCrossingCommand;

  coredcc::Result<coredcc::BlockHandle> target(coredcc::Context &ctx) const
  {
    return Base::block_input(ctx);
  }

  /** The inputs' own refusals, so that they cost no exec. */
  coredcc::Status canRun(coredcc::Context &ctx) const
  {
    CDCC_TRY(Base::canRun(ctx));
    std::vector<topo::FaceRef> faces;
    bool named = false;
    return read(ctx, faces, named);
  }

  coredcc::Status edit(EditSession<C> &s, coredcc::Context &ctx)
  {
    std::vector<topo::FaceRef> faces;
    bool named = false;
    CDCC_TRY(read(ctx, faces, named));
    const bool allowed = ctx.inputs()->get("allowed")->asBool();
    const topo::Complex<C> &k = s.complex();

    /* what the regions will be, on a copy, so that nothing is committed before the last refusal */
    std::optional<topo::Complex<C>> copy;
    if (k.regions_dirty) {
      copy.emplace(k);
      topo::RegionReport rr;
      if (!topo::build_regions(*copy, rr)) {
        return occupancy_detail::regions_error(kLabel, rr);
      }
    }
    if (allowed) {
      CDCC_TRY(leave_sheets(copy ? *copy : k, faces, named));
    }
    std::erase_if(faces, [&](topo::FaceRef f) { return has_mark(k, f) == allowed; });
    if (!allowed) {
      s.on_crossing("These faces cross or touch, so the permission to cross can't be taken away. Move them apart first");
      if (copy && !faces.empty()) {
        CDCC_TRY(check_apart(s, *copy, faces));
      }
    }

    if (k.regions_dirty) {
      CDCC_TRY(s.rebuild_regions());
    }
    if (!faces.empty()) {
      CDCC_TRY(s.txn(allowed ? "allow crossing" : "forbid crossing", [&](topo::Editor<C> &ed) {
        return ed.set_may_cross(std::span<const topo::FaceRef>(faces.data(), faces.size()), allowed);
      }));
    }
    ctx.setChangedNothing(s.changed_nothing());
    CDCC_TRY(ctx.outputs()->set("changed", coredcc::PropValue::ofInt(int64_t(faces.size()))));
    return ctx.outputs()->set("version", coredcc::PropValue::ofInt(int64_t(k.version())));
  }

  static coredcc::lbt::Struct<ComplexSetCrossing> *defineBindings()
  {
    auto *st =
        new coredcc::lbt::Struct<ComplexSetCrossing>("ubertopo::dcc::ComplexSetCrossing", sizeof(ComplexSetCrossing));
    UBERTOPO_BIND_EDIT_COMMAND(st);
    return st;
  }

private:
  static bool has_mark(const topo::Complex<C> &k, topo::FaceRef f)
  {
    return (k.face_flags(f) & topo::face_flags::MayCross) != 0;
  }

  /** The faces given, @p named, or else every face. */
  coredcc::Status read(coredcc::Context &ctx, std::vector<topo::FaceRef> &faces, bool &named) const
  {
    const coredcc::PropertyBag &in = *ctx.inputs();
    const ComplexBlock<C> &b = *complex_block<C>(*ctx.library(), *target(ctx));
    CDCC_TRY(check_version(kLabel, in, b.complex().version()));
    const auto given = [&](const char *name) {
      const coredcc::PropValue *v = in.get(name);
      return v && !v->isUndefined();
    };
    named = given("keys") || given("ids");
    if (!named) {
      b.complex().faces.for_each_live([&](uint32_t f) { faces.push_back(topo::FaceRef(f)); });
      return faces.empty() ? this->error(coredcc::StatusCode::FailedPrecondition, "the complex has no faces") :
                             coredcc::Status();
    }
    const coredcc::Result<std::vector<uint32_t>> rows = read_elements(kLabel, in, b, topo::Grp::Faces);
    CDCC_TRY(rows.status());
    if (rows->empty()) {
      return this->error(coredcc::StatusCode::InvalidArgument,
                         "no faces given: leave out keys and ids for every face that bounds no solid");
    }
    for (const uint32_t f : *rows) {
      faces.push_back(topo::FaceRef(f));
    }
    return coredcc::Status();
  }

  /** Leaves the faces that bound no solid in @p k, whose regions are current. Refuses if one of the faces @p named does,
   * or if none is left. */
  coredcc::Status leave_sheets(const topo::Complex<C> &k, std::vector<topo::FaceRef> &faces, bool named) const
  {
    const auto solid = [&](topo::FaceRef f) { return !topo::bounds_nothing<C>(k, f); };
    const auto first = std::find_if(faces.begin(), faces.end(), solid);
    if (first == faces.end()) {
      return coredcc::Status();
    }
    constexpr const char *kWayOut = ". A sheet can cross a solid if it is an object of its own";
    if (named) {
      const size_t more = size_t(std::count_if(first + 1, faces.end(), solid));
      const std::string rest = more ? " (and " + std::to_string(more) + " more)" : "";
      return this->error(coredcc::StatusCode::FailedPrecondition,
                         ("face " + id_key(k.face_id(*first)) + rest +
                          " bounds a solid, so crossing can't be allowed for it" + kWayOut)
                             .c_str());
    }
    std::erase_if(faces, solid);
    if (faces.empty()) {
      return this->error(coredcc::StatusCode::FailedPrecondition,
                         (std::string("every face bounds a solid, so crossing can't be allowed for any") + kWayOut).c_str());
    }
    return coredcc::Status();
  }

  /** The refusal that taking the mark from @p faces will meet, if they cross anything, tried on @p copy. */
  static coredcc::Status check_apart(const EditSession<C> &s, topo::Complex<C> &copy,
                                     const std::vector<topo::FaceRef> &faces)
  {
    topo::ValidateFilter flt;
    for (const topo::FaceRef f : faces) {
      copy.faces.template get<".f.flags">().set(f.i, uint8_t(copy.face_flags(f) & ~topo::face_flags::MayCross));
      flt.faces.append(f.i);
    }
    std::sort(flt.faces.begin(), flt.faces.end());
    topo::EditReport rep;
    topo::validate_global<C>(copy, rep.validation, &flt);
    rep.code = topo::EditCode::Invalid;
    return is_crossing(rep.code, rep) ? s.status_of(rep.code, rep) : coredcc::Status();
  }
};

/** Registers `ubertopo.complex.setCrossing`. */
template <geom::CoordType C> coredcc::Status register_complex_crossing(coredcc::Runtime &rt)
{
  using coredcc::PropAccess;
  using coredcc::PropertyDef;
  const auto optional = [](PropertyDef p, const char *what) {
    return p.access(PropAccess::Optional).access(PropAccess::NotRemembered).description(what);
  };
  coredcc::CommandDef def(kComplexSetCrossingCommand);
  def.uiName("Allow Crossing")
      .description("Allows faces of a complex to cross, touch or lie on each other where they share no edge or vertex, as "
                   "leaves, grass and overlapping cloth do. Two faces may cross only if both have this mark and neither "
                   "bounds a solid. It is saved with the complex, and the pieces of a face that is split keep it. "
                   "ubertopo.complex.validate counts the marks and lists the faces that cross. A sheet can cross a solid "
                   "only if it is an object of its own")
      .input(PropertyDef::pointerProp("block", coredcc::StructId())
                 .access(PropAccess::NotRemembered)
                 .description("The complex the faces belong to"))
      .input(optional(PropertyDef::listProp("keys", PropertyDef::stringProp("item")),
                      "The keys of the faces. Without keys and ids: every face that bounds no solid, or with allowed "
                      "false every face that has the mark. A face that bounds a solid is refused"))
      .input(optional(PropertyDef::bytesProp("ids"), "The same as 16 bytes a face, instead of keys"))
      .input(PropertyDef::boolProp("allowed")
                 .defaultValue(coredcc::PropValue::ofBool(true))
                 .access(PropAccess::NotRemembered)
                 .description("False takes the mark away, which is refused while one of the faces crosses another"));
  add_version_input(def);
  def.output(PropertyDef::intProp("changed").description("How many faces got the mark, or lost it. 0: nothing changed"))
      .output(PropertyDef::intProp("version").description("The complex's version after it"));
  return coredcc::addNativeCommand<ComplexSetCrossing<C>>(rt, std::move(def)).status();
}

} // namespace ubertopo::dcc
