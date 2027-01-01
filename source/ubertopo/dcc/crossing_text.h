#pragma once

/** \file
 * What a message says about faces that cross or touch and may not (plan
 * 2026-12-28-crossing-sheets, stage 3). Commands that are refused, `make` with
 * the option `crossing` and the issues of `ubertopo.complex.validate` all take
 * it from here, so that a script always gets the same advice.
 *
 * It is made from topo::CrossingNote, which the validator wrote down, and not
 * from the faces: those that a refused edit made are gone by now. */

#include "ubertopo/topo/edit/edit_types.h"
#include "ubertopo/topo/validate.h"

#include <string>

namespace ubertopo::dcc {

/** Explains why the crossing isn't allowed, and what to do about it. @p face and @p other name the two faces as
 * "face 3f2a…", and @p face names the face that note.marked refers to. Pass an empty string for a deleted face. */
inline std::string crossing_text(const topo::CrossingNote &note, const std::string &face, const std::string &other)
{
  if (note.now_solid) {
    return topo::edit_detail::kNowSolid;
  }
  if (!note.bound_nothing) {
    return std::string(topo::validate_code_text(topo::ValidateCode::FaceIntersection)) +
           ". Crossing can't be allowed for a face that bounds a solid. A sheet can cross a solid if it is an object of "
           "its own.";
  }
  std::string s = "Two faces cross or touch where they share no edge or vertex. If these sheets are meant to cross, such "
                  "as leaves or cloth, ";
  if (note.marked == note.other_marked) {
    s += "allow it for both with ubertopo.complex.setCrossing (for a new face: the option crossing).";
  }
  else {
    const std::string &without = note.marked ? other : face;
    s += without.empty() ? "allow it for the new face too, with the option crossing of ubertopo.complex.addFace. A face "
                           "that another command makes takes it from the face it is made from." :
                           "allow it for " + without + " too with ubertopo.complex.setCrossing. The other one has it.";
  }
  return s + " Else leave a gap or make them share edges.";
}

} // namespace ubertopo::dcc
