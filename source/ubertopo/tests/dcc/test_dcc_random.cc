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
 * that are updated only now and then, and then equal buffers filled afresh.
 * ubertopo.complex.setPositions (forgedcc's script geometry plan §3.5) moves a
 * whole complex, which succeeds, or one vertex, refused when it bends a face
 * (move_positions).
 *
 * The world and its oracle's helpers are random/world.h, the steps that run a
 * command random/commands.h. */

#include "random/commands.h"

#include <cstdio>
#include <cstdlib>

namespace {

struct World : WorldCommands {
  using WorldCommands::WorldCommands;

  void step(int i)
  {
    /* 19-23: D6's datapath set, gesture, group, drag by path, armed fault;
     * 24, 25, 26, 27: a mark, a sheet, an unwrap, a layout deleted or renamed;
     * 28: a move by positions */
    static const int kWeights[kKinds] = {25, 8, 8, 5, 1, 1, 15, 12, 2, 3, 1, 2, 2, 2, 10, 2, 2, 1, 1, 8, 3, 5, 4, 2, 10, 4, 4, 4, 4};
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
      case 28:
        if (pick_live(&h)) {
          move_positions(h, i);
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
};


/* fault_partial over all seeds: a fault that fires part way through a group is
 * rare, 0 to 5 in a seed's steps, so one seed can miss it */
int g_fault_partial = 0;
/* marks_refused_dirty_redo over all seeds: 0 to a few in a seed's steps */
int g_marks_refused_dirty_redo = 0;
int g_at_refused_dirty_redo = 0;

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
  UT_CHECK(s.at_marks > 0 && s.at_dirty > 0 && s.at_refused > 0);
  g_at_refused_dirty_redo += s.at_refused_dirty_redo;
  printf("  moves by positions: %d, %d refused, %d by nothing\n", s.moves, s.moves_refused, s.moves_still);
  UT_CHECK(s.moves > 0 && s.moves_refused > 0);
  printf("  unwraps: %d (%d into a new layout)\n", s.unwraps, s.unwraps_created);
  UT_CHECK(s.unwraps > s.unwraps_created && s.unwraps_created > 0);
  printf("  layouts: %d deleted, %d renamed (%d active), %d refused\n", s.layout_deletes, s.layout_renames,
         s.layout_active, s.layout_refused);
  UT_CHECK(s.layout_deletes > 0 && s.layout_renames > 0 && s.layout_active > 0 && s.layout_refused > 0);
  UT_CHECK(s.path_drags_two > 0 && s.fault_rolled > 0 && s.fault_barriers > 0);
  g_fault_partial += s.fault_partial;
}

} // namespace

/* test_dcc_random [steps]: a run's steps, 4000 if not given */
int main(int argc, char **argv)
{
  const int steps = argc > 1 ? atoi(argv[1]) : 4000;
  topo::register_column_types();
  for (uint64_t seed : {1, 2, 3, 4}) {
    run(seed, steps);
  }
  UT_CHECK(g_fault_partial > 0);
  UT_CHECK(g_marks_refused_dirty_redo > 0);
  UT_CHECK(g_at_refused_dirty_redo > 0);
  UT_CHECK(live_commands().empty());
  return ut_test_end();
}
