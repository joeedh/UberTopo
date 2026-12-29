#pragma once

/* Small value types and flag bits stored in topology columns (design 01 §2). */

#include <array>
#include <cstdint>

#include "litestl/attr/pool_ref.h"
#include "ubertopo/ident/ref.h"

namespace ubertopo::topo {

using ident::NONE;

/** Reference into the complex's geometry store (design 05, plan P4a §4.1).
 * kNoRef means a straight segment / planar face. */
using GeomRef = litestl::attr::PoolRef;

/** The 4-byte geometry reference of formats 1 and 2 (always NONE there);
 * kept for io_legacy.cc only. */
struct LegacyGeomRef {
  uint32_t i = NONE;
  friend constexpr bool operator==(LegacyGeomRef a, LegacyGeomRef b) = default;
};
static_assert(sizeof(LegacyGeomRef) == 4 && std::has_unique_object_representations_v<LegacyGeomRef>);

using U32x2 = std::array<uint32_t, 2>;
using U32x4 = std::array<uint32_t, 4>;
inline constexpr U32x2 kNone2 = {NONE, NONE};
inline constexpr U32x4 kNone4 = {NONE, NONE, NONE, NONE};

enum Side : uint32_t { FRONT = 0, BACK = 1 };

namespace coedge_flags {
inline constexpr uint8_t Sense = 1; /* runs vs[0] -> vs[1] */
}
namespace face_flags {
inline constexpr uint8_t Virtual = 1;  /* tile seam or world box */
inline constexpr uint8_t Aperture = 2; /* fills a hole of another face */
inline constexpr uint8_t Reversed = 4; /* surface normal opposes the front side */
/** Projected face, amendment A1: (axis + 1) << 4; 0 = exactly planar. Set by
 * the builder and the editor on a face that isn't exactly planar, which is one of
 *  - a face that is flat except for rounding, in a complex with double
 *    coordinates (flat_enough.h, DEC-031);
 *  - a bent face, in a complex that allows them (AllowsProjectable).
 * So the bits don't say that a face is bent: face_is_bent (face_tess.h) does. */
inline constexpr uint8_t ProjAxisMask = 0x30;
inline constexpr int ProjAxisShift = 4;
/** The author allows this face to cross others that have the mark too, as leaves and cloth do. It counts only while the
 * face bounds no solid: may_cross.h has the rule. */
inline constexpr uint8_t MayCross = 0x08;
} // namespace face_flags

/** The projection axis of a projected face, or -1 for an exactly planar one. */
constexpr int proj_axis(uint8_t flags)
{
  return int((flags & face_flags::ProjAxisMask) >> face_flags::ProjAxisShift) - 1;
}
constexpr uint8_t with_proj_axis(uint8_t flags, int axis)
{
  return uint8_t((flags & ~face_flags::ProjAxisMask) | ((axis + 1) << face_flags::ProjAxisShift));
}
namespace region_flags {
inline constexpr uint8_t Unbounded = 1; /* index 0 only */
inline constexpr uint8_t Virtual = 2;
} // namespace region_flags

/** Disk-cycle link: (edge << 1) | slot, slot = which endpoint of that edge. */
constexpr uint32_t disk_pack(uint32_t edge, uint32_t slot)
{
  return (edge << 1) | slot;
}
constexpr uint32_t disk_edge(uint32_t packed)
{
  return packed >> 1;
}
constexpr uint32_t disk_slot(uint32_t packed)
{
  return packed & 1u;
}

} // namespace ubertopo::topo
