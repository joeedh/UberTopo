/* The S4 randomised test (plan 2026-11-29-delegated-undo §5): 10,000 random
 * steps over two complexes, their duplicates and object moves, against the
 * v4 oracle:
 *  - the hash chain: every successful undo of an edit gives its content hash
 *    before, every redo its hash after (Rig::undo/redo);
 *  - expected clears: a journal's generation may move only in a step that
 *    allows it (history.clear(), NoUndo, UndoBarrier, a failed undo or redo,
 *    a drag poisoned by an outside write, a mid-drag clear), or on a block
 *    with a pending outside write or uncommanded commit;
 *  - expected successes: an undo or redo must succeed unless one of its
 *    EditCommands holds a handle of an older generation, or its block has a
 *    pending outside write or uncommanded commit, or (redo) a failed command
 *    dropped the journal's redo stack under coredcc's;
 *  - invariants after every step: Rig::check_block on every block with data,
 *    LinearHistory::validate(), no sticky error, no interactive command open
 *    and none pushed Open, memoryUsed() >= every journal's bytes, and each
 *    block's Spatial bounds equal a fresh scan (complex-spatial plan).
 * Datapath-undo D6 adds datapath sets, gestures and their cancels, groups over
 * one and two complexes, drags by path (one and two paths per tick), and
 * injected undo faults (dcc_rig.h's ut.fault, in groups beside the sets), with
 * D3's, D4's and D5's rules:
 *  - an undo stopped by HistoryLost (ok with a notice) or refused by a
 *    preflight leaves every hash unchanged;
 *  - an undo whose fault fired rolls forward: every hash is as before it (but
 *    the complex the fault wrote from outside), and an unchecked fault's record
 *    becomes a barrier;
 *  - a failed undo or redo clears no journal, except the one a fault wrote
 *    from outside;
 *  - a drag by path commits every path it wrote, at its last value.
 * ubertopo.complex.setOccupancy (plan 2026-12-20-occupancy-command) marks a side of
 * a random face, with regions that sheets and edits leave dirty:
 *  - it succeeds exactly on the inside of the box, and the face reads the value;
 *  - a refusal changes no hash and costs no redo (set_redo isn't told of it).
 * ubertopo.complex.setOccupancyAt (plan 2026-12-20-occupancy-at-point) marks the
 * space at a point, against an oracle over the regions (mark_at).
 * ubertopo.complex.unwrap (plan 2026-12-20-uv-commands) unwraps into one of
 * three layouts (unwrap): it always succeeds, and undo gives the hash before.
 * ubertopo.complex.deleteLayout and renameLayout (plan
 * 2026-12-21-uv-layout-commands) do the same to one of them (change_layout),
 * and the active UV set follows.
 * RenderGeometry (plan 2026-12-20-b3-render-geometry): each block keeps buffers
 * that are updated only now and then, and then equal buffers filled afresh. */

#include "dcc_rig.h"
#include "spatial_check.h"

#include "../support/locate_oracle.h"
#include "../support/splitmix64.h"

#include "coredcc/scene/active_attributes.h"
#include "coredcc/scene/geometry_buffers.h"

#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <vector>

namespace {

using Cell = dcc::JournalCell<C>;
using d3 = litestl::math::double3;

/* What may make a block's history disagree with coredcc's, until the
 * journal next clears. */
struct Suspect {
  bool done = false; /* an outside write or an uncommanded commit */
  bool redo = false; /* a failed command dropped the journal's redo stack */
};

struct Stats {
  int steps[27] = {};
  int undo_ok = 0, undo_fail = 0, redo_ok = 0, redo_fail = 0;
  /* ok with a notice: the preflight answered HistoryLost (datapath-undo D4) */
  int undo_lost = 0, redo_lost = 0;
  int drag_commit = 0, drag_cancel = 0, drag_poisoned = 0, drag_clear_mid = 0;
  int expected = 0; /* undos and redos the oracle required to succeed */
  /* D6 */
  int sets = 0, gestures = 0, gesture_cancels = 0, groups = 0, groups_two = 0;
  int path_drags = 0, path_drags_two = 0, faults = 0, fault_rolled = 0, fault_partial = 0, fault_barriers = 0;
  int marks = 0, marks_dirty = 0, marks_refused = 0, marks_refused_dirty_redo = 0;
  int at_marks = 0, at_dirty = 0, at_refused = 0, at_refused_dirty_redo = 0, at_inside_refused = 0;
  int unwraps = 0, unwraps_created = 0;
  int layout_deletes = 0, layout_renames = 0, layout_refused = 0, layout_active = 0;
  int evicted = 0, clears = 0, max_blocks = 0, max_history = 0;
};

struct World {
  Rig r;
  litestl::test::SplitMix64 rng;
  std::vector<cd::BlockHandle> blocks;
  std::map<const Cell *, Suspect> sus;
  std::map<const Cell *, std::multiset<uint64_t>> uncommanded;
  int64_t next_n = 1000;
  Stats st;
  /* UT_DCC_TRACE=1: one line per step */
  const bool trace = getenv("UT_DCC_TRACE") != nullptr;

  explicit World(uint64_t seed) : rng(seed)
  {
    UT_CHECK(cd::registerSceneTypes(r.rt).ok());
    blocks = {r.a, r.b};
    g_fault_arm = 0;
    for (cd::BlockHandle h : blocks) {
      name_a_set(h);
    }
  }

  /* So that the block has its active names' attachment from the start: a first
   * name given later would keep earlier steps from restoring the block
   * (coredcc, setActiveAttribute). */
  void name_a_set(cd::BlockHandle h)
  {
    UT_CHECK(cd::setActiveAttribute(r.lib, h, cd::GeometryRole::Color, "keep").ok());
  }

