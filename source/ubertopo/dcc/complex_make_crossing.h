#pragma once

/** \file
 * The option `crossing` of `ubertopo.complex.make` (plan
 * 2026-12-28-crossing-sheets, stage 3): the new mesh's faces that bound no solid
 * get the mark face_flags::MayCross, as ubertopo.complex.setCrossing gives it.
 *
 * Without the option make checks no crossings. With it, it refuses those that
 * the marks don't allow, such as a card stuck in a solid trunk. The faces have
 * no keys that a script could look up, as the mesh was never made, so a message
 * names them by their places in the input. */

#include "ubertopo/dcc/crossing_text.h"
#include "ubertopo/topo/may_cross.h"

#include <cstdint>
#include <span>
#include <string>

namespace ubertopo::dcc {

/** Marks the faces of @p k that bound no solid, and checks the mesh. The regions are current. Returns why it is refused, or
 * an empty string. @p ids: the faces' ids in the order of the input. */
template <geom::CoordType C>
std::string allow_crossing(topo::Complex<C> &k, std::span<const ident::PersistentId> ids)
{
  uint32_t marked = 0;
  k.faces.for_each_live([&](uint32_t f) {
    if (topo::bounds_nothing<C>(k, topo::FaceRef(f))) {
      k.faces.template get<".f.flags">().set(f, uint8_t(k.face_flags(topo::FaceRef(f)) | topo::face_flags::MayCross));
      marked++;
    }
  });
  if (marked == 0) {
    return "crossing: every face bounds a solid, so crossing can't be allowed for any. A sheet can cross a solid if it is "
           "an object of its own";
  }
  const topo::ValidationReport rep = topo::validate(k, topo::ValidateLevel::Global);
  if (rep.ok()) {
    return "";
  }
  const topo::ValidationIssue &i = rep.issues[0];
  /* the place of a face in the input */
  const auto place = [&](uint32_t row) -> std::string {
    if (row < k.faces.capacity() && k.faces.live(row)) {
      for (size_t n = 0; n < ids.size(); n++) {
        if (ids[n] == k.face_id(topo::FaceRef(row))) {
          return std::to_string(n);
        }
      }
    }
    return "?";
  };
  const std::string fault = std::string("Invalid (") + topo::validate_code_name(i.code) + ")";
  if (i.code == topo::ValidateCode::FaceIntersection) {
    const std::string a = place(i.index), b = place(i.other_face);
    return fault + " at faces " + a + " and " + b + ", counted from 0 in the order given (" +
           crossing_text(i.crossing, "face " + a, "face " + b) + ")";
  }
  const std::string text = topo::validate_code_text(i.code);
  return fault + (i.kind == ident::ElemKind::Face ? " at face " + place(i.index) + ", counted from 0" : "") +
         (text.empty() ? "" : " (" + text + ")");
}

} // namespace ubertopo::dcc
