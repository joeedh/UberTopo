#pragma once

/* Whole-complex serialisation and hashing (plan P2 W10).
 *
 * Stream: magic "UTCX", format version, coordinate key, tile frame,
 * regions_dirty and frozen flags, the domains' generation floors (format 2),
 * the canonical geometry store (format 3), then each domain group in a fixed
 * order
 * (vertices, edges, coedges, loops, faces, face sides, shells, regions,
 * global) through AttrGroup::write (layout-checked on read), then the
 * trailing content hash. The allocator state is the ".live" columns; frozen
 * caches are rebuilt after read(). read() replaces the target only on
 * success. It refuses a vertex position that isn't finite or is too large
 * for the exact predicates, and reads a coordinate too small for them as 0
 * (geom::to_input), so such a stream's content_hash changes when it is read.
 *
 * content_hash covers everything serialised, the store's reachable entries
 * in canonical order included; both hashes see geometry refs through the
 * store's canonical map, so they equal the hashes of the written (canonical)
 * complex. The generation floors enter the
 * hashes only when one is non-zero, so all-zero states hash as in format 1. topology_hash leaves out .g.skeleton_tol and the
 * coordinate type, the frame's geometry and vertex positions, so the same
 * model built in double and in Lattice has the same topology hash. */

#include <cstdint>

#include "litestl/io/bytes.h"
#include "ubertopo/ident/id.h"
#include "ubertopo/topo/complex.h"

namespace ubertopo::topo {

inline constexpr uint32_t kComplexMagic = 0x58435455u; /* "UTCX" little-endian */
/* 1: P2. 2: P3b, adds the seven generation floors after the header (read
 * from format 1 as zero). 3: P4a, the geometry store (canonical, after the
 * floors), PoolRef Geom columns, .e.range, .e.geom_flags, .g.curve_tol.
 * 4: P4b, the pcurve and surface kinds appended to the store (the stored
 * hash covers the pool count) and .g.skeleton_tol.
 * 5: P4c, the heightfield kind appended to the store, .e.tol and
 * .g.max_edge_tol.
 * Formats 1 and 2 are read by io_legacy.cc; format 3 by read() with its own
 * global schema and a hash over the first kFormat3Pools pools; format 4 with
 * its own global schema and a hash over the first kFormat4Pools pools; both
 * with an edge schema without .e.tol. */
inline constexpr uint32_t kComplexFormat = 5;
/* the store's pools in format 3 (the P4a kinds) and format 4 (with P4b's) */
inline constexpr uint32_t kFormat3Pools = 6;
inline constexpr uint32_t kFormat4Pools = 9;
inline constexpr uint32_t kComplexFormatMin = 1;

/** How read() treats its input. The defaults are read()'s behaviour before
 * these options existed; a reader of untrusted bytes (a document's payload,
 * plan 2026-12-03-complex-serialize §2.2) sets limits and `validate`. */
struct ReadOptions {
  /** Every attribute group's read. */
  attr::ReadLimits limits;
  /** The geometry store's read. */
  attr::PoolReadLimits pool;
  /** Tests only: false skips every hash check (the store's, each group's and
   * the complex's), so fuzzers reach what lies behind them. */
  bool verify_hash = true;
  /** Validate the combinatorial layer before the complex is used or frozen:
   * a hash proves integrity, not that UberTopo wrote the stream. */
  bool validate = false;
};

template <geom::CoordType C> void write(const Complex<C> &k, litestl::io::ByteWriter &w);
/** write(), but false with a message where write() aborts: a geometry store
 * that doesn't canonicalize. @p w may hold part of a stream then. */
template <geom::CoordType C> bool try_write(const Complex<C> &k, litestl::io::ByteWriter &w, const char **err = nullptr);
template <geom::CoordType C> bool read(Complex<C> &k, litestl::io::ByteReader &r, const char **err = nullptr);
template <geom::CoordType C>
bool read(Complex<C> &k, litestl::io::ByteReader &r, const ReadOptions &opts, const char **err = nullptr);

template <geom::CoordType C> ident::PersistentId content_hash(const Complex<C> &k);
template <geom::CoordType C> ident::PersistentId topology_hash(const Complex<C> &k);

#define UT_IO_EXTERN(C)                                                                            \
  extern template void write<C>(const Complex<C> &, litestl::io::ByteWriter &);                   \
  extern template bool try_write<C>(const Complex<C> &, litestl::io::ByteWriter &, const char **); \
  extern template bool read<C>(Complex<C> &, litestl::io::ByteReader &, const char **);           \
  extern template bool read<C>(Complex<C> &, litestl::io::ByteReader &, const ReadOptions &, const char **); \
  extern template ident::PersistentId content_hash<C>(const Complex<C> &);                        \
  extern template ident::PersistentId topology_hash<C>(const Complex<C> &);
UT_IO_EXTERN(double)
UT_IO_EXTERN(float)
UT_IO_EXTERN(geom::Lattice)
#undef UT_IO_EXTERN

} // namespace ubertopo::topo
