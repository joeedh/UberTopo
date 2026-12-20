#pragma once

/* Whether each region is solid or empty (plan 2026-12-19-region-occupancy).
 * Faces can't tell: a room inside thick walls and a solid inside another solid
 * have the same faces. So whatever makes a complex states it, and nothing
 * guesses: what isn't stated is Unknown.
 *
 * The values are an optional region column. A complex without it keeps its
 * bytes, its hash and its cost. build_regions() carries the values through
 * splits and merges by a vote of the face sides (regions/region_write_impl.h);
 * for that, the editor keeps .f.region of a complex with the column up to date
 * on the faces it splits, joins and flips. */

#include <cstdint>
#include <span>
#include <utility>

#include "litestl/util/map.h"
#include "litestl/util/sort.h"
#include "ubertopo/topo/complex.h"
#include "ubertopo/topo/hint_votes.h"

namespace ubertopo::topo {

/** Solid: filled with something other than air, so water is solid. Empty: air.
 * The numbers are serialised. */
enum class Occupancy : uint8_t { Unknown = 0, Solid = 1, Empty = 2 };

/** On the region group, in the namespace of media (design 03 §8). */
using RegionOccupancy = AttrDef<"medium.occupancy", attr::Column<uint8_t>>;

/** A stored value; a number that is none reads as Unknown. */
constexpr Occupancy occupancy_value(uint8_t stored)
{
  return stored <= uint8_t(Occupancy::Empty) ? Occupancy(stored) : Occupancy::Unknown;
}

inline const attr::Column<uint8_t> *occupancy_column(const ComplexBase &k)
{
  return attr::find<RegionOccupancy>(k.regions.group());
}

/** Region 0, the outside, is always Empty, also while the regions are dirty.
 * Any other region is Unknown if nobody stated it, if it is dead, and while the
 * regions are dirty.
 *
 * `.f.region` is out of date while they are dirty, so a face side can still name
 * region 0 and read Empty: whoever looks a region up there checks
 * k.regions_dirty first. */
inline Occupancy occupancy(const ComplexBase &k, RegionRef r)
{
  if (r.i == 0) {
    return Occupancy::Empty;
  }
  const attr::Column<uint8_t> *c = occupancy_column(k);
  return c && !k.regions_dirty && k.regions.live(r.i) ? occupancy_value((*c)[r.i]) : Occupancy::Unknown;
}

/** States a region's value, outside an editor (with one: edit_occupancy.h).
 * Adds the column if it is missing. False, and nothing written: region 0, a
 * dead region, dirty regions, a frozen complex, no such value, or a column of
 * that name that is another. */
template <geom::CoordType C> bool set_occupancy(Complex<C> &k, RegionRef r, Occupancy v)
{
  if (r.i == 0 || v > Occupancy::Empty || k.regions_dirty || k.frozen() || !k.regions.live(r.i)) {
    return false;
  }
  attr::Column<uint8_t> *c = attr::ensure<RegionOccupancy>(k.regions.group());
  if (!c) {
    return false;
  }
  c->set(r.i, uint8_t(v));
  return true;
}

/** For generators, after build_regions(): each region gets the value stated for
 * the side hint that wins it (hint_votes.h). Two regions that a hint wins both
 * get it. Of two values for one hint the later counts. @p unmatched: how many
 * of @p values no region was won by. False, and nothing written: dirty regions,
 * a frozen complex, the unbounded hint or none, no such value, or a column of
 * that name that is another. */
template <geom::CoordType C>
bool state_occupancy(Complex<C> &k,
                     std::span<const std::pair<ident::PersistentId, Occupancy>> values,
                     uint32_t *unmatched = nullptr)
{
  namespace util = litestl::util;
  if (k.regions_dirty || k.frozen()) {
    return false;
  }
  util::Map<ident::PersistentId, Occupancy> of;
  for (const auto &[hint, v] : values) {
    if (hint == ident::kNoId || hint == ident::unbounded_region_id() || v > Occupancy::Empty) {
      return false;
    }
    of.add_overwrite(hint, v);
  }
  if (values.size() > 0 && !attr::ensure<RegionOccupancy>(k.regions.group())) {
    return false;
  }
  const auto &region = k.faces.template get<".f.region">();
  const auto &hint = k.faces.sides().template get<".fs.hint">();
  util::KeyGroups sides;
  util::group_by_key(
      2 * k.faces.capacity(), k.regions.capacity(),
      [&](uint32_t s) {
        const uint32_t r = k.faces.live(s / 2) ? region[s / 2][s & 1] : 0;
        return r != 0 && r < k.regions.capacity() && !(hint[s] == ident::kNoId) ? r : util::kNoGroup;
      },
      sides);
  util::Map<ident::PersistentId, bool> won;
  HintVotes votes;
  for (uint32_t r = 1; r < k.regions.capacity(); r++) {
    votes.clear();
    for (uint32_t s : sides[r]) {
      votes.add(hint[s]);
    }
    const ident::PersistentId h = votes.winner();
    if (const Occupancy *v = of.lookup_ptr(h)) {
      set_occupancy(k, RegionRef(r), *v);
      won.add_overwrite(h, true);
    }
  }
  if (unmatched) {
    *unmatched = 0;
    for (const auto &[h, v] : values) {
      *unmatched += won.lookup_ptr(h) ? 0 : 1;
    }
  }
  return true;
}

} // namespace ubertopo::topo
