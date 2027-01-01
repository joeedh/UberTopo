#pragma once

/* Shared types of the editor (plan P3a): group ids, result codes, the
 * failure report, op records (for redo) and lineage records. */

#include <cstdint>
#include <vector>

#include "litestl/util/vector.h"
#include "ubertopo/geom/coord.h"
#include "ubertopo/ident/id.h"
#include "ubertopo/ident/ref.h"
#include "ubertopo/topo/validate.h"

namespace ubertopo::topo {

/** The attribute groups of a complex, in a fixed order (captures, roots). */
enum class Grp : uint8_t { Verts, Edges, Coedges, Loops, Faces, Sides, Shells, Regions, Global };
inline constexpr uint32_t kGroupCount = 9;

enum class EditCode : uint16_t {
  Ok,
  /* transactions and journal */
  Frozen,          /* the complex is frozen: thaw it first */
  NoTransaction,   /* commit/rollback without begin */
  OpenTransaction, /* undo/redo/barrier inside an open transaction */
  SchemaChanged,   /* columns were added or removed inside a transaction */
  NothingToUndo,
  NothingToRedo,
  JournalStale, /* the complex changed outside the editor since the transaction */
  NotOnTop,     /* undo_expect/redo_expect: the named transaction is not the next one */
  /* arguments */
  DeadElement,  /* an argument names a freed or out-of-range slot */
  DuplicateId,  /* a new element's persistent ID is already used */
  BadArgument,  /* malformed argument (side, column, sizes) */
  BadCoordinate, /* a position isn't finite, or is too large for the exact predicates (geom::to_input) */
  /* preconditions */
  NotIsolated,       /* kill_vertex / embed: the vertex has edges */
  NotWire,           /* the edge has coedges */
  SameVertex,        /* make_edge(a, a) */
  EdgeExists,        /* an edge already joins the two vertices */
  NotOnEdge,         /* split_edge: the point isn't strictly inside the edge */
  NotJoinable,       /* join_edge / join_faces preconditions */
  Incompatible,      /* merged elements differ in flags, containers or hints */
  NotInLoop,         /* split_face: a or b isn't on the face's outer loop */
  Adjacent,          /* split_face: a and b are adjacent along the loop */
  NotOuterLoop,      /* split_face: the vertices lie on a hole loop */
  BadLoop,           /* make_face: loop too short, missing edge, repeated vertex */
  EdgeUsedTwice,     /* make_face: a face would use an edge twice */
  ContainedElement,  /* make_face over embedded vertices / wires */
  FaceHasInclusions, /* kill_face: vertices or wires are embedded in the face */
  HintInUse,         /* removing the last carrier of a container hint */
  UnhintedRegion,    /* embed into a region no hint names */
  RegionsDirty,      /* the operation needs current regions */
  ReservedFaceFlags, /* the caller set the projection bits */
  InclusionOnChord,  /* split_face: an embedded element lies on the chord */
  HoleOnChord,       /* split_face: a hole touches a child's outer loop */
  BadRule,           /* a propagation rule doesn't fit the column type */
  CurvedEdge,        /* split_edge on an edge with a carrier: use split_edge_at (P4a) */
  /* geometry */
  NonPlanarFace,
  NotProjectable,
  HoleOrientation,
  DegenerateLoop,
  RadialTie, /* Radial sort found two faces at exactly the same angle around one edge. */
  /* P3b */
  ChainNotSimple, /* an imprint/hole chain repeats, branches or is disconnected */
  NotEmbedded,    /* a chain element is not embedded in the face */
  HoleInside,     /* a hole would be nested in a new hole or island (refused) */
  EdgeShared,     /* a hole's edges or vertices belong to other faces */
  Coincident,     /* A weld was given a vertex pair with differing positions. */
  /* P4b */
  SurfacedFace, /* the edit would touch a face with a surface (plan P4b §5.2, OI-P4b-2) */
  /* results */
  Invalid,         /* the edit produced an invalid complex (see report().validation) */
  RegionsFailed,   /* build_regions failed (see report().region_code) */
  PropagationFailed,
};

const char *edit_code_name(EditCode c);

namespace edit_detail {
/** The report's detail for BadCoordinate. */
inline constexpr const char *kBadCoordinate = "a coordinate isn't finite, or is too large to compute with exactly";
/** The report's detail when rebuild_regions refuses a crossing (CrossingNote::now_solid). */
inline constexpr const char *kNowSolid =
    "The faces now enclose a solid, so they may no longer cross. An earlier move may have caused this.";
} // namespace edit_detail

/** Details of the last failure. */
struct EditReport {
  EditCode code = EditCode::Ok;
  ident::ElemKind kind = ident::ElemKind::Vertex;
  uint32_t index = NONE;
  ValidationReport validation; /* for Invalid */
  int region_code = -1;        /* RegionCode for RegionsFailed */
  const char *detail = nullptr;
  /** For NonPlanarFace: how far the face's corners are from the plane midway
   * between them (FaceFlatness::off), or 0 if that isn't known. */
  double off = 0;
};

/** Journaled operations (redo re-executes them). */
enum class OpKind : uint8_t {
  MakeVertex,
  KillVertex,
  MakeEdge,
  KillEdge,
  SetPosition,
  EmbedVertex,
  EmbedEdge,
  SplitEdge,
  JoinEdge,
  MakeFace,
  KillFace,
  SplitFace,
  JoinFaces,
  FlipFace,
  SetSideHint,
  SetAttr,
  RebuildRegions,
  Compact,
  Imprint,
  Unimprint,
  AddHole,
  RemoveHole,
  Weld,
  /* P4a W6 */
  SetEdgeCurve, /* u: e, pool, slot, t0 lo, t0 hi, t1 lo, t1 hi (doubles as two words) */
  SplitEdgeAt,  /* u: e, t lo, t hi */
  /* P4b W5 */
  SetFaceSurface,  /* u: f, pool, slot, reversed, then (c, pool, slot) per listed pcurve */
  SetCoedgePcurve, /* u: c, pool, slot */
  /* plan connect-loops */
  ConnectLoops,    /* u: f, then the path */
  DisconnectLoops, /* u: e */
  /* P4c W2 */
  SetEdgeTol, /* u: e, tol lo, tol hi */
  /* a barrier (column_edit.h; its encoding is in editor_impl_columns.h) */
  EditColumns,
  /* W17 (Editor::set_attr_bulk): u: group, column, then the rows; bytes:
   * one value per row */
  SetAttrBulk,
  /* Editor::set_positions (forgedcc's script geometry plan §3.5): u: the
   * vertices; pts: their positions */
  SetPositions,
  /* Editor::split_edges (plan 2026-12-27-mesh-bands): u: six words a cut,
   * edge, axis + 1, t lo, t hi, at lo, at hi; ids: the keys given */
  SplitEdges,
  /* Editor::set_may_cross (plan 2026-12-28-crossing-sheets): u: the mark,
   * then the faces it changed */
  SetMayCross,
  /* Editor::set_side_regions (plan 2026-12-30-chamfers): u: the face, then the
   * regions of its two sides */
  SetSideRegions,
};

/** One cut of Editor::split_edges: @p edge at the fraction @p t of the way from
 * its first vertex (edge_verts) to its second. With an @p axis (0, 1 or 2) the
 * new vertex gets exactly the coordinate @p at there, so that cuts of many
 * edges by one plane square to an axis are exactly in the plane. */
struct EdgeCut {
  EdgeRef edge;
  double t = 0;
  int axis = -1;
  double at = 0;
};

/** Arguments of one operation: indices, IDs, points and raw bytes. The
 * payloads that hold PoolRefs: SetAttr bytes, which JournalRoots visits
 * through the column (plan P3 C9); SetEdgeCurve's and SetCoedgePcurve's
 * u[1], u[2]; SetFaceSurface's u[1], u[2] and each listed pcurve's pair. */
template <geom::CoordType C> struct OpRecord {
  OpKind kind;
  bool sort_later = false; /* it left its radial cycles to be sorted later (EditorOptions::cycles_at_commit) */
  litestl::util::Vector<uint32_t, 8> u;
  litestl::util::Vector<ident::PersistentId, 4> ids;
  litestl::util::Vector<geom::Point<C>, 2> pts;
  std::vector<uint8_t> bytes;
};

enum class LineageKind : uint8_t { Split, Merge };

/** ID lineage: @p child was derived from @p parent by a split or a merge. */
struct Lineage {
  ident::PersistentId parent, child;
  ident::ElemKind kind;
  LineageKind how;
};

} // namespace ubertopo::topo