  /* a datapath Context rooted at block @p h */
  std::unique_ptr<cd::Context> ctx_for(cd::BlockHandle h)
  {
    auto c = std::make_unique<cd::Context>(&r.rt, &r.lib, dcc::complex_ref(r.lib, h));
    c->setExecutor(&r.ex);
    return c;
  }
  /* the weight of a random live face of @p h */
  std::string weight_path(cd::BlockHandle h)
  {
    const Complex<C> &k = r.data(h).complex();
    const uint32_t row = dcc::datapath_detail::nth_live(k, Grp::Faces, int64_t(rng.below(k.faces.live_count())));
    return "faces[\"" + dcc::id_key(k.faces.template get<".id">()[row]) + "\"].weight";
  }
  double get_f(cd::Context &c, const std::string &path)
  {
    cd::Result<cd::PropValue> v = cd::getValue(c, path);
    UT_CHECK(v.ok());
    return v.ok() ? v->asFloat() : -1;
  }
  std::map<cd::BlockHandle, ident::PersistentId> live_hashes()
  {
    std::map<cd::BlockHandle, ident::PersistentId> m;
    for (cd::BlockHandle b : blocks) {
      if (r.live(b)) {
        m[b] = content_hash(r.data(b).complex());
      }
    }
    return m;
  }
  /* every block in @p before still has its hash, but @p skip */
  void same_hashes(const std::map<cd::BlockHandle, ident::PersistentId> &before, int i, const char *what,
                   const Complex<C> *skip = nullptr)
  {
    for (auto &[b, hh] : before) {
      if (!r.live(b) || &r.data(b).complex() == skip) {
        continue;
      }
      const bool same = content_hash(r.data(b).complex()) == hh;
      UT_CHECK(same);
      if (!same) {
        fprintf(stderr, "  step %d: %s changed a complex\n", i, what);
      }
    }
  }
  cd::BlockHandle block_of(const Complex<C> *k)
  {
    for (cd::BlockHandle b : blocks) {
      if (r.data_or_null(b) && &r.data(b).complex() == k) {
        return b;
      }
    }
    return cd::BlockHandle();
  }

  const Cell *cell_of(cd::BlockHandle h)
  {
    ComplexBlock<C> *d = r.data_or_null(h);
    return d ? &d->journal_cell() : nullptr;
  }
  int64_t take_n(int k = 1)
  {
    const int64_t n = next_n;
    next_n += k;
    return n;
  }
  bool pick_live(cd::BlockHandle *out)
  {
    std::vector<cd::BlockHandle> l;
    for (cd::BlockHandle h : blocks) {
      if (r.live(h)) {
        l.push_back(h);
      }
    }
    if (l.empty()) {
      return false;
    }
    *out = l[rng.below(l.size())];
    return true;
  }

  /* whether an EditCommand with @p hs on @p c must undo (or redo) */
  bool expect_handles(const std::vector<TxnHandle> &hs, const std::shared_ptr<Cell> &c, bool redo)
  {
    if (hs.empty()) {
      return true;
    }
    if (!c) {
      return false;
    }
    for (const TxnHandle &t : hs) {
      if (t.gen != c->journal.generation()) {
        return false;
      }
    }
    const Suspect s = sus[c.get()];
    return !s.done && !(redo && s.redo);
  }
  /* whether the live EditCommand at @p key must undo (or redo) */
  bool expect_cmd(const void *key, bool redo)
  {
    auto it = live_commands().find(key);
    if (it == live_commands().end()) {
      return false;
    }
    return expect_handles(*it->second.handles, it->second.cell(), redo);
  }
  /* the record and its sub-commands (groups, composites) */
  bool expect_rec(const cd::CommandRecord &rec, bool redo)
  {
    cd::Command &c = const_cast<cd::CommandRecord &>(rec).command();
    bool ok = true;
    if (AddVertex *p = c.as<AddVertex>()) {
      ok = expect_cmd(p, redo);
    }
    else if (AddTwo *p = c.as<AddTwo>()) {
      ok = expect_cmd(p, redo);
    }
    else if (Nest *p = c.as<Nest>()) {
      ok = expect_cmd(p, redo);
    }
    else if (Drag *p = c.as<Drag>()) {
      ok = expect_cmd(p, redo);
    }
    else if (const dcc::ComplexSet *p = c.as<dcc::ComplexSet>()) {
      ok = expect_handles(p->handles(), p->cell(), redo);
    }
    else if (const dcc::ComplexDrag *p = c.as<dcc::ComplexDrag>()) {
      ok = expect_handles(p->handles(), p->cell(), redo);
    }
    else if (const dcc::ComplexSetOccupancy *p = c.as<dcc::ComplexSetOccupancy>()) {
      ok = expect_handles(p->handles(), p->cell(), redo);
    }
    else if (const dcc::ComplexSetOccupancyAt *p = c.as<dcc::ComplexSetOccupancyAt>()) {
      ok = expect_handles(p->handles(), p->cell(), redo);
    }
    else if (const dcc::ComplexUnwrap *p = c.as<dcc::ComplexUnwrap>()) {
      ok = expect_handles(p->handles(), p->cell(), redo);
    }
    else if (const dcc::ComplexDeleteLayout *p = c.as<dcc::ComplexDeleteLayout>()) {
      ok = expect_handles(p->handles(), p->cell(), redo);
    }
    else if (const dcc::ComplexRenameLayout *p = c.as<dcc::ComplexRenameLayout>()) {
      ok = expect_handles(p->handles(), p->cell(), redo);
    }
    else if (AddSheet *p = c.as<AddSheet>()) {
      ok = expect_cmd(p, redo);
    }
    else if (c.as<Fault>() || c.as<CheckedFault>()) {
      ok = redo || g_fault_arm == 0;
    }
    for (int k = 0; k < rec.subCount(); k++) {
      ok = expect_rec(rec.sub(k), redo) && ok;
    }
    return ok;
  }
  bool expect_record(int i, bool redo)
  {
    /* a barrier stops undo */
    if (redo ? !r.history.canRedo() : !r.history.canUndo()) {
      return false;
    }
    if (i < 0 || i >= r.history.size()) {
      return false;
    }
    return expect_rec(r.history.at(i), redo);
  }

