#pragma once

/** \file
 * The Status of a refused edit: which command, what was wrong, where, and what
 * can be done about it. EditSession (edit_command.h) makes it for every
 * command. */

#include "ubertopo/dcc/complex_block.h"
#include "ubertopo/dcc/crossing_text.h"
#include "ubertopo/topo/edit/report_element.h"

#include <cstdio>
#include <string>

namespace ubertopo::dcc {

/** A Status for a failed edit: FailedPrecondition, with the command, the code
 * and the report's detail. */
inline coredcc::Status edit_status(const char *who, topo::EditCode c, const topo::EditReport &rep)
{
  std::string msg = std::string(who) + ": " + topo::edit_code_name(c);
  if (rep.detail) {
    msg += " (";
    msg += rep.detail;
    msg += ")";
  }
  return coredcc::Status::error(coredcc::StatusCode::FailedPrecondition, msg.c_str());
}

/** A distance in a message: 3 digits, such as 0.31 or 1.2e-05. */
inline std::string short_number(double x)
{
  char buf[32];
  std::snprintf(buf, sizeof buf, "%.3g", x);
  return buf;
}

/** What a command says about its own refusals in place of the general text. Null: nothing of its own. */
struct RefusalAdvice {
  /** After a refusal because a face would be bent: what the caller can do about it. */
  const char *unbend = nullptr;
  /** Instead of crossing_text(), if faces cross. */
  const char *crossing = nullptr;
};

/** Whether the edit was refused because faces cross: that is the first fault in @p rep. */
inline bool is_crossing(topo::EditCode c, const topo::EditReport &rep)
{
  return c == topo::EditCode::Invalid && rep.validation.issues.size() &&
         rep.validation.issues[0].code == topo::ValidateCode::FaceIntersection;
}

/** " at faces A and B" for a refused crossing. For a face that no longer exists (a face that the edit had made), the
 * returned text says that the edit made the face. */
inline std::string crossing_place(const topo::CrossedFaces &x)
{
  const bool a = x.id != ident::kNoId, b = x.other != ident::kNoId;
  if (!a && !b) {
    return " at two new faces, which are gone again";
  }
  if (a && b) {
    /* one face twice: both were cut from it */
    return x.id == x.other ? " at face " + id_key(x.id) : " at faces " + id_key(x.id) + " and " + id_key(x.other);
  }
  return " at face " + id_key(a ? x.id : x.other) + " and a new face, which is gone again";
}

/** edit_status, also naming the element the report names by its key, when it
 * is a live vertex, edge or face of @p k (forgedcc's script geometry plan
 * §3.8): "who: NonPlanarFace at face 3f2a…". For Invalid, the first issue's
 * code and what it means, and an element of its issues
 * (topo/edit/report_element.h). Call it
 * after the refusal's rollback: a row it freed isn't live, so a message never
 * names an element that is gone.
 *
 * Faces that cross are both named, and the text says how crossing can be
 * allowed, if it can (crossing_text.h).
 *
 * NonPlanarFace says by how much the face would be bent, if the report knows,
 * and then the advice's `unbend`. */
template <geom::CoordType C>
coredcc::Status edit_status_at(const char *who,
                               topo::EditCode c,
                               const topo::EditReport &rep,
                               const topo::Complex<C> &k,
                               const RefusalAdvice &advice = {})
{
  std::string msg = std::string(who) + ": " + topo::edit_code_name(c);
  if (c == topo::EditCode::Invalid && rep.validation.issues.size()) {
    msg += std::string(" (") + topo::validate_code_name(rep.validation.issues[0].code) + ")";
  }
  std::string detail = rep.detail ? rep.detail : "";
  if (is_crossing(c, rep)) {
    const topo::CrossedFaces x = topo::crossed_faces(k, rep);
    const auto named = [](ident::PersistentId id) { return id == ident::kNoId ? std::string() : "face " + id_key(id); };
    msg += crossing_place(x);
    detail = advice.crossing ? advice.crossing : crossing_text(x.note, named(x.id), named(x.other));
  }
  else if (const topo::ReportElement e = topo::report_element(k, rep); e.id != ident::kNoId) {
    const char *word = e.kind == ident::ElemKind::Vertex ? "vertex" : e.kind == ident::ElemKind::Edge ? "edge" : "face";
    msg += std::string(" at ") + word + " " + id_key(e.id);
  }
  if (detail.empty() && c == topo::EditCode::Invalid && rep.validation.issues.size()) {
    detail = topo::validate_code_text(rep.validation.issues[0].code);
  }
  if (c == topo::EditCode::NonPlanarFace && rep.off > 0 && detail.empty()) {
    detail = advice.unbend ? "the move would bend this face by " + short_number(rep.off) + ". " + advice.unbend :
                             "it would be bent by " + short_number(rep.off);
  }
  if (!detail.empty()) {
    msg += " (" + detail + ")";
  }
  return coredcc::Status::error(coredcc::StatusCode::FailedPrecondition, msg.c_str());
}

} // namespace ubertopo::dcc
