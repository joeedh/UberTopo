#pragma once

/** \file
 * What `ubertopo.complex.make` does about faces that cross (plan
 * 2026-12-28-crossing-sheets, stage 3 and question 3).
 *
 * - With the option `crossing` (allow_crossing) the new mesh's faces that bound
 *   no solid get the mark face_flags::MayCross, as ubertopo.complex.setCrossing
 *   gives it. Crossings that the marks don't allow are refused, such as a card
 *   stuck in a solid trunk. The mesh is never made then, so its faces have no
 *   keys that a script could look up, and a message names them by their places
 *   in the input.
 * - Without the option (warn_of_crossing) the mesh is made as it is, and a
 *   warning names the first faces that cross, by their keys. The search ends
 *   early and has limits (topo/first_crossings.h), so that make stays fast. A
 *   warning says if the mesh wasn't searched, or only in part. */

#include "ubertopo/dcc/crossing_text.h"
#include "ubertopo/dcc/complex_block.h"
#include "ubertopo/topo/first_crossings.h"
#include "ubertopo/topo/may_cross.h"

#include <cstdint>
#include <span>
#include <string>
#include <vector>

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

/** The sizes up to which make looks for faces that cross. */
struct CrossingLimits {
  /** Triangles of the mesh. At the limit the search adds 0.1 to 0.2 s to the 0.5 to 1 s that make takes. */
  uint64_t triangles = 100000;
  /** Corners of one face, holes included. The faces have to be triangulated first, and that can take 75 ns times the square
   * of the corners, on one thread: for a slanted sawtooth 0.07 s at the limit, and 1 s for 4000 corners. */
  uint64_t corners = 1000;
  /** The sum of these squares, over the faces with more than kShort corners. */
  uint64_t squares = 4000000;
  static constexpr uint64_t kShort = 64;
};

/** Looks for faces of the new mesh @p k that cross, and appends the make command's messages about those faces to @p
 * out. Appends nothing if no faces cross. The regions of @p k must be current. @p tied: the edges with a RadialTie,
 * which has a warning of its own. */
template <geom::CoordType C>
void warn_of_crossing(const topo::Complex<C> &k, std::span<const uint32_t> tied, std::vector<std::string> &out,
                      const CrossingLimits &limits = {})
{
  const auto key = [&](uint32_t f) { return id_key(k.face_id(topo::FaceRef(f))); };
  uint64_t triangles = 0, most = 0, squares = 0;
  uint32_t largest = topo::NONE;
  k.faces.for_each_live([&](uint32_t f) {
    uint64_t corners = 0, loops = 0;
    k.for_each_loop(topo::FaceRef(f), [&](topo::LoopRef l) {
      loops++;
      k.for_each_coedge(l, [&](topo::CoedgeRef) { corners++; });
    });
    triangles += corners + 2 * loops - 4;
    squares += corners > CrossingLimits::kShort ? corners * corners : 0;
    if (corners > most) {
      most = corners;
      largest = f;
    }
  });
  if (triangles > limits.triangles || most > limits.corners || squares > limits.squares) {
    out.push_back("The mesh wasn't checked for faces that cross: " +
                  (triangles > limits.triangles ?
                       "it has " + std::to_string(triangles) + " triangles, and make checks up to " +
                           std::to_string(limits.triangles) :
                       "its outlines are too long, the longest with " + std::to_string(most) + " corners at face " +
                           key(largest)) +
                  ". ubertopo.complex.validate checks it.");
    return;
  }

  topo::FirstCrossings found;
  found.tied = tied;
  topo::first_crossings<C>(k, found);

  /* the pairs with the same advice together: sheets first, then those with a solid */
  std::string text;
  for (const bool sheets : {true, false}) {
    std::string names, advice;
    for (const topo::FirstCrossings::Pair &p : found.pairs) {
      if (p.note.bound_nothing == sheets) {
        const std::string a = key(p.face), b = key(p.other);
        names += (names.empty() ? "" : ", ") + a + " and " + b;
        advice = crossing_text(p.note, "face " + a, "face " + b);
      }
    }
    if (!names.empty()) {
      text += (text.empty() ? "FaceIntersection at faces " : ", and at faces ") + names + " (" + advice + ")";
    }
  }
  if (!text.empty()) {
    out.push_back(text + (found.more ? ". There are more: ubertopo.complex.validate counts them." : ""));
  }
  if (found.gave_up && !found.more) {
    out.push_back("Only a part of the mesh was checked for faces that cross, as very many triangles lie close together. "
                  "ubertopo.complex.validate checks all of it.");
  }
  if (!found.left_out.empty()) {
    const size_t n = found.left_out.size();
    out.push_back("Face " + key(found.left_out[0]) + (n > 1 ? " and " + std::to_string(n - 1) + " more" : "") +
                  " can't be checked for crossing other faces, as the outline is faulty. ubertopo.complex.validate says how.");
  }
}

} // namespace ubertopo::dcc
