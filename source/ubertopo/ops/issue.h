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

  bool ok() const
  {
    return code == topo::EditCode::Ok;
  }
};

} // namespace ubertopo::ops