  void step(int i)
  {
    /* 19-23: D6's datapath set, gesture, group, drag by path, armed fault;
     * 24, 25, 26, 27: a mark, a sheet, an unwrap, a layout deleted or renamed */
    static const int kWeights[] = {25, 8, 8, 5, 1, 1, 15, 12, 2, 3, 1, 2, 2, 2, 10, 2, 2, 1, 1, 8, 3, 5, 4, 2, 10, 4, 4, 4};
    int total = 0;
    for (int w : kWeights) {
      total += w;
    }
    int roll = int(rng.below(uint64_t(total))), kind = 0;
    while (roll >= kWeights[kind]) {
      roll -= kWeights[kind++];
    }

    /* keep one live complex: deletes and evictions can destroy them all */
    cd::BlockHandle any;
    if (!pick_live(&any)) {
      blocks.push_back(r.make_block("fresh"));
      name_a_set(blocks.back());
      forget(cell_of(blocks.back()));
    }

    std::map<const Cell *, uint64_t> gen0;
    for (cd::BlockHandle h : blocks) {
      if (const Cell *c = cell_of(h)) {
        gen0[c] = c->journal.generation();
      }
    }
    bool allow_all = false;
    std::set<const Cell *> allow, must_clear, set_done, set_redo;
    std::map<const Cell *, uint64_t> new_uncommanded; /* applied after the clears */
    cd::BlockHandle h;
    const int fired0 = g_fault_fired.n;
    bool partial_step = false;

    switch (kind) {
      case 0: /* an edit */
        if (pick_live(&h)) {
          UT_CHECK(r.run(r.add, h, take_n()).ok());
        }
        break;
      case 1: /* three transactions; a quarter fail after two */
        if (pick_live(&h)) {
          const bool fail = rng.below(4) == 0;
          const cd::Status s = r.run(r.two, h, take_n(2), fail ? 1 : 0);
          UT_CHECK(s.ok() != fail);
          if (fail) {
            set_redo.insert(cell_of(h));
          }
        }
        break;
      case 2:
        UT_CHECK(r.run_move(1, int64_t(rng.below(3) * 512)).ok());
        break;
      case 3: /* a composite over two blocks */
        if (r.live(r.a) && r.live(r.b)) {
          const bool fail = rng.below(5) == 0;
          UT_CHECK(r.run_pair(r.a, r.b, take_n(2), fail ? 1 : 0).ok() != fail);
          if (fail) {
            set_redo.insert(cell_of(r.a));
            set_redo.insert(cell_of(r.b));
          }
        }
        break;
      case 4:
      case 5: /* NoUndo, UndoBarrier */
        if (pick_live(&h)) {
          UT_CHECK(r.run(kind == 4 ? r.add_noundo : r.add_barrier, h, take_n()).ok());
          /* the command discards itself: releasing its transaction above
           * others clears; its write belongs to no record */
          allow.insert(cell_of(h));
          unowned_writes()[&r.data(h).complex()]++;
          if (kind == 4) {
            /* coredcc keeps its redo side, but the commit dropped the
             * journal's: a later redo there refuses */
            set_redo.insert(cell_of(h));
          }
        }
        break;
      case 6: {
        const bool can = r.history.canUndo();
        const bool expect = expect_record(r.history.cursor() - 1, false);
        const auto before = live_hashes();
        const cd::Status s = r.undo();
        const bool lost = s.ok() && !r.history.lastNotice().empty();
        UT_CHECK((s.ok() && !lost) || !expect);
        if (lost && expect) {
          fprintf(stderr, "  step %d: undo stopped: %s\n", i, std::string(r.history.lastNotice()).c_str());
        }
        UT_CHECK(can || !s.ok());
        if (!s.ok() && expect) {
          fprintf(stderr, "  step %d: undo failed: %s\n", i, s.message());
        }
        (lost ? st.undo_lost : s.ok() ? st.undo_ok : st.undo_fail)++;
        st.expected += expect;
        if (g_fault_fired.n != fired0) {
          /* D5: rolled forward. Every hash is as before the undo, but the
           * complex the fault wrote from outside; with that write, redoing
           * what was undone on that complex fails (Partial) */
          const std::string msg = s.ok() ? "" : s.message();
          UT_CHECK(!s.ok());
          const bool partial = msg.find("a redo failed too") != std::string::npos;
          UT_CHECK(!partial || g_fault_fired.wrote);
          if (!partial) {
            UT_CHECK(msg.find("redone") != std::string::npos);
            same_hashes(before, i, "a rolled-forward undo", g_fault_fired.wrote);
          }
          (partial ? st.fault_partial : st.fault_rolled)++;
          partial_step = partial;
          /* Partial: what is applied is unknown, and LinearHistory drops the
           * record and every one after it (plan §4). Releasing their
           * transactions from the middle of another complex's journal clears
           * it, so any journal may clear */
          allow_all = allow_all || partial;
          if (!partial && !g_fault_fired.checked) {
            UT_CHECK(!r.history.canUndo()); /* an unchecked roll-forward is a barrier */
            st.fault_barriers++;
          }
        }
        else if (!s.ok() || lost) {
          same_hashes(before, i, lost ? "an undo stopped by HistoryLost" : "a refused undo");
        }
        break;
      }
      case 7: {
        const bool can = r.history.canRedo();
        const bool expect = expect_record(r.history.cursor(), true);
        const auto before = live_hashes();
        const cd::Status s = r.redo();
        const bool lost = s.ok() && !r.history.lastNotice().empty();
        UT_CHECK((s.ok() && !lost) || !expect);
        if (lost && expect) {
          fprintf(stderr, "  step %d: redo stopped: %s\n", i, std::string(r.history.lastNotice()).c_str());
        }
        UT_CHECK(can || !s.ok());
        if (!s.ok() && expect) {
          fprintf(stderr, "  step %d: redo failed: %s\n", i, s.message());
        }
        (lost ? st.redo_lost : s.ok() ? st.redo_ok : st.redo_fail)++;
        st.expected += expect;
        if (!s.ok() || lost) {
          same_hashes(before, i, lost ? "a redo stopped by HistoryLost" : "a refused redo");
        }
        break;
      }
      case 8: /* revertHead of the head */
        if (r.history.cursor() > 0) {
          const bool expect = expect_record(r.history.cursor() - 1, false);
          int left = 1;
          const cd::Status s = r.ex.revertHead(r.ctx, [&](cd::CommandRecord &) { return left-- > 0; });
          UT_CHECK(s.ok() || !expect);
          allow_all = !s.ok();
        }
        break;
      case 9: /* rerunHead of an edit or a move, with new inputs */
        if (r.history.cursor() > 0) {
          const cd::CommandRecord &rec = r.history.at(r.history.cursor() - 1);
          const bool is_add = &rec.def() == r.add, is_move = &rec.def() == r.move;
          if (is_add || is_move) {
            /* only a head nothing was undone or redone over since its push */
            const bool expect = r.history.head() && expect_record(r.history.cursor() - 1, false);
            cd::PropertyBag in = rec.def().newInputs();
            if (is_add) {
              UT_CHECK(in.set("block", *rec.inputs().get("block")).ok());
              UT_CHECK(in.set("n", cd::PropValue::ofInt(take_n())).ok());
            }
            else {
              UT_CHECK(in.set("by", cd::PropValue::ofInt(2)).ok());
            }
            const cd::Status s = r.ex.rerunHead(r.ctx, std::move(in));
            UT_CHECK(s.ok() || !expect);
            if (!s.ok() && expect) {
              fprintf(stderr, "  step %d: rerunHead failed: %s\n", i, s.message());
            }
            allow_all = !s.ok();
          }
        }
        break;
      case 10:
        r.history.clear();
        allow_all = true;
        break;
      case 11: { /* eviction */
        const int n = r.history.size();
        r.history.setMemoryBudget(r.history.memoryUsed() / 2 + 1);
        r.history.setMemoryBudget(uint64_t(256) << 20);
        st.evicted += n - r.history.size();
        break;
      }
      case 12:
        if (pick_live(&h)) {
          UT_CHECK(r.run_delete(h).ok());
        }
        break;
      case 13:
        if (blocks.size() < 6 && pick_live(&h)) {
          const cd::BlockHandle c = r.run_duplicate(h);
          UT_CHECK(bool(c));
          if (c) {
            blocks.push_back(c);
            forget(cell_of(c));
            UT_CHECK(content_hash(r.data(c).complex()) == content_hash(r.data(h).complex()));
            UT_CHECK(r.journal(c).undo_count() == 0);
          }
        }
        break;
      case 14: /* a drag */
        if (pick_live(&h)) {
          DragPlan p;
          p.updates = int(rng.below(6));
          p.fail_odd = rng.below(2) == 0;
          p.outside_at = rng.below(7) == 0 ? int(rng.below(uint64_t(p.updates) + 1)) : -1;
          p.clear_at = rng.below(20) == 0 ? int(rng.below(uint64_t(p.updates) + 1)) : -1;
          const uint64_t e = rng.below(20);
          p.end = e < 12 ? DragPlan::Commit : e < 17 ? DragPlan::Cancel : DragPlan::Undo;
          const Cell *c = cell_of(h);
          const cd::Status s = r.drag(h, take_n(), p);
          if (p.outside_at >= 0) {
            UT_CHECK(!s.ok() || p.end != DragPlan::Commit);
            must_clear.insert(c);
            st.drag_poisoned++;
          }
          else {
            UT_CHECK(s.ok());
            (p.end == DragPlan::Commit ? st.drag_commit : st.drag_cancel)++;
          }
          if (p.clear_at >= 0) {
            allow_all = true;
            st.drag_clear_mid++;
          }
          if (p.outside_at >= 0) {
            allow.insert(c); /* otherwise it must not clear */
          }
        }
        break;
      case 15: /* an outside write between commands */
        if (pick_live(&h)) {
          r.outside_write(h, int32_t(i));
          set_done.insert(cell_of(h));
        }
        break;
      case 16: /* an uncommanded commit */
        if (pick_live(&h)) {
          uint64_t id = 0;
          UT_CHECK(dcc::test_access::mutable_editor(r.data(h))->rebuild_regions(&id) == EditCode::Ok);
          unowned_writes()[&r.data(h).complex()]++;
          if (id != 0) {
            set_done.insert(cell_of(h));
            new_uncommanded[cell_of(h)] = id;
          }
        }
        break;
      case 17:
        if (pick_live(&h)) {
          UT_CHECK(r.run(r.nest, h).ok());
        }
        break;
      case 18: /* a composite failing after its sub */
        if (pick_live(&h)) {
          cd::PropertyBag in = r.fail_after_sub->newInputs();
          UT_CHECK(in.set("block", block_ptr(r.lib, h)).ok());
          UT_CHECK(!r.ex.run(r.ctx, *r.fail_after_sub, std::move(in)).ok());
          set_redo.insert(cell_of(h));
        }
        break;
      case 19: /* a datapath set */
        if (pick_live(&h)) {
          set_weight(h, 0, i);
        }
        break;
      case 20: /* a gesture: one record; a third are cancelled */
        if (pick_live(&h)) {
          auto c = ctx_for(h);
          const std::string p = weight_path(h);
          const uint64_t g = cd::beginGesture(r.rt);
          const int cur0 = r.history.cursor();
          const int ticks = 2 + int(rng.below(4));
          bool all_ok = true;
          for (int t = 0; t < ticks; t++) {
            all_ok = cd::setValueUndo(*c, p, cd::PropValue::ofFloat(double(take_n())), g).ok() && all_ok;
          }
          UT_CHECK(all_ok);
          /* after the first tick's exec: an outside write it found is
           * cleared, so the cancel's hash is this one's */
          st.gestures++;
          UT_CHECK(r.history.cursor() == cur0 + 1); /* folded */
          if (rng.below(3) == 0) {
            const cd::Status s = cd::cancelGesture(r.ctx, g);
            st.gesture_cancels++;
            UT_CHECK(s.ok() || g_fault_fired.n != fired0);
            if (!s.ok()) {
              fprintf(stderr, "  step %d: cancelGesture: %s\n", i, s.message());
            }
            allow_all = !s.ok();
          }
        }
        break;
      case 21: { /* a group of sets, edits and faults over one or two complexes */
        UT_CHECK(r.ex.beginGroup(r.ctx, "ut.group").ok());
        const int n = 2 + int(rng.below(3));
        std::set<cd::BlockHandle> touched;
        for (int k = 0; k < n && pick_live(&h); k++) {
          const uint64_t what = rng.below(10);
          if (what < 5) {
            set_weight(h, 0, i);
          }
          else if (what < 8) {
            UT_CHECK(r.run(r.add, h, take_n()).ok());
          }
          else {
            const cd::CommandDef *def = what == 9 ? r.fault_checked : r.fault;
            cd::PropertyBag in = def->newInputs();
            UT_CHECK(in.set("block", block_ptr(r.lib, h)).ok());
            UT_CHECK(in.set("outside", cd::PropValue::ofInt(rng.below(3) == 0 ? 1 : 0)).ok());
            UT_CHECK(r.ex.run(r.ctx, *def, std::move(in)).ok());
            st.faults++;
          }
          touched.insert(h);
        }
        UT_CHECK(r.ex.endGroup(r.ctx).ok());
        st.groups++;
        st.groups_two += touched.size() > 1;
        break;
      }
      case 22: /* a drag by path, one or two paths per tick */
        if (pick_live(&h)) {
          drag_by_path(h, i);
        }
        break;
      case 23: /* arm one undo fault */
        if (g_fault_arm == 0) {
          g_fault_arm = 1;
        }
        break;
      case 24:
        if (pick_live(&h)) {
          if (rng.below(2) == 0) {
            mark(h, i);
          }
          else {
            mark_at(h, i);
          }
        }
        break;
      case 25: /* dirties the regions */
        if (pick_live(&h)) {
          UT_CHECK(r.run(r.sheet, h, take_n()).ok());
        }
        break;
      case 26:
        if (pick_live(&h)) {
          unwrap(h, i);
        }
        break;
      case 27:
        if (pick_live(&h)) {
          change_layout(h, i);
        }
        break;
    }
    /* a fault that fired wrote from outside: like case 15 */
    if (g_fault_fired.n != fired0 && g_fault_fired.wrote) {
      if (const cd::BlockHandle x = block_of(g_fault_fired.wrote)) {
        allow.insert(cell_of(x));
        set_done.insert(cell_of(x));
      }
    }
    st.steps[kind]++;
    if (trace) {
      fprintf(stderr, "step %d kind %d: cursor %d/%d", i, kind, r.history.cursor(), r.history.size());
      for (cd::BlockHandle b : blocks) {
        if (const Cell *c = cell_of(b)) {
          fprintf(stderr, " [%s gen %llu done %u undone %u last %llu top %llu%s]", r.live(b) ? "live" : "hist",
                  (unsigned long long)(c->journal.generation() % 1000), c->journal.undo_count(),
                  c->journal.redo_count(), (unsigned long long)(c->last_issued % 1000),
                  (unsigned long long)(c->journal.top_id() % 1000), sus[c].done ? " sus" : "");
        }
      }
      fprintf(stderr, "\n");
    }

    /* expected clears */
    for (auto &[c, g] : gen0) {
      if (!cell_of_alive(c)) {
        continue;
      }
      const bool moved = c->journal.generation() != g;
      if (moved) {
        st.clears++;
        const bool ok = allow_all || allow.count(c) || sus[c].done;
        UT_CHECK(ok);
        if (!ok) {
          fprintf(stderr, "  step %d (kind %d): an unexpected clear (refused %u, fault fired %d, wrote %d, partial %d)\n",
                  i, kind, c->clears.refused, int(g_fault_fired.n != fired0), int(g_fault_fired.wrote != nullptr),
                  int(partial_step));
        }
        sus[c] = Suspect{};
        uncommanded[c].clear();
      }
      if (must_clear.count(c)) {
        UT_CHECK(moved);
      }
    }
    for (const Cell *c : set_done) {
      sus[c].done = true;
    }
    for (auto &[c, id] : new_uncommanded) {
      uncommanded[c].insert(id);
    }
    for (const Cell *c : set_redo) {
      sus[c].redo = true;
    }
    if (r.history.cursor() == r.history.size()) {
      for (auto &[c, s] : sus) {
        s.redo = false;
      }
    }

    /* drop destroyed blocks; then the invariants */
    std::vector<cd::BlockHandle> keep;
    for (cd::BlockHandle b : blocks) {
      if (r.data_or_null(b)) {
        keep.push_back(b);
      }
    }
    blocks = keep;
    UT_CHECK(!r.ex.interactiveOpen());
    for (int k = 0; k < r.history.size(); k++) {
      const Drag *d = const_cast<cd::CommandRecord &>(r.history.at(k)).command().as<Drag>();
      UT_CHECK(!d || !d->is_open());
    }
    UT_CHECK(r.history.validate().ok());
    if (i % 50 == 49) { /* edits check only what they touch: now the whole */
      for (cd::BlockHandle b : blocks) {
        UT_CHECK(topo::validate(r.data(b).complex()).ok());
      }
    }
    UT_CHECK(!r.rt.hasStickyError());
    if (r.rt.hasStickyError()) {
      fprintf(stderr, "  step %d (kind %d): sticky error %s\n", i, kind, r.rt.takeStickyError().message());
    }
    uint64_t bytes = 0;
    for (cd::BlockHandle b : blocks) {
      bytes += r.check_block(b, &uncommanded[cell_of(b)]);
    }
    /* the Spatial cache follows every step (plan 2026-12-01-complex-spatial);
     * a deleted block answers no interfaces */
    for (cd::BlockHandle b : blocks) {
      if (!r.live(b)) {
        continue;
      }
      const cd::Spatial sp = r.lib.query<cd::Spatial>(b);
      UT_CHECK(bool(sp) && test::same_box(sp.localBounds(), test::fresh_bounds(r.data(b).complex())));
      UT_CHECK(test::entries_fresh(r.data(b)));
      UT_CHECK(faces_by_tree(r.data(b)) == faces_by_scan(r.data(b)));
      if ((i + int(b.index)) % 5 == 0) {
        check_render(b);
      }
    }
    UT_CHECK(r.history.memoryUsed() >= bytes);
    st.max_blocks = std::max(st.max_blocks, int(blocks.size()));
    st.max_history = std::max(st.max_history, r.history.size());
  }

