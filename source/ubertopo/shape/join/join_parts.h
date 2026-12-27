#pragma once

/* Joins several placed bodies into one with a union (body.realize, in realize.cc;
 * docs/plans/2026-12-24-barriers-and-power-lines/ops.md). */

#include "ubertopo/shape/join/placed_part.h"
#include "ubertopo/topo/validate.h"

namespace ubertopo::shape {

/** The face of a part that a face of the result is, or is a piece of. */
struct FaceFrom {
  uint32_t part = 0;
  uint32_t face = 0;
  /** 0 for the first piece of a face that was cut, and so on. The order comes from where the corners are. */
  uint32_t piece = 0;
};

struct PartToJoin {
  /** The union's names come from it and from the ids in the part. */
  ident::PersistentId id;
  /** What FaceFrom::part calls it. */
  uint32_t number = 0;
  const PlacedPart *part = nullptr;
};

struct JoinedParts {
  /** The ids are those that the union gives. No face has a class, a material, a thickness or a draw key. */
  BodyParts parts;
  /** By face. */
  Vector<FaceFrom> from;
  /** The closed gaps between the parts, which are spaces of the result, and empty. */
  Vector<ident::PersistentId> gaps;
};

struct JoinFault {
  /** The numbers of the parts that are to blame. */
  Vector<uint32_t> parts;
  /** What is wrong with them, to go behind their names and a colon. */
  string text;
};

/** The first part keeps all it has, and each of the others what no part before it takes. The solid spaces of all parts
 * stay apart, and win over empty ones. False, with a fault, if a part isn't valid or if they can't be joined. */
bool join_parts(std::span<const PartToJoin> list, JoinedParts &out, JoinFault &fault);

/** What a fault of build_body() says without the names of faces. */
string body_fault_text(const BodyFault &fault);
/** The same for the first issue of a report, which has one. */
string issue_text(const topo::ValidationReport &report);

} // namespace ubertopo::shape
