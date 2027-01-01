#pragma once

/* For the tests of attached parts: connectors that point along no axis, a check that two connectors meet, and
 * collections that are changed after a run, as a host or a graph with attr.set could change them. */

#include "proc_placements.h"

#include <cmath>

namespace ubertopo::test {

/** Connectors that point along no axis and lie beside the plane in which parts are mirrored. */
inline const std::vector<ConnectorEntry> kSkewPole = {{"seat", "arm", {0.3, 0.7, 5}, {1, 2, 3}, {-2, 0.5, 1}}};
inline const std::vector<ConnectorEntry> kSkewArm = {
    {"base", "base", {0.1, -0.4, 0.2}, {0.3, 1, 0}, {0.5, 0.25, -1}},
    {"inner", "insulator", {1, 0.6, 0.1}, {1, 1, 0.2}, {0.2, -1, 3}},
    {"outer", "insulator", {2, -0.6, 0.3}, {0, 1, 0.2}, {1, 0.1, 0.3}}};
inline const std::vector<ConnectorEntry> kSkewInsulator = {
    {"foot", "base", {0.05, 0.1, -0.2}, {1, -1, 0.5}, {0.1, 0.4, -2}}};

inline Frame frame_of(const ConnectorEntry &c)
{
  Frame out;
  UT_CHECK(frame_from_directions(c.at, c.x, c.z, out) == DirectionFault::None);
  return out;
}

/** Whether the connector @p own of a part meets the connector @p there of its parent, with @p gap between them and the
 * part turned by @p degrees about the z direction of `there`. The function compares positions computed from matrices,
 * flags, and sine and cosine of the angle. Both connectors must give the same position for a test point beside one
 * connector. */
inline bool meet(const Placements &parents, int parent, const ConnectorEntry &there, const Placements &items, int row,
                 const ConnectorEntry &own, double gap, double most, double degrees = 0)
{
  const double angle = degrees * (3.14159265358979323846 / 180), s = std::sin(angle), c = std::cos(angle);
  /* Points: origin, along x, along z. Connector z is reversed. Connector y is reversed too, and a mirror flips y
   * back. */
  constexpr double kBeside[][3] = {{0, 0, 0}, {2, 0, 0}, {0, 0, 2}, {1, 0, -3}};
  for (const auto &p : kBeside) {
    const double from_parent[3] = {c * p[0], s * p[0], p[2] + gap}, from_part[3] = {p[0], 0, -p[2]};
    double in_parent[3], in_part[3], a[3], b[3];
    matrix_of(frame_of(there)).point(from_parent, in_parent);
    matrix_of(frame_of(own)).point(from_part, in_part);
    parents.matrix(parent).point(in_parent, a);
    items.matrix(row).point(in_part, b);
    if (!is_near(a, b, most)) {
      return false;
    }
  }
  return true;
}

/* ---- Changed collections ---- */

/** @p items with another column @p name. */
inline Collection with_column(const Collection &items, const char *name, CellsPtr cells)
{
  Collection out = items;
  out.set(name, std::move(cells));
  return out;
}
/** @p items, whose row @p row (-1: every row) has the frame that @p change gives for the old one. */
template <typename F> Collection with_frames(const Collection &items, int row, const F &change)
{
  CellsBuilder frames(CellType::Frame, items.size());
  for (int i = 0; i < items.size(); i++) {
    const Frame old = placements_of(items).frame(i);
    add_frame(frames, row < 0 || row == i ? change(old) : old);
  }
  string why;
  CellsPtr cells = frames.finish(why);
  UT_CHECK(cells);
  return with_column(items, "frame", std::move(cells));
}
/** @p items with one column of refs. */
inline Collection with_refs(const Collection &items, const char *name, const std::vector<PersistentId> &refs)
{
  CellsBuilder b(CellType::Ref, items.size());
  for (const PersistentId &id : refs) {
    b.add_ref(id);
  }
  string why;
  return with_column(items, name, b.finish(why));
}
/** @p items with a column of texts or numbers. If there are fewer than rows, they start again. */
inline Collection with_text(const Collection &items, const char *name, const std::vector<std::string> &texts)
{
  CellsBuilder b(CellType::String, items.size());
  for (int row = 0; row < items.size(); row++) {
    b.add_text(texts[size_t(row) % texts.size()]);
  }
  string why;
  return with_column(items, name, b.finish(why));
}
inline Collection with_numbers(const Collection &items, const char *name, const std::vector<double> &numbers)
{
  CellsBuilder b(CellType::Float, items.size());
  for (int row = 0; row < items.size(); row++) {
    b.add_float(numbers[size_t(row) % numbers.size()]);
  }
  string why;
  return with_column(items, name, b.finish(why));
}

/** The ids of @p rows of @p items, or the null id for -1. */
inline std::vector<PersistentId> ids_of(const Collection &items, const std::vector<int> &rows)
{
  std::vector<PersistentId> out;
  for (const int row : rows) {
    out.push_back(row < 0 ? PersistentId() : (*items.ids())[row]);
  }
  return out;
}

} // namespace ubertopo::test
