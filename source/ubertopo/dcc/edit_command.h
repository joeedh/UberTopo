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
 * An interactive command (§3.4) sets `static constexpr bool kInteractive =
 * true` instead of supplying edit(), and binds with
 * UBERTOPO_BIND_INTERACTIVE_EDIT_COMMAND(st). Its exec opens the outer
 * transaction; the tool drives each live update through
 * CommandExecutor::updateInteractive, calling update(ctx, fn) on the command
 * (cmd.as<Self>()); finishInteractive commits, and coredcc's cancel (undo,
 * then discard) rolls everything back.
 *
 * Rules (§3.1, §3.7): only EditCommands write a held complex; no EditCommand
 * runs inside another's exec on the same block; no EditCommand sub-command
 * under a parent without a redo slot; no PoolRef in a command's bags.
 */

#include "ubertopo/dcc/complex_block.h"
#include "ubertopo/topo/edit/report_element.h"

#include "coredcc/api/change_bus.h"
#include "coredcc/command/command.h"
#include "coredcc/command/executor.h" /* UndoPreflight */
#include "coredcc/command/history_block.h"

#include <cstdio>
#include <memory>
#include <span>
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

/** A distance in a message: 3 digits, such as 0.31 or 1.2e-05. */
inline std::string short_number(double x)
{
  char buf[32];
  std::snprintf(buf, sizeof buf, "%.3g", x);
  return buf;
}

/** edit_status, also naming the element the report names by its key, when it
 * is a live vertex, edge or face of @p k (forgedcc's script geometry plan
 * §3.8): "who: NonPlanarFace at face 3f2a…". For Invalid, the first issue's
 * code and what it means, and an element of its issues
 * (topo/edit/report_element.h). Call it
 * after the refusal's rollback: a row it freed isn't live, so a message never
 * names an element that is gone.
 *
 * Faces that may no longer cross because they enclose a solid now
 * (CrossingNote::now_solid) are both named.
 *
 * NonPlanarFace says by how much the face would be bent, if the report knows,
 * and then @p unbend, what the caller can do about it. */
template <geom::CoordType C>
coredcc::Status edit_status_at(const char *who,
                               topo::EditCode c,
                               const topo::EditReport &rep,
                               const topo::Complex<C> &k,
                               const char *unbend = nullptr)
{
  std::string msg = std::string(who) + ": " + topo::edit_code_name(c);
  if (c == topo::EditCode::Invalid && rep.validation.issues.size()) {
    msg += std::string(" (") + topo::validate_code_name(rep.validation.issues[0].code) + ")";
  }
  if (const topo::CrossedFaces x = topo::crossed_faces(k, rep);
      x.note.now_solid && x.id != ident::kNoId && x.other != ident::kNoId)
  {
    msg += " at faces " + id_key(x.id) + " and " + id_key(x.other);
  }
  else if (const topo::ReportElement e = topo::report_element(k, rep); e.id != ident::kNoId) {
    const char *word = e.kind == ident::ElemKind::Vertex ? "vertex" : e.kind == ident::ElemKind::Edge ? "edge" : "face";
    msg += std::string(" at ") + word + " " + id_key(e.id);
  }
  const char *detail = rep.detail;
  if (!detail && c == topo::EditCode::Invalid && rep.validation.issues.size()) {
    detail = topo::validate_code_text(rep.validation.issues[0].code);
  }
  std::string bent;
  if (c == topo::EditCode::NonPlanarFace && rep.off > 0 && !detail) {
    bent = unbend ? "the move would bend this face by " + short_number(rep.off) + ". " + unbend :
                    "it would be bent by " + short_number(rep.off);
    detail = bent.c_str();
  }
  if (detail && *detail) {
    msg += std::string(" (") + detail + ")";
  }
  return coredcc::Status::error(coredcc::StatusCode::FailedPrecondition, msg.c_str());
}

/** Opens a block's write scope for its lifetime (plan 2026-11-30-datapath-undo
 * §3.3.2). Nests: an inner scope keeps the outer's session and owner. */
