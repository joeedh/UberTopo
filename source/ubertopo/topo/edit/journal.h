#pragma once

/* The edit journal (design 04 §6; plan P3 §3.2, C9, C12, C13).
 *
 * A committed transaction keeps
 *  - its physical undo log (TxnLog): the pre-transaction bytes of every row it
 *    wrote (all columns of the row), its allocator events and the group sizes
 *    and regions_dirty at its start. Undo replays the log in reverse and is
 *    exact: the content hash returns to its pre-transaction value;
 *  - a full copy-on-write snapshot instead, for barrier transactions
 *    (rebuild_regions), which replace whole domains;
 *  - its operation records: redo re-executes them through a fresh editor
 *    (the primitives are deterministic, and undo restored the exact
 *    pre-state, allocator included);
 *  - its ID lineage.
 *
 * Undo and redo require that the complex wasn't changed outside the editor
 * since (checked with the version stamp), and that no group's column set
 * changed. A new transaction after undos drops the redo tail.
 *
 * Ids (plan 2026-11-29-delegated-undo §3.2). Every committed transaction has
 * an id, and the journal a generation that moves on every clear(). Both come
 * from one process-wide counter, so a handle {generation, id} kept by a caller
 * (a coredcc command) can never name a different transaction later. Undo and
 * redo keep a transaction's id. release() drops a transaction the caller no
 * longer needs; see there for the rules.
 *
 * JournalRoots registers everything the journal holds with a PoolStore
 * (DEC-015): captured row bytes, barrier snapshots, SetAttr payloads and
 * SetEdgeCurve payloads (plan P4a §5.2), and SetFaceSurface and
 * SetCoedgePcurve payloads (plan P4b §5.1). A barrier snapshot's own store is
 * not used: undo keeps the live store. */

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "litestl/attr/pool_store.h"
#include "litestl/util/vector.h"
#include "ubertopo/topo/complex.h"
#include "ubertopo/topo/edit/edit_types.h"
#include "ubertopo/topo/edit/pending_cycles.h"