  /* a block's kept buffers, brought up to date, against fresh ones: a version
   * that came back with other content would leave the kept ones stale */
  std::map<cd::BlockId, std::unique_ptr<cd::GeometryBuffers>> kept;
  static void init_render(cd::GeometryBuffers &g)
  {
    static const struct {
      const char *name;
      int n;
    } kWant[] = {{"normal", 3}, {"face", 1}, {"uv:main", 2}, {"uv:light", 2}, {"uv:UVMap.001", 2}};
    cd::GeometryAttribute want[5];
    for (int a = 0; a < 5; a++) {
      want[a].name = kWant[a].name;
      want[a].componentCount = kWant[a].n;
    }
    UT_CHECK(g.init(want).ok());
  }
  void check_render(cd::BlockHandle h)
  {
    std::unique_ptr<cd::GeometryBuffers> &g = kept[r.lib.get(h)->id()];
    if (!g) {
      g = std::make_unique<cd::GeometryBuffers>();
      init_render(*g);
    }
    cd::GeometryBuffers fresh;
    init_render(fresh);
    UT_CHECK(g->update(r.ctx, h).ok() && fresh.update(r.ctx, h).ok() && fresh.validate().ok());
    const auto same = [](const auto &x, const auto &y) {
      return x.size() == y.size() && std::equal(x.begin(), x.end(), y.begin());
    };
    bool ok = same(g->positions(), fresh.positions()) && same(g->indices(), fresh.indices()) &&
              g->skipped() == fresh.skipped() && g->approximated() == fresh.approximated();
    for (int a = 0; a < 5; a++) {
      ok = ok && same(g->attribute(a), fresh.attribute(a)) && g->attributeSource(a) == fresh.attributeSource(a);
    }
    UT_CHECK(ok);
  }

