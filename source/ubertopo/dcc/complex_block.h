#pragma once

/** \file
 * The `ubertopo.Complex` block type: a coredcc block whose data is a complex
 * with its editor and journal (plan 2026-11-29-delegated-undo §3.3, OQ-3).
 *
 * - ComplexBlock<C> is the block's data. It never moves while the block exists
 *   (claim 4), so the editor's `Complex&` stays valid.
 * - JournalCell<C> holds the journal and the adapter state. The block data
 *   holds the only strong reference; each EditCommand holds a weak one, so a
 *   command releases its transactions in any block state, and a command that
 *   outlives the block finds nothing to release (OQ-7).
 * - ComplexProvider<C> is the BlockProvider: data, forEachRef (a complex holds
 *   no RefCells), destroy, byteSize and duplicate. No Spatial in the spike
 *   (OQ-3).
 */

#include "coredcc/base/iface/registry.h"
#include "coredcc/lib/library.h"
#include "coredcc/lib/provider.h"
#include "coredcc/lib/registry.h"

#include "ubertopo/curves/curve.h"
#include "ubertopo/topo/complex.h"
#include "ubertopo/topo/edit/editor.h"
#include "ubertopo/topo/edit/journal.h"

#include <map>
#include <memory>
#include <string>
#include <utility>

