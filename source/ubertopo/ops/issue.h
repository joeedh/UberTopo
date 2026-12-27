#pragma once

/** \file
 * What a modeling operator of ops/ refused on (extrude.h, hole.h). */

#include "ubertopo/ident/id.h"
#include "ubertopo/topo/edit/edit_types.h"

namespace ubertopo::ops {

/** What an operator refused on: a code, and the element it names by id (kNoId
 * when it names none). */
struct OpIssue {
  topo::EditCode code = topo::EditCode::Ok;
  ident::ElemKind kind = ident::ElemKind::Face;
  ident::PersistentId id = ident::kNoId;
  const char *detail = nullptr;
  /** For NonPlanarFace: how far a corner would be off the face's plane, in units; 0 when it isn't known. */
  double off = 0;
  /** For a hole's corner that isn't on the face: which one, counted from 0. */
  uint32_t corner = topo::NONE;

  bool ok() const
  {
    return code == topo::EditCode::Ok;
  }
};

} // namespace ubertopo::ops
