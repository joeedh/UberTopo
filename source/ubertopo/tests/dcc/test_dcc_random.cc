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
 *    block's Spatial bounds equal a fresh scan (complex-spatial plan). */

#include "dcc_rig.h"
#include "spatial_check.h"

#include "../support/splitmix64.h"

#include <cstdio>
#include <cstdlib>
#include <vector>

namespace {

using Cell = dcc::JournalCell<C>;

/* What may make a block's history disagree with coredcc's, until the
 * journal next clears. */
struct Suspect {
  bool done = false; /* an outside write or an uncommanded commit */
  bool redo = false; /* a failed command dropped the journal's redo stack */
};

struct Stats {
  int steps[20] = {};
  int undo_ok = 0, undo_fail = 0, redo_ok = 0, redo_fail = 0;
  /* ok with a notice: the preflight answered HistoryLost (datapath-undo D4) */
  int undo_lost = 0, redo_lost = 0;
  int drag_commit = 0, drag_cancel = 0, drag_poisoned = 0, drag_clear_mid = 0;
  int expected = 0; /* undos and redos the oracle required to succeed */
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
    blocks = {r.a, r.b};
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

  /* whether the live EditCommand at @p key must undo (or redo) */
  bool expect_cmd(const void *key, bool redo)
  {
    auto it = live_commands().find(key);
    if (it == live_commands().end()) {
      return false;
    }
    std::shared_ptr<Cell> c = it->second.cell();
    if (!c) {
      return false;
    }
    for (const TxnHandle &t : *it->second.handles) {
      if (t.gen != c->journal.generation()) {
        return false;
      }
    }
    const Suspect s = sus[c.get()];
    return !s.done && !(redo && s.redo);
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
    cd::Command &c = const_cast<cd::CommandRecord &>(r.history.at(i)).command();
    if (AddVertex *p = c.as<AddVertex>()) {
      return expect_cmd(p, redo);
    }
    if (AddTwo *p = c.as<AddTwo>()) {
      return expect_cmd(p, redo);
    }
    if (Nest *p = c.as<Nest>()) {
      return expect_cmd(p, redo);
    }
    if (Drag *p = c.as<Drag>()) {
      return expect_cmd(p, redo);
    }
    if (Pair *p = c.as<Pair>()) {
      for (const void *s : p->subs) {
        if (!expect_cmd(s, redo)) {
          return false;
        }
      }
    }
    return true;
  }

  /* the journal cells of the EditCommands in the record at @p i */
  std::set<const Cell *> cells_of_record(int i)
  {
    std::set<const Cell *> out;
    if (i < 0 || i >= r.history.size()) {
      return out;
    }
    std::vector<const void *> keys;
    cd::Command &c = const_cast<cd::CommandRecord &>(r.history.at(i)).command();
    if (AddVertex *p = c.as<AddVertex>()) {
      keys.push_back(p);
    }
    if (AddTwo *p = c.as<AddTwo>()) {
      keys.push_back(p);
    }
    if (Nest *p = c.as<Nest>()) {
      keys.push_back(p);
    }
    if (Drag *p = c.as<Drag>()) {
      keys.push_back(p);
    }
    if (Pair *p = c.as<Pair>()) {
      keys.insert(keys.end(), p->subs.begin(), p->subs.end());
    }
    for (const void *k : keys) {
      auto it = live_commands().find(k);
      if (it != live_commands().end()) {
        if (std::shared_ptr<Cell> cell = it->second.cell()) {
          out.insert(cell.get());
        }
      }
    }
    return out;
  }

  void step(int i)
  {
    static const int kWeights[] = {25, 8, 8, 5, 1, 1, 15, 12, 2, 3, 1, 2, 2, 2, 10, 2, 2, 1, 1};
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
        const std::set<const Cell *> cells = cells_of_record(r.history.cursor() - 1);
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
        if (!s.ok() && can) {
          allow = cells; /* a refusal clears the journals of its own commands */
        }
        break;
      }
      case 7: {
        const bool can = r.history.canRedo();
        const bool expect = expect_record(r.history.cursor(), true);
        const std::set<const Cell *> cells = cells_of_record(r.history.cursor());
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
        if (!s.ok() && can) {
          allow = cells;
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
          fprintf(stderr, "  step %d (kind %d): an unexpected clear\n", i, kind);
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
    }
    UT_CHECK(r.history.memoryUsed() >= bytes);
    st.max_blocks = std::max(st.max_blocks, int(blocks.size()));
    st.max_history = std::max(st.max_history, r.history.size());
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
}

} // namespace

int main()
{
  topo::register_column_types();
  for (uint64_t seed : {1, 2, 3, 4}) {
    run(seed, 10000);
  }
  UT_CHECK(live_commands().empty());
  return ut_test_end();
}