namespace ubertopo::dcc {

template <geom::CoordType C> class EditSession;

/** The journal of one complex, and what the adapter keeps beside it. */
template <geom::CoordType C> struct JournalCell {
  topo::Journal<C> journal;
  /** The id of the newest transaction an EditCommand committed or redid, or 0.
   * A top_id() that differs at exec means something committed without a
   * command (the top check, §3.3). */
  uint64_t last_issued = 0;
  /** Set for the whole of an EditCommand's exec: no nesting on one block. */
  bool in_exec = false;
  /** A release dropped transactions; the next exec collects (review 3, 9). */
  bool collect_next = false;
  /** Collect when the store has taken this many slots since the last one. */
  uint64_t collect_threshold = 256;
  /** The write scope (plan 2026-11-30-datapath-undo §3.3.2): open only while an
   * EditCommand's own code is inside a transaction it opened (a txn body, or a
   * live update). Datapath setters write only then, through @c session's
   * editor. @c owner is the EditCommand that opened it, for the handler's
   * check that the running command is that one (§3.3.3, step 2). All three
   * are set and cleared together. */
  uint32_t write_open = 0;
  EditSession<C> *session = nullptr;
  const void *owner = nullptr;
  /** Clears the adapter made, by cause, for reports and tests. */
  struct Clears {
    uint32_t uncommanded = 0; /* the top check */
    uint32_t refused = 0;     /* an undo or redo found its handles not on top */
    uint32_t drag = 0;        /* a cancelled drag that an outside write poisoned */
  } clears;

  JournalCell()
  {
    journal.track_releases(true);
  }
};

template <geom::CoordType C> class ComplexBlock;

/** A datapath collection item: an element of a held complex, by persistent ID
 * (plan 2026-11-30-datapath-undo §3.3.1). The block keeps one per element the
 * datapath has reached (ComplexBlock::item), so a PointerRef to it stays valid
 * while the block exists; the row is looked up again on every access. */
template <geom::CoordType C> struct ElementItem {
  const ComplexBlock<C> *block = nullptr;
  topo::Grp g = topo::Grp::Verts;
  ident::PersistentId id;
};

/** The data of an `ubertopo.Complex` block. Neither copyable nor movable. */
template <geom::CoordType C, class Self> class EditCommand;
template <geom::CoordType C> struct ComplexProvider;
namespace test_access {
struct Access; /* defined only in tests (tests/dcc/dcc_test_access.h) */
}

/** A complex held by a coredcc block, with its editor and journal.
 *
 * Nothing outside the adapter can change the complex (plan
 * 2026-11-30-datapath-undo §3.3.8): the complex, the editor and the journal
 * cell are private, and only EditCommand, EditSession and the block provider
 * reach them. Everyone else gets const views. In builds with
 * LITESTL_WRITE_GUARD a write guard also locks the complex's stores, so a write
 * that gets past the access rules (a const_cast, a stale span) aborts at the
 * write instead of clearing the undo history later. */
template <geom::CoordType C> class ComplexBlock {
public:
  ComplexBlock() : cell(std::make_shared<JournalCell<C>>()), ed(k, &cell->journal)
  {
    hold();
  }
  explicit ComplexBlock(topo::Complex<C> &&from)
      : k(std::move(from)), cell(std::make_shared<JournalCell<C>>()), ed(k, &cell->journal)
  {
    hold();
  }
  ComplexBlock(const ComplexBlock &) = delete;
  ComplexBlock &operator=(const ComplexBlock &) = delete;
  ComplexBlock(ComplexBlock &&) = delete;
  ComplexBlock &operator=(ComplexBlock &&) = delete;

  const topo::Complex<C> &complex() const
  {
    return k;
  }
  const topo::Editor<C> &editor() const
  {
    return ed;
  }
  const JournalCell<C> &journal_cell() const
  {
    return *cell;
  }
  /** The datapath item for the element of group @p g with ID @p id. Items
   * are adapter state, not complex data: they hold no row. */
  ElementItem<C> *item(topo::Grp g, ident::PersistentId id) const
  {
    ElementItem<C> &it = items[{uint8_t(g), id}];
    it.block = this;
    it.g = g;
    it.id = id;
    return &it;
  }

private:
  template <geom::CoordType, class> friend class EditCommand;
  friend class EditSession<C>;
  friend struct ComplexProvider<C>;
  friend struct test_access::Access;

  /** Locks the complex's stores against writes from outside its editor.
   * First, so it outlives the stores bound to it. */
  litestl::attr::WriteGuard guard{"ubertopo::dcc::ComplexBlock"};
  topo::Complex<C> k;
  std::shared_ptr<JournalCell<C>> cell;
  topo::Editor<C> ed;
  mutable std::map<std::pair<uint8_t, ident::PersistentId>, ElementItem<C>> items;

  void hold()
  {
    k.bind_write_guard(&guard);
    ed.set_write_guard(&guard);
    guard.lock();
  }
};

/** Bytes a complex takes: its columns and caches, and its geometry store's
 * entries (KindOps::entry_bytes, an estimate). Not the journal: the commands
 * that own its transactions count those. */
template <geom::CoordType C> uint64_t complex_bytes(const topo::Complex<C> &k)
{
  uint64_t n = topo::edit_detail::snapshot_bytes(k);
  for (uint32_t p = 1; p <= k.geom.pool_count(); p++) {
    const litestl::attr::PoolBase &pool = k.geom.pool_any(p);
    for (uint32_t s = 0; s < pool.slot_count(); s++) {
      if (pool.live(s)) {
        n += curves::entry_bytes(k.geom, litestl::attr::PoolRef{p, s});
      }
    }
  }
  return n;
}

template <geom::CoordType C> struct ComplexProvider {
  void *data(const coredcc::Datablock &b) const
  {
    return b.clientData();
  }
  void forEachRef(const coredcc::Datablock &, coredcc::RefVisitor &) const {}
  void destroy(const coredcc::Datablock &b)
  {
    litestl::alloc::Delete(static_cast<ComplexBlock<C> *>(b.clientData()));
  }
  uint64_t byteSize(const coredcc::Datablock &b) const
  {
    auto *cb = static_cast<ComplexBlock<C> *>(b.clientData());
    return cb ? complex_bytes(cb->k) : 0;
  }
  /** A copy with an empty journal; its geometry store is collected, since its
   * copy holds entries only the source's journal roots (§3.7). */
  coredcc::Status duplicate(const coredcc::Datablock &src, coredcc::BlockCopy &out)
  {
    auto *from = static_cast<ComplexBlock<C> *>(src.clientData());
    if (!from) {
      return coredcc::Status::error(coredcc::StatusCode::FailedPrecondition, "ubertopo.Complex: no data to copy");
    }
    auto *cb = litestl::alloc::New<ComplexBlock<C>>("ubertopo::dcc::ComplexBlock", topo::Complex<C>(from->k));
    if (cb->ed.collect_geometry() != topo::EditCode::Ok) {
      litestl::alloc::Delete(cb);
      return coredcc::Status::error(coredcc::StatusCode::Internal, "ubertopo.Complex: collecting the copy failed");
    }
    out.setData(cb);
    return coredcc::Status();
  }
  static coredcc::lbt::Struct<ComplexProvider> *defineBindings()
  {
    auto *st = new coredcc::lbt::Struct<ComplexProvider>(provider_struct_name(), sizeof(ComplexProvider));
    BIND_STRUCT_METHOD(st, data, MARGS("block"));
    BIND_STRUCT_METHOD(st, forEachRef, MARGS("block", "visitor"));
    BIND_STRUCT_METHOD(st, destroy, MARGS("block"));
    BIND_STRUCT_METHOD(st, byteSize, MARGS("block"));
    BIND_STRUCT_METHOD(st, duplicate, MARGS("src", "out"));
    return st;
  }
  static const char *provider_struct_name();
};

template <> inline const char *ComplexProvider<double>::provider_struct_name()
{
  return "ubertopo::dcc::ComplexProvider<double>";
}

/** The type name of complex blocks with coordinate type C. */
template <geom::CoordType C> const char *complex_type_name();
template <> inline const char *complex_type_name<double>()
{
  return "ubertopo.Complex";
}

template <geom::CoordType C> coredcc::TypeId complex_type()
{
  return coredcc::TypeId::of(complex_type_name<C>());
}

/** The coredcc client UberTopo's block types belong to. */
inline constexpr const char *kClientName = "ubertopo";

/** Registers the block type with @p rt's BlockTypeRegistry (and the
 * "ubertopo" client, if it isn't yet), with the datapath's data struct and
 * undo handler when given (register_complex in complex_api.h gives them). */
template <geom::CoordType C>
coredcc::Status register_complex_type(coredcc::Runtime &rt,
                                      coredcc::StructId data_struct = {},
                                      coredcc::SetUndoFn set_undo = {})
{
  const std::string impl = std::string(complex_type_name<C>()) + "#provider";
  if (coredcc::Status s = coredcc::registerImpl<coredcc::BlockProvider, ComplexProvider<C>>(rt, impl);
      !s.ok())
  {
    return s;
  }
  coredcc::Result<coredcc::Owned<coredcc::BlockProvider>> p = coredcc::own<coredcc::BlockProvider>(
      rt, impl, litestl::alloc::New<ComplexProvider<C>>("ubertopo::dcc::ComplexProvider"));
  if (!p.ok()) {
    return p.status();
  }
  coredcc::ClientRegistry &clients = rt.ext<coredcc::ClientRegistry>();
  const coredcc::ClientId client = coredcc::ClientId::of(kClientName);
  if (!clients.isRegistered(client)) {
    if (coredcc::Result<coredcc::ClientId> c = clients.add(kClientName); !c.ok()) {
      return c.status();
    }
  }
  coredcc::BlockTypeInfo info;
  info.name = complex_type_name<C>();
  info.client = client;
  info.dataStruct = data_struct;
  info.setUndo = std::move(set_undo);
  return rt.ext<coredcc::BlockTypeRegistry>().add(info, std::move(p).value()).status();
}

/** A new complex block in @p lib, taking @p k. */
template <geom::CoordType C>
coredcc::Result<coredcc::BlockHandle>
create_complex_block(coredcc::Library &lib, std::string_view name, topo::Complex<C> k)
{
  auto *cb = litestl::alloc::New<ComplexBlock<C>>("ubertopo::dcc::ComplexBlock", std::move(k));
  coredcc::Result<coredcc::BlockHandle> h = lib.create(complex_type<C>(), name, cb);
  if (!h.ok()) {
    litestl::alloc::Delete(cb);
  }
  return h;
}

/** The block data behind @p h, or null when it isn't Live. */
template <geom::CoordType C> ComplexBlock<C> *complex_block(const coredcc::Library &lib, coredcc::BlockHandle h)
{
  return static_cast<ComplexBlock<C> *>(lib.data(h));
}

} // namespace ubertopo::dcc
