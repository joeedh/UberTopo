#pragma once

/* by its own name: this header's directory is support/, and gcc looks for a
 * quoted include there before the -I paths, not in the includer's directory */
#include "legacy_fixture.h"
#include "ubertopo/topo/complex.h"

namespace ubertopo::test {

/* The coordinate-free structure hash (P4b plan §6), shared by the road
 * tests: structure_hash without the coordinate key, the frame, positions,
 * geometry columns (skeleton_tol among them) or the ProjAxis bits of
 * .f.flags, which rounding may change. */
template <geom::CoordType C> ident::PersistentId shape_hash(const topo::Complex<C> &k)
{
  ident::Hasher128 h(ident::DomainTag::Content);
  h.boolean(k.regions_dirty);
  for (uint32_t f : {k.verts.gen_floor(), k.edges.gen_floor(), k.coedges.gen_floor(), k.loops.gen_floor(),
                     k.faces.gen_floor(), k.shells.gen_floor(), k.regions.gen_floor()})
  {
    h.u32(f);
  }
  const auto &flags = k.faces.template get<".f.flags">();
  for (const litestl::attr::AttrGroup *g :
       {&k.verts.group(), &k.edges.group(), &k.coedges.group(), &k.loops.group(), &k.faces.group(),
        &k.faces.sides().group(), &k.shells.group(), &k.regions.group(), &k.global.group()})
  {
    h.u32(g->size());
    for (int i : g->canonical_order()) {
      const auto name = g->name(uint32_t(i));
      const litestl::attr::ColumnBase &c = g->column(uint32_t(i));
      using litestl::attr::ColumnFlags;
      if (is_geometry_column(name) || has_flag(c.flags(), ColumnFlags::Temp) ||
          has_flag(c.flags(), ColumnFlags::Derived) || name == "pos")
      {
        continue;
      }
      h.str(name);
      if (g == &k.faces.group() && name == ".f.flags") {
        for (uint32_t r = 0; r < g->size(); r++) {
          h.u32(flags[r] & ~topo::face_flags::ProjAxisMask);
        }
        continue;
      }
      c.hash_into(h);
    }
  }
  return h.finish();
}

} // namespace ubertopo::test
