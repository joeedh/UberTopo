#pragma once

/* What a caller of Editor<C> (editor.h) passes to it: how much an edit is
 * validated, the options, and where embedded vertices and wires go. */

#include "ubertopo/topo/types.h"

namespace ubertopo::topo {

struct CrossingWork; /* validate.h */

enum class ValidateMode : uint8_t {
  Full,     /* validate(k, Global) after every primitive (the oracle) */
  Local,    /* validate_local on the elements each primitive touched */
  None,     /* no validation: the caller guarantees validity (tests, bulk tools) */
  OnCommit, /* validate_local once, on everything the outermost transaction
             * touched; intermediate states may be invalid (plan P3b §3.5) */
};

struct EditorOptions {
  ValidateMode validate = ValidateMode::Full;
  /** Redo re-executes without validating; with this set it compares the
   * result's content hash with the one stored at commit and fails with
   * JournalStale on a mismatch (plan P3b C11). Costs O(N) per commit. */
#ifdef NDEBUG
  bool verify_redo = false;
#else
  bool verify_redo = true;
#endif
  /** A flush that leaves the face BVH degraded() rebuilds it in full, and
   * counts it (face_bvh_quality_rebuilds()). Off: the caller calls
   * rebuild_face_bvh() when it chooses (plan 2026-11-26-bvh-stage-b §3.3). */
  bool bvh_rebuild_degraded = true;
  /** With OnCommit: a piece that a chord cuts from a face which is flat except
   * for rounding may be too narrow to count as flat itself, until the commit
   * checks it. For an operator that goes on cutting until only triangles are
   * left, which are always flat (ops/triangulate.h). */
  bool flat_at_commit = false;
  /** With OnCommit and an open transaction: split_face and connect_loops don't
   * sort the radial cycles round the pieces of a face that is flat except for
   * rounding, which takes the triangles of the pieces and of all faces beside
   * them. The cycles are sorted once: by sort_cycles(), before the next
   * primitive of another kind, or when the innermost transaction commits. Until
   * then an edge has the right coedges, but maybe not in order.
   * What a cut would have been refused for, such as RadialTie, is found only
   * then, and refuses that primitive or commit. An operator that wants the
   * refusals of single cuts repeats its work without the option
   * (cut_sorting_once in ops/op_support.h). Redo does what was done first. */
  bool cycles_at_commit = false;
  /** For tests: counts what the checks for crossing faces do (Local and OnCommit). */
  CrossingWork *crossing_work = nullptr;
};

/** A container for embed(): a face, a region (by index; needs current
 * regions), or none. */
struct EmbedTarget {
  enum class Kind : uint8_t { None, Face, Region };
  Kind kind = Kind::None;
  uint32_t index = NONE;
  static EmbedTarget face(FaceRef f)
  {
    return {Kind::Face, f.i};
  }
  static EmbedTarget region(RegionRef r)
  {
    return {Kind::Region, r.i};
  }
};

} // namespace ubertopo::topo
