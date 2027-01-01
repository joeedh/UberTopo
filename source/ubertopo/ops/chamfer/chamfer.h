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
#include "ubertopo/ops/chamfer/corner_style.h"
#include "ubertopo/ops/issue.h"
#include "ubertopo/topo/edit/editor.h"

namespace ubertopo::ops {

/** What a new face has in the column ChamferInput::material_column. This also says which old face it follows: that face
 * gives it all its other columns, its flags, side hints and front, and the values at its corners. */
struct ChamferMaterial {
  enum class From : uint8_t {
    /** On a chamfer: its face on the larger side before the chamfers. A side is the face beside the edge. If the edge is
     * part of a straight line (see ChamferEdge::side_a), it is all faces on that side that touch the line, so that dividing
     * a face doesn't change the choice. If both sides have the same area, the side with the smallest face id wins.
     *
     * On an end face: see ChamferInput::corner_materials. */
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
   * with the smaller id if nobody stated what is solid.
   *
   * Several edges can lie in one straight line, one after the other, with faces in only two planes. All edges of the line,
   * chamfered or not, then have side A on the same side: that of the chamfered edge with the smallest id that has a side_a,
   * or else that of the edge with the smallest id. An edge's own side_a always counts for that edge. The rim of an open
   * sheet can be part of the line. It has no side A, but the line goes on behind it. At a vertex where several fans of faces
   * touch, the line goes on only if a chamfer ends there in the line's own fan. */
  topo::FaceRef side_a;
  /** Instead of ChamferInput::material. */
  std::optional<ChamferMaterial> material;
};

/** How the chamfers meet at a vertex (plan docs/plans/2026-12-30-chamfers/corner-styles.md). With only one chamfer at the
 * vertex, or in the middle of a straight edge, all styles are the same, and count as Point. */
enum class ChamferCornerStyle : uint8_t {
  /** Flat where both convex and concave edges are chamfered, otherwise Point.
   *
   * If the complex takes only exactly flat faces and rounding has bent one, all chamfers are made again, with Flat at every
   * corner that is Automatic (ChamferResult::flat_for_rounding). */
  Automatic,
  /** The planes of the chamfers and faces meet each other. If there are several ways, one can be chosen. */
  Point,
  /** A patch through the points where the chamfers' borders meet on the faces. With three edges it is a triangle. */
  Flat,
  /** Each chamfer ends square to its edge, and a patch fills what is left. */
  Square,
};

/** What to do at one corner, instead of what the rest of the input says. */
struct ChamferCornerChoice {
  /** An end of a chamfered edge. If several fans of faces touch in the vertex, the style is for all of them. */
  topo::VertRef vertex;
  /** Instead of ChamferInput::corner_style. */
  std::optional<ChamferCornerStyle> style;
  /** The way to use instead of the best one. Only with Point, or without a style, which then means Point.
   *
   * If several fans of faces touch in the vertex, it is for the fan that has the faces and edges in the way's name, and the
   * others use their best way. If no fan has them, all use their best way and report ChamferResult::Corner::fell_back. */
  std::optional<CornerWayName> way;
};

/** The material of the small faces at a corner: the one that closes a chamfer's end, or those of a patch. */
struct ChamferCornerMaterial {
  /** An end of a chamfered edge. If several fans of faces touch in the vertex, the material is for all of them. */
  topo::VertRef vertex;
  ChamferMaterial material;
};

struct ChamferInput {
  std::span<const ChamferEdge> edges;
  /** For all corners. If Flat or Square doesn't fit at a corner, that corner uses Point. */
  ChamferCornerStyle corner_style = ChamferCornerStyle::Automatic;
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
   * nothing.
   *
   * All of this is true of patches too. All chamfers at the corner count for a patch, and all its faces get the same. */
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
  BadChoice,   /* a choice for a vertex that isn't an end of a chamfered edge, a second one for the same vertex, or a way
                * together with a style other than Point */
  NoColumn,    /* faces have no column ChamferInput::material_column */
  ColumnGroup, /* only another kind of element has it */
  BadColumn,   /* it is builtin, holds refs, or is one that UberTopo flags for itself */
  ValueSize,   /* a custom value hasn't as many bytes as an element of the column */
  CustomWithoutColumn, /* a custom value, but no material_column */
  BadOverride, /* a material for a vertex that isn't an end of a chamfered edge, or a second one for the same vertex */
  /* The body. If several fans of faces touch in a vertex, only those with a chamfered edge count. */
  CurvedEdge,  /* an edge at a corner is curved */
  SurfacedFace, /* a face at a corner has a surface */
  BentFace,    /* a face at a corner isn't flat */
  WireEdge,    /* an edge at a corner has no faces. This counts in any case, since the edge would hang in the air */
  ManyFaces,   /* an edge at a corner has three or more faces */
  VirtualFace, /* a face at a corner is virtual, or fills an opening */
  FlatEdge,    /* a chamfered edge lies between two faces in one plane */
  FoldedFaces, /* two neighbouring faces lie on each other */
  FacesCross,  /* the faces at a corner touch or cross each other already */
  EdgesInLine, /* two parts of a straight edge meet at the vertex, and each has the larger distance on one of the two sides */
  OpenEdge,    /* an edge to chamfer has only one face, because the edge lies on the rim of an open sheet */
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
  /** A small face at a corner. */
  struct Closing {
    enum class Kind : uint8_t {
      EndFace, /* closes the end of a chamfer. A corner has at most one, and only with Point */
      Patch,   /* the patch of Flat or Square, or one of its triangles */
    };
    ident::PersistentId face;
    /** The old face that it follows. */
    ident::PersistentId follows;
    Kind kind = Kind::EndFace;
  };
  /** One fan at an end of a chamfered edge: faces that are connected by edges at the vertex. Most vertices have only one. */
  struct Corner {
    /** The old vertex, and the vertices that the fan has in its place. */
    ident::PersistentId vertex;
    litestl::util::Vector<ident::PersistentId> verts;
    /** The old vertex still exists. The old vertex can only stay if it has several fans, and then this flag has the
     * same value for all of the fans. The cause is a fan without a chamfered edge, or a fan with a point at the old
     * vertex's position. In the second case `verts` has the old vertex too. */
    bool vertex_stays = false;
    /** The style that was used, never Automatic. */
    ChamferCornerStyle style = ChamferCornerStyle::Point;
    /** With Flat and Square it is empty if the chamfers' ends meet without a patch. */
    litestl::util::Vector<Closing> closing;
    /** All ways that there were, the best first, and which one was used. Empty unless the style is Point. */
    litestl::util::Vector<CornerWayName> ways;
    uint32_t used = 0;
    /** The chosen way isn't possible, so the best one was used. Or the style that was asked for doesn't fit, so it is
     * Point. Automatic asks for Flat where convex and concave edges are chamfered. */
    bool fell_back = false;
    /** Why the style doesn't fit. */
    CornerMisfit why = CornerMisfit::None;
  };
  /** In the order of the input's edges. */
  litestl::util::Vector<Chamfer> chamfers;
  /** Automatic means Flat at all corners here, because rounding would have bent a face with Point. */
  bool flat_for_rounding = false;
  /** All ends of the chamfered edges, sorted by the vertex's id. If several fans at a vertex have a chamfered edge, each has an
   * entry, sorted by the fan's smallest face id. */
  litestl::util::Vector<Corner> corners;

