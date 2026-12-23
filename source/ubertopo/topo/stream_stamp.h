#pragma once

/** \file
 * StreamStamp: tells whether topo::write would give the bytes it gave before,
 * without writing (forgedcc's plan 2026-12-23-large-scene-speed, stage 2).
 */

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>

#include "ubertopo/topo/complex.h"
#include "ubertopo/topo/io_detail.h"

namespace ubertopo::topo {

/** Everything topo::write reads of a complex, by version or by value. While
 * two stamps are equal the streams are, too: versions are unique in the
 * process, so stamps of different complexes and of diverged copies differ
 * unless their contents are the same. The other way round nothing is promised. */
using StreamStamp = std::array<uint64_t, 32>;

/** The stamp of @p k as it is now. Reading a version fills a cache in the
 * columns, so call it on the thread that owns the complex. */
template <geom::CoordType C> StreamStamp stream_stamp(const Complex<C> &k)
{
  StreamStamp s{};
  size_t n = 0;
  /* Both: a group's version is the newest of its columns' and the schema's,
   * so it hides an old schema stamp that a redo put back. */
  for (const litestl::attr::AttrGroup *g :
       {&k.verts.group(), &k.edges.group(), &k.coedges.group(), &k.loops.group(), &k.faces.group(),
        &k.faces.sides().group(), &k.shells.group(), &k.regions.group(), &k.global.group()})
  {
    s[n++] = g->version();
    s[n++] = g->schema_version();
  }
  s[n++] = k.geom.version();
  for (int i = 0; i < 3; i++) {
    s[n++] = std::bit_cast<uint64_t>(k.frame.origin[i]);
  }
  s[n++] = uint64_t(int64_t(k.frame.quantum_log2));
  s[n++] = k.frame.frame_id;
  s[n++] = (k.regions_dirty ? 1u : 0u) | (k.frozen() ? 2u : 0u);
  /* A floor moves without a version. */
  for (uint32_t f : detail::floors_of(k)) {
    s[n++] = f;
  }
  return s;
}

} // namespace ubertopo::topo
