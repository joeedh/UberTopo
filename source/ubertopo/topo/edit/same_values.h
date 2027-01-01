#pragma once

/** \file
 * Whether a write would leave everything as it is. A command that finds this
 * writes nothing and adds no undo step (EditSession::changed_nothing).
 *
 * The functions compare bit patterns instead of numeric values. Writing -0 over 0
 * therefore counts as a change, and a NaN with identical bits counts as unchanged. Each function stops at the first
 * difference, so a real edit pays for the values before it only.
 */

#include "ubertopo/topo/complex.h"

#include <cstring>
#include <span>
#include <vector>

namespace ubertopo::topo {

/** Whether two points are the same to the last bit. */
template <geom::CoordType C>
bool same_point(const typename geom::CoordTraits<C>::Point &a, const typename geom::CoordTraits<C>::Point &b)
{
  for (int i = 0; i < 3; i++) {
    const C x = a[i], y = b[i];
    if (std::memcmp(&x, &y, sizeof(C)) != 0) {
      return false;
    }
  }
  return true;
}

/** Whether each of @p verts has its position in @p to already, as
 * Editor::set_positions would store it (geom::to_input). False for whatever
 * set_positions refuses: no vertices, lengths that differ, a dead vertex or a
 * coordinate that is too large. Only a vertex listed twice isn't looked for. */
template <geom::CoordType C>
bool same_positions(const Complex<C> &k, std::span<const VertRef> verts,
                    std::span<const typename geom::CoordTraits<C>::Point> to)
{
  if (verts.empty() || verts.size() != to.size()) {
    return false;
  }
  for (size_t i = 0; i < verts.size(); i++) {
    if (verts[i].i >= k.verts.capacity() || !k.verts.live(verts[i].i)) {
      return false;
    }
    typename geom::CoordTraits<C>::Point p = to[i];
    if (!geom::to_input<C>(p) || !same_point<C>(k.pos(verts[i]), p)) {
      return false;
    }
  }
  return true;
}

/** Whether each of @p rows, which are live, has its value in @p values already:
 * the column's elem_size() bytes a row, in the order of the rows. */
inline bool same_values(const litestl::attr::ColumnBase &column, std::span<const uint32_t> rows,
                        std::span<const uint8_t> values)
{
  const size_t n = column.elem_size();
  if (rows.empty() || values.size() != rows.size() * n) {
    return false;
  }
  std::vector<uint8_t> at(n);
  for (size_t i = 0; i < rows.size(); i++) {
    column.get_bytes(rows[i], at.data());
    if (std::memcmp(at.data(), values.data() + i * n, n) != 0) {
      return false;
    }
  }
  return true;
}

} // namespace ubertopo::topo
