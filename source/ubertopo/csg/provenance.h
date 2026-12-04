#pragma once

/* Which elements of the operands the elements of a result are parts of (plan
 * 2026-11-25-boolean-repair §4). */

#include "ubertopo/csg/names.h"

namespace ubertopo::csg {

struct Provenance {
  struct Vertex {
    uint32_t leaf = kNone, vert = kNone; /* leaf kNone: from none */
  };
  struct Edge {
    uint32_t leaf = kNone, edge = kNone;
    double part = 0; /* of the operand's edge */
  };
  struct Face {
    uint32_t leaf = kNone, face = kNone;
    bool reversed = false;
    double part = 0;
  };

  litestl::util::Vector<Vertex> verts; /* by point */
  litestl::util::Vector<Edge> edges;   /* by result edge */
  litestl::util::Vector<Face> faces;   /* by result face */
  /* the other operand edges that a result edge is on (where it merges
   * several), by result edge from also_off[x] to also_off[x + 1] */
  litestl::util::Vector<Edge> also;
  litestl::util::Vector<uint32_t> also_off;
  /* of the corners of the result's faces, face after face, each in the order
   * of its pts: in the coedges of the face's operand (faces[f].leaf); face f's
   * are from corner_off[f] to corner_off[f + 1] */
  litestl::util::Vector<CornerSource> corners;
  litestl::util::Vector<uint32_t> corner_off;
};

/** Of a result of operands. Without names (of vertices and edges): faces only.
 * A corner of a result face is one of its source face's corners (a point the
 * source face has, as Input::corner_src says), or on an edge of it between two
 * adjacent corners (interpolated by length), or nothing (inside the face). */
void find_provenance(const Arrangement &a, const Result &result, const Names &names, Provenance &out);

/** Of a result whose arrangement is that of another result's faces: what
 * Polygon::face, SrcEdge::edge and SrcVert::vert are there (a point) is known
 * by @p before. Pieces of an edge share what it has. Faces share what their
 * @p root has, a face of a first result (@p first); what was outside of a solid
 * still is. Corners are found as find_provenance finds them, from the corners
 * that read_rounded gave the polygons (@p before's). */
void compose_provenance(const Provenance &before, const Provenance &first, std::span<const uint32_t> root,
                        const Arrangement &a, const Result &result, const Names &names, Provenance &out);

} // namespace ubertopo::csg