  ChamferRefusal refusal = ChamferRefusal::None;
  /** The code that chamfer() returned, and the edge, face or vertex that a refusal is about. It is always one that the body
   * has: a chamfer is named by its edge, and an end face, a patch or a new vertex by the old vertex. */
  OpIssue issue;
  /** If two faces would cross or touch, the other one, named in the same way. Empty if both have the same name, such as two
   * small faces at one corner. If a wire would cross a face, the face. */
  ident::PersistentId other;
  ident::ElemKind other_kind = ident::ElemKind::Face;
  /** One sentence that says what is wrong. issue.detail is the same or more general. */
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
 *   own lines. How the planes meet at a vertex is solve_corner()'s to find, or solve_corner_style()'s if the corner has a
 *   style with a patch.
 * - A straight edge can be divided by vertices, and the faces beside it by edges in their plane. Each part that is
 *   chamfered gets a face of its own. Where two of them meet, an edge runs across, to the end of the nearest edge that
 *   divides a face there. Where a chamfer stops or its distances change, an end face closes the step.
 * - The faces around the ends are made again with their ids, holes, flags, side hints and values, and so are the edges
 *   that end there. The old vertices are replaced by new ones.
 * - Several fans of faces can touch in a vertex, without a common edge there. Each fan with a chamfered edge gets a corner of
 *   its own, as if the others weren't there. The other fans don't change and keep the vertex. If chamfers of two fans
 *   touch or cross, the validation refuses them.
 * - A chamfer can end at the rim of an open sheet. The two rim edges at the vertex get shorter or longer along their lines,
 *   and new edges with one face join their ends. All of these lie in the plane of the two rim edges. If those are in one
 *   line, the plane goes from it straight away from the faces that end there.
 * - A solid stays solid, although all its faces may be new (Editor::set_side_regions).
 * - A new vertex gets the values of the old one. A new corner of an old face gets its values from that face's own corners:
 *   along the old edge that it is on (extended if the edge got longer), otherwise in the triangle of the face that holds it.
 *   Each column follows the editor's rule for PropEvent::Interp. A column that can't be interpolated copies the nearest
 *   corner.
 * - A chamfer and an end face get the columns of the face they follow, and of its sides and outer loop. Their corners get
 *   values as if they were unfolded into that face's plane: a chamfer about its contact line, an end face about the edge
 *   that it shares with the chamfer it follows. So a UV layout keeps its lengths, but can overlap itself.
 * - The faces of a patch get the same from the face they follow. One of them is unfolded like an end face, about its edge
 *   with the largest chamfer among those that the corner's material comes from. The others are unfolded about the edges
 *   between them. So in a UV layout the patch is one piece, and continues that chamfer.
 * - If SideA or SideB is set for the corner, that chamfer may follow its other face. The end face or patch is then where it
 *   would be if the chamfer followed the same face. So it touches the followed face in the layout, but not the chamfer.
 * - A new edge gets the values of the old edge between the two faces that the faces beside it follow. If they follow the
 *   same face, it gets default values. So seams and sharp edges go on around the chamfer, on one side of it. A new edge at a
 *   rim gets the values of the old rim edge of the face that the face beside it follows.
 * - New ids come from the seed and the old elements' ids, and at a corner with a patch also from its style. The result is
 *   the same for any order of the edges.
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
