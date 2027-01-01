#pragma once

/** \file
 * `ubertopo.complex.setOccupancyAt`: says whether the space holding a point is
 * solid, empty or unknown (plan 2026-12-20-occupancy-at-point). The space is
 * named by a point in the world and an object showing the complex, where
 * `setOccupancy` takes a face and a side.
 *
 * - The point goes to the complex's frame by the inverse of the object's world
 *   matrix at the scene's time. The frame origin is in that matrix for objects
 *   made by `ubertopo.complex.newObject`; a host that makes the object itself
 *   must put it there.
 * - Refused: a point outside every space, on a face, within `eps` of one (the
 *   transform's rounding could put it on the wrong side), one that several
 *   spaces claim, and one near a face that has no triangles.
 * - Output `face` and `side`: where the segment `locate` follows first leaves
 *   the space. `side` is relative to the face's normal in the complex, so a
 *   mirroring object turns it round as seen in the world.
 * - Points are answered by the faces' triangles T(f), as regions are.
 * - Where solids cross and a shell was nested wrongly, no test at one point
 *   sees it: the command trusts the regions there (the plan's "Solids that
 *   cross", accepted by the owner).
 * - Everything is refused before the first commit, as in setOccupancy, and
 *   the steps after that are the same. A call that finds the value there already
 *   adds no undo step, unless it rebuilt the regions. It still gives its outputs.
 */

#include "ubertopo/dcc/complex_occupancy.h"
#include "ubertopo/topo/face_bvh.h"
#include "ubertopo/topo/query/face_query.h"

#include "coredcc/scene/capabilities.h"
#include "coredcc/scene/commands.h"
#include "coredcc/scene/object.h"
#include "coredcc/scene/scene.h"
#include "litestl/math/transform.h"

#include <cmath>
#include <optional>
#include <string>

namespace ubertopo::dcc {

inline constexpr const char *kComplexSetOccupancyAtCommand = "ubertopo.complex.setOccupancyAt";

namespace occupancy_detail {

/** Holds a query point converted to the complex's frame, and the distance at which a face counts as too near. */
struct LocalPoint {
  geom::Point<double> p;
  double eps = 0;
};

/** eps = 2^-40 max(1, |w|inf, |y|inf) max(1, |A^-1|inf), with A^-1 the 3x3 part
 * of the inverse and |.|inf its largest row sum (plan, "Near a face"). */
inline double near_eps(const litestl::math::mat4d &inv, const litestl::math::double3 &w, const litestl::math::double3 &y)
{
  const double *d = inv;
  double rows = 0;
  for (int r = 0; r < 3; r++) {
    rows = std::max(rows, std::abs(d[r]) + std::abs(d[4 + r]) + std::abs(d[8 + r]));
  }
  double mag = 1;
  for (int i = 0; i < 3; i++) {
    mag = std::max({mag, std::abs(w[i]), std::abs(y[i])});
  }
  return std::ldexp(mag * std::max(1.0, rows), -40);
}

} // namespace occupancy_detail

struct ComplexSetOccupancyAt : EditCommand<double, ComplexSetOccupancyAt> {
  using Base = EditCommand<double, ComplexSetOccupancyAt>;
  static constexpr const char *kLabel = "ubertopo.complex.setOccupancyAt";

  /** The data block of `object`. */
  coredcc::Result<coredcc::BlockHandle> target(coredcc::Context &ctx) const
  {
    coredcc::Result<coredcc::BlockHandle> ob = object_of(ctx);
    if (!ob.ok()) {
      return ob.status();
    }
    const coredcc::Transformable t = ctx.library()->query<coredcc::Transformable>(*ob);
    if (!t) {
      return error(coredcc::StatusCode::TypeMismatch, "object: this isn't an object");
    }
    coredcc::ObjectInfo info;
    coredcc::ChannelBlock channels;
    t.read(info, channels);
    const coredcc::BlockHandle h = ctx.library()->find(info.data);
    const coredcc::Datablock *d = h ? ctx.library()->get(h) : nullptr;
    if (!d || d->type() != complex_type<double>()) {
      return error(coredcc::StatusCode::FailedPrecondition, "object: its data isn't a complex");
    }
    return h;
  }

  /** Checks the point in the complex's frame and the column as well. canRun() does not
   * locate the point, because locating it can take a rebuild. */
  coredcc::Status canRun(coredcc::Context &ctx) const
  {
    CDCC_TRY(Base::canRun(ctx));
    CDCC_TRY(local_point(ctx).status());
    return occupancy_detail::check_column(kLabel, complex_block<double>(*ctx.library(), *target(ctx))->complex());
  }

