#pragma once

/** \file
 * Chamfers on the edges of a body (plan docs/plans/2026-12-30-chamfers.md, stage 2). No coredcc.
 *
 * chamfer() runs in one transaction, nested in the caller's if one is open, with ValidateMode::OnCommit. A caller with
 * an open transaction must have it in OnCommit too. All corners are solved and all lengths are checked before anything
 * changes. A refusal leaves the body as it was, and names elements by their ids. */

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

#include "litestl/util/vector.h"
#include "ubertopo/ident/id.h"
#include "ubertopo/ops/chamfer/corner.h"
#include "ubertopo/ops/issue.h"
#include "ubertopo/topo/edit/editor.h"

namespace ubertopo::ops {

/** What a new face has in the column ChamferInput::material_column. This also says which old face it follows: that face
 * gives it all its other columns, its flags, side hints and front, and the values at its corners. */
struct ChamferMaterial {
  enum class From : uint8_t {
    /** On a chamfer: the larger of its two faces before the chamfers, or the one with the smaller id if both have the same
     * area. On an end face: see ChamferInput::corner_materials. */
    Automatic,
    SideA,
    SideB,
    /** As Automatic, and then the column gets `value`. */
    Custom,
  };
  From from = From::Automatic;
  /** The bytes of one element of the column, as ColumnBase::get_bytes writes them. Only for Custom. */
  std::span<const uint8_t> value;
};

/** One edge to chamfer. */
struct ChamferEdge {
  topo::EdgeRef edge;
  /** From the edge to the chamfer's two sides, measured on side A's face and on side B's, in the units of the
   * coordinates (steps on the lattice). */
  double distance[2] = {0, 0};
  /** The face that is side A. If it is empty, side A is the face on the left when walking along the edge, seen from
   * outside, from the end with the smaller id. Outside is where the body isn't solid, or in front of the edge's face
   * with the smaller id if nobody stated what is solid. */
  topo::FaceRef side_a;
  /** Instead of ChamferInput::material. */
  std::optional<ChamferMaterial> material;
};

/** Which way to use at a corner, instead of the best one. */
struct ChamferCornerChoice {
  /** An end of a chamfered edge. */
  topo::VertRef vertex;
  CornerWayName way;
};

/** The material of the small face that closes a chamfer's end, if the corner has one. */
struct ChamferCornerMaterial {
  /** An end of a chamfered edge. */
  topo::VertRef vertex;
  ChamferMaterial material;
};

struct ChamferInput {
  std::span<const ChamferEdge> edges;
  std::span<const ChamferCornerChoice> choices;
  /** Part of all new ids. */
  std::string_view seed;

  /** The dynamic column of faces that Custom writes and that end faces compare. Empty if there is none. */
  std::string_view material_column;
  /** For all chamfers. */
  ChamferMaterial material;
  /**
   * For end faces. Without an entry, or with Automatic, an end face gets what most of the chamfers next to it have in the
   * material column. If two values are as frequent, the one whose chamfers have the larger area together wins, then the one
   * with the chamfered edge of the smallest id. A chamfer's area here is the edge's length times the chamfer's width. The
   * end face follows the same face as the largest chamfer with that value. Without a material column, the faces that the
   * chamfers follow are counted.
   *
   * With SideA or SideB, the faces on that side of the chamfers are counted. An entry for a corner without an end face does
   * nothing. */
  std::span<const ChamferCornerMaterial> corner_materials;
};

/** Why nothing was chamfered. */
enum class ChamferRefusal : uint8_t {
  None,
  /* the input */
  NoEdges,
  DeadEdge,
  EdgeTwice,   /* an edge is given twice */
  BadDistance, /* a distance isn't positive and finite */
  NotASide,    /* ChamferEdge::side_a isn't a face of the edge */
  BadChoice,   /* a choice for a vertex that isn't an end of a chamfered edge, or a second one for the same vertex */
  NoColumn,    /* faces have no column ChamferInput::material_column */
  ColumnGroup, /* only another kind of element has it */
  BadColumn,   /* it is builtin, holds refs, or is one that UberTopo flags for itself */
  ValueSize,   /* a custom value hasn't as many bytes as an element of the column */
  CustomWithoutColumn, /* a custom value, but no material_column */
  BadOverride, /* a material for a vertex that isn't an end of a chamfered edge, or a second one for the same vertex */
  /* the body */
  CurvedEdge,  /* an edge at a corner is curved */
  SurfacedFace, /* a face at a corner has a surface */
  BentFace,    /* a face at a corner isn't flat */
  WireEdge,    /* an edge at a corner has no faces */
  ManyFaces,   /* an edge at a corner has three or more faces */
  VirtualFace, /* a face at a corner is virtual, or fills an opening */
  FlatEdge,    /* a chamfered edge lies between two faces in one plane */
  FoldedFaces, /* two neighbouring faces lie on each other */
  FacesCross,  /* the faces at a corner touch or cross each other already */
  /* stage 3 of the plan makes these work */
  OpenEdge,    /* an edge at a corner has one face: the rim of an open sheet */
  SeveralFans, /* several groups of faces touch only in the vertex */
  EdgesInLine, /* the vertex is in the middle of a straight edge */
  /* the result */
  NoWay,         /* the chamfers can't be joined at a corner */
  TooManyPlanes, /* too many faces and chamfers meet at a corner */
  BadCorner,     /* the corner makes no sense to the solver, for example because the distances are close to rounding */
  TooLong,       /* an edge isn't long enough; ChamferResult::scale says which distances would fit */
  IdTaken,       /* a new element's id is used already: use another seed */
  Edit,          /* the editor or the validation refused; ChamferResult::issue has its code */
};

/** The refusal's name, as in the enum. */
const char *chamfer_refusal_name(ChamferRefusal r);

struct ChamferResult {
  struct Chamfer {
    /** The edge that is gone, and the face in its place. */
    ident::PersistentId edge, face;
    /** The face that the chamfer has its front, flags, side hints and values from. */
    ident::PersistentId follows;
  };
  struct Corner {
    /** The vertex that is gone, and those in its place. */
    ident::PersistentId vertex;
    litestl::util::Vector<ident::PersistentId> verts;
    /** The small face that closes the end of a chamfer, and the face that it follows. No ids if there is none. */
    ident::PersistentId end_face, end_follows;
    /** All ways that there were, the best first, and which one was used. */
    litestl::util::Vector<CornerWayName> ways;
    uint32_t used = 0;
    /** The chosen way isn't possible, so the best one was used. */
    bool fell_back = false;
  };
  /** In the order of the input's edges. */
  litestl::util::Vector<Chamfer> chamfers;
  /** All ends of the chamfered edges, sorted by the vertex's id. */
  litestl::util::Vector<Corner> corners;

