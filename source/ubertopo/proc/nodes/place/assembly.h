#pragma once

/* Several tables of instances that belong together, such as poles, arms and insulators. This file has two things:
 *
 * - The reader for hosts: what a program needs that shows the placements of a graph
 *   (docs/plans/2026-12-24-placement-record/record.md, "The reader for hosts"). It is called after a run, so nothing
 *   that it finds stops one. An op that moves instances sees only its own table. Here parts are found that were left
 *   behind.
 * - The type `assembly`, a list of such tables as one value, for ops that need all of them
 *   (docs/plans/2026-12-24-barriers-and-power-lines/ops.md). */

#include "ubertopo/proc/nodes/place/placement.h"

#include <span>

namespace ubertopo::proc {

struct AssemblyTable {
  /** What the messages call it. */
  std::string_view name;
  /** Not null. */
  const Collection *items = nullptr;
};

/** A row of one of the tables. */
struct AssemblyInstance {
  PersistentId id;
  /** The table has it. */
  const Prototype *prototype = nullptr;
  /** Where it stands, never relative to its parent. */
  Frame frame;
  /** Left and right are swapped before the frame applies. */
  bool mirrored = false;
  /** How many times as large as its prototype it is, from kLeastScale to kMostScale. This applies first of all. */
  double scale = 1;
  int table = 0, row = 0;
  /** The instance that it is attached to, or the null id. A part that was only placed has none. */
  PersistentId parent;
  /** Where the parent is in AssemblyList::instances, or -1 if it isn't there. */
  int parent_at = -1;

  /** Where the points of the prototype go. If the instance is mirrored, the determinant is negative, and its triangles
   * have to be wound the other way. */
  FrameMatrix matrix() const
  {
    return placement_matrix(frame, mirrored, scale);
  }
};

/** Why a part may be in the wrong place. PlacedConnectorMissing and PlacedApart are about parts that were only placed.
 * They can be meant, so they are hints. The others are about attached parts, and a host should show them as warnings.
 */
enum class AssemblyFault : uint8_t {
  /** Its parent isn't in any of the tables. */
  ParentMissing,
  /** Its prototype or that of its parent doesn't have the connector. */
  ConnectorMissing,
  /** The two connectors don't meet, or they aren't turned or shifted by the value of the joint. */
  ConnectorsApart,
  /** The prototype of the instance on which it was placed doesn't have the connector. */
  PlacedConnectorMissing,
  /** It doesn't stand on the connector on which it was placed. */
  PlacedApart,
  /** The value of its joint is outside the limits, or the least is above the most. */
  JointLimit,
  /** It is attached to itself, directly or through other parts. Only the parts of the loop are reported, and not those
   * that are attached to them. A step from a part that was only placed isn't followed. */
  Loop,
};
inline constexpr int kAssemblyFaults = 7;

/** All rows of one table with one fault. */
struct AssemblyReport {
  AssemblyFault fault;
  int table = 0;
  /** At least one, from the first to the last. */
  Vector<int, 1> rows;
  /** For a person. It has the number of rows and names the first one, with its joint or its loop if the fault is about
   * that. */
  string text;
};

/** The prototypes belong to the tables, which have to stay as long as this. */
struct AssemblyList {
  /** By table, then by row. */
  Vector<AssemblyInstance, 1> instances;
  /** By table, then by fault. At most one for each table and fault. */
  Vector<AssemblyReport, 1> reports;
};

/** How far apart the origins of two connectors that meet may be in each coordinate, in metres, and how much their
 * directions may differ in each component. Rounding in place.move stays far below both. */
inline constexpr double kMostApart = 0x1p-14;
inline constexpr double kMostTurned = 0x1p-20;

/** Lists the instances of all @p tables, and reports parts that no longer stand on their connectors, joints whose
 * values aren't allowed, and loops. The time grows evenly with the number of rows. A part that is reported is in the
 * list too. The result is false, with a reason and an empty list, if a table isn't one of instances, or if one id is
 * there twice. */
bool read_assembly(std::span<const AssemblyTable> tables, AssemblyList &out, string &why);

/* ---- The type `assembly` ---- */

inline constexpr const char *kAssemblyType = "assembly";

/** The value of the type `assembly`: tables of instances with names, in the order in which they were added. No name is
 * empty or there twice, read_placements() takes each table as one of instances, and no id is there twice. */
class AssemblyTables : public Object {
public:
  struct Table {
    string name;
    /** A Collection. */
    ObjectPtr items;
  };
  /** The tables as above. */
  explicit AssemblyTables(Vector<Table, 1> tables);

  int size() const
  {
    return int(tables_.size());
  }
  const string &name(int table) const
  {
    return tables_[table].name;
  }
  const Collection &items(int table) const
  {
    return static_cast<const Collection &>(*tables_[table].items);
  }
  const Vector<Table, 1> &tables() const
  {
    return tables_;
  }
  /** Of all tables together. */
  int64_t row_count() const;
  /** For read_assembly(). They point into this value. */
  Vector<AssemblyTable, 1> views() const;
  /** Without the collections, which are parts of the value (TypeFns::parts). */
  int64_t bytes() const;

private:
  Vector<Table, 1> tables_;
};

/** The ids of all instances are the value's elements, as in a collection. The collections are its parts. */
TypeFns assembly_fns();

/** Adds the type `assembly` and the ops `assembly.add` and `switch.assembly`. The table needs the types `coll`, `frame`
 * and `proto` first (add_placement_ops()). An assembly can't be in a prototype, as it holds prototypes itself. */
bool add_assembly_ops(OpTable &table, string &why);

/** What assembly.place writes: a `ref` to the row of its `frames` on which the copy stands. If a copy is copied again,
 * it leads to the frame of the last copying. */
inline constexpr const char *kCopyOfColumn = "copy_of";
/** The list type of assembly.place: which joint gets its value from which column of the frames. Its fields are `joint`
 * (a string, the key of the entry), `column` (a string; empty: the column with the joint's name), and `times` and
 * `plus` (floats, 1 and 0 if they aren't given). A joint's value is number * times + plus. */
inline constexpr const char *kPoseType = "pose";
/** Adds the list type `pose` with its op `pose.add`, and the exact op `assembly.place`. The table needs
 * add_assembly_ops() first, which doesn't call this function, so that the ops before it keep their places in the
 * table. */
bool add_assembly_place(OpTable &table, string &why);
/** Adds the exact op `assembly.table`, which gives the table `name` of an assembly. It is the same value that is in the
 * assembly, so the ids stay, and with them the keys of the copies (RunOptions::copy_row_keys). The table needs
 * add_assembly_ops() first, which doesn't call this function either. */
bool add_assembly_table(OpTable &table, string &why);
/** The most tables that assembly.merge gives, and the most bytes in a name that it makes. */
inline constexpr int kMostMergedTables = 4096;
inline constexpr int kMostMergedName = 4096;
/** Adds the exact op `assembly.merge`: the tables of `first`, and then those of `second` with `prefix` before their
 * names. The tables are the same values, as with `assembly.table`. An id or a name that both have is an error. The table
 * needs add_assembly_ops() first, which doesn't call this function either. */
bool add_assembly_merge(OpTable &table, string &why);

} // namespace ubertopo::proc
