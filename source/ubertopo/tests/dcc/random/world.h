#pragma once

/* test_dcc_random's world: the rig, its blocks, the random stream, and the
 * oracle's expectations of undo and redo (split from test_dcc_random.cc). The
 * steps that run a command are WorldCommands (commands.h); World::step, which
 * draws a kind of step and checks what it may change, is in the test. */

#include "../dcc_rig.h"
#include "../spatial_check.h"

#include "../../support/locate_oracle.h"
#include "../../support/splitmix64.h"

#include "coredcc/scene/active_attributes.h"
#include "coredcc/scene/geometry_buffers.h"

#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <vector>
#include <set>

namespace {

using Cell = dcc::JournalCell<C>;
using d3 = litestl::math::double3;

/* What may make a block's history disagree with coredcc's, until the
 * journal next clears. */
struct Suspect {
  bool done = false; /* an outside write or an uncommanded commit */
  bool redo = false; /* a failed command dropped the journal's redo stack */
};

/* the kinds of step World::step draws from */
constexpr int kKinds = 29;

struct Stats {
  int steps[kKinds] = {};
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
  int moves = 0, moves_refused = 0, moves_still = 0;
  int layout_deletes = 0, layout_renames = 0, layout_refused = 0, layout_active = 0;
  int evicted = 0, clears = 0, max_blocks = 0, max_history = 0;
};


struct WorldBase {
  Rig r;
  litestl::test::SplitMix64 rng;
  std::vector<cd::BlockHandle> blocks;
  std::map<const Cell *, Suspect> sus;
  std::map<const Cell *, std::multiset<uint64_t>> uncommanded;
  int64_t next_n = 1000;
  Stats st;
  /* UT_DCC_TRACE=1: one line per step */
  const bool trace = getenv("UT_DCC_TRACE") != nullptr;

  explicit WorldBase(uint64_t seed) : rng(seed)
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
    else if (const dcc::ComplexSetPositions<C> *p = c.as<dcc::ComplexSetPositions<C>>()) {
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

} // namespace
