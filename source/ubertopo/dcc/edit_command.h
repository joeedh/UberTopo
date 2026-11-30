#pragma once

/** \file
 * EditCommand: an UberTopo edit as a coredcc command (plan
 * 2026-11-29-delegated-undo §3.3). The command owns the journal transactions
 * it commits: it holds a {generation, id} handle for each, undoes them newest
 * first and redoes them oldest first, and releases them when coredcc discards
 * it.
 *
 * A concrete command derives from EditCommand<C, Self> and supplies:
 *   static constexpr const char *kLabel;  // names it in errors
 *   coredcc::Result<coredcc::BlockHandle> target(coredcc::Context &) const;
 *   coredcc::Status edit(EditSession<C> &, coredcc::Context &);
 * and binds its slots with UBERTOPO_BIND_EDIT_COMMAND(st) in defineBindings.
 *
 * Rules (§3.1, §3.7): only EditCommands write a held complex; no EditCommand
 * runs inside another's exec on the same block; no EditCommand sub-command
 * under a parent without a redo slot; no PoolRef in a command's bags.
 */

#include "ubertopo/dcc/complex_block.h"

#include "coredcc/command/command.h"
#include "coredcc/command/history_block.h"

#include <memory>
#include <string>
#include <vector>

namespace ubertopo::dcc {

/** One journal transaction a command owns. */
struct TxnHandle {
  uint64_t gen = 0; /* the journal's generation when the transaction was committed */
  uint64_t id = 0;
};

/** A Status for a failed edit: FailedPrecondition, with the command, the code
 * and the report's detail. */
inline coredcc::Status edit_status(const char *who, topo::EditCode c, const topo::EditReport &rep)
{
  std::string msg = std::string(who) + ": " + topo::edit_code_name(c);
  if (rep.detail) {
    msg += " (";
    msg += rep.detail;
    msg += ")";
  }
  return coredcc::Status::error(coredcc::StatusCode::FailedPrecondition, msg.c_str());
}

/** What an EditCommand's body edits through. Every transaction goes through
 * txn() or a barrier, which record its handle. */
template <geom::CoordType C> class EditSession {
public:
  EditSession(ComplexBlock<C> &b, std::vector<TxnHandle> &out, const char *who)
      : b_(b), out_(out), who_(who)
  {
  }

  topo::Editor<C> &editor()
  {
    return b_.ed;
  }
  topo::Complex<C> &complex()
  {
    return b_.k;
  }

  /** One transaction: begin(@p label), @p fn(editor) returning an EditCode,
   * commit. A failure rolls it back and returns a Status. */
  template <typename F> coredcc::Status txn(std::string_view label, F &&fn)
  {
    topo::Editor<C> &ed = b_.ed;
    if (topo::EditCode c = ed.begin(label); c != topo::EditCode::Ok) {
      return edit_status(who_, c, ed.report());
    }
    if (topo::EditCode c = fn(ed); c != topo::EditCode::Ok) {
      const topo::EditReport rep = ed.report();
      ed.rollback();
      return edit_status(who_, c, rep);
    }
    uint64_t id = 0;
    if (topo::EditCode c = ed.commit(&id); c != topo::EditCode::Ok) {
      return edit_status(who_, c, ed.report());
    }
    record(id);
    return coredcc::Status();
  }
  /** The barriers, as transactions of this command. */
  coredcc::Status rebuild_regions()
  {
    uint64_t id = 0;
    if (topo::EditCode c = b_.ed.rebuild_regions(&id); c != topo::EditCode::Ok) {
      return edit_status(who_, c, b_.ed.report());
    }
    record(id);
    return coredcc::Status();
  }
  coredcc::Status compact()
  {
    uint64_t id = 0;
    if (topo::EditCode c = b_.ed.compact(&id); c != topo::EditCode::Ok) {
      return edit_status(who_, c, b_.ed.report());
    }
    record(id);
    return coredcc::Status();
  }

private:
  void record(uint64_t id)
  {
    if (id == 0) {
      return; /* nothing changed, or an outside write kept it out of the journal */
    }
    /* the generation now, not at exec: a clear may have come between (review 3, 5) */
    out_.push_back(TxnHandle{b_.cell->journal.generation(), id});
    b_.cell->last_issued = id;
  }

  ComplexBlock<C> &b_;
  std::vector<TxnHandle> &out_;
  const char *who_;
};

template <geom::CoordType C, class Self> class EditCommand {
public:
  coredcc::Status canRun(coredcc::Context &ctx) const
  {
    coredcc::Result<ComplexBlock<C> *> b = resolve_target(ctx);
    return b.status();
  }

  coredcc::Status exec(coredcc::Context &ctx)
  {
    coredcc::Result<ComplexBlock<C> *> rb = resolve_target(ctx);
    if (!rb.ok()) {
      return rb.status();
    }
    ComplexBlock<C> &b = **rb;
    JournalCell<C> &cell = *b.cell;
    if (cell.in_exec) {
      return error(coredcc::StatusCode::FailedPrecondition, "another edit command is running on this complex");
    }
    if (b.ed.depth() != 0) {
      return error(coredcc::StatusCode::FailedPrecondition, "a transaction is open on this complex");
    }
    /* the top check: something committed without a command */
    if (b.ed.top_id() != cell.last_issued) {
      cell.journal.clear();
      cell.last_issued = 0;
      cell.clears.uncommanded++;
    }
    hb_ = coredcc::HistoryBlock(*lib_, target_);
    cell_ = b.cell;
    const uint64_t gen0 = cell.journal.generation();

    cell.in_exec = true;
    EditSession<C> s(b, h_, Self::kLabel);
    coredcc::Status st = self().edit(s, ctx);
    cell.in_exec = false;

    if (!st.ok()) {
      /* coredcc drops a failed command without its undo (executor.cc:602-613),
       * so take back what was committed; discard then releases the handles */
      for (size_t i = h_.size(); i-- > 0;) {
        if (b.ed.undo_expect(h_[i].id) != topo::EditCode::Ok) {
          cell.journal.clear();
          break;
        }
      }
      resync(cell, gen0);
      state_ = State::Undone;
      return st;
    }
    resync(cell, gen0);
    /* collect after the commit, where barriers collect (the rooting rule); a
     * failed collect doesn't fail the command */
    if (cell.collect_next || b.k.geom.taken_since_collect() >= cell.collect_threshold) {
      if (b.ed.collect_geometry() == topo::EditCode::Ok) {
        cell.collect_next = false;
      }
    }
    measure(cell);
    state_ = State::Done;
    return coredcc::Status();
  }

  void undo(coredcc::Context &ctx)
  {
    ComplexBlock<C> *b = held(ctx);
    if (!b) {
      return;
    }
    JournalCell<C> &cell = *b->cell;
    const topo::Journal<C> &j = cell.journal;
    /* pass 1: every handle, before touching any */
    bool ok = !b->ed.journal_stale() && h_.size() <= j.undo_count();
    for (size_t k = 0; ok && k < h_.size(); k++) {
      const TxnHandle &h = h_[h_.size() - 1 - k];
      ok = h.gen == j.generation() && j.txn(j.undo_count() - 1 - uint32_t(k)).id == h.id;
    }
    if (!ok) {
      refuse(ctx, cell, "undo");
      return;
    }
    /* pass 2 */
    for (size_t k = h_.size(); k-- > 0;) {
      if (b->ed.undo_expect(h_[k].id) != topo::EditCode::Ok) {
        refuse(ctx, cell, "undo");
        return;
      }
    }
    cell.last_issued = b->ed.top_id();
    state_ = State::Undone;
  }

  coredcc::Status redo(coredcc::Context &ctx)
  {
    ComplexBlock<C> *b = held(ctx);
    if (!b) {
      return ctx.runtime().takeStickyError();
    }
    JournalCell<C> &cell = *b->cell;
    const topo::Journal<C> &j = cell.journal;
    bool ok = !b->ed.journal_stale() && h_.size() <= j.redo_count();
    for (size_t k = 0; ok && k < h_.size(); k++) {
      ok = h_[k].gen == j.generation() && j.undone_txn(j.redo_count() - 1 - uint32_t(k)).id == h_[k].id;
    }
    if (!ok) {
      return refused(cell, "redo");
    }
    for (size_t k = 0; k < h_.size(); k++) {
      if (b->ed.redo_expect(h_[k].id) == topo::EditCode::Ok) {
        continue;
      }
      /* undo those already redone, as coredcc requires (executor.h:148) */
      for (size_t r = k; r-- > 0;) {
        if (b->ed.undo_expect(h_[r].id) != topo::EditCode::Ok) {
          break;
        }
      }
      return refused(cell, "redo");
    }
    cell.last_issued = b->ed.top_id();
    measure(cell);
    state_ = State::Done;
    return coredcc::Status();
  }

  uint64_t byteSize() const
  {
    return bytes_;
  }

  void discard()
  {
    if (std::shared_ptr<JournalCell<C>> cell = cell_.lock()) {
      /* oldest first: newest first would find the newest not at the bottom of
       * the undo stack and clear the journal (review 3, 6) */
      for (const TxnHandle &h : h_) {
        const topo::ReleaseResult r = cell->journal.release(h.gen, h.id);
        if (r == topo::ReleaseResult::Cleared ||
            (r == topo::ReleaseResult::Dropped && h.id == cell->last_issued))
        {
          cell->last_issued = 0; /* review 3, 7 */
        }
        if (r == topo::ReleaseResult::Dropped || r == topo::ReleaseResult::Cleared) {
          cell->collect_next = true;
        }
      }
    }
    h_.clear();
    hb_.release();
  }

  /** For tests: the handles this command holds, and its journal cell. */
  const std::vector<TxnHandle> &handles() const
  {
    return h_;
  }
  std::shared_ptr<JournalCell<C>> cell() const
  {
    return cell_.lock();
  }

  /** The usual target: the block named by a "block" pointer input. */
  static coredcc::Result<coredcc::BlockHandle> block_input(coredcc::Context &ctx)
  {
    const coredcc::PropValue *v = ctx.inputs() ? ctx.inputs()->get("block") : nullptr;
    const coredcc::StableRef *ref = v ? v->tryPointer() : nullptr;
    const bool is_block = ref && ref->owner.kind == coredcc::OwnerKey::Kind::Block;
    const coredcc::BlockHandle h = is_block ? ctx.library()->find(ref->owner.block) : coredcc::BlockHandle();
    if (!h) {
      return coredcc::Status::error(coredcc::StatusCode::FailedPrecondition,
                                    (std::string(Self::kLabel) + ": block: no such block").c_str());
    }
    return h;
  }

protected:
  coredcc::Status error(coredcc::StatusCode code, const char *what) const
  {
    return coredcc::Status::error(code, (std::string(Self::kLabel) + ": " + what).c_str());
  }

private:
  enum class State : uint8_t { New, Done, Undone };

  Self &self()
  {
    return static_cast<Self &>(*this);
  }
  const Self &self() const
  {
    return static_cast<const Self &>(*this);
  }

  coredcc::Result<ComplexBlock<C> *> resolve_target(coredcc::Context &ctx) const
  {
    coredcc::Library *lib = ctx.library();
    if (!lib) {
      return error(coredcc::StatusCode::FailedPrecondition, "no library");
    }
    coredcc::Result<coredcc::BlockHandle> h = self().target(ctx);
    if (!h.ok()) {
      return h.status();
    }
    const coredcc::Datablock *d = lib->get(*h);
    if (!d || d->type() != complex_type<C>()) {
      return error(coredcc::StatusCode::TypeMismatch, "the target isn't a complex block");
    }
    ComplexBlock<C> *b = complex_block<C>(*lib, *h);
    if (!b) {
      return error(coredcc::StatusCode::FailedPrecondition, "the complex block isn't live");
    }
    lib_ = lib;
    target_ = *h;
    return b;
  }

  /** The block data for undo or redo, or null with the sticky error set. */
  ComplexBlock<C> *held(coredcc::Context &ctx)
  {
    coredcc::Library *lib = hb_.library();
    const coredcc::BlockHandle h = hb_.get();
    ComplexBlock<C> *b = lib ? complex_block<C>(*lib, h) : nullptr;
    if (!b) {
      ctx.runtime().setStickyError(error(coredcc::StatusCode::FailedPrecondition, "the complex block isn't live"));
      return nullptr;
    }
    if (b->ed.depth() != 0) {
      ctx.runtime().setStickyError(error(coredcc::StatusCode::FailedPrecondition, "a transaction is open on this complex"));
      return nullptr;
    }
    return b;
  }

  /** The histories disagree: nothing older on this complex can be undone, so
   * clear its journal, and fail loudly. */
  coredcc::Status refused(JournalCell<C> &cell, const char *what)
  {
    cell.journal.clear();
    cell.last_issued = 0;
    cell.clears.refused++;
    return error(coredcc::StatusCode::FailedPrecondition,
                 (std::string(what) + " refused: the complex changed outside this command's history, "
                                      "and its undo history was cleared")
                     .c_str());
  }
  void refuse(coredcc::Context &ctx, JournalCell<C> &cell, const char *what)
  {
    ctx.runtime().setStickyError(refused(cell, what));
  }

  /** After a journal clear inside this exec, every transaction left is ours. */
  static void resync(JournalCell<C> &cell, uint64_t gen0)
  {
    if (cell.journal.generation() != gen0) {
      cell.last_issued = cell.journal.top_id();
    }
  }

  void measure(const JournalCell<C> &cell)
  {
    bytes_ = 0;
    for (const TxnHandle &h : h_) {
      bytes_ += cell.journal.txn_bytes(h.id);
    }
  }

  mutable coredcc::Library *lib_ = nullptr;
  mutable coredcc::BlockHandle target_{};
  coredcc::HistoryBlock hb_;
  std::weak_ptr<JournalCell<C>> cell_;
  std::vector<TxnHandle> h_;
  uint64_t bytes_ = 0;
  State state_ = State::New;
};

/** Binds an EditCommand's slots (in the concrete command's defineBindings). */
#define UBERTOPO_BIND_EDIT_COMMAND(st)                                                   \
  BIND_STRUCT_METHOD(st, canRun, MARGS("ctx"));                                          \
  BIND_STRUCT_METHOD(st, exec, MARGS("ctx"));                                            \
  BIND_STRUCT_METHOD(st, undo, MARGS("ctx"));                                            \
  BIND_STRUCT_METHOD(st, redo, MARGS("ctx"));                                            \
  BIND_STRUCT_METHOD(st, byteSize, MARGS());                                             \
  BIND_STRUCT_METHOD(st, discard, MARGS())

} // namespace ubertopo::dcc