  coredcc::Status edit(EditSession<double> &s, coredcc::Context &ctx)
  {
    const coredcc::Result<occupancy_detail::LocalPoint> lp = local_point(ctx);
    if (!lp.ok()) {
      return lp.status();
    }
    const topo::Occupancy value = topo::Occupancy(ctx.inputs()->get("value")->asEnum());
    const topo::Complex<double> &k = s.complex();
    /* the face side at the point, found on clean regions: the block's, or a
     * scratch copy's. The block's tree is tried first for the copy too: a
     * rebuild writes no column the tree's stamps read */
    topo::FaceBvh<double> bvh = s.editor().face_bvh();
    coredcc::Result<std::pair<topo::FaceRef, uint32_t>> at = error(coredcc::StatusCode::Internal, "not located");
    if (!k.regions_dirty) {
      at = locate(k, bvh, *lp);
    }
    else {
      topo::Complex<double> scratch(k);
      topo::RegionReport rr;
      if (!topo::build_regions(scratch, rr)) {
        return occupancy_detail::regions_error(kLabel, rr);
      }
      if (!bvh.current(scratch)) {
        bvh.build(scratch);
      }
      at = locate(scratch, bvh, *lp);
    }
    if (!at.ok()) {
      return at.status();
    }
    const auto [f, side] = *at;
    CDCC_TRY(occupancy_detail::apply_occupancy(s, f, side, value));
    ctx.setChangedNothing(s.changed_nothing());
    return write_outputs(ctx, s.complex(), f, side);
  }

  static coredcc::lbt::Struct<ComplexSetOccupancyAt> *defineBindings()
  {
    auto *st = new coredcc::lbt::Struct<ComplexSetOccupancyAt>("ubertopo::dcc::ComplexSetOccupancyAt",
                                                               sizeof(ComplexSetOccupancyAt));
    UBERTOPO_BIND_EDIT_COMMAND(st);
    return st;
  }

private:
  coredcc::Result<coredcc::BlockHandle> object_of(coredcc::Context &ctx) const
  {
    coredcc::Result<coredcc::BlockHandle> ob = coredcc::detail::blockOf(ctx, "object");
    if (!ob.ok()) {
      return error(ob.status().code(), (std::string("object: ") + ob.status().message()).c_str());
    }
    if (!*ob) {
      return error(coredcc::StatusCode::InvalidArgument, "object: no object given");
    }
    return *ob;
  }

  /** `point` through the inverse of the object's world matrix. */
  coredcc::Result<occupancy_detail::LocalPoint> local_point(coredcc::Context &ctx) const
  {
    using litestl::math::double3;
    coredcc::Result<coredcc::BlockHandle> ob = object_of(ctx);
    if (!ob.ok()) {
      return ob.status();
    }
    const coredcc::Scene *scene = ctx.scene() ? coredcc::Scene::of(*ctx.library(), ctx.scene()) : nullptr;
    coredcc::Result<coredcc::TransformState> st =
        coredcc::computeState(*ctx.library(), *ob, scene ? scene->time() : 0.0);
    if (!st.ok()) {
      return error(st.status().code(), (std::string("object: ") + st.status().message()).c_str());
    }
    litestl::math::mat4d inv;
    if (!litestl::math::tryInverse(st->world, inv)) {
      return error(coredcc::StatusCode::FailedPrecondition, "object: its matrix can't be inverted");
    }
    const coredcc::PropValue *pv = ctx.inputs()->get("point");
    if (!pv || pv->componentCount() != 3) {
      return error(coredcc::StatusCode::InvalidArgument, "point: needs three coordinates");
    }
    const double3 w(pv->component(0), pv->component(1), pv->component(2));
    const double3 y = litestl::math::transformPoint(inv, w);
    for (int i = 0; i < 3; i++) {
      if (!std::isfinite(w[i]) || !std::isfinite(y[i])) {
        return error(coredcc::StatusCode::InvalidArgument, "point: isn't finite, in the world or in the complex");
      }
    }
    occupancy_detail::LocalPoint out;
    out.p = geom::Point<double>(y[0], y[1], y[2]);
    out.eps = occupancy_detail::near_eps(inv, w, y);
    return out;
  }

