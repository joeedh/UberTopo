#pragma once

/** \file
 * The stamp of a complex, for a ProcSnapshotKind that reads one (snapshot.h).
 */

#include "ubertopo/ident/id.h"
#include "ubertopo/proc/text/text.h"
#include "ubertopo/topo/stream_stamp.h"

namespace ubertopo::dcc {

/** Made from topo::StreamStamp, which covers all that topo::content_hash() does. Complex::version() isn't
 * enough: the generation floors move without it, and an undo can bring back an old one (DEC-029). Call it on
 * the thread that owns the complex. */
template <geom::CoordType C> proc::Hash128 complex_stamp(const topo::Complex<C> &k)
{
  ident::Hasher128 h(ident::tag::ProcStamp);
  h.str("complex");
  for (uint64_t part : topo::stream_stamp(k)) {
    h.u64(part);
  }
  return h.finish();
}

} // namespace ubertopo::dcc
