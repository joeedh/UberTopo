#pragma once

/* What a command leaves alone when it finds nothing to do: coredcc's "A run that changed nothing"
 * (command/command.h). For the tests of commands on a rig's first complex. */

#include "dcc_rig.h"

#include "coredcc/command/snapshot_audit.h"
#include "coredcc/lib/io/library_io.h"
#include "coredcc/scene/commands.h"

#include <functional>
#include <vector>

namespace {

std::vector<uint8_t> saved(Rig &r)
{
  const cd::Result<litestl::util::Vector<uint8_t>> file = cd::saveLibrary(r.lib);
  UT_CHECK(file.ok() && file->size() > 0);
  return file.ok() ? std::vector<uint8_t>(file->begin(), file->end()) : std::vector<uint8_t>();
}

/* Runs @p nothing, which has nothing to do, and compares the history, the complex and the saved file. coredcc's audit
 * looks for blocks that a run changed though it said that it changed nothing. */
void check_untouched(Rig &r, const std::function<void()> &nothing)
{
  const cd::HistoryState s0 = r.history.state();
  const int size = r.history.size(), cursor = r.history.cursor();
  const uint32_t done = r.journal(r.a).undo_count(), undone = r.journal(r.a).redo_count();
  const uint64_t version = r.data(r.a).complex().version();
  const ident::PersistentId hash = content_hash(r.data(r.a).complex());
  const std::vector<uint8_t> file = saved(r);
  cd::SnapshotAudit &audit = r.rt.ext<cd::SnapshotAudit>();
  const int findings = audit.findings();
  audit.setEnabled(true);
  nothing();
  audit.setEnabled(false);
  UT_CHECK(audit.findings() == findings);
  const cd::HistoryState s1 = r.history.state();
  UT_CHECK(s1.serial == s0.serial && s1.undoId == s0.undoId && s1.redoId == s0.redoId && s1.oldestId == s0.oldestId);
  UT_CHECK(r.history.size() == size && r.history.cursor() == cursor);
  UT_CHECK(r.journal(r.a).undo_count() == done && r.journal(r.a).redo_count() == undone);
  UT_CHECK(r.data(r.a).complex().version() == version && content_hash(r.data(r.a).complex()) == hash);
  UT_CHECK(saved(r) == file);
  r.check();
}

/* @p divide changes the complex in one step. After it, @p nothing has nothing to do. Both check their own outputs. */
void check_nothing_to_do(Rig &r, const std::function<void()> &divide, const std::function<void()> &nothing)
{
  UT_CHECK(cd::registerSceneCommands(r.rt).ok()); /* for saving */
  const auto hash = [&] { return content_hash(r.data(r.a).complex()); };
  const auto undo = [&] { return r.undo().ok() && r.history.lastNotice().empty(); };
  const auto redo = [&] { return r.redo().ok() && r.history.lastNotice().empty(); };
  const int steps = r.history.size();
  const ident::PersistentId h0 = hash();
  divide();
  const ident::PersistentId h1 = hash();
  UT_CHECK(!(h1 == h0) && r.history.size() == steps + 1);

  /* the next undo takes back the step before the call */
  check_untouched(r, nothing);
  check_untouched(r, nothing);
  UT_CHECK(undo() && hash() == h0 && r.history.cursor() == steps);
  UT_CHECK(redo() && hash() == h1);

  /* what was undone can still be redone */
  UT_CHECK(r.run(r.add, r.a, 1).ok());
  const ident::PersistentId h2 = hash();
  UT_CHECK(undo() && hash() == h1);
  check_untouched(r, nothing);
  UT_CHECK(r.history.canRedo() && redo() && hash() == h2);
  UT_CHECK(undo() && hash() == h1);

  /* a group of only such calls is no step, and in another group they add nothing */
  check_untouched(r, [&] {
    UT_CHECK(r.ex.beginGroup(r.ctx, "ut.nothing").ok());
    nothing();
    nothing();
    UT_CHECK(r.ex.openGroup() && r.ex.openGroup()->subCount() == 0);
    UT_CHECK(r.ex.endGroup(r.ctx).ok());
  });
  UT_CHECK(r.ex.beginGroup(r.ctx, "ut.group").ok());
  nothing();
  UT_CHECK(r.run(r.add, r.a, 2).ok());
  nothing();
  UT_CHECK(r.ex.openGroup() && r.ex.openGroup()->subCount() == 1);
  UT_CHECK(r.ex.endGroup(r.ctx).ok());
  const ident::PersistentId h3 = hash();
  UT_CHECK(!(h3 == h1) && r.history.size() == steps + 2);
  UT_CHECK(undo() && hash() == h1 && undo() && hash() == h0);
  UT_CHECK(redo() && hash() == h1 && redo() && hash() == h3);
  r.check();
}

} // namespace
