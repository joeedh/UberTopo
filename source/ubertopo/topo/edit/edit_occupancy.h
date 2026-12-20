#pragma once

/* States whether regions are solid or empty through an editor (occupancy.h;
 * plan 2026-12-19-region-occupancy). */

#include <vector>

#include "ubertopo/topo/edit/editor.h"
#include "ubertopo/topo/occupancy.h"

namespace ubertopo::topo {

/** One undo step, and one more before it if the column is missing. An added
 * column is a barrier, so then no transaction may be open (OpenTransaction). Of
 * two values for one region the later counts.
 *
 * An operator that makes, attaches or removes a solid calls this after its
 * rebuild_regions(), for the regions it touched: the rebuild can't always know
 * (a pillar on a room's floor reads Empty). If it is refused, the operator
 * undoes its earlier steps.
 *
 * Refused with nothing changed: RegionsDirty; BadArgument for region 0, no such
 * value, or a column of that name that is another; DeadElement. */
template <geom::CoordType C>
EditCode set_occupancy(Editor<C> &ed, std::span<const std::pair<RegionRef, Occupancy>> values)
{
  const Complex<C> &k = ed.complex();
  if (k.frozen()) {
    return EditCode::Frozen;
  }
  if (k.regions_dirty) {
    return EditCode::RegionsDirty;
  }
  std::vector<uint32_t> rows;
  std::vector<uint8_t> bytes;
  for (const auto &[r, v] : values) {
    if (r.i == 0 || v > Occupancy::Empty) {
      return EditCode::BadArgument;
    }
    if (!k.regions.live(r.i)) {
      return EditCode::DeadElement;
    }
    rows.push_back(r.i);
    bytes.push_back(uint8_t(v));
  }
  if (rows.empty()) {
    return EditCode::Ok;
  }
  uint64_t added = 0;
  using Def = RegionOccupancy;
  EditCode code = ed.template ensure_column<Def::column_type>(Grp::Regions, Def::name, Def::default_value(), Def::flags,
                                                              &added);
  if (code != EditCode::Ok) {
    return code;
  }
  code = ed.set_attr_bulk(Grp::Regions, uint32_t(k.regions.group().index_of(Def::name)), rows, bytes);
  if (code != EditCode::Ok && added != 0) {
    (void)ed.undo_expect(added);
  }
  return code;
}

} // namespace ubertopo::topo