  /* every face and its distance from a corner of the bounds, by scanning the
   * faces and through the editor's face BVH (plan 2026-12-20-spatial-face-bvh) */
  using Near = std::vector<std::pair<int32_t, double>>;
  static Near near_faces(const ComplexBlock<C> &b, dcc::FaceSearch how)
  {
    const cd::Box3d box = dcc::spatial_detail::local_bounds(b);
    Near out;
    if (box.empty()) {
      return out;
    }
    cd::NearestOptions o;
    o.domain = cd::ElementDomain::Face;
    o.maxCount = 1 << 20;
    cd::mat4d w;
    w.identity();
    const cd::NearQuery q(litestl::math::double3(box.min[0], box.min[1], box.min[2]), 1e9, o, w);
    cd::NearSink sink(q);
    b.spatial_cache().face_search = how;
    dcc::spatial_detail::closest_elements(b, q, sink);
    b.spatial_cache().face_search = dcc::FaceSearch::Auto;
    for (const cd::NearHit &h : sink.hits()) {
      out.emplace_back(h.element, h.distance);
    }
    return out;
  }
  static Near faces_by_scan(const ComplexBlock<C> &b)
  {
    return near_faces(b, dcc::FaceSearch::Scan);
  }
  static Near faces_by_tree(const ComplexBlock<C> &b)
  {
    return near_faces(b, dcc::FaceSearch::Tree);
  }