  /** The face side where the segment from the point out of the tree's box first
   * leaves the point's region; every refusal about the point. @p k has clean
   * regions and @p bvh is current for it. */
  coredcc::Result<std::pair<topo::FaceRef, uint32_t>>
  locate(const topo::Complex<double> &k, const topo::FaceBvh<double> &bvh, const occupancy_detail::LocalPoint &lp) const
  {
    using coredcc::StatusCode;
    const topo::FaceQuery<double> q(k, bvh);
    const topo::Located at = q.locate(lp.p);
    switch (at.status) {
      case topo::LocateStatus::InRegion: break;
      case topo::LocateStatus::OnBoundary: return error(StatusCode::InvalidArgument, "point: lies on a face");
      case topo::LocateStatus::Inconsistent:
        return error(StatusCode::InvalidArgument,
                     "point: more than one space claims it, or the spaces are wrong here (solids that cross?)");
      case topo::LocateStatus::Incomplete:
        return error(StatusCode::FailedPrecondition, "point: a face near it has no triangles");
      default:
        return error(StatusCode::Internal,
                     (std::string("point: can't be located (") + topo::locate_status_name(at.status) + ")").c_str());
    }
    if (at.region.i == 0) {
      return error(StatusCode::InvalidArgument, "point: is outside every space, where it is always empty");
    }
    switch (q.any_within(lp.p, lp.eps)) {
      case topo::NearStatus::Clear: break;
      case topo::NearStatus::Near:
        return error(StatusCode::InvalidArgument, "point: is too near a face to tell which side it is on");
      case topo::NearStatus::Incomplete:
        return error(StatusCode::FailedPrecondition, "point: a face near it has no triangles");
      default: return error(StatusCode::Internal, "point: can't be measured against the faces");
    }
    /* the first face side on the way out, which bounds the region */
    geom::Point<double> out;
    if (!geom::exit_point<double>(lp.p, bvh.lo(), bvh.hi(), out)) {
      return error(StatusCode::Internal, "point: no way out of the faces' box");
    }
    litestl::util::Vector<topo::Hit, 16> hits;
    const topo::SegmentResult sr = q.ordered_hits(lp.p, out, at.region, hits);
    if (sr.status != topo::SegmentStatus::Ok || hits.size() == 0 || hits[0].before != at.region) {
      return error(StatusCode::InvalidArgument,
                   (std::string("point: more than one space claims it, or the spaces are wrong here (") +
                    topo::segment_status_name(sr.status) + ")")
                       .c_str());
    }
    return std::pair<topo::FaceRef, uint32_t>(hits[0].face, hits[0].side);
  }

  /** `face`, as a reference that resolves to the ubertopo.Face item (the form
   * setOccupancy's `face` takes), and `side`. */
  coredcc::Status write_outputs(coredcc::Context &ctx, const topo::Complex<double> &k, topo::FaceRef f, uint32_t side) const
  {
    coredcc::StableRef ref;
    ref.owner = coredcc::OwnerKey::ofBlock(ctx.library()->get(*target(ctx))->id());
    ref.key.append(coredcc::KeySegment::member("faces"));
    ref.key.append(coredcc::KeySegment::stringKey(id_key(k.face_id(f))));
    ref.type = coredcc::StructId::of(kFaceStruct);
    CDCC_TRY(ctx.outputs()->set("face", coredcc::PropValue::ofPointer(ref)));
    return ctx.outputs()->set("side", coredcc::PropValue::ofEnum(int64_t(side)));
  }};

/** Registers `ubertopo.complex.setOccupancyAt`. */
inline coredcc::Status register_complex_occupancy_at(coredcc::Runtime &rt)
{
  using coredcc::PropAccess;
  using coredcc::PropertyDef;
  return coredcc::addNativeCommand<ComplexSetOccupancyAt>(
             rt,
             coredcc::CommandDef(kComplexSetOccupancyAtCommand)
                 .uiName("Set Solid or Empty at a Point")
                 .description("Says whether the space holding a point is solid, empty or unknown. The point is in "
                              "world coordinates and goes to the complex through the object's world matrix. "
                              "Refused outside every space, on or very near a face, and where several spaces "
                              "claim the point. Outputs a face of the space and the side of it the space is on, "
                              "relative to the face's normal in the complex")
                 .input(PropertyDef::pointerProp("object", coredcc::StructId()).access(PropAccess::NotRemembered))
                 .input(PropertyDef::vecProp("point", 3).access(PropAccess::NotRemembered))
                 .input(occupancy_prop("value").access(PropAccess::NotRemembered))
                 .output(PropertyDef::pointerProp("face", coredcc::StructId::of(kFaceStruct)))
                 .output(PropertyDef::enumProp("side").item("FRONT", 0).item("BACK", 1)))
      .status();
}

} // namespace ubertopo::dcc