template <geom::CoordType C> class WriteScopeOpen {
public:
  WriteScopeOpen(JournalCell<C> &cell, EditSession<C> *session, const void *owner) : cell_(cell)
  {
    if (cell_.write_open++ == 0) {
      cell_.session = session;
      cell_.owner = owner;
    }
  }
  ~WriteScopeOpen()
  {
    if (--cell_.write_open == 0) {
      cell_.session = nullptr;
      cell_.owner = nullptr;
    }
  }
  WriteScopeOpen(const WriteScopeOpen &) = delete;
  WriteScopeOpen &operator=(const WriteScopeOpen &) = delete;

private:
  JournalCell<C> &cell_;
};

/** What an EditCommand's body edits through. Every transaction goes through
 * txn() or a barrier, which record its handle. @p owner is the EditCommand
 * (its implementation object) the session belongs to. */
template <geom::CoordType C> class EditSession {
public:
  EditSession(ComplexBlock<C> &b, std::vector<TxnHandle> &out, const char *who, const void *owner = nullptr)
      : b_(b), out_(out), who_(who), owner_(owner), version0_(b.k.version())
  {
  }

  topo::Editor<C> &editor()
  {
    return b_.ed;
  }
  const topo::Complex<C> &complex() const
  {
    return b_.k;
  }
  const char *who() const
  {
    return who_;
  }

  /** Whether the session has changed nothing so far, which its command may then
   * say with coredcc's Context::setChangedNothing. Both have to hold:
   * - no transaction was journaled. Even one that wrote nothing cuts off what the
   *   journal could redo;
   * - the complex has the version it had. Every write to a column gives it a new
   *   one, also a write that went past the journal (record()) and a write that was
   *   rolled back. */
  bool changed_nothing() const
  {
    return out_.empty() && b_.k.version() == version0_;
  }

  /** From now on, each transaction of this session is validated once, at its
   * commit, over everything it touched (ValidateMode::OnCommit), rather than
   * after each primitive; the block's own mode is back after each. A refusal
   * also names its element by key (edit_status_at). For the commands of
   * forgedcc's script geometry plan (§3.5, O3), whose operators pass through
   * states that aren't valid on the way. */
  void on_commit()
  {
    on_commit_ = true;
  }
  /** What a message says after a refusal because a face would be bent
   * (edit_status_at). Only for a command where it helps. */
  void on_bend(const char *unbend)
  {
    unbend_ = unbend;
  }

  /** One transaction: begin(@p label), @p fn(editor) returning an EditCode,
   * commit. A failure rolls it back and returns a Status. The body runs inside
   * the block's write scope, so datapath setters called from it write into
   * this transaction. */
  template <typename F> coredcc::Status txn(std::string_view label, F &&fn)
  {
    topo::EditCode failed = topo::EditCode::Ok;
    topo::EditReport rep;
    const coredcc::Status st = txn_status(label, [&](topo::Editor<C> &ed) -> coredcc::Status {
      failed = fn(ed);
      if (failed == topo::EditCode::Ok) {
        return coredcc::Status();
      }
      rep = ed.report();
      return edit_status(who_, failed, rep);
    });
    /* named after the transaction's rollback, which frees the rows it made */
    return failed != topo::EditCode::Ok && on_commit_ ? edit_status_at(who_, failed, rep, b_.k, unbend_) : st;
  }
  /** txn() whose body returns a Status (a datapath setValue). */
  template <typename F> coredcc::Status txn_status(std::string_view label, F &&fn)
  {
    topo::Editor<C> &ed = b_.ed;
    ModeScope mode(ed, on_commit_);
    if (topo::EditCode c = ed.begin(label); c != topo::EditCode::Ok) {
      return edit_status(who_, c, ed.report());
    }
    coredcc::Status st;
    {
      WriteScopeOpen<C> scope(*b_.cell, this, owner_);
      st = fn(ed);
    }
    if (!st.ok()) {
      ed.rollback();
      return st;
    }
    uint64_t id = 0;
    if (topo::EditCode c = ed.commit(&id); c != topo::EditCode::Ok) {
      return refusal(c);
    }
    record(id);
    return coredcc::Status();
  }
  /** The Status for a refused edit, after its rollback. */
  coredcc::Status refusal(topo::EditCode c) const
  {
    return on_commit_ ? edit_status_at(who_, c, b_.ed.report(), b_.k, unbend_) : edit_status(who_, c, b_.ed.report());
  }
  /** The barriers, as transactions of this command. */
  coredcc::Status rebuild_regions()
  {
    uint64_t id = 0;
    if (topo::EditCode c = b_.ed.rebuild_regions(&id); c != topo::EditCode::Ok) {
      /* A crossing that was allowed is no fault of the faces the command was given, so its faces are named. One of them
       * can be a face that the command made, which exec takes back after this. */
      return topo::crossed_faces(b_.k, b_.ed.report()).note.now_solid ? edit_status_at(who_, c, b_.ed.report(), b_.k) :
                                                                         edit_status(who_, c, b_.ed.report());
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
  /** Adds @p Def's column if it is missing; a barrier like those above. */
  template <litestl::attr::AttrDefinition Def> coredcc::Status ensure_column(topo::Grp g)
  {
    uint64_t id = 0;
    if (topo::EditCode c = b_.ed.template ensure_column<typename Def::column_type>(
            g, Def::name, Def::default_value(), Def::flags, &id);
        c != topo::EditCode::Ok)
    {
      return edit_status(who_, c, b_.ed.report());
    }
    record(id);
    return coredcc::Status();
  }
  /** Adds, removes and renames columns, as one barrier. */
  coredcc::Status edit_columns(std::span<const topo::ColumnEdit> edits)
  {
    uint64_t id = 0;
    if (topo::EditCode c = b_.ed.edit_columns(edits, &id); c != topo::EditCode::Ok) {
      return edit_status(who_, c, b_.ed.report());
    }
    record(id);
    return coredcc::Status();
  }
  /** Takes over a transaction committed through editor() by a function that
   * runs its own. Call it for each, oldest first, right after they commit. */
  void adopt(uint64_t id)
  {
    record(id);
  }

private:
  /** ValidateMode::OnCommit for one transaction, when on_commit() was called. */
  struct ModeScope {
    topo::Editor<C> &ed;
    topo::ValidateMode before;
    ModeScope(topo::Editor<C> &e, bool on) : ed(e), before(e.options().validate)
    {
      if (on) {
        ed.options().validate = topo::ValidateMode::OnCommit;
      }
    }
    ~ModeScope()
    {
      ed.options().validate = before;
    }
    ModeScope(const ModeScope &) = delete;
    ModeScope &operator=(const ModeScope &) = delete;
  };

  void record(uint64_t id)
  {
    if (id == 0) {
      return; /* nothing changed, or an outside write kept it out of the journal, which exec notices */
    }
    /* the generation now, not at exec: a clear may have come between (review 3, 5) */
    out_.push_back(TxnHandle{b_.cell->journal.generation(), id});
    b_.cell->last_issued = id;
  }

  ComplexBlock<C> &b_;
  std::vector<TxnHandle> &out_;
  const char *who_;
  const void *owner_;
  const char *unbend_ = nullptr;
  uint64_t version0_; /* the complex's, when the session began */
  bool on_commit_ = false;
};

template <geom::CoordType C, class Self> class EditCommand {
  static constexpr bool interactive()
  {
    if constexpr (requires { Self::kInteractive; }) {
      return Self::kInteractive;
    }
    else {
      return false;
    }
  }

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
    /* so that an outside write found from here on is this command's own */
    b.ed.accept_outside_writes();
    cell.last_issued = b.ed.top_id();
    const uint64_t outside0 = b.ed.outside_writes();
    hb_ = coredcc::HistoryBlock(*lib_, target_);
    cell_ = b.cell;
    const uint64_t gen0 = cell.journal.generation();

    if constexpr (interactive()) {
      /* Open: the outer transaction stays open for the drag. begin() clears a
       * journal that an outside write made stale */
      if (topo::EditCode c = b.ed.begin(Self::kLabel); c != topo::EditCode::Ok) {
        resync(cell, gen0);
        return edit_status(Self::kLabel, c, b.ed.report());
      }
      resync(cell, gen0);
      drag_version_ = b.k.version();
      state_ = State::Open;
      return coredcc::Status();
    }

    cell.in_exec = true;
    EditSession<C> s(b, h_, Self::kLabel, static_cast<const void *>(&self()));
    coredcc::Status st;
    if constexpr (!interactive()) {
      st = self().edit(s, ctx);
    }
    cell.in_exec = false;
    outside_ = b.ed.outside_writes() != outside0 || b.ed.journal_stale();

    if (!st.ok()) {
      /* coredcc drops a failed command without its undo (executor.cc:602-613),
       * so take back what was committed; discard then releases the handles */
      for (size_t i = h_.size(); i-- > 0;) {
        if (b.ed.undo_expect(h_[i].id) != topo::EditCode::Ok) {
          cell.journal.clear();
          break;
        }
      }
      /* the top is the one before this exec again, not the last id record()
       * set; leaving that would make the next exec see a phantom
       * uncommanded commit (found by the S4 random test) */
      cell.last_issued = b.ed.top_id();
      state_ = State::Undone;
      /* the take-back changed the complex too (plan 2026-12-01-complex-spatial §2.5) */
      notify(ctx);
      return st;
    }
    /* collect after the commit, where barriers collect (the rooting rule); a
     * failed collect doesn't fail the command */
    if (cell.collect_next || b.k.geom.taken_since_collect() >= cell.collect_threshold) {
      if (b.ed.collect_geometry() == topo::EditCode::Ok) {
        cell.collect_next = false;
      }
    }
    /* after the collect: on a command that committed nothing, the collect is
     * the editor's first look since an outside write, and it clears the
     * journal (found by the S4 random test) */
    resync(cell, gen0);
    measure(cell);
    state_ = State::Done;
    notify(ctx);
    return coredcc::Status();
  }

  void undo(coredcc::Context &ctx)
  {
    if (state_ == State::Open || state_ == State::Poisoned) {
      cancel_drag();
      return;
    }
    ComplexBlock<C> *b = held(ctx);
    if (!b) {
      return;
    }
    JournalCell<C> &cell = *b->cell;
    const topo::Journal<C> &j = cell.journal;
    /* pass 1: every handle, before touching any */
    /* a command with no transactions does nothing (§3.3), even on a stale journal */
    bool ok = !outside_ && (h_.empty() || (!b->ed.journal_stale() && h_.size() <= j.undo_count()));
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
        /* those undone before it stay undone (complex-spatial §2.5) */
        notify(ctx);
        return;
      }
    }
    cell.last_issued = b->ed.top_id();
    state_ = State::Undone;
    notify(ctx);
  }

  coredcc::Status redo(coredcc::Context &ctx)
  {
    ComplexBlock<C> *b = held(ctx);
    if (!b) {
      return ctx.runtime().takeStickyError();
    }
    JournalCell<C> &cell = *b->cell;
    const topo::Journal<C> &j = cell.journal;
    bool ok = !outside_ && (h_.empty() || (!b->ed.journal_stale() && h_.size() <= j.redo_count()));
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
      /* the undo of those may have failed part way (complex-spatial §2.5) */
      coredcc::Status st = refused(cell, "redo");
      notify(ctx);
      return st;
    }
    cell.last_issued = b->ed.top_id();
    measure(cell);
    state_ = State::Done;
    notify(ctx);
    return coredcc::Status();
  }

  /**
   * The preflight (plan 2026-11-30-datapath-undo §3.3.6): whether undo (redo)
   * would pass, without changing anything. coredcc asks every record of an
   * undo step before any acts, so a step that would fail on one complex
   * changes none.
   * - The journal is reached through the weak cell, not held(): an earlier
   *   step of the same pass may restore the block (a group [set X, delete
   *   X]). With the block not Live, the act's own check decides.
   * - Records on one journal earlier in the pass are undone (redone) before
   *   this one, so its handles are checked below theirs: the pass's counter
   *   for this journal says how many transactions they hold.
   * - HistoryLost (the step becomes a barrier): the command itself wrote the
   *   complex outside the editor (outside_), the cell is gone, the journal
   *   was cleared (generation), another transaction is where this one's should
   *   be, the complex was written outside the editor (the act would clear the
   *   journal), or the top transaction's column sets differ from the
   *   complex's (undo clears on that). A transaction left open is an ordinary
   *   refusal: closing it lets the undo pass.
   */
  coredcc::Status checkUndo(coredcc::Context &ctx) const
  {
    /* Open or Poisoned: undo is a cancel, which always acts */
    if (state_ == State::Open || state_ == State::Poisoned) {
      return coredcc::Status();
    }
    return check(ctx, false);
  }
  coredcc::Status checkRedo(coredcc::Context &ctx) const
  {
    return check(ctx, true);
  }

  /**
   * One live update of an Open command (§3.4): roll back the last update's
   * savepoint, then run @p fn(editor) -> EditCode in a new one, applying the
   * edit from the drag's start. A write from outside the editor since the
   * last update poisons the command: it sets the sticky error, and coredcc
   * cancels it at commit. A failed update rolls back its own savepoint and
   * leaves the command Open with none.
   */
  template <typename F> coredcc::Status update(coredcc::Context &ctx, F &&fn)
  {
    if (state_ == State::Poisoned) {
      return error(coredcc::StatusCode::FailedPrecondition, "a write from outside the editor poisoned this drag");
    }
    if (state_ != State::Open) {
      return error(coredcc::StatusCode::FailedPrecondition, "update: the command isn't open");
    }
    ComplexBlock<C> *b = data();
    if (!b) {
      return error(coredcc::StatusCode::FailedPrecondition, "the complex block isn't live");
    }
    if (b->k.version() != drag_version_) {
      state_ = State::Poisoned; /* and never records the version again */
      coredcc::Status st =
          error(coredcc::StatusCode::FailedPrecondition, "a write from outside the editor during the drag");
      ctx.runtime().setStickyError(st);
      return st;
    }
    if (live_) {
      b->ed.rollback();
      live_ = false;
    }
    coredcc::Status st;
    if (topo::EditCode c = b->ed.begin("live"); c != topo::EditCode::Ok) {
      st = edit_status(Self::kLabel, c, b->ed.report());
    }
    else {
      /* the live savepoint is the write scope (§3.3.2) */
      std::vector<TxnHandle> none;
      EditSession<C> s(*b, none, Self::kLabel, static_cast<const void *>(&self()));
      topo::EditCode c2;
      {
        WriteScopeOpen<C> scope(*b->cell, &s, static_cast<const void *>(&self()));
        c2 = fn(b->ed);
      }
      if (c2 != topo::EditCode::Ok) {
        const topo::EditReport rep = b->ed.report();
        b->ed.rollback();
        st = edit_status(Self::kLabel, c2, rep);
      }
      else {
        live_ = true;
      }
    }
    drag_version_ = b->k.version();
    /* a live update moves the complex like a commit: the scene and the
     * datapath's watchers hear of it (plan 2026-12-01-complex-spatial §2.5) */
    notify(ctx);
    return st;
  }

  /** Open -> Committed (§3.4). A failure makes coredcc cancel the command. A
   * drag that ends with nothing changed says so, and is no undo step: one with
   * no update, or whose last update wrote nothing. The complex's version may
   * have moved all the same, as each live update writes and is rolled back. */
  coredcc::Status finishInteractive(coredcc::Context &ctx)
  {
    if (state_ != State::Open && state_ != State::Poisoned) {
      return error(coredcc::StatusCode::FailedPrecondition, "finishInteractive: the command isn't open");
    }
    ComplexBlock<C> *b = data();
    if (!b) {
      return error(coredcc::StatusCode::FailedPrecondition, "the complex block isn't live");
    }
    /* Not journal_stale(): inside the open transaction the drag's own writes
     * have moved the version from the journal's. The drag's recorded version
     * is the check here; journal_stale() is the one after the commit. */
    if (state_ == State::Poisoned || b->k.version() != drag_version_) {
      state_ = State::Poisoned;
      return error(coredcc::StatusCode::FailedPrecondition, "a write from outside the editor during the drag");
    }
    JournalCell<C> &cell = *b->cell;
    if (live_) {
      b->ed.commit(); /* into the outer transaction */
      live_ = false;
    }
    uint64_t id = 0;
    if (topo::EditCode c = b->ed.commit(&id); c != topo::EditCode::Ok) {
      return edit_status(Self::kLabel, c, b->ed.report()); /* commit rolled back */
    }
    CDCC_ASSERT(b->ed.depth() == 0, "finishInteractive left a transaction open");
    if (id == 0 && b->ed.journal_stale()) {
      state_ = State::Poisoned; /* so the cancel clears the journal */
      return error(coredcc::StatusCode::FailedPrecondition, "a write from outside the editor during the drag");
    }
    if (id != 0) {
      /* the generation now: the history may have cleared the journal during
       * the drag (review 3, 5) */
      h_.push_back(TxnHandle{cell.journal.generation(), id});
      cell.last_issued = id;
    }
    if (cell.collect_next || b->k.geom.taken_since_collect() >= cell.collect_threshold) {
      if (b->ed.collect_geometry() == topo::EditCode::Ok) {
        cell.collect_next = false;
      }
    }
    measure(cell);
    state_ = State::Done;
    /* nothing was journaled, and nothing went past the journal (journal_stale
     * above), so the complex is as it was at the drag's start */
    ctx.setChangedNothing(id == 0);
    notify(ctx);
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
  /** An interactive command between exec and its commit or cancel. */
  bool is_open() const
  {
    return state_ == State::Open || state_ == State::Poisoned;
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

  /** For a foldFrom (plan 2026-11-30-datapath-undo §3.3.4): takes @p next's
   * handles when its transactions sit directly above this command's in the
   * same journal, or either side holds none; then re-measures. False, with
   * nothing changed, otherwise, and when either wrote outside the editor:
   * only that one can't be undone. */
  bool fold_handles_from(EditCommand &next)
  {
    if (outside_ || next.outside_) {
      return false;
    }
    if (!next.h_.empty() && !h_.empty()) {
      std::shared_ptr<JournalCell<C>> cell = cell_.lock();
      if (!cell || next.cell_.lock() != cell) {
        return false;
      }
      const topo::Journal<C> &j = cell->journal;
      if (next.h_.front().gen != j.generation() || h_.back().gen != j.generation()) {
        return false;
      }
      /* the transaction just below next's first must be our last */
      bool adjacent = false;
      for (uint32_t i = 1; i < j.undo_count(); i++) {
        if (j.txn(i).id == next.h_.front().id) {
          adjacent = j.txn(i - 1).id == h_.back().id;
          break;
        }
      }
      if (!adjacent) {
        return false;
      }
    }
    if (next.h_.empty()) {
      return true;
    }
    if (h_.empty()) {
      cell_ = next.cell_;
    }
    h_.insert(h_.end(), next.h_.begin(), next.h_.end());
    next.h_.clear();
    if (std::shared_ptr<JournalCell<C>> cell = cell_.lock()) {
      measure(*cell);
    }
    return true;
  }

private:
  /* Open and Poisoned only for interactive commands (§3.4); Cancelled is
   * after a cancel, until discard */
  enum class State : uint8_t { New, Open, Poisoned, Done, Undone, Cancelled };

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

  /** The held block's data, or null when it isn't Live. */
  ComplexBlock<C> *data() const
  {
    coredcc::Library *lib = hb_.library();
    return lib ? complex_block<C>(*lib, hb_.get()) : nullptr;
  }

  /** Every exit from Open or Poisoned that isn't a commit: roll back to depth
   * 0, then clear the journal if the rollback couldn't undo everything (an
   * outside write). Not a version comparison: every live update moves the
   * version though the content comes back (review 3, E1). */
  void cancel_drag()
  {
    ComplexBlock<C> *b = data();
    if (b) {
      while (b->ed.depth() > 0) {
        b->ed.rollback();
      }
      if (state_ == State::Poisoned || b->ed.journal_stale()) {
        JournalCell<C> &cell = *b->cell;
        cell.journal.clear();
        cell.last_issued = 0;
        cell.clears.drag++;
      }
    }
    live_ = false;
    state_ = State::Cancelled;
    notify_owner();
  }

  /** Tells the datapath's watchers the complex changed (§3.3.3). */
  void notify(coredcc::Context &ctx)
  {
    coredcc::Library *lib = hb_.library();
    const coredcc::Datablock *d = lib ? lib->get(hb_.get()) : nullptr;
    if (d) {
      ctx.runtime().ext<coredcc::ChangeBus>().notify(coredcc::OwnerKey::ofBlock(d->id()));
    }
  }
  void notify_owner()
  {
    coredcc::Library *lib = hb_.library();
    const coredcc::Datablock *d = lib ? lib->get(hb_.get()) : nullptr;
    if (d) {
      lib->runtime().ext<coredcc::ChangeBus>().notify(coredcc::OwnerKey::ofBlock(d->id()));
    }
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

  coredcc::Status lost(const char *why) const
  {
    return error(coredcc::StatusCode::HistoryLost, why);
  }

  /** checkUndo and checkRedo; see checkUndo. */
  coredcc::Status check(coredcc::Context &ctx, bool redo) const
  {
    /* before the next check: such a command may hold no transaction */
    if (outside_) {
      return lost("it changed the complex outside its transactions, which can't be undone");
    }
    /* a command with no transactions does nothing (§3.3) */
    if (h_.empty()) {
      return coredcc::Status();
    }
    const std::shared_ptr<JournalCell<C>> cell = cell_.lock();
    if (!cell) {
      return lost("its complex's undo history is gone");
    }
    const ComplexBlock<C> *b = data();
    if (b) {
      if (b->cell.get() != cell.get()) {
        return lost("its complex's undo history is gone");
      }
      if (b->ed.depth() != 0) {
        return error(coredcc::StatusCode::FailedPrecondition, "a transaction is open on this complex");
      }
      if (b->ed.journal_stale()) {
        return lost("the complex was changed outside its undo history");
      }
    }
    int64_t none = 0;
    int64_t &d = ctx.preflight() ? ctx.preflight()->counter(cell.get()) : none;
    const topo::Journal<C> &j = cell->journal;
    for (const TxnHandle &h : h_) {
      if (h.gen != j.generation()) {
        return lost("the complex's undo history was cleared");
      }
    }
    const uint32_t count = redo ? j.redo_count() : j.undo_count();
    if (d < 0 || uint64_t(d) + h_.size() > count) {
      return lost("its transactions are no longer in the complex's undo history");
    }
    for (size_t k = 0; k < h_.size(); k++) {
      const TxnHandle &h = redo ? h_[k] : h_[h_.size() - 1 - k];
      const uint32_t at = count - 1 - uint32_t(d) - uint32_t(k);
      const topo::Txn<C> &t = redo ? j.undone_txn(at) : j.txn(at);
      if (t.id != h.id) {
        return lost("another change to the complex is in the way");
      }
      /* Undo compares the top transaction's column sets with the complex's
       * and clears the journal if they differ. Only the first undone in the
       * pass meets today's columns; each undo restores the columns the next
       * one was committed with. Redo doesn't compare them. */
      if (!redo && b && d == 0 && k == 0) {
        for (uint32_t g = 0; g < topo::kGroupCount; g++) {
          if (topo::group_of(b->complex(), topo::Grp(g)).schema_version() != t.schema_ver[g]) {
            return lost("the complex's attribute columns changed outside its undo history");
          }
        }
      }
    }
    d += int64_t(h_.size());
    return coredcc::Status();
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
  /* its exec wrote the complex outside the editor. No transaction holds that
   * write, and a rollback doesn't restore it, so the command can't be undone */
  bool outside_ = false;
  /* interactive: the version after the editor's last write of the drag, and
   * whether a live savepoint is open */
  uint64_t drag_version_ = 0;
  bool live_ = false;
};

/** Binds an EditCommand's slots (in the concrete command's defineBindings). */
#define UBERTOPO_BIND_EDIT_COMMAND(st)                                                   \
  BIND_STRUCT_METHOD(st, canRun, MARGS("ctx"));                                          \
  BIND_STRUCT_METHOD(st, exec, MARGS("ctx"));                                            \
  BIND_STRUCT_METHOD(st, undo, MARGS("ctx"));                                            \
  BIND_STRUCT_METHOD(st, redo, MARGS("ctx"));                                            \
  BIND_STRUCT_METHOD(st, checkUndo, MARGS("ctx"));                                       \
  BIND_STRUCT_METHOD(st, checkRedo, MARGS("ctx"));                                       \
  BIND_STRUCT_METHOD(st, byteSize, MARGS());                                             \
  BIND_STRUCT_METHOD(st, discard, MARGS())

/** Binds an interactive EditCommand's slots, finishInteractive included. */
#define UBERTOPO_BIND_INTERACTIVE_EDIT_COMMAND(st)                                       \
  UBERTOPO_BIND_EDIT_COMMAND(st);                                                        \
  BIND_STRUCT_METHOD(st, finishInteractive, MARGS("ctx"))

} // namespace ubertopo::dcc