  /* one complex.set, as a top-level command or into an open group */
  void set_weight(cd::BlockHandle h, uint64_t gesture, int i)
  {
    auto c = ctx_for(h);
    const cd::Status s = cd::setValueUndo(*c, weight_path(h), cd::PropValue::ofFloat(double(take_n())), gesture);
    UT_CHECK(s.ok());
    if (!s.ok()) {
      fprintf(stderr, "  step %d: set: %s\n", i, s.message());
    }
    st.sets++;
  }

  /* ubertopo.complex.unwrap into one of three layouts, on a small page */
  void unwrap(cd::BlockHandle h, int i)
  {
    static const char *const kNames[] = {"main", "light", "UVMap.001"};
    const char *name = kNames[rng.below(3)];
    const bool had = uv::has_layout(r.data(h).complex(), name);
    const cd::CommandDef *def = r.rt.ext<cd::CommandRegistry>().find(dcc::kComplexUnwrapCommand);
    cd::PropertyBag in = def->newInputs();
    UT_CHECK(in.set("block", block_ptr(r.lib, h)).ok());
    UT_CHECK(in.set("layout", cd::PropValue::ofString(name)).ok());
    UT_CHECK(in.set("charting", cd::PropValue::ofEnum(int64_t(rng.below(3)))).ok());
    UT_CHECK(in.set("pack", cd::PropValue::ofEnum(int64_t(rng.below(3)))).ok());
    UT_CHECK(in.set("resolution", cd::PropValue::ofInt(64)).ok());
    UT_CHECK(in.set("padding", cd::PropValue::ofFloat(1)).ok());
    const std::string was(cd::activeAttribute(r.lib, h, cd::GeometryRole::Uv));
    Probe p;
    p.probe_start(r.data(h).complex());
    cd::Result<cd::PropertyBag> out = r.ex.run(r.ctx, *def, std::move(in));
    UT_CHECK(out.ok());
    if (!out.ok()) {
      fprintf(stderr, "  step %d: unwrap: %s\n", i, out.status().message());
      return;
    }
    p.post = content_hash(r.data(h).complex());
    p.has_post = true;
    r.occupancy_probes[r.history.head()->command().as<dcc::ComplexUnwrap>()] = p;
    UT_CHECK(out->get("created")->asBool() == !had && uv::has_layout(r.data(h).complex(), name));
    /* a block with no active UV set gets this layout as its active one */
    UT_CHECK(out->get("madeActive")->asBool() == was.empty());
    UT_CHECK(cd::activeAttribute(r.lib, h, cd::GeometryRole::Uv) == (was.empty() ? std::string(name) : was));
    st.unwraps++;
    st.unwraps_created += !had;
  }

  /* a layout deleted or renamed, half the time after it was made active. It
   * succeeds exactly if the layout exists and the new name is free */
  void change_layout(cd::BlockHandle h, int i)
  {
    static const char *const kNames[] = {"main", "light", "UVMap.001"};
    const std::string name = kNames[rng.below(3)], to = kNames[rng.below(3)];
    const bool rename = rng.below(2) == 0;
    const auto has = [&](const std::string &n) { return uv::has_layout(r.data(h).complex(), n); };
    const auto active = [&] { return std::string(cd::activeAttribute(r.lib, h, cd::GeometryRole::Uv)); };
    const cd::CommandRegistry &reg = r.rt.ext<cd::CommandRegistry>();
    const bool had = has(name), free = !has(to);
    if (had && active() != name && rng.below(2) == 0) {
      const cd::CommandDef *set = reg.find(cd::kSetActiveAttributeCommand);
      cd::PropertyBag in = set->newInputs();
      UT_CHECK(in.set("block", block_ptr(r.lib, h)).ok() && in.set("set", cd::PropValue::ofString(name)).ok());
      UT_CHECK(r.ex.run(r.ctx, *set, std::move(in)).ok());
    }
    const std::string was = active();
    const cd::CommandDef *def = reg.find(rename ? dcc::kComplexRenameLayoutCommand : dcc::kComplexDeleteLayoutCommand);
    cd::PropertyBag in = def->newInputs();
    UT_CHECK(in.set("block", block_ptr(r.lib, h)).ok() && in.set("layout", cd::PropValue::ofString(name)).ok());
    if (rename) {
      UT_CHECK(in.set("name", cd::PropValue::ofString(to)).ok());
    }
    const bool want = had && (!rename || free);
    Probe p;
    p.probe_start(r.data(h).complex());
    const int size = r.history.size(), cursor = r.history.cursor();
    cd::Result<cd::PropertyBag> out = r.ex.run(r.ctx, *def, std::move(in));
    UT_CHECK(out.ok() == want);
    if (out.ok() != want) {
      fprintf(stderr, "  step %d: %s: %s\n", i, def->name().c_str(), out.ok() ? "ok" : out.status().message());
    }
    const ident::PersistentId after = content_hash(r.data(h).complex());
    if (!out.ok()) {
      UT_CHECK(after == p.pre && active() == was && r.history.size() == size && r.history.cursor() == cursor);
      st.layout_refused++;
      return;
    }
    p.post = after;
    p.has_post = true;
    cd::Command c = r.history.head()->command();
    r.occupancy_probes[rename ? static_cast<const void *>(c.as<dcc::ComplexRenameLayout>()) :
                                static_cast<const void *>(c.as<dcc::ComplexDeleteLayout>())] = p;
    UT_CHECK(!has(name) && (!rename || has(to)) && out->get("wasActive")->asBool() == (was == name));
    UT_CHECK(active() == (was != name ? was : rename ? to : std::string()));
    (rename ? st.layout_renames : st.layout_deletes)++;
    st.layout_active += was == name;
  }