  ChamferRefusal refusal = ChamferRefusal::None;
  /** The code that chamfer() returned, and the edge, face or vertex that a refusal is about. */
  OpIssue issue;
  /** If two faces would cross or touch, the other one. */
  ident::PersistentId other;
  /** One sentence that says what is wrong. issue.detail is the same or, if the corner solver refused, more general. */
  std::string message;
  /** For TooLong: all distances times this would fit, as far as the lengths of edges tell. */
  double scale = 0;
};

/** The id that all new ids come from: derive(GeneratorEmit, "ubertopo.complex.chamfer", seed). */
ident::PersistentId chamfer_root(std::string_view seed);

/**
 * Chamfers straight edges between flat faces.
 *
 * - A chamfer is a plane, fixed by its two distances. The other edges at its ends get shorter or longer along their
 *   own lines. How the planes meet at a vertex is solve_corner()'s to find.
 * - The faces around the ends are made again with their ids, holes, flags, side hints and values, and so are the edges
 *   that end there. The old vertices are replaced by new ones.
 * - A solid stays solid, although all its faces may be new (Editor::set_side_regions).
 * - A new vertex gets the values of the old one. A new corner of an old face gets its values from that face's own corners:
 *   along the old edge that it is on (extended if the edge got longer), otherwise in the triangle of the face that holds it.
 *   Each column follows the editor's rule for PropEvent::Interp. A column that can't be interpolated copies the nearest
 *   corner.
 * - A chamfer and an end face get the columns of the face they follow, and of its sides and outer loop. Their corners get
 *   values as if they were unfolded into that face's plane: a chamfer about its contact line, an end face about the edge
 *   that it shares with the chamfer it follows. So a UV layout keeps its lengths, but can overlap itself.
 * - A new edge gets the values of the old edge between the two faces that the faces beside it follow. If they follow the
 *   same face, it gets default values. So seams and sharp edges go on around the chamfer, on one side of it.
 * - New ids come from the seed and the old elements' ids. The result is the same for any order of the edges.
 *
 * It is refused if an edge at one of the ends, or a face there, is of a kind that ChamferRefusal lists.
 */
template <geom::CoordType C>
topo::EditCode chamfer(topo::Editor<C> &ed, const ChamferInput &input, ChamferResult &out);

extern template topo::EditCode chamfer<double>(topo::Editor<double> &, const ChamferInput &, ChamferResult &);
extern template topo::EditCode chamfer<float>(topo::Editor<float> &, const ChamferInput &, ChamferResult &);
extern template topo::EditCode chamfer<geom::Lattice>(topo::Editor<geom::Lattice> &, const ChamferInput &,
                                                      ChamferResult &);

} // namespace ubertopo::ops
