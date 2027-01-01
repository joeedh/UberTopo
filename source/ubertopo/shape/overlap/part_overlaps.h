#pragma once

/** \file
 * Which placed parts of generated objects stand in each other, in groups
 * (docs/plans/2026-12-29-parts-in-each-other.md, stage 2). It changes nothing and doesn't decide what is a mistake.
 *
 * - Everything that a body encloses counts as solid, its rooms too. So a camera in a room is in the building.
 * - Two parts overlap if a ball with a diameter over the tolerance fits inside both (topo/query/overlap.h). Parts that
 *   only touch don't.
 * - A group is a pair of tables, together with the materials of the faces that are crossed on each side. So a pole that
 *   goes through the asphalt of the road isn't in the group of those that go through grass, although road and grass are
 *   one body. Faces between two spaces of one body don't count: only its outer faces can be crossed.
 * - The same parts give the same answer in any order: all parts and pairs are sorted first. */

#include "ubertopo/shape/draw/placed_mesh.h"

#include "litestl/math/vector.h"

#include <span>

namespace ubertopo::shape {

/** A part as the caller hands it over. A PlacedMesh::Placement has all but the texts and the number of the object. */
struct OverlapPart {
  /** A number of the caller for the object, which also sorts: it has to be the same in every call for the same scene. */
  int object = 0;
  /** PlacedBody::table. */
  string table;
  /** Only for sorting. The answer names parts by their place in the input. */
  string row_key, copy_row_key;
  ident::PersistentId id;
  proc::ObjectPtr body;
  /** From the metres of the body to those of the space in which all parts are compared: that of the world, say. */
  proc::FrameMatrix matrix;
  /** PlacedBody::material: for faces that have none of their own. */
  string material;
  /** Only pairs with at least one part that is asked for are compared. */
  bool asked = true;
};

struct PartOverlapOptions {
  /** In metres. */
  double tolerance = 0.001;
  /** The limit for all pairs together, in units of topo::Overlap::work. The pairs of tables take turns, one pair of parts
   * each time, until it is used up. A pair that has been started is finished. */
  uint64_t total_work = 30'000'000;
  /** For one pair: to find an answer, and to find a wider ball after that. */
  uint64_t pair_work = 200'000, measure_work = 1'000;
  /** How many pairs a group names. */
  int pairs_per_group = 3;
};

struct PartOverlaps {
  /** A table of an object, or a single body. */
  struct Table {
    int object = 0;
    string name;
    /** Its parts that have faces, and those of them that can't be compared: they enclose nothing, or a face of theirs
     * couldn't be split into triangles or placed. */
    int parts = 0, open = 0, broken = 0;
    uint64_t wires = 0;
  };
  /** One of the two sides of a group. */
  struct Side {
    /** A place in `tables`. */
    int table = 0;
    /** The materials of its faces that the other side crosses, sorted by their bytes. An empty name marks a face with
     * no stated material. Without any, the parts overlap but cross no face of each other. */
    Vector<string, 2> crossed;
    /** How many of its parts are in the group, each once. The two sides report the same count if both sides are one
     * table. */
    int parts = 0;
    /** How many of those stand wholly inside the other part. */
    int inside = 0;
  };
  struct Pair {
    /** Places in the input. The first belongs to the first side. */
    int part[2] = {-1, -1};
    /** Of the ball that was found inside both, and its middle. */
    double diameter = 0;
    litestl::math::double3 at;
  };
  struct Group {
    Side side[2];
    /** How many pairs of parts overlap. */
    int pairs = 0;
    double widest = 0;
    /** The widest pairs, the widest first. */
    Vector<Pair, 3> examples;
  };
  /** Pairs of parts without an answer. */
  struct Rest {
    int table[2] = {0, 0};
    /** The search was given up because of `pair_work`. */
    uint64_t undecided = 0;
    /** Not compared because of `total_work`. */
    uint64_t skipped = 0;
  };
  /** Two objects that show the same parts in the same place. Those aren't compared with themselves. */
  struct SamePlace {
    int object[2] = {0, 0};
    int parts = 0;
  };

  /** Sorted by object and name. */
  Vector<Table> tables;
  /** Those come first in which the smallest share of a table's parts overlaps, and those with whole tables last. After
   * them come the groups of two tables with one part each. */
  Vector<Group> groups;
  /** In the order of the tables. */
  Vector<Rest> rest;
  Vector<SamePlace> same_place;
  /** The one that was used. Rounding at a far-off place can force a value larger than the requested one. */
  double tolerance = 0;
  /** Pairs of parts whose boxes meet, and those that were compared. */
  uint64_t pairs = 0, compared = 0;
  /** The units of topo::Overlap::work, and how many pairs of triangles were looked at for the materials. */
  uint64_t work = 0, triangle_pairs = 0;
  /** Milliseconds: making the solids, comparing (with placing), and finding the materials. Not part of the answer. */
  double solids_ms = 0, compare_ms = 0, materials_ms = 0;
};

/** @p parts has each part once, as PlacedMesh::placements does. They only need to live during the call. */
PartOverlaps find_part_overlaps(std::span<const OverlapPart> parts, const PartOverlapOptions &options = {});

} // namespace ubertopo::shape