  /* ubertopo.complex.setOccupancy on a random side. The box's faces have four
   * vertices and point outwards; a sheet's have three, and the outside on both
   * sides. */
  void mark(cd::BlockHandle h, int i)
  {
    const Complex<C> &k = r.data(h).complex();
    uint32_t row = dcc::datapath_detail::nth_live(k, Grp::Faces, int64_t(rng.below(k.faces.live_count())));
    if (rng.below(2) == 0) {
      row = dcc::datapath_detail::nth_live(k, Grp::Faces, int64_t(rng.below(6)));
    }
    int corners = 0;
    k.for_each_loop(FaceRef(row), [&](LoopRef l) { k.for_each_coedge(l, [&](CoedgeRef) { corners++; }); });
    const int side = int(rng.below(4) != 0); /* mostly the back */
    const bool inside = corners == 4 && side == 1;
    const topo::Occupancy v = topo::Occupancy(rng.below(3));
    const bool dirty = k.regions_dirty;
    const ident::PersistentId before = content_hash(k);
    const ident::PersistentId id = k.faces.template get<".id">()[row];
    const cd::Status s = r.run_occupancy(h, id, side, v);
    UT_CHECK(s.ok() == inside);
    if (s.ok() != inside) {
      fprintf(stderr, "  step %d: mark: %s\n", i, s.ok() ? "ok" : s.message());
    }
    if (s.ok()) {
      auto c = ctx_for(h);
      const cd::Result<cd::PropValue> got = cd::getValue(*c, "faces[\"" + dcc::id_key(id) + "\"].occupancyBack");
      UT_CHECK(got.ok() && got->asEnum() == int64_t(v));
      st.marks++;
      st.marks_dirty += dirty;
    }
    else {
      UT_CHECK(content_hash(k) == before && k.regions_dirty == dirty);
      st.marks_refused++;
      st.marks_refused_dirty_redo += dirty && r.history.canRedo() && r.journal(h).redo_count() > 0;
    }
  }

  /* ubertopo.complex.setOccupancyAt at a random point of the box's
   * neighbourhood: on half-integer grid points mostly, on integer ones (often on
   * faces) sometimes. The object's transform is the identity. Checked against
   * the oracle over the regions (rebuilt on a copy when dirty):
   *  - a success marks the region the oracle finds, through the output face
   *    side, and nothing claims the point twice;
   *  - the outside, a face and a point two regions claim are refused;
   *  - a refusal changes no hash and costs no redo. */
  void mark_at(cd::BlockHandle h, int i)
  {
    const Complex<C> &k = r.data(h).complex();
    const double u = test::unit<C>();
    d3 g;
    for (int j = 0; j < 3; j++) {
      g[j] = double(int64_t(rng.below(7)) - 1) + (rng.below(4) == 0 ? 0.0 : 0.5);
    }
    const d3 world(g[0] * u, g[1] * u, g[2] * u);
    const topo::Occupancy v = topo::Occupancy(rng.below(3));
    const bool dirty = k.regions_dirty;
    const ident::PersistentId before = content_hash(k);
    /* the oracle, on clean regions */
    Complex<C> copy(k);
    bool built = true;
    if (copy.regions_dirty) {
      RegionReport rr;
      built = build_regions(copy, rr);
    }
    uint32_t want = NONE;
    bool touching = false;
    if (built) {
      const test::Oracle<C> o(copy);
      const geom::Point<C> p(world[0], world[1], world[2]);
      touching = !o.touching(p).empty();
      want = touching ? NONE : o.region(p);
    }
    const ident::PersistentId want_id = want == NONE ? ident::kNoId : copy.regions.template get<".id">()[want];
    ident::PersistentId face{};
    int side = -1;
    const cd::Status s = r.run_occupancy_at(h, world, v, &face, &side);
    const bool may = built && !touching && want != NONE && want != 0;
    UT_CHECK(!s.ok() || may);
    if (s.ok() && !may) {
      fprintf(stderr, "  step %d: mark at (%g, %g, %g): ok, the oracle says %u\n", i, g[0], g[1], g[2], want);
    }
    if (s.ok()) {
      const topo::IdLookup l = r.data(h).editor().find_id(Grp::Faces, face);
      UT_CHECK(l.count == 1 && (side == 0 || side == 1));
      if (l.count == 1) {
        const RegionRef rg = r.data(h).complex().region(FaceRef(l.row), uint32_t(side));
        UT_CHECK(r.data(h).complex().regions.template get<".id">()[rg.i] == want_id);
        auto c = ctx_for(h);
        const cd::Result<cd::PropValue> got = cd::getValue(
            *c, "faces[\"" + dcc::id_key(face) + "\"]." + (side == 0 ? "occupancyFront" : "occupancyBack"));
        UT_CHECK(got.ok() && got->asEnum() == int64_t(v));
      }
      st.at_marks++;
      st.at_dirty += dirty;
    }
    else {
      UT_CHECK(content_hash(k) == before && k.regions_dirty == dirty);
      st.at_refused++;
      st.at_refused_dirty_redo += dirty && r.history.canRedo() && r.journal(h).redo_count() > 0;
      /* inside one region, off every face: only nearness may refuse it */
      if (may) {
        st.at_inside_refused++;
        const bool near = std::string(s.message()).find("too near a face") != std::string::npos;
        UT_CHECK(near);
        if (!near) {
          fprintf(stderr, "  step %d: mark at (%g, %g, %g): %s\n", i, g[0], g[1], g[2], s.message());
        }
      }
    }
  }

