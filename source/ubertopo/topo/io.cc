#include "ubertopo/topo/io.h"

#include <array>
#include <bit>
#include <cstdio>
#include <cstdlib>

#include "ubertopo/topo/freeze.h"
#include "ubertopo/topo/geom_store.h"
#include "ubertopo/topo/io_detail.h"
#include "ubertopo/topo/schema.h"

namespace ubertopo::topo {

using namespace detail;

namespace {

/* the groups in stream order, ref columns through the canonical map (raw
 * ref values without one); @p edges and @p global stand in for k's (an older
 * format's groups) */
template <geom::CoordType C>
void hash_groups(const Complex<C> &k,
                 ident::Hasher128 &h,
                 bool with_pos,
                 const attr::RefRemap *map,
                 const attr::AttrGroup *global = nullptr,
                 const attr::AttrGroup *edges = nullptr)
{
  auto hash = [&](const attr::AttrGroup &g, auto keep) {
    if (map) {
      g.hash_into(h, keep, *map);
    }
    else {
      g.hash_into(h, keep);
    }
  };
  auto all = [](std::string_view, const attr::ColumnBase &) { return true; };
  auto no_pos = [](std::string_view name, const attr::ColumnBase &) { return name != "pos"; };
  /* the topology hash also leaves out the tolerances: in frame units, like
   * positions, so double and Lattice builds of one model differ there */
  auto no_etol = [](std::string_view name, const attr::ColumnBase &) { return name != ".e.tol"; };
  auto no_gtol = [](std::string_view name, const attr::ColumnBase &) {
    return name != ".g.skeleton_tol" && name != ".g.max_edge_tol";
  };
  hash(k.verts.group(), [&](std::string_view n, const attr::ColumnBase &c) { return with_pos ? all(n, c) : no_pos(n, c); });
  const attr::AttrGroup &eg = edges ? *edges : k.edges.group();
  if (with_pos) {
    hash(eg, all);
  }
  else {
    hash(eg, no_etol);
  }
  for (const attr::AttrGroup *g : {&k.coedges.group(), &k.loops.group(), &k.faces.group(), &k.faces.sides().group(),
                                   &k.shells.group(), &k.regions.group()})
  {
    hash(*g, all);
  }
  const attr::AttrGroup &gg = global ? *global : k.global.group();
  if (with_pos) {
    hash(gg, all);
  }
  else {
    hash(gg, no_gtol);
  }
}

/* One path for both hashes (plan P4a §4.3): the groups hashed through the
 * store's canonical map, which is cheap (no copy, no renumbering), so the
 * hashes equal those of the canonicalised complex that write() emits. Refs
 * that don't validate (dangling, refused, or into another store) get a
 * marker and the groups hashed with raw ref values: deterministic, still
 * sensitive to every ref, and equal to no valid complex's hash. */
template <geom::CoordType C> void hash_body(const Complex<C> &k, ident::Hasher128 &h, bool content)
{
  const GeomRoots<C> roots(k);
  attr::PoolStore::CanonicalMap map;
  if (!k.geom.canonical_map(roots.roots(), map)) {
    h.u32(0xBAD6E0u);
    hash_groups(k, h, content, nullptr);
  }
  else {
    hash_groups(k, h, content, &map);
    if (content) {
      k.geom.hash_into(h, map);
    }
  }
  hash_floors(k, h);
}

/* The content hash an older writer computed for s (plan P4b §2, P4c §5.8):
 * its edge and global groups in place of s's, and the store hashed over its first
 * @p pools pools (kFormat3Pools, kFormat4Pools). False if the refs don't
 * validate or a later pool has a reachable entry. */
template <geom::CoordType C>
bool older_content_hash(const Complex<C> &s,
                        const attr::AttrGroup &edges,
                        const attr::AttrGroup &g,
                        uint32_t pools,
                        ident::PersistentId &out)
{
  ident::Hasher128 h(ident::DomainTag::Content);
  hash_frame(s, h);
  h.boolean(s.regions_dirty);
  const GeomRoots<C> roots(s);
  attr::PoolStore::CanonicalMap map;
  if (!s.geom.canonical_map(roots.roots(), map)) {
    return false;
  }
  hash_groups(s, h, true, &map, &g, &edges);
  if (!s.geom.hash_into(h, map, pools)) {
    return false;
  }
  hash_floors(s, h);
  out = h.finish();
  return true;
}

} // namespace

template <geom::CoordType C> ident::PersistentId content_hash(const Complex<C> &k)
{
  ident::Hasher128 h(ident::DomainTag::Content);
  hash_frame(k, h);
  h.boolean(k.regions_dirty);
  hash_body(k, h, true);
  return h.finish();
}

template <geom::CoordType C> ident::PersistentId topology_hash(const Complex<C> &k)
{
  ident::Hasher128 h(kTopologyHash);
  h.u64(k.frame.frame_id);
  h.boolean(k.regions_dirty);
  hash_body(k, h, false);
  return h.finish();
}

template <geom::CoordType C> void write(const Complex<C> &k, litestl::io::ByteWriter &w)
{
  const char *err = nullptr;
  if (!try_write(k, w, &err)) {
    fprintf(stderr, "topo::write: %s\n", err ? err : "?");
    abort();
  }
}

template <geom::CoordType C> bool try_write(const Complex<C> &k, litestl::io::ByteWriter &w, const char **err)
{
  auto fail = [&](const char *m) {
    if (err) {
      *err = m;
    }
    return false;
  };
  /* from a canonicalised copy (07 §13): copy-on-write, so k is untouched */
  Complex<C> c = k;
  {
    const GeomMutRoots<C> roots(c);
    if (!c.geom.canonicalize(roots.roots(), nullptr, nullptr)) {
      return fail("the geometry store does not validate");
    }
  }
  w.u32(kComplexMagic);
  w.u32(kComplexFormat);
  w.str(geom::CoordTraits<C>::key);
  for (int i = 0; i < 3; i++) {
    w.u64(std::bit_cast<uint64_t>(c.frame.origin[i]));
  }
  w.i64(c.frame.quantum_log2);
  w.u64(c.frame.frame_id);
  w.u8(c.regions_dirty ? 1 : 0);
  w.u8(k.frozen() ? 1 : 0);
  for (uint32_t f : floors_of(c)) {
    w.u32(f);
  }
  {
    const GeomRoots<C> roots(c);
    if (!c.geom.write(w, roots.roots())) {
      return fail("the geometry store is not canonical after canonicalize");
    }
  }
  c.verts.group().write(w);
  c.edges.group().write(w);
  c.coedges.group().write(w);
  c.loops.group().write(w);
  c.faces.group().write(w);
  c.faces.sides().group().write(w);
  c.shells.group().write(w);
  c.regions.group().write(w);
  c.global.group().write(w);
  const ident::PersistentId h = content_hash(c);
  w.u64(h.lo);
  w.u64(h.hi);
  return true;
}

template <geom::CoordType C> bool read(Complex<C> &k, litestl::io::ByteReader &r, const char **err)
{
  return read(k, r, ReadOptions{}, err);
}

template <geom::CoordType C>
bool read(Complex<C> &k, litestl::io::ByteReader &r, const ReadOptions &options, const char **err)
{
  ReadOptions opts = options;
  opts.limits.verify_hash = opts.limits.verify_hash && opts.verify_hash;
  opts.pool.verify_hash = opts.pool.verify_hash && opts.verify_hash;
  auto fail = [&](const char *m) {
    if (err) {
      *err = m;
    }
    return false;
  };
  register_column_types();
  if (r.u32() != kComplexMagic || r.failed()) {
    return fail("not a complex stream");
  }
  const uint32_t format = r.u32();
  if (format < kComplexFormatMin || format > kComplexFormat) {
    return fail("unsupported complex format version");
  }
  if (r.str() != std::string_view(geom::CoordTraits<C>::key)) {
    return fail("coordinate type mismatch");
  }
  if (format < 3) {
    return read_legacy(k, r, format, opts, err);
  }
  /* the strict owner sequence (plan P4a §4.3) */
  Complex<C> s;
  for (int i = 0; i < 3; i++) {
    s.frame.origin[i] = std::bit_cast<double>(r.u64());
  }
  s.frame.quantum_log2 = int(r.i64());
  s.frame.frame_id = r.u64();
  s.regions_dirty = r.u8() != 0;
  const bool frozen = r.u8() != 0;
  uint32_t floors[7] = {};
  for (uint32_t &f : floors) {
    f = r.u32();
  }
  if (r.failed()) {
    return fail("truncated header");
  }
  const char *gerr = nullptr;
  if (!s.geom.read(r, opts.pool, &gerr)) {
    return fail(gerr ? gerr : "geometry store read failed");
  }
  /* formats 3 and 4: older edge and global groups, migrated below (format
   * 3: no .g.skeleton_tol; both: no .e.tol or .g.max_edge_tol) */
  attr::TypedGroup<Format3GlobalSchema> g3;
  attr::TypedGroup<Format4GlobalSchema> g4;
  attr::TypedGroup<Format4EdgeSchema> e4;
  const bool older = format <= 4;
  attr::AttrGroup &global = format == 3 ? g3.group() : format == 4 ? g4.group() : s.global.group();
  attr::AttrGroup &edges = older ? e4.group() : s.edges.group();
  const attr::ReadLimits &lim = opts.limits;
  if (!s.verts.group().read(r, lim, &gerr) || !edges.read(r, lim, &gerr) ||
      !s.coedges.group().read(r, lim, &gerr) || !s.loops.group().read(r, lim, &gerr) ||
      !s.faces.group().read(r, lim, &gerr) || !s.faces.sides().group().read(r, lim, &gerr) ||
      !s.shells.group().read(r, lim, &gerr) || !s.regions.group().read(r, lim, &gerr) ||
      !global.read(r, lim, &gerr))
  {
    return fail(gerr ? gerr : "group read failed");
  }
  if (s.faces.sides().size() != 2 * s.faces.capacity() || global.size() != 1) {
    return fail("face side or global group size mismatch");
  }
  if (older) {
    /* the hash below reads s's other groups and these two; the edge domain
     * needs its rows before the floors and the audit */
    auto keep_all = [](std::string_view, const attr::ColumnBase &) { return true; };
    if (!s.edges.group().migrate_from(edges, keep_all, &gerr)) {
      return fail(gerr ? gerr : "edge migration failed");
    }
  }
  set_floors(s, floors);
  {
    const GeomRoots<C> roots(s);
    if (!s.geom.audit(roots.roots(), true)) {
      return fail("geometry store: a dangling, refused or unreachable entry");
    }
  }
  {
    const GeomMutRoots<C> roots(s);
    bool changed = true;
    if (!s.geom.canonicalize(roots.roots(), &changed, &gerr) || changed) {
      return fail("geometry store is not in canonical order");
    }
  }
  ident::PersistentId h;
  h.lo = r.u64();
  h.hi = r.u64();
  if (older) {
    ident::PersistentId want;
    if (r.failed() || !older_content_hash(s, edges, global, format == 3 ? kFormat3Pools : kFormat4Pools, want) ||
        (opts.verify_hash && !(h == want)))
    {
      return fail("content hash mismatch");
    }
    auto keep_all = [](std::string_view, const attr::ColumnBase &) { return true; };
    if (!s.global.group().migrate_from(global, keep_all, &gerr) || s.global.size() != 1) {
      return fail(gerr ? gerr : "global migration failed");
    }
  }
  else if (r.failed() || (opts.verify_hash && !(h == content_hash(s)))) {
    return fail("content hash mismatch");
  }
  return finish_read(k, std::move(s), frozen, opts, err);
}

#define UT_IO_INST(C)                                                                              \
  template void write<C>(const Complex<C> &, litestl::io::ByteWriter &);                          \
  template bool try_write<C>(const Complex<C> &, litestl::io::ByteWriter &, const char **);       \
  template bool read<C>(Complex<C> &, litestl::io::ByteReader &, const ReadOptions &, const char **); \
  template bool read<C>(Complex<C> &, litestl::io::ByteReader &, const char **);                  \
  template ident::PersistentId content_hash<C>(const Complex<C> &);                               \
  template ident::PersistentId topology_hash<C>(const Complex<C> &);
UT_IO_INST(double)
UT_IO_INST(float)
UT_IO_INST(geom::Lattice)
#undef UT_IO_INST

} // namespace ubertopo::topo
