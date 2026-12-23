#pragma once

/** \file
 * The datapath's collections of a held complex's elements (plan
 * 2026-11-30-datapath-undo §3.3.1): `faces`, `verts` and `edges`, keyed by
 * persistent ID.
 *
 * - An item is the block's ElementItem for one ID; its row is looked up again
 *   on every access (row_of), so a path keeps naming its element after rows
 *   are freed and reused, and after undo and redo.
 * - Only vertices, edges and faces have items: they are the groups whose IDs
 *   Editor::find_id serves.
 * - `at(i)` walks the live rows, so it is O(n), as a collection by key is
 *   meant to be read: a few elements at a time. Walks use the topology view.
 */

#include "ubertopo/dcc/complex_block.h"

#include "coredcc/api/struct.h"

#include <string>

namespace ubertopo::dcc {

namespace datapath_detail {

template <geom::CoordType C> const ComplexBlock<C> &block_of(const coredcc::PointerRef &self)
{
  return *static_cast<const ComplexBlock<C> *>(self.data);
}
template <geom::CoordType C> const ElementItem<C> &item_of(const coredcc::PointerRef &self)
{
  return *static_cast<const ElementItem<C> *>(self.data);
}

/** The row holding the item's ID, or why there is none. */
template <geom::CoordType C> coredcc::Result<uint32_t> row_of(const ElementItem<C> &it)
{
  const topo::IdLookup l = it.block->editor().find_id(it.g, it.id);
  if (l.count == 1) {
    return l.row;
  }
  if (l.count == 0) {
    return coredcc::Status::error(coredcc::StatusCode::NotFound,
                                  ("ubertopo.Complex: no element with ID " + id_key(it.id)).c_str());
  }
  return coredcc::Status::error(coredcc::StatusCode::FailedPrecondition,
                                ("ubertopo.Complex: ambiguous persistent ID " + id_key(it.id)).c_str());
}

/** f(row) for each live row of group @p g: Verts, Edges or Faces. Any other
 * group has no items, and visits nothing. */
template <geom::CoordType C, typename F> void for_each_live_in(const topo::Complex<C> &k, topo::Grp g, F &&f)
{
  switch (g) {
    case topo::Grp::Verts:
      k.verts.for_each_live(f);
      break;
    case topo::Grp::Edges:
      k.edges.for_each_live(f);
      break;
    case topo::Grp::Faces:
      k.faces.for_each_live(f);
      break;
    default:
      break;
  }
}

template <geom::CoordType C> uint32_t live_in(const topo::Complex<C> &k, topo::Grp g)
{
  switch (g) {
    case topo::Grp::Verts:
      return k.verts.live_count();
    case topo::Grp::Edges:
      return k.edges.live_count();
    case topo::Grp::Faces:
      return k.faces.live_count();
    default:
      return 0;
  }
}

/** The @p index-th live row of group @p g, or ~0u. */
template <geom::CoordType C> uint32_t nth_live(const topo::Complex<C> &k, topo::Grp g, int64_t index)
{
  uint32_t found = ~0u;
  int64_t n = 0;
  for_each_live_in(k, g, [&](uint32_t r) {
    if (n++ == index) {
      found = r;
    }
  });
  return found;
}

template <geom::CoordType C> ident::PersistentId id_at(const topo::Complex<C> &k, topo::Grp g, uint32_t row)
{
  switch (g) {
    case topo::Grp::Verts:
      return k.verts.template get<".id">()[row];
    case topo::Grp::Edges:
      return k.edges.template get<".id">()[row];
    case topo::Grp::Faces:
      return k.faces.template get<".id">()[row];
    default:
      return ident::kNoId;
  }
}

/** A collection of the elements of group @p g, keyed by persistent ID. */
template <geom::CoordType C> coredcc::CollectionAccessor collection(topo::Grp g, const char *item_struct)
{
  coredcc::CollectionAccessor a;
  a.itemStruct = coredcc::StructId::of(item_struct);
  a.length = [g](const coredcc::PointerRef &self, coredcc::Context &) {
    return int64_t(live_in(block_of<C>(self).complex(), g));
  };
  a.at = [g, item_struct](const coredcc::PointerRef &self, coredcc::Context &, int64_t index) {
    const ComplexBlock<C> &b = block_of<C>(self);
    const uint32_t row = nth_live(b.complex(), g, index);
    if (row == ~0u) {
      return coredcc::PointerRef();
    }
    return coredcc::PointerRef{b.item(g, id_at(b.complex(), g, row)), coredcc::StructId::of(item_struct), {}};
  };
  /* find, not lookup, so a key can fail with its own Status: a badly spelled
   * key is InvalidArgument, a duplicated ID is ambiguous, and only an ID no
   * live element holds is NotFound (an ok null) */
  a.find = [g, item_struct](const coredcc::PointerRef &self,
                            coredcc::Context &,
                            const coredcc::KeySegment &key) -> coredcc::Result<coredcc::PointerRef> {
    ident::PersistentId id;
    if (key.kind != coredcc::KeySegment::Kind::StringKey || !parse_id_key(key.text.c_str(), &id)) {
      return coredcc::Status::error(coredcc::StatusCode::InvalidArgument,
                                    "a complex element's key is its persistent ID as exactly 32 lowercase hex digits");
    }
    const ComplexBlock<C> &b = block_of<C>(self);
    const uint32_t n = b.editor().find_id(g, id).count;
    if (n == 0) {
      return coredcc::PointerRef();
    }
    if (n > 1) {
      return coredcc::Status::error(coredcc::StatusCode::FailedPrecondition,
                                    ("ambiguous persistent ID " + id_key(id) + ": " + std::to_string(n) +
                                     " live elements hold it")
                                        .c_str());
    }
    return coredcc::PointerRef{b.item(g, id), coredcc::StructId::of(item_struct), {}};
  };
  a.keyOf = [](const coredcc::PointerRef &, coredcc::Context &, const coredcc::PointerRef &item) {
    const ElementItem<C> &it = item_of<C>(item);
    if (it.id == ident::kNoId) {
      return coredcc::KeySegment::member(""); /* no key: canonicalising fails */
    }
    return coredcc::KeySegment::stringKey(id_key(it.id));
  };
  return a;
}

} // namespace datapath_detail

} // namespace ubertopo::dcc