  /* ubertopo.complex.drag: 1-4 ticks writing one or two paths; commit,
   * cancel, or an undo (which cancels) */
  void drag_by_path(cd::BlockHandle h, int i)
  {
    auto c = ctx_for(h);
    const std::string p1 = weight_path(h), p2 = weight_path(h);
    const bool two = p1 != p2 && rng.below(2) == 0;
    const ident::PersistentId h0 = content_hash(r.data(h).complex());
    const int size0 = r.history.size();
    const cd::CommandDef *def = r.rt.ext<cd::CommandRegistry>().find(dcc::kComplexDragCommand);
    cd::PropertyBag in = def->newInputs();
    UT_CHECK(in.set("block", block_ptr(r.lib, h)).ok());
    const cd::Status b = r.ex.beginInteractive(*c, *def, std::move(in));
    UT_CHECK(b.ok());
    if (!b.ok()) {
      fprintf(stderr, "  step %d: drag by path: %s\n", i, b.message());
      return;
    }
    /* begin cleared a journal an outside write made stale: this is the hash a
     * cancel comes back to */
    const ident::PersistentId h1 = content_hash(r.data(h).complex());
    (void)h0;
    double v1 = 0, v2 = 0;
    const int ticks = 1 + int(rng.below(4));
    for (int t = 0; t < ticks; t++) {
      v1 = double(take_n());
      UT_CHECK(cd::writeInteractive(*c, p1, cd::PropValue::ofFloat(v1)).ok());
      if (two) {
        v2 = double(take_n());
        UT_CHECK(cd::writeInteractive(*c, p2, cd::PropValue::ofFloat(v2)).ok());
      }
    }
    const uint64_t e = rng.below(20);
    if (e < 12) {
      UT_CHECK(r.ex.commit(*c).ok());
      /* every path it wrote, at its last value */
      UT_CHECK(get_f(*c, p1) == v1 && (!two || get_f(*c, p2) == v2));
      UT_CHECK(r.history.cursor() == r.history.size());
      st.path_drags++;
      st.path_drags_two += two;
    }
    else {
      UT_CHECK((e < 17 ? r.ex.cancel(*c) : r.ex.undo(*c)).ok());
      UT_CHECK(content_hash(r.data(h).complex()) == h1 && r.history.size() == size0);
    }
    UT_CHECK(!r.ex.interactiveOpen());
  }

  /* a new cell may reuse a destroyed one's address */
  void forget(const Cell *c)
  {
    sus.erase(c);
    uncommanded.erase(c);
  }

  bool cell_of_alive(const Cell *c)
  {
    for (cd::BlockHandle b : blocks) {
      if (cell_of(b) == c) {
        return true;
      }
    }
    return false;
  }
};

/* fault_partial over all seeds: a fault that fires part way through a group is
 * rare, 0 to 5 in a seed's steps, so one seed can miss it */
int g_fault_partial = 0;
/* marks_refused_dirty_redo over all seeds: 0 to a few in a seed's steps */
int g_marks_refused_dirty_redo = 0;

void run(uint64_t seed, int steps)
{
  World w(seed);
  const int fails0 = test::failures();
  for (int i = 0; i < steps; i++) {
    w.step(i);
    if (test::failures() > fails0 + 20) {
      fprintf(stderr, "seed %llu: stopping at step %d\n", (unsigned long long)seed, i);
      break;
    }
  }
  const Stats &s = w.st;
  printf("seed %llu: undo %d/%d/%d redo %d/%d/%d (ok/failed/lost), %d required; drags: %d committed, %d cancelled, %d poisoned, "
         "%d cleared mid-drag; %d evicted; %d clears; up to %d blocks, %d records\n",
         (unsigned long long)seed, s.undo_ok, s.undo_fail, s.undo_lost, s.redo_ok, s.redo_fail, s.redo_lost, s.expected, s.drag_commit, s.drag_cancel,
         s.drag_poisoned, s.drag_clear_mid, s.evicted, s.clears, s.max_blocks, s.max_history);
  /* coverage: the run must have reached every kind of step that matters */
  UT_CHECK(s.undo_ok > 0 && s.undo_fail > 0 && s.redo_ok > 0 && s.redo_fail > 0);
  UT_CHECK(s.drag_commit > 0 && s.drag_cancel > 0 && s.drag_poisoned > 0 && s.drag_clear_mid > 0);
  UT_CHECK(s.evicted > 0 && s.max_blocks > 2);
  printf("  D6: %d sets, %d gestures (%d cancelled), %d groups (%d over two complexes), %d drags by path (%d with "
         "two paths), %d faults: %d rolled forward (%d barriers), %d partial\n",
         s.sets, s.gestures, s.gesture_cancels, s.groups, s.groups_two, s.path_drags, s.path_drags_two, s.faults,
         s.fault_rolled, s.fault_barriers, s.fault_partial);
  UT_CHECK(s.sets > 0 && s.gestures > 0 && s.gesture_cancels > 0 && s.groups_two > 0);
  printf("  marks: %d (%d on dirty regions), %d refused (%d on dirty regions with edits to redo)\n", s.marks,
         s.marks_dirty, s.marks_refused, s.marks_refused_dirty_redo);
  UT_CHECK(s.marks > 0 && s.marks_dirty > 0 && s.marks_refused > 0);
  g_marks_refused_dirty_redo += s.marks_refused_dirty_redo;
  printf("  marks at points: %d (%d on dirty regions), %d refused (%d on dirty regions with edits to redo, %d "
         "inside)\n",
         s.at_marks, s.at_dirty, s.at_refused, s.at_refused_dirty_redo, s.at_inside_refused);
  UT_CHECK(s.at_marks > 0 && s.at_dirty > 0 && s.at_refused > 0 && s.at_refused_dirty_redo > 0);
  printf("  unwraps: %d (%d into a new layout)\n", s.unwraps, s.unwraps_created);
  UT_CHECK(s.unwraps > s.unwraps_created && s.unwraps_created > 0);
  printf("  layouts: %d deleted, %d renamed (%d active), %d refused\n", s.layout_deletes, s.layout_renames,
         s.layout_active, s.layout_refused);
  UT_CHECK(s.layout_deletes > 0 && s.layout_renames > 0 && s.layout_active > 0 && s.layout_refused > 0);
  UT_CHECK(s.path_drags_two > 0 && s.fault_rolled > 0 && s.fault_barriers > 0);
  g_fault_partial += s.fault_partial;
}

} // namespace

int main()
{
  topo::register_column_types();
  for (uint64_t seed : {1, 2, 3, 4}) {
    run(seed, 10000);
  }
  UT_CHECK(g_fault_partial > 0);
  UT_CHECK(g_marks_refused_dirty_redo > 0);
  UT_CHECK(live_commands().empty());
  return ut_test_end();
}
