#include "ubertopo/proc/nodes/assembly.h"

#include <cmath>

namespace ubertopo::proc {

/* False for a NaN. */
static bool is_near(double a, double b, double most)
{
  return std::fabs(a - b) <= most;
}

static bool same_origin(const Frame &a, const Frame &b)
{
  return is_near(a.at[0], b.at[0], kMostApart) && is_near(a.at[1], b.at[1], kMostApart) &&
         is_near(a.at[2], b.at[2], kMostApart);
}

/* Whether the direction @p axis (0: x, 2: z) of @p a is that of @p b, or the opposite one if @p sign is -1. */
static bool same_direction(const FrameMatrix &a, const FrameMatrix &b, int axis, double sign)
{
  return is_near(a.m[0][axis], sign * b.m[0][axis], kMostTurned) &&
         is_near(a.m[1][axis], sign * b.m[1][axis], kMostTurned) &&
         is_near(a.m[2][axis], sign * b.m[2][axis], kMostTurned);
}

/* The rows of a table, and where the first of them is in the list. */
struct TableRows {
  Placements rows;
  int first = 0;
};

/* A row of one of the tables. */
struct RowAt {
  const Placements &items;
  int row;
};

/* What is wrong with a part that is attached to @p parent. False if nothing is. */
static bool attached_fault(const RowAt &part, const RowAt &parent, AssemblyFault &fault)
{
  const Placements &items = part.items;
  const Connector *own = items.prototype(part.row).find(items.mate_connector->text(part.row));
  const Connector *there = parent.items.prototype(parent.row).find(items.attached_connector->text(part.row));
  if (!own || !there) {
    fault = AssemblyFault::ConnectorMissing;
    return true;
  }
  const Frame target = parent.items.frame_on(parent.row, with_gap(*there, items.mate_offset->number(part.row)));
  const Frame got = items.connector_frame(part.row, *own);
  const FrameMatrix a = matrix_of(target), b = matrix_of(got);
  fault = AssemblyFault::ConnectorsApart;
  return !same_origin(target, got) || !same_direction(a, b, 2, -1) || !same_direction(a, b, 0, 1);
}

/* The same for a part that was only placed on @p parent. A sign may face any way on its post, so only the z directions
 * have to agree. */
static bool placed_fault(const RowAt &part, const RowAt &parent, AssemblyFault &fault)
{
  const Connector *there = parent.items.prototype(parent.row).find(part.items.connector->text(part.row));
  if (!there) {
    fault = AssemblyFault::PlacedConnectorMissing;
    return true;
  }
  const Frame target = parent.items.connector_frame(parent.row, *there), got = part.items.frame(part.row);
  fault = AssemblyFault::PlacedApart;
  return !same_origin(target, got) || !same_direction(matrix_of(target), matrix_of(got), 2, 1);
}

static const char *fault_text(AssemblyFault fault)
{
  switch (fault) {
  case AssemblyFault::ParentMissing:
    return "attached to an instance that isn't in any of the tables";
  case AssemblyFault::ConnectorMissing:
    return "attached by a connector that the prototype of the part or of its parent doesn't have";
  case AssemblyFault::ConnectorsApart:
    return "attached, but the two connectors don't meet, as the part or its parent was moved afterwards";
  case AssemblyFault::PlacedConnectorMissing:
    return "placed on a connector that the prototype of the instance there doesn't have";
  case AssemblyFault::PlacedApart:
    return "placed on a connector, but no longer there; if that is meant, take out the columns \"connector_of\" and "
           "\"connector\" with attr.remove";
  }
  return "";
}

/* `arms: attached, but …: 3 rows, the first is row 2 (id …)` */
static string report_text(const AssemblyReport &report, const AssemblyTable &table)
{
  string out;
  append(out, table.name);
  append(out, ": ");
  append(out, fault_text(report.fault));
  append(out, ": ");
  if (report.rows.size() > 1) {
    append_int(out, int64_t(report.rows.size()));
    append(out, " rows, the first is ");
  }
  append_row(out, *table.items->ids(), report.rows[0]);
  return out;
}

bool read_assembly(std::span<const AssemblyTable> tables, AssemblyList &out, string &why)
{
  out = AssemblyList();
  why = "";
  Vector<TableRows, 1> all;
  int count = 0;
  for (const AssemblyTable &table : tables) {
    TableRows rows;
    rows.first = count;
    if (!read_placements(*table.items, table.name, PlacementRows::Instances, rows.rows, why)) {
      return false;
    }
    count += rows.rows.size();
    all.append(rows);
  }

  AssemblyList list;
  list.instances.reserve_exact(size_t(count));
  litestl::util::Map<PersistentId, int> places;
  places.reserve(size_t(count));
  for (int t = 0; t < int(all.size()); t++) {
    const Placements &items = all[t].rows;
    for (int row = 0; row < items.size(); row++) {
      AssemblyInstance made;
      made.id = items.id(row);
      made.prototype = &items.prototype(row);
      made.frame = items.frame(row);
      made.mirrored = items.is_mirrored(row);
      made.table = t;
      made.row = row;
      if (items.attached_to) {
        made.parent = (*items.attached_to->refs())[row];
      }
      if (!places.add(made.id, int(list.instances.size()))) {
        const AssemblyInstance &other = list.instances[places.lookup(made.id)];
        append(why, "the id ");
        append_hash(why, made.id);
        append(why, " is there twice, in row ");
        append_int(why, other.row);
        append(why, " of ");
        append_excerpt(why, tables[size_t(other.table)].name);
        append(why, " and in row ");
        append_int(why, row);
        append(why, " of ");
        append_excerpt(why, tables[size_t(t)].name);
        append(why, "; it can name only one instance");
        return false;
      }
      list.instances.append(made);
    }
  }

  for (int t = 0; t < int(all.size()); t++) {
    const Placements &items = all[t].rows;
    const Cells *refs = items.attached_to ? items.attached_to : items.connector_of;
    if (!refs) {
      continue;
    }
    AssemblyReport found[kAssemblyFaults];
    for (int row = 0; row < items.size(); row++) {
      const PersistentId id = (*refs->refs())[row];
      if (id == ident::kNoId) {
        continue;
      }
      const int *at = places.lookup_ptr(id);
      AssemblyFault fault = AssemblyFault::ParentMissing;
      bool is_wrong = !at && items.attached_to; /* the instance under a placed part may not be meant to be shown */
      if (at) {
        const AssemblyInstance &there = list.instances[*at];
        const RowAt part{items, row}, parent{all[there.table].rows, there.row};
        is_wrong = items.attached_to ? attached_fault(part, parent, fault) : placed_fault(part, parent, fault);
        if (items.attached_to) {
          list.instances[all[t].first + row].parent_at = *at;
        }
      }
      if (is_wrong) {
        found[int(fault)].rows.append(row);
      }
    }
    for (int i = 0; i < kAssemblyFaults; i++) {
      if (found[i].rows.size() > 0) {
        found[i].fault = AssemblyFault(i);
        found[i].table = t;
        found[i].text = report_text(found[i], tables[size_t(t)]);
        list.reports.append(std::move(found[i]));
      }
    }
  }
  out = std::move(list);
  return true;
}

} // namespace ubertopo::proc