namespace ubertopo::topo {

/** Transaction ids and journal generations: unique across the process. They
 * touch no content hash. */
uint64_t next_journal_id(); /* out of line (journal.cc): one counter per process */

/** What Journal::release did. */
enum class ReleaseResult : uint8_t {
  Dropped, /* the transaction left the journal */
  Cleared, /* it was in the middle of the undo stack: the journal was cleared */
  Skipped, /* an older generation's, or already dropped by the journal itself */
  Miss,    /* this generation never issued it, or it was released before */
};

struct RowCapture {
  uint32_t row;
  uint32_t off; /* into TxnLog::bytes */
  uint32_t epoch;
  uint8_t g; /* Grp */
};

enum class AllocKind : uint8_t { FromFree, Append, Free };
struct AllocEvent {
  uint32_t row;
  uint8_t g;
  AllocKind kind;
};

/** Physical undo log of one transaction. */
struct TxnLog {
  litestl::util::Vector<RowCapture> rows;
  litestl::util::Vector<uint8_t> bytes;
  litestl::util::Vector<AllocEvent> alloc;
  uint32_t start_size[kGroupCount] = {};
  bool regions_dirty = true;
};

namespace edit_detail {
/** Where begin() stood in the open transaction's log and lists: what its rollback goes back to. */
struct Savepoint {
  uint32_t rows, bytes, alloc, ops, lineage, epoch;
  uint32_t size[kGroupCount];
  bool regions_dirty;
  PendingCycles::Mark pending;
};
} // namespace edit_detail

/** A column that holds PoolRefs, in the row layout of a transaction's
 * captures: found again by name and type when the journal is visited (a
 * barrier may have replaced the group object since, C9). */
struct RefCol {
  uint32_t index;  /* column index at commit */
  uint32_t offset; /* byte offset in a captured row */
  std::string name;
  const litestl::attr::ColumnType *type;
};

template <geom::CoordType C> struct Txn {
  /** Unique across the process; kept through undo and redo. */
  uint64_t id = 0;
  /** An upper bound on the memory this transaction holds, computed once at
   * commit and kept through undo and redo (txn_bytes_of in editor_impl_txn.h). */
  uint64_t bytes = 0;
  std::string label;
  std::vector<OpRecord<C>> ops;
  std::vector<Lineage> lineage;
  TxnLog log;
  std::unique_ptr<Complex<C>> snapshot; /* barrier: the complex before */
  uint64_t schema_ver[kGroupCount] = {}; /* column sets after the transaction */
  /** content_hash after commit, when EditorOptions::verify_redo is set (C11) */
  ident::PersistentId post_hash{};
  std::vector<RefCol> ref_cols[kGroupCount];
};

template <geom::CoordType C> class Journal {
public:
  uint32_t undo_count() const
  {
    return uint32_t(done_.size());
  }
  uint32_t redo_count() const
  {
    return uint32_t(undone_.size());
  }
  /** Applied transactions, oldest first. */
  const Txn<C> &txn(uint32_t i) const
  {
    return done_[i];
  }
  /** Undone transactions; the next to redo is the last. */
  const Txn<C> &undone_txn(uint32_t i) const
  {
    return undone_[i];
  }
  /** Drops every transaction, and starts a new generation. */
  void clear()
  {
    done_.clear();
    undone_.clear();
    truncated_.clear();
    generation_ = next_journal_id();
  }

  uint64_t generation() const
  {
    return generation_;
  }
  /** The id of the transaction undo would revert, or 0. */
  uint64_t top_id() const
  {
    return done_.empty() ? 0 : done_.back().id;
  }
  /** The id of the transaction redo would apply, or 0. */
  uint64_t redo_top_id() const
  {
    return undone_.empty() ? 0 : undone_.back().id;
  }
  /** Txn::bytes of transaction @p id, or 0 if the journal doesn't hold it. */
  uint64_t txn_bytes(uint64_t id) const
  {
    const Txn<C> *t = find(id);
    return t ? t->bytes : 0;
  }

  /** The caller no longer needs transaction @p id of generation @p gen:
   *  - the oldest applied transaction is dropped;
   *  - an undone one is dropped, with every undone one that would be redone
   *    after it (redoing those would cross it);
   *  - any other applied one clears the journal: nothing below it can be
   *    undone any more, because that undo would cross the dropped one;
   *  - an id of an older generation, or one the journal dropped by itself
   *    (the redo stack a commit truncates), is skipped.
   * release_misses() counts the releases that match none of these: ids this
   * generation never issued, ids released twice, and handles whose generation
   * doesn't match their id. */
  ReleaseResult release(uint64_t gen, uint64_t id)
  {
    const bool current = gen == generation_;
    for (size_t i = 0; i < done_.size(); i++) {
      if (done_[i].id != id) {
        continue;
      }
      misses_ += current ? 0 : 1;
      if (i == 0) {
        done_.erase(done_.begin());
        return ReleaseResult::Dropped;
      }
      clear();
      return ReleaseResult::Cleared;
    }
    for (size_t i = 0; i < undone_.size(); i++) {
      if (undone_[i].id != id) {
        continue;
      }
      misses_ += current ? 0 : 1;
      for (size_t k = 0; k < i && tracks_; k++) {
        truncated_.push_back(undone_[k].id);
      }
      undone_.erase(undone_.begin(), undone_.begin() + ptrdiff_t(i + 1));
      return ReleaseResult::Dropped;
    }
    if (current) {
      auto it = std::find(truncated_.begin(), truncated_.end(), id);
      if (it != truncated_.end()) {
        truncated_.erase(it);
        return ReleaseResult::Skipped;
      }
    }
    else if (gen < generation_) {
      return ReleaseResult::Skipped;
    }
    misses_++;
    return ReleaseResult::Miss;
  }
  uint64_t release_misses() const
  {
    return misses_;
  }
  /** Whether the journal remembers the ids it drops by itself (a truncated
   * redo stack, and the undone transactions a release takes with it), so
   * that their later releases are skips rather than misses. Off by default:
   * a journal nobody releases from would keep 8 bytes per id for ever. The
   * coredcc adapter turns it on. Turning it off forgets the ids. */
  void track_releases(bool on)
  {
    tracks_ = on;
    if (!on) {
      truncated_.clear();
    }
  }
  /** The ids remembered for track_releases, in drop order. */
  const std::vector<uint64_t> &truncated_ids() const
  {
    return truncated_;
  }

  /** IDs derived from @p id by the applied transactions (direct children). */
  std::vector<ident::PersistentId> forward(ident::PersistentId id) const
  {
    std::vector<ident::PersistentId> out;
    for (const Txn<C> &t : done_) {
      for (const Lineage &l : t.lineage) {
        if (l.parent == id && !(l.child == id)) {
          out.push_back(l.child);
        }
      }
    }
    return out;
  }
  /** IDs @p id was derived from (direct parents). */
  std::vector<ident::PersistentId> backward(ident::PersistentId id) const
  {
    std::vector<ident::PersistentId> out;
    for (const Txn<C> &t : done_) {
      for (const Lineage &l : t.lineage) {
        if (l.child == id && !(l.parent == id)) {
          out.push_back(l.parent);
        }
      }
    }
    return out;
  }

private:
  template <geom::CoordType> friend class Editor;
  template <geom::CoordType> friend class JournalRoots;
  const Txn<C> *find(uint64_t id) const
  {
    for (const auto *list : {&done_, &undone_}) {
      for (const Txn<C> &t : *list) {
        if (t.id == id) {
          return &t;
        }
      }
    }
    return nullptr;
  }
  /** A commit after undos: the redo stack goes, and its ids are remembered
   * until they are released, so those releases are skips, not misses. */
  void truncate_redo()
  {
    for (size_t i = 0; i < undone_.size() && tracks_; i++) {
      truncated_.push_back(undone_[i].id);
    }
    undone_.clear();
  }

  std::vector<Txn<C>> done_;
  std::vector<Txn<C>> undone_; /* redo stack: last undone at the back */
  /* complex version after the last commit / undo / redo through the journal */
  uint64_t expected_version_ = 0;
  uint64_t generation_ = next_journal_id();
  /* with tracks_: ids the journal dropped by itself that nobody has released
   * yet, 8 bytes each until a release or clear() */
  std::vector<uint64_t> truncated_;
  bool tracks_ = false;
  uint64_t misses_ = 0;
};

/** The groups of a complex in Grp order. */
template <geom::CoordType C> inline litestl::attr::AttrGroup &group_of(Complex<C> &k, Grp g)
{
  switch (g) {
    case Grp::Verts:
      return k.verts.group();
    case Grp::Edges:
      return k.edges.group();
    case Grp::Coedges:
      return k.coedges.group();
    case Grp::Loops:
      return k.loops.group();
    case Grp::Faces:
      return k.faces.group();
    case Grp::Sides:
      return k.faces.sides().group();
    case Grp::Shells:
      return k.shells.group();
    case Grp::Regions:
      return k.regions.group();
    case Grp::Global:
      break;
  }
  return k.global.group();
}
template <geom::CoordType C> inline const litestl::attr::AttrGroup &group_of(const Complex<C> &k, Grp g)
{
  return group_of(const_cast<Complex<C> &>(k), g);
}

namespace edit_detail {

/** A barrier snapshot's size as if none of its pages were shared: every page
 * of every column, an allowance for each column object and page header, and
 * the freeze caches (contracted when the snapshot was taken). */
template <geom::CoordType C> uint64_t snapshot_bytes(const Complex<C> &s)
{
  uint64_t n = sizeof(Complex<C>);
  for (uint32_t g = 0; g < kGroupCount; g++) {
    const litestl::attr::AttrGroup &gr = group_of(s, Grp(g));
    for (uint32_t c = 0; c < gr.column_count(); c++) {
      const litestl::attr::ColumnBase &col = gr.column(c);
      const uint64_t pages = col.page_count();
      n += (pages << col.page_shift()) * col.elem_size() + pages * 16 + 128;
    }
  }
  const FrozenCaches &fc = s.caches;
  for (const auto *v : {&fc.v2e_off,
                        &fc.v2e,
                        &fc.shell_off,
                        &fc.shell_sides,
                        &fc.face_incl_off,
                        &fc.face_incl,
                        &fc.region_incl_off,
                        &fc.region_incl})
  {
    n += uint64_t(v->size()) * sizeof(uint32_t);
  }
  return n;
}

/** Drops the spare capacity of a freeze-cache copy, so its size is its heap. */
inline void contract_caches(FrozenCaches &fc)
{
  for (auto *v : {&fc.v2e_off,
                  &fc.v2e,
                  &fc.shell_off,
                  &fc.shell_sides,
                  &fc.face_incl_off,
                  &fc.face_incl,
                  &fc.region_incl_off,
                  &fc.region_incl})
  {
    v->contract();
  }
}

} // namespace edit_detail

/** Every ref transaction @p t holds, through three callbacks:
 *  - elem(col, bytes): one captured element of ref-holding column col;
 *  - whole(col): a ref-holding column of the barrier snapshot;
 *  - raw(slot): a PoolRef stored as two uint32_t in an op payload.
 * Captured bytes are read through the columns the transaction recorded at
 * commit, found again in @p k by name and type; a column removed since is
 * skipped. */
template <geom::CoordType C, typename ElemFn, typename ColFn, typename RefFn>
void for_each_txn_ref(const Complex<C> &k, Txn<C> &t, ElemFn &&elem, ColFn &&whole, RefFn &&raw)
{
  auto column = [&](uint32_t g, const RefCol &rc) -> const litestl::attr::ColumnBase * {
    const litestl::attr::ColumnBase *c = group_of(k, Grp(g)).find_any(rc.name);
    return c && &c->type() == rc.type ? c : nullptr;
  };
  for (const RowCapture &rc : t.log.rows) {
    for (const RefCol &r : t.ref_cols[rc.g]) {
      if (const litestl::attr::ColumnBase *col = column(rc.g, r)) {
        elem(*col, t.log.bytes.data() + rc.off + r.offset);
      }
    }
  }
  for (OpRecord<C> &op : t.ops) {
    if ((op.kind == OpKind::SetEdgeCurve || op.kind == OpKind::SetCoedgePcurve) && op.u.size() >= 3) {
      raw(op.u.data() + 1);
      continue;
    }
    if (op.kind == OpKind::SetFaceSurface && op.u.size() >= 4) {
      raw(op.u.data() + 1);
      for (uint32_t i = 4; i + 2 < uint32_t(op.u.size()); i += 3) {
        raw(op.u.data() + i + 1);
      }
      continue;
    }
    if (op.kind != OpKind::SetAttr || op.u.size() < 3 || op.u[0] >= kGroupCount) {
      continue;
    }
    for (const RefCol &r : t.ref_cols[op.u[0]]) {
      const litestl::attr::ColumnBase *col = r.index == op.u[2] ? column(op.u[0], r) : nullptr;
      if (col && op.bytes.size() == col->elem_size()) {
        elem(*col, op.bytes.data());
      }
    }
  }
  if (t.snapshot) {
    for (uint32_t gi = 0; gi < kGroupCount; gi++) {
      litestl::attr::AttrGroup &g = group_of(*t.snapshot, Grp(gi));
      for (uint32_t c = 0; c < g.column_count(); c++) {
        if (g.column(c).holds_refs()) {
          whole(g.column(c));
        }
      }
    }
  }
}

/** PoolStore root over a journal's captured bytes, barrier snapshots and
 * SetAttr payloads (plan P3 C9). Captured bytes are interpreted through the
 * ref-holding columns each transaction recorded at commit, found again in
 * @p k by name and type; a column removed since is skipped. */
template <geom::CoordType C> class JournalRoots final : public litestl::attr::RefRoot {
public:
  JournalRoots(Journal<C> &j, Complex<C> &k) : j_(j), k_(k) {}

  void visit_refs(litestl::attr::RefVisitor &v) const override
  {
    each([&](const litestl::attr::ColumnBase &col, uint8_t *bytes) { col.visit_elem_refs(bytes, v); },
         [&](litestl::attr::ColumnBase &col) { col.visit_refs(v); },
         [&](uint32_t *pool_slot) {
           const litestl::attr::PoolRef r{pool_slot[0], pool_slot[1]};
           if (!r.none()) {
             v.visit(r, 1);
           }
         });
  }
  void remap_refs(const litestl::attr::RefRemap &m) override
  {
    each([&](const litestl::attr::ColumnBase &col, uint8_t *bytes) { col.remap_elem_refs(bytes, m); },
         [&](litestl::attr::ColumnBase &col) { col.remap_refs(m); },
         [&](uint32_t *pool_slot) {
           const litestl::attr::PoolRef r = m.map(litestl::attr::PoolRef{pool_slot[0], pool_slot[1]});
           pool_slot[0] = r.pool;
           pool_slot[1] = r.slot;
         });
  }

private:
  template <typename ElemFn, typename ColFn, typename RefFn> void each(ElemFn &&elem, ColFn &&whole, RefFn &&raw) const
  {
    for (auto *list : {&j_.done_, &j_.undone_}) {
      for (Txn<C> &t : *list) {
        for_each_txn_ref(k_, t, elem, whole, raw);
      }
    }
  }

  Journal<C> &j_;
  Complex<C> &k_;
};

} // namespace ubertopo::topo
